#!/usr/bin/env python3
r"""Test src/radio/rds.c on the PC: make a made-up FM baseband (MPX) with a 19 kHz pilot, RDS on 57 kHz (PI 7B33,
station name "WOPN", a made-up station, radio text), mono audio-like noise, stereo (38 kHz) content and white noise, at a sample rate a
little off the one the decoder is told, then run tests/rds_host.c on it and check what it decoded.

    python tests/rds_host.py [--snr-db 20] [--seconds 6]

The RDS signal is built from the public standard (IEC 62106): blocks with check word and offset, differential
coding, biphase symbols, DSB on 57 kHz locked to the pilot (at an arbitrary phase, as the FM block's filters
leave it). Needs numpy and a host gcc (MSYS2 mingw64 on Windows: C:\msys64\mingw64\bin on PATH).
"""
import argparse
import os
import subprocess
import sys

import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
POLY = 0x5B9
OFFSETS = [0x0FC, 0x198, 0x168, 0x1B4]          # A B C D (2A groups use C)
PI = 0x7B33
PS = 'WOPN    '
RT = 'OPEN-UV5R-MINI RDS TEST'


def check(data16):
    reg = data16 << 10
    for i in range(25, 9, -1):
        if reg & (1 << i):
            reg ^= POLY << (i - 10)
    return reg & 0x3FF


PTY = 10                                         # COUNTRY in the RBDS list
PTYN = 'COUNTRY!'
AF = [(224 + 3) << 8 | 136, 158 << 8 | 111]     # 0A block C, method A: "3 AFs follow", 101.1; 103.3, 98.6
CT = (2026, 11, 27, 7, 45, -10)                  # UTC 2026-11-27 07:45, local offset -5 h (in half hours)
# This station sends the clock in every round of its groups (1.3 s), so that a run of 6 s has it; a real one sends it
# once a minute, on the minute. tests/rds_fields_host.py has that station, and how long each field takes.


def mjd(y, m, d):
    import datetime
    return (datetime.date(y, m, d) - datetime.date(1858, 11, 17)).days


# --dynamic-ps: the station name carries the song a word at a time, as many US stations do ("scrolling PS"): each
# word for two rounds of the name, then the next
WORDS = ['WOPN    ', 'NOW     ', 'PLAYING ', 'SONG    ', 'BY      ', 'ARTIST  ']
DYNAMIC = False


def groups():
    rt = (RT + '\r').ljust(32)
    out = []
    flags = (1 << 10) | (PTY << 5)               # TP on, the programme type
    rounds = 0
    while True:
        ps = WORDS[rounds // 2 % len(WORDS)] if DYNAMIC else PS
        rounds += 1
        for seg in range(4):                     # 0A: station name, AF, music, DI bit 0 (stereo) in segment 3
            b = (0 << 12) | flags | (1 << 3) | ((1 << 2) if seg == 3 else 0) | seg
            out.append((PI, b, AF[seg % 2], (ord(ps[2 * seg]) << 8) | ord(ps[2 * seg + 1])))
        y, mo, d, h, mi, off = CT                # 4A: clock time
        j = mjd(y, mo, d)
        out.append((PI, (4 << 12) | flags | (j >> 15), ((j & 0x7FFF) << 1) | (h >> 4),
                    ((h & 15) << 12) | (mi << 6) | ((1 << 5) if off < 0 else 0) | abs(off)))
        for seg in range(2):                     # 10A: programme type name
            out.append((PI, (10 << 12) | flags | seg, (ord(PTYN[4 * seg]) << 8) | ord(PTYN[4 * seg + 1]),
                        (ord(PTYN[4 * seg + 2]) << 8) | ord(PTYN[4 * seg + 3])))
        for seg in range(8):                     # 2A: radio text
            b = (2 << 12) | flags | seg
            c = (ord(rt[4 * seg]) << 8) | ord(rt[4 * seg + 1])
            d = (ord(rt[4 * seg + 2]) << 8) | ord(rt[4 * seg + 3])
            out.append((PI, b, c, d))
        yield from out
        out = []


def bits(nbits):
    res = []
    for g in groups():
        for j, w in enumerate(g):
            blk = (w << 10) | (check(w) ^ OFFSETS[j])
            res.extend((blk >> (25 - i)) & 1 for i in range(26))
        if len(res) >= nbits:
            return np.array(res[:nbits])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--snr-db', type=float, default=20.0, help='RDS power to noise power in the RDS band (+-2.4 kHz)')
    ap.add_argument('--seconds', type=float, default=6.0)
    ap.add_argument('--dynamic-ps', action='store_true', help='the name carries the song a word at a time')
    ap.add_argument('--fade', default='', help='EVERY,FOR: the RDS gone for FOR s every EVERY s (a fade; the pilot stays)')
    a = ap.parse_args()
    global DYNAMIC
    DYNAMIC = a.dynamic_ps

    fs_told = 599552                            # 1171 interrupts a second times 512, as measured on Sean's radio
    fs = fs_told * (1 + 300e-6)                  # the real rate is a little off
    n = int(a.seconds * fs)
    t = np.arange(n) / fs
    rng = np.random.default_rng(1)
    fp = 19000.0
    ph0 = 0.7
    pilot = 3600 * np.cos(2 * np.pi * fp * t + ph0)

    nb = int(a.seconds * fp / 16) + 2
    d = bits(nb)
    e = np.bitwise_xor.accumulate(np.concatenate([[0], d]))[1:]   # differential coding
    tb = (2 * np.pi * fp * t + ph0) / (2 * np.pi) / 16           # bit clock locked to the pilot
    k = np.floor(tb).astype(int)
    half = (tb - k) < 0.5
    sym = np.where(e[k] == 1, np.where(half, 1.0, -1.0), np.where(half, -1.0, 1.0))
    w = int(fs / 4750)                                            # soften the edges a little
    sym = np.convolve(sym, np.ones(w) / w, mode='same')
    rds_amp = 1600.0
    rds = rds_amp * sym * np.cos(3 * (2 * np.pi * fp * t + ph0) + 1.1)
    if a.fade:                                   # fades: the RDS down 30 dB for a while, again and again
        every, dur = (float(v) for v in a.fade.split(','))
        rds = rds * np.where((t % every) >= every - dur, 0.03, 1.0)

    def band_noise(rms, hi):
        x = rng.standard_normal(n)
        X = np.fft.rfft(x)
        f = np.fft.rfftfreq(n, 1 / fs)
        X[f > hi] = 0
        x = np.fft.irfft(X, n)
        return x * rms / x.std()

    mono = band_noise(9000, 15000)
    stereo = band_noise(3000, 15000) * np.cos(2 * (2 * np.pi * fp * t + ph0))
    # white noise set so the RDS band (4.8 kHz wide) has the asked SNR; RDS power = rds_amp^2 / 2 (DSB) roughly
    p_rds = np.mean(rds ** 2)
    p_noise_band = p_rds / 10 ** (a.snr_db / 10)
    sigma = np.sqrt(p_noise_band * (fs / 2) / 4800)
    noise = rng.standard_normal(n) * sigma
    x = pilot + rds + mono + stereo + noise
    x = np.clip(np.round(x), -51000, 51000).astype('<i4')

    out = os.path.join(ROOT, 'build', 'host')
    os.makedirs(out, exist_ok=True)
    raw = os.path.join(out, 'rds_mpx.bin')
    x.tofile(raw)
    exe = os.path.join(out, 'rds_host' + ('.exe' if os.name == 'nt' else ''))
    subprocess.run(['gcc', '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-I', os.path.join(ROOT, 'src'),
                    os.path.join(ROOT, 'tests', 'rds_host.c'), os.path.join(ROOT, 'src', 'radio', 'rds.c'),
                    '-o', exe], check=True)
    r = subprocess.run([exe, raw, str(fs_told)], capture_output=True, text=True, check=True).stdout
    print('SNR %.1f dB in the RDS band, %.1f s%s:' % (a.snr_db, a.seconds, ', fades ' + a.fade if a.fade else ''))
    print('\n'.join(l for l in r.splitlines() if not l.startswith('~')))
    # what was on screen on the way: a character shown that the station did not send there, and a text wiped
    want = {'ps': PS, 'rt': (RT + ' ').ljust(64), 'ptyn': PTYN, 'pty': '10', 'flags': '101'}
    wrong = {k: 0 for k in want}
    wiped = {k: 0 for k in want}
    last = {k: '' for k in want}
    for l in r.splitlines():
        if not l.startswith('~'):
            continue
        k, v = l[1:].split(' ', 1)
        v = v[1:-1]
        if k == 'pty':                           # the type tag: only the station's, never another on the way
            if v != '10':
                wrong[k] += 1
        elif k == 'flags':                       # TP, TA, MS: a flag the station does not send never on, one it sends never off again
            if any(c == '1' and w == '0' for c, w in zip(v, want[k])) or any(p == '1' and c == '0' for p, c in zip(last[k], v)):
                wrong[k] += 1
        elif k == 'ps' and DYNAMIC:
            if v.strip() and v not in WORDS:     # only whole words, never two mixed
                wrong[k] += 1
        elif any(c != ' ' and c != w for c, w in zip(v, want[k])):
            wrong[k] += 1
        if last[k].strip() and not v.strip():
            wiped[k] += 1
        last[k] = v
    print('shown wrong: ' + ', '.join('%s %d' % (k, wrong[k]) for k in want)
          + '; wiped: ' + ', '.join('%s %d' % (k, wiped[k]) for k in want))
    names = sum(1 for l in r.splitlines() if l.startswith('~ps '))
    if DYNAMIC:
        print('names shown: %d (of %d words)' % (names, len(WORDS)))
    ok = ('states ct 2 ptyn 2 af 2' in r) and ('pi 7B33' in r) and (DYNAMIC and names >= len(WORDS) or 'ps [WOPN    ]' in r) and (RT in r) and ('ct 2026-11-27 07:45 off -10' in r) \
        and ('pty 10 COUNTRY tp 1 ms 1' in r) and ('ptyn [COUNTRY!]' in r) and ('af 111 136 158 \n' in r) \
        and ('call WOPN' in r) and not any(wrong.values()) and not any(wiped.values())
    print('PASS' if ok else 'FAIL')
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main())
