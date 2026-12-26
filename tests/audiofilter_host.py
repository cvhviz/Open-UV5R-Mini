#!/usr/bin/env python3
"""AUDIO LINK's filter (src/app/audiolink.c) on the PC: the voice comes through level at 6 and at 8 kHz, and what is above it does
not come back folded. Until Bandit 1.14 it was the mean of four samples: 3.4 dB less at 2.9 kHz, 3.5 kHz back at 2.5 only 5 dB weaker.
   python tests/audiofilter_host.py"""
import json, math, os, subprocess, sys
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
os.chdir(ROOT); os.makedirs('build', exist_ok=True)
exe = 'build/audiofilter_host'
subprocess.run([os.environ.get('CC', 'gcc'), '-std=c11', '-O1', '-Wall', '-Wextra', '-Werror', '-Isrc', '-o', exe, 'tests/audiofilter_host.c',
                'src/app/audiolink.c', '-lm'], check=True)
out = subprocess.run([exe], check=True, capture_output=True, text=True).stdout.splitlines()
JS = "import {decodeLine} from './web/lib/audio.js'; import {readFileSync} from 'node:fs'; const r=[]; for (const l of readFileSync(0,'utf8').split('\\n')) if (l) { const d=decodeLine(l.slice(1)); r.push(d ? [...d.samples] : null); } console.log(JSON.stringify(r));"
bad = 0
def ok(good, what):
    global bad
    bad += not good
    print(('ok    ' if good else 'FAIL  ') + what)

runs, state = [], None
for l in out:
    if l.startswith('t '): runs.append((int(l.split()[1]), int(l.split()[2]), []))
    elif l.startswith('s '): state = l
    else: runs[-1][2].append(l)
lines = [l for r in runs for l in r[2]]
got = json.loads(subprocess.run(['node', '--input-type=module', '-e', JS], input='\n'.join(lines), check=True, capture_output=True, text=True).stdout)
ok(None not in got and all(l[0] == ('&' if r[0] == 8000 else '%') for r in runs for l in r[2]), 'every line decodes, "%" at 6 kHz and "&" at 8')
at, level = 0, {}
for n, (rate, hz, ls) in enumerate(runs):
    x = [v for line in got[at:at + len(ls)] for v in line]; at += len(ls)
    ok(abs(len(x) - rate) <= 240, f'{rate}: {hz} Hz: {len(x)} samples a second') if hz in (300, 1000) else None
    x = x[len(x) // 4:]
    f = abs(hz - rate * round(hz / rate))        # where it is heard
    w = 2 * math.pi * f / rate; k = len(x) // rate * rate or len(x)
    a = 2 / len(x) * math.hypot(sum(v * math.cos(w * i) for i, v in enumerate(x)), sum(v * math.sin(w * i) for i, v in enumerate(x)))
    if n < 32: level[rate, hz] = 20 * math.log10(a / (150 * 16 * 2 / 32768) + 1e-9)
    else: ok(max(map(abs, x)) <= 1 and a > 0.45, f'as loud as the converter goes: whole, {a:.2f}')
for rate, flat, top in ((6000, 2400, 3500), (8000, 3000, 5000)):
    v = [level[rate, h] for h in (300, 600, 1000, 1500, 2000, 2400, 2800, 3000, 3400) if h <= flat]
    ok(max(map(abs, v)) < 1.2, f'{rate}: level up to {flat} Hz: ' + ' '.join(f'{a:+.1f}' for a in v) + ' dB')
    v = {h: level[rate, h] for h in (3500, 4000, 4500, 5000, 6500, 7000, 8300) if h >= top}
    ok(all(a < {3500: -9, 5000: -15 if rate == 8000 else -25, 8300: -20}.get(h, -24) for h, a in v.items()), f'{rate}: folded back: ' + ' '.join(f'{h}:{a:.0f}' for h, a in v.items()) + ' dB')
ok(state == 's 1 0 1 0', "an app's own start changes nothing while it is on, and is 6 kHz else: " + str(state))
# broadcast FM: its sound comes from the FM receiver, and the converter is let go of meanwhile (since Bandit 1.15)
subprocess.run([os.environ.get('CC', 'gcc'), '-std=c11', '-O1', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function', '-DAPP_FM_ENABLE=1', '-Isrc', '-o', exe,
                'tests/audiofilter_host.c', 'src/app/audiolink.c', '-lm'], check=True)
out = subprocess.run([exe], check=True, capture_output=True, text=True).stdout.splitlines()
want = ['channel wire 1 station 0 let go 1', 'station wire 0 station 1 let go 0', 'app wire 0 station 0 let go 0', 'release wire 0 station 0 let go 0',
        'channel wire 1 station 0 let go 1', 'off wire 0 station 0 let go 0'] * 2
ok([l[2:] for l in out if l.startswith('w ')] == want, 'a channel from the converter, a station from the FM receiver, never both, and neither in another app')
lines = [l for l in out if l[0] in '%&']
got = json.loads(subprocess.run(['node', '--input-type=module', '-e', JS], input='\n'.join(lines), check=True, capture_output=True, text=True).stdout)
for c, rate in (('%', 6000), ('&', 8000)):
    x = [v for l, g in zip(lines, got) if l[0] == c for v in g]
    ok(abs(len(x) - rate) <= 240, f'a station at {rate}: {len(x)} samples a second')
    x = x[rate // 4:rate // 4 + rate // 2]; w = 2 * math.pi * 1000 / rate
    a = 2 / len(x) * math.hypot(sum(v * math.cos(w * i) for i, v in enumerate(x)), sum(v * math.sin(w * i) for i, v in enumerate(x)))
    ok(abs(a - 20000 / 32768) < 0.02, f'as loud as the receiver gives it: {a:.2f}')
print('ALL OK' if not bad else f'{bad} FAILED')
sys.exit(1 if bad else 0)
