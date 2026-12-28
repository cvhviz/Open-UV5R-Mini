#!/usr/bin/env python3
"""OUR image's whole power-on in the emulator: the core, a system patch that waits (--patch: a made-up change of the
running system, put in the stage and the journal as the updater does), the system's start, then the main loop.

    python emu/boot_chain.py --isa ../pi32v2-isa [--patch] [--ticks 3] [--held] [--serve [--ext FILE] [--equals]]

Keys up (--held: PTT-A + = down, so the update mode must start). The flash functions, which drive the flash controller
the emulator lacks, are Python here: the same calls, on a raw flash image with the stored bytes encrypted.
--serve: then the main loop goes on, with stdin's lines as bytes from the cable and what the radio sends on stdout
(tests/settings_emu.mjs drives the remote link's settings that way); the external flash is a blank one, or FILE.
--lcd: with --serve, the display is drawn (slower), and the line LCD prints #lcd, the emulated milliseconds and the
128x128 screen as RGB565 hex, or same when nothing changed since the last LCD. emu/ui_sim.py shows it in a browser with a keypad.
"""
import argparse
import os
import struct
import subprocess
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(ROOT, 'tools'))
import aes
import uv5r_emu as E  # noqa: E402
import mkpatch as P  # noqa: E402
from fm_cost import symbols  # noqa: E402
from jl_ufw_unpack import jl_crypt  # noqa: E402

APP, APP_END = 0x4000, 0x7C000             # flash.bin (its app area at 0x3000) sits at flash 0x1000
BLE_IN = 0x3FE00                            # --ble-link: a received packet (128 bytes), in the emulator's RAM only


def crypt(at, b):
    return b''.join(jl_crypt(b[o:o + 32], 0xB50F ^ ((at + o - APP >> 2) & 0xFFFF)) for o in range(0, len(b), 32))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--isa', default=os.path.join(os.path.dirname(ROOT), 'pi32v2-isa'))
    ap.add_argument('--dir', default=os.path.join(ROOT, 'build', 'fw'))
    ap.add_argument('--tools', default=os.environ.get('PI32V2_TOOLS', 'E:/toolchains/pi32v2-llvm/bin'), help='pi32v2-llvm bin folder (default: PI32V2_TOOLS)')
    ap.add_argument('--patch', action='store_true')
    ap.add_argument('--held', action='store_true')
    ap.add_argument('--equals', action='store_true')
    ap.add_argument('--ticks', type=int, default=3)
    ap.add_argument('--serve', action='store_true')
    ap.add_argument('--ble-link', action='store_true', help='with --serve: model Bluetooth monitor input; UART hex injects wired data')
    ap.add_argument('--air', default='', help='with --ble-link: MS,N,C: the link has an interval of MS ms and takes N notifications in each; the radio has C credits (bt_le.c CREDITS), and has them back only when it runs the controller (BTLE_Tick, BTLE_Pump)')
    ap.add_argument('--bt', action='store_true', help='with --serve: Bluetooth goes on and off, with nothing behind it')
    ap.add_argument('--ext')
    ap.add_argument('--hw', choices=('1.7', '1.0'), help='the factory\'s record of the hardware version in the data flash (src/app/version.c)')
    ap.add_argument('--calib', action='store_true', help='with --serve: a made-up transmit calibration, so that it transmits')
    ap.add_argument('--ptt-no-pulls', action='store_true', help='model lost paddle pull-ups at startup and trace CW sidetone')
    ap.add_argument('--texts', action='store_true', help='with --serve: what is printed, and the power-hold latch (PB10), as event lines')
    ap.add_argument('--lcd', action='store_true', help='with --serve: the display is drawn, and LCD prints the screen')
    ap.add_argument('--tones', action='store_true', help='with --serve: the BK4819 tone registers (0x30, 0x70-0x72; 0x24, and the squelch tail 0x51, 0x07, 0x52), the squelch levels (0x78) and the DAC sidetone (FMRX_Tone2, answered as played) as event lines')
    ap.add_argument('--af', action='store_true', help='with --serve: "#af MS N" when the receive audio is switched (REG_47 bits 8-11, 0 muted) and "#tx MS ON" when the transmitter is; SQHOLD n: the squelch bit stays n ms after the signal ended, as the chip notices late')
    ap.add_argument('--lively', action='store_true', help='with --serve: what is received goes up and down in level and loudness, so that the main screen moves all the time')
    ap.add_argument('--slow', type=int, default=0, help='with --listen: every third pass of the main loop takes so many ms more, as a radio that draws and packs a picture')
    ap.add_argument('--every', type=int, default=3, help='with --slow: every so many passes instead of every third')
    ap.add_argument('--draws', action='store_true', help='with --slow: that time is a draw: gLcdAfter is called every 2 ms of it, as after each block for the display')
    ap.add_argument('--baud', type=int, default=0, help='with --serve: the cable takes this long: UART_SendStart says no while the last bytes are on their way (0: no time at all)')
    ap.add_argument('--listen', choices=('out', 'wire'), help='with --serve: the received sound for !audio, a 600 Hz tone of 150 counts, on the DAC\'s right output once it is let go of (out) or on PC6 (wire); #pin lines when the output, its switch or the sampling changes')
    ap.add_argument('--same', action='store_true', help='with --listen: the received sound is quiet until a line "SAME FILE [LEVEL]" plays FILE (a WAV, mono, 16 bits, 24 kHz) once, full scale LEVEL counts (150 if not given), on the output or the wire as --listen says; "#same MS" when it ends (tests of WX ALERT, SYS_FEATURE_HEAR)')
    ap.add_argument('--shown', action='store_true', help='with --serve: "#shown X Y TEXT" for each string drawn, and drawn as ever (with --lcd the screen keeps it; --texts does not draw)')
    ap.add_argument('--fmplay', action='store_true', help='with --serve: the FM receiver (bcast.c) starts and plays, its sound rising and falling (BCAST_AudioPeak), as the emulator has no FM block')
    ap.add_argument('--bcast', action='store_true', help='with --fmplay: broadcast FM on the main screen by bcast.c itself (it parks the BK4819), on a made-up FMRX_*')
    ap.add_argument('--rds', help='with --fmplay: a file of what the station sends, lines "MS PS TEXT", "MS RT TEXT" and "MS AT OFFSET:HEX", bytes of RdsInfo_t (ms since FM RADIO opened)')
    ap.add_argument('--calls', default='', help='with --serve: a #call NAME line each time one of these system functions (comma-separated) starts')
    ap.add_argument('--pins', action='store_true', help='with --serve: changes of the lamp/backlight/LED pins and the P33 red LED, as event lines')
    ap.add_argument('--drop', type=lambda x: int(x, 16), help='a module address to leave empty')
    ap.add_argument('--add', action='append', default=[], metavar='ADDR=FILE', help='a module put into the flash at an address')
    ap.add_argument('--limit', type=int, default=120_000_000)
    a = ap.parse_args()
    nm = os.path.join(a.tools, 'llvm-nm')
    binf = os.path.join(a.dir, 'firmware.bin')
    core, sysm = symbols(nm, os.path.join(a.dir, 'core', 'core.elf')), symbols(nm, os.path.join(a.dir, 'firmware.elf'))
    image = open(binf, 'rb').read()
    if a.drop:
        o = a.drop - 0x01E00100
        image = image[:o] + bytes([255]) * 64 + image[o + 64:]
    for x in a.add:
        at, f = x.split('=', 1)
        o, d = int(at, 16) - 0x01E00100, open(f, 'rb').read()
        image = image[:o] + b'\xFF' * (o - len(image)) + d + image[o + len(d):]
    m = E.Machine(a.isa, binf, log=lambda s: None)
    xip = bytearray(b'\xFF' * 0x100 + image)
    xip += b'\xFF' * (APP_END - APP - len(xip))
    m.bus.flash = xip
    nor = m.bus.nor
    n = 0x100 + len(image) + 31 & ~31
    nor[APP:APP + n] = crypt(APP, bytes(xip[:n]))
    nor[APP + n:APP_END] = b'\xFF' * (APP_END - APP - n)          # the rest is erased, as stored
    xip[n:] = crypt(APP + n, bytes(nor[APP + n:APP_END]))
    if a.hw:
        rec = bytes.fromhex('a400302004010000' if a.hw == '1.0' else '2400302007010000')
        nor[0x93FE0:0x93FE8] = nor[0x94FE0:0x94FE8] = rec
    old = P.system_of(image)
    want = old
    if a.patch:
        new = bytearray(old)
        end = P.head_of(old)['end'] - P.SYSTEM + 31 & ~31
        new[24:32] = b'PATCHED!'                      # its build name, and what follows the image: nothing that runs
        for at in range(end, P.SYS_LEN - 64, 0x400):
            new[at:at + 64] = b'PATCHED!' * 8
        want = bytes(new[:P.SYS_LEN])
        data, i = P.make(old, want)
        fl = lambda x: x - 0x01E00000 + APP
        h = struct.pack('<8I', 0x314A554F, i['layout'], i['kind'], i['steps'], i['len'], i['crc'], i['old'], i['new']) + bytes(28)
        h += struct.pack('<I', zlib.crc32(h))
        waiting_patch = data
        nor[fl(0x01E69000):fl(0x01E69000) + 64] = h
        print('a patch of %d bytes, %d sectors, waits' % (len(data), i['steps']))
    state = {'sym': core, 'ticks': 0, 'what': ''}
    cpu, bus, p = m.cpu, m.bus, m.periph
    region = bus._region
    bus._region = lambda x: (bus.ram, x - 0x02000000) if state['sym']['__ramfunc_start'] <= x < state['sym']['__ramfunc_end'] else region(x)
    outside = []

    def ret(v=0):
        cpu.R[0] = v
        cpu.pc = cpu.rets

    # The flash is read by driving pins: until its chip select, the clock, the data line and the LCD's chip select are
    # outputs (DIR bit clear; inputs at reset), nothing is sent and the pulled-up MISO reads 0xFF. On a radio the
    # core once read the waiting patch this way and dropped it (2026-12-08).
    PA_DIR, PB_DIR = 0x1E5008, 0x1E5048
    p.regs.setdefault(PA_DIR, 0xFFFFFFFF)
    p.regs.setdefault(PB_DIR, 0xFFFFFFFF)

    def core_ext_read(c):                       # the core reads the waiting patch from the external flash
        if p.regs[PA_DIR] & 1 << 3 or p.regs[PB_DIR] & (1 << 0 | 1 << 1 | 1 << 5):
            bus.write(c.R[1], bytes([255]) * c.R[2])
            return ret()
        off = c.R[0] - 0x0CA000
        got = waiting_patch[off:off + c.R[2]] if a.patch else b''
        bus.write(c.R[1], bytes(got) + bytes([255]) * (c.R[2] - len(got)))
        ret()

    for n, f in (('EXTFLASH_Read', core_ext_read),):
        if n in core:
            m.observe[core[n]] = f

    def sync(at, n):                             # the window shows the new bytes
        s = at & ~31
        e = (at + n + 31) & ~31
        if APP <= s and e <= APP_END:
            xip[s - APP:e - APP] = crypt(s, bytes(nor[s:e]))

    def allowed(at, n):
        ok = (0xA000 <= at and at + n <= 0x7B000) if state['sym'] is core else (0x56000 <= at and at + n <= 0x7B000)
        if not ok:
            outside.append((at, n))
        return ok

    def flash(c):
        s, R = state['sym'], cpu.R
        if c.pc == s['FLASH_Read']:
            bus.write(R[1], bytes(nor[R[0]:R[0] + R[2]]))
        elif c.pc == s['FLASH_Erase4K']:
            if allowed(R[0], 0x1000):
                nor[R[0]:R[0] + 0x1000] = b'\xFF' * 0x1000
                sync(R[0], 0x1000)
        else:
            d = bus.read(R[1], R[2])
            if allowed(R[0], R[2]):
                for k, v in enumerate(d):
                    nor[R[0] + k] &= v
                sync(R[0], R[2])
        ret()

    def drop(at, n):                             # the code made from what was there: until then the old one runs, as with the CPU's cache
        for d in (cpu.fast, cpu.cache, m.hot):
            for pc in [x for x in d if at <= x < at + n]:
                del d[pc]
    rom_call = m.rom.call

    def ram(c):
        s = state['sym']
        if c.pc in (s['FLASH_Read'], s['FLASH_Erase4K'], s['FLASH_Program']):
            flash(c)
        elif c.pc == s.get('FLASH_DropCache'):
            drop(cpu.R[0], cpu.R[1])
            ret()
        elif s['__ramfunc_start'] <= c.pc < s['__ramfunc_end']:
            c.step()
        else:
            rom_call(c)
    m.rom.call = ram
    low = ()
    ptt_lcd = [0]                                # PTTLCD: the picture is asked for when PTT is let go
    ptt = [0, 0]                                 # the PTT switches: PA4 and PA12, held low; [1] clock ms to let go at
    for at in (0x1E5004, 0x1E5044, 0x1E5084, 0x1E50C4):      # the ports' inputs: nothing pressed
        p.read_hooks[at] = lambda base: 0xFFFF

    def ptt_now():                               # a timed hold ends by itself (the link is not read while sending)
        if ptt[1] and clock[0] >= ptt[1]:
            ptt[0] = ptt[1] = 0
            if a.af:
                print('#ptt %d 0' % clock[0], flush=True)
            if ptt_lcd[0]:                       # PTTLCD: the picture at the end of the transmission
                ptt_lcd[0] = 0
                print('#txlcd ' + b''.join(struct.pack('>128H', *m.lcd.ram[y][32:160]) for y in range(128)).hex(), flush=True)
        return ptt[0]
    p.read_hooks[0x1E5004] = lambda base: 0xFFFF & ~ptt_now()
    pa_pull_up, ptt_pins = 0x1E5010, 0x1010        # PA pull-up register, PA4 and PA12
    if a.ptt_no_pulls:
        # Model floating paddle inputs reading low, independently of a physically held contact.
        p.read_hooks[0x1E5004] = lambda base: 0xFFFF & ~(ptt[0] | (ptt_pins & ~p.regs.get(pa_pull_up, 0)))

        def cw_sidetone(c):
            if c.R[0] == 700:
                print('#cw-sidetone', flush=True)

        m.observe[sysm['RADIO_Beep']] = cw_sidetone
    p.read_hooks[0x1E3100] = lambda base: p.regs[base] | 0x80
    station_on = [0]                             # --fmplay: the FM receiver plays
    same_air = {'x': None, 'i': 0, 'level': 150}      # --same: the file playing, where, and its full scale in counts
    if a.listen:
        # The DAC's right output rests at 402 and, with its two enables off (DAA_CON1 bits 21, 25), carries the radio chip's sound; driven
        # it holds still (measured, tests/soundpin_app.c). Timer 1's interrupt is not modelled: at each AUDIO_Tick the samples it
        # would have taken since the last go to its tap.
        import math
        t_, was, busy, up, due, slow_ = [0], [None], [0], [0], [0, 0], [0]
        nm_ = [l.split() for l in subprocess.check_output([nm, os.path.join(a.dir, 'firmware.elf')], text=True).splitlines()]
        at = lambda name: [int(x[0], 16) for x in nm_ if x[-1] == name]
        beep_at = at('s_beep')[0]
        open_at = max(x for x in at('s_open') if x < beep_at)          # fmrx.c's, beside it
        taps, tap_fns = at('s_tap'), at('tap') + at('hear_tap')   # hear_tap: an app's HEAR (app/audiolink.c)
        lis = at('s_lis')                    # a station's sound for Listen (FMRX_Listen): with --fmplay, 1000 Hz, while FMRX_Open has the receiver

        def heard(feed=True):
            c = p.regs.get(0x1E3100, 0) >> 8 & 15
            if a.same:                   # --same: a file's sound, else quiet; only the samples the interrupt takes move it on
                x, i = same_air['x'], same_air['i']
                v = 0.0
                if x is not None and i < len(x):
                    v = same_air['level'] * x[i] / 32768.0
                    if feed:
                        same_air['i'] = i + 1
                        if i + 1 == len(x):
                            print('#same %d' % clock[0], flush=True)
            else:
                v = 150 * math.sin(2 * math.pi * 600 * t_[0] / 24000)
            t_[0] += 1
            if c == 11:
                return int(round(470 + v)) if a.listen == 'wire' else 967
            if c == 15:
                if p.regs.get(0x1E19EC, 0) >> 24 & 0x7F != 0x71:
                    return 0
                return int(round(402 + (0 if p.regs.get(0x1E19C4, 0) & (1 << 21 | 1 << 25) else v)))
            return 700
        p.read_hooks[0x1E3104] = lambda base: heard(False)

        def audio_tick(c):
            if not up[0]:                # the DAC open for the beeps, as at power-on; its registers as read on a radio
                up[0] = 1
                bus.write(open_at, bytes([1]))
                bus.write(beep_at, bytes([1]))
                for i, v in enumerate((0x03A41403, 0x266E739C, 0x33100000, 0x0001A000)):
                    p.regs[0x1E19C0 + 4 * i] = v
            now = (p.regs.get(0x1E19C4, 0), p.regs.get(0x1E19EC, 0) >> 24 & 0x7F, p.regs.get(0x1E0500, 0) & 1, p.regs.get(0x1E3100, 0) >> 8 & 15)
            if now != was[0]:
                was[0] = now
                print('#pin con1 %08X mux %02X timer %d ch %d' % now, flush=True)
            if busy[0]:
                return
            slow_[0] += 1
            if a.slow and slow_[0] % a.every == 0:
                f = struct.unpack('<I', bytes(bus.read(sysm['gLcdAfter'], 4)))[0] if a.draws else 0
                end = clock[0] + a.slow
                if f:
                    busy[0] = 1
                    keep = list(cpu.R), cpu.sp, cpu.rets, cpu.pc
                    while clock[0] < end:
                        clock[0] += 2
                        m.call(f, [], stack=keep[1] - 512)
                    cpu.R[:] = keep[0]
                    cpu.sp, cpu.rets, cpu.pc = keep[1:]
                    busy[0] = 0
                clock[0] = max(clock[0], end)
            due[1] += min(clock[0] - due[0], 250) * 24   # samples since the last tick
            due[0] = clock[0]
            f_lis = struct.unpack('<I', bytes(bus.read(lis[0], 4)))[0] if lis and station_on[0] else 0
            if not now[2] and not f_lis:
                due[1] = 0
                return
            busy[0] = 1
            keep = list(cpu.R), cpu.sp, cpu.rets, cpu.pc
            sp = keep[1] - 512
            while due[1] >= 32:
                due[1] -= 32
                if f_lis:
                    bus.write(sp, struct.pack('<32h', *(int(4000 * math.sin(2 * math.pi * 1000 * (t_[0] + i) / 24000)) for i in range(32))))
                    t_[0] += 32
                    m.call(f_lis, [sp, 32], stack=sp - 64)
                    continue
                bus.write(sp, struct.pack('<32h', *((heard() - 512) * 16 for _ in range(32))))
                for l in taps:
                    f = struct.unpack('<I', bytes(bus.read(l, 4)))[0]
                    if f in tap_fns:
                        m.call(f, [sp, 32], stack=sp - 64)
            cpu.R[:] = keep[0]
            cpu.sp, cpu.rets, cpu.pc = keep[1:]
            busy[0] = 0
        m.observe[sysm['AUDIO_Tick']] = audio_tick
    if a.equals:                                 # = alone held at power-on: the menu at its hidden items
        p.read_hooks[0x1E5084] = lambda base: 0xFFFB
    if a.held:
        low = ('UPDATE_Requested',)

    for s in (core, sysm):
        for n in ('SYSTEM_DelayMs', 'SYSTEM_DelayUs', 'delay', 'delay_us', 'udelay'):
            if n in s:
                m.observe[s[n]] = lambda c: ret(c.R[0])
    clock = [0]                                  # every look at the clock: a millisecond later

    def ms(c):
        clock[0] += 1
        ret(clock[0])
    m.observe[sysm['SYSTEM_Ms']] = ms
    waits = [0, 0, 0]                            # between two passes: going round, the CPU stopped, stopped and at the sleep's pace
    if 'SYSTEM_WaitUntil' in sysm:
        def wait_until(c):
            on = [n in sysm and bus.read(sysm[n], 1)[0] for n in ('gSystemRest', 'gSystemNap')]
            waits[2 if on[0] else 1 if on[1] else 0] += 1
            ret()
        m.observe[sysm['SYSTEM_WaitUntil']] = wait_until
    if low:
        m.observe[core['UPDATE_Requested']] = lambda c: ret(1)
    lcd_text = []

    def note(what, stop=False):
        def f(c):
            print('%-28s after %9d steps' % (what, cpu.steps), flush=True)
            state['what'] = what
            if stop:
                raise StopIteration
        return f

    def entered(c):
        note('the system starts')(c)
        state['sym'] = sysm
    if a.serve:
        ext = bytearray(open(a.ext, 'rb').read() if a.ext else bytes([255]) * 0x200000)
        waiting, held = [], [0, 0]
        key_ms, key_until = [0], [0]             # KEY n ms: how long, and the clock ms to let the key go at
        key_at = [0]                             # KEY n ms after: the clock ms it goes down at, 0 = at the next reading
        ble_in = bytearray()
        cable_paused = False

        pb10, sw, later = [1], [0], [-1]
        lcd_last = [None]
        if a.lcd:                                # MADCTL 0xA8 (row/column exchange) addresses columns 32..159
            m.lcd.W = m.lcd.H = 162
            m.lcd.ram = [[0] * 162 for _ in range(162)]

        def keys(c):
            if later[0] >= 0 and not pb10[0]:
                held[:] = [later[0], 60]
                later[0] = -1
            if key_ms[0] and key_at[0] < 0:  # KEY n ms after: after counts from the first reading of the keys
                key_at[0] = clock[0] - key_at[0]
            if key_ms[0] and clock[0] < key_at[0]:
                ret(255)
            elif key_ms[0]:                  # KEY n ms: its time runs from the first reading that sees it, and it
                if not key_until[0]:         # is read at least 8 times (an answer on the cable can take the time of
                    key_until[0], held[1] = clock[0] + key_ms[0], 8   # a short press with no reading of the keys in it)
                held[1] -= held[1] > 0
                if clock[0] >= key_until[0] and not held[1]:
                    key_ms[0] = key_until[0] = 0
                    ret(255)
                else:
                    ret(held[0])
            elif held[1]:
                held[1] -= 1
                ret(held[0])
            else:
                ret(255)

        def ext_read(c):
            bus.write(c.R[1], bytes(ext[c.R[0]:c.R[0] + c.R[2]]))
            ret()

        def ext_ok(at, n):
            good = at + n <= 0xB000 or 0xB000 <= at and at + n <= 0xC000 or 0xC000 <= at and at + n <= 0xD000 or 0xC0000 <= at and at + n <= 0xC8000 or 0xC8000 <= at and at + n <= 0xC9000 or 0xC9000 <= at and at + n <= 0x100000 or 0x100000 <= at and at + n <= 0x200000
            if not good:
                print('EXT WRITE OUTSIDE %x' % at, flush=True)
            return good

        def ext_erase(c):
            at = c.R[0]
            if ext_ok(at, 0x1000):
                ext[at:at + 0x1000] = bytes([255]) * 0x1000
            ret(0)

        def ext_prog(c):
            if ext_ok(c.R[0], c.R[2]):
                for k, v in enumerate(bus.read(c.R[1], c.R[2])):
                    ext[c.R[0] + k] &= v
            ret(0)

        def serve_line():
            print('.', flush=True)           # nothing left: the next line
            line = sys.stdin.readline()
            if not line or line.startswith('QUIT'):
                raise StopIteration
            if line.startswith('KEY '):      # KEY n: a key of the radio's own held for a while, once the keys are read;
                w = line[4:].split()         # KEY n ms: held for ms of the radio's clock, as a finger does;
                held[:] = [int(w[0]), 60]    # KEY n ms after: it goes down after ms more (in a transmission, where
                key_ms[0], key_until[0] = int(w[1]) if len(w) > 1 else 0, 0   # the radio reads no line: send it before PTT)
                key_at[0] = -int(w[2]) if len(w) > 2 else 0
                line = ''
            if line.startswith('PTTLCD'):    # PTTLCD, before PTT a ms (--lcd): #txlcd and the picture, as LCD's, when it is let go
                ptt_lcd[0] = 1               # (the radio reads no line while it transmits, so LCD comes too late)
                line = ''
            if line.startswith('PTT '):      # PTT a|b|ab|- [ms]: the PTT switches, held as a finger does (PA4, PA12 low), let go after ms
                w = line[4:].split()
                ptt[0] = (0x10 if 'a' in w[0] else 0) | (0x1000 if 'b' in w[0] else 0)   # PA4, PA12
                ptt[1] = clock[0] + int(w[1]) if len(w) > 1 and ptt[0] else 0
                line = ''
            if line.startswith('KEYLATER '):  # as KEY, once the power-hold latch is low
                later[0] = int(line[9:])
                line = ''
            if line.startswith('EXT '):      # the external flash as it is now, into a file
                open(line[4:].strip(), 'wb').write(ext)
                line = ''
            if line.startswith('MAIN '):     # the main flash as it is now, plain, as firmware.bin has it (from 0x1E00100, to the
                b = bytes(xip[0x100:]).rstrip(b'\xff')      # last byte written): --add 0x1E00100=file, for after a restart
                open(line[5:].strip(), 'wb').write(b + b'\xff' * (len(image) - len(b)))
                line = ''
            if line.startswith('SWITCH '):
                sw[0] = int(line[7:])
                line = ''
            if line.startswith('RX '):       # RX 1: a strong signal at the BK4819, RX 0: none, RX f: on f (10 Hz) only;
                w = line[3:].split()         # RX f level: REG_67 reads level there (180 if not given; nothing is 60)
                signal[0] = int(w[0])
                level[0] = int(w[1]) if len(w) > 1 else 180
                sq_at[0] = sq_end[0] = clock[0]
                if a.af:
                    print('#sig %d %d' % (clock[0], signal[0]), flush=True)
                line = ''
            if line.startswith('TRACK '):    # TRACK file: a receiver's readings from now on, over RX: JSON, a list of [ms, RSSI (REG_67), noise
                t = line[6:].strip()         # (REG_65), glitch (REG_63), squelch bit (REG_0C bit 1), 1 while the station sends], each from its ms on,
                track[:] = [] if t == '0' else __import__('json').load(open(t))   # the last one stays. With --af "#sig MS N" when the station
                track_at[0] = [clock[0], -1]   # comes and goes. TRACK 0: none. (tests/tail_track_emu.mjs)
                line = ''
            if line.startswith('CHIP '):     # CHIP n: with TRACK, the squelch bit is the chip's own verdict on the readings and its limits as written
                chip_ms[0] = int(line[5:])   # (REG_4F, 4D, 4E): shut at each receiver start (REG_30), open once they fit for n ms on end, shut
                chip_at[:] = [0, clock[0], 0]    # again after 80 ms over one of them. CHIP -1: the track's bit, as at first
                line = ''
            if line.startswith('MIC '):      # MIC n n n ..: what REG_64 reads while sending, each for 10 ms, then from the first again
                mic[:] = [int(x) for x in line[4:].split()]
                line = ''
            if line.startswith('UPTIME '):   # UPTIME ms: the radio has run that long (up_ms of !state): the times in HEARD are then longer
                bus.write(sysm['gAppsUptimeMs'], struct.pack('<I', int(line[7:])))
                line = ''
            if line.startswith('SQHOLD '):   # SQHOLD n: with --af
                sq_hold[0] = int(line.split()[1])
                line = ''
            if line.startswith('SQDELAY '):  # SQDELAY n: the squelch bit (REG_0C bit 1) opens only n ms after the last
                sq_delay[0] = int(line[8:])  # receiver start (REG_30 written non-zero) and after the signal came; 0: at once
                line = ''
            if line.startswith('CSS '):      # CSS C 1000: the signal's CTCSS in 0.1 Hz; CSS D 7FF8A3: its 23-bit DCS word; CSS 0: none
                w = line[4:].split()
                css[:] = [w[0], int(w[1], 16 if w[0] == 'D' else 10)] if w[0] in ('C', 'D') else []
                line = ''
            if line.startswith('COUNT '):    # COUNT f: what the frequency counter reads (10 Hz) while REG_32 runs it; COUNT 0: nothing
                count[0] = int(line[6:])
                line = ''
            if line.startswith('NOISE '):    # NOISE n: one RSSI read in n is a spike (static), the squelch stays shut; 0 = none
                noise[0] = int(line[6:])
                line = ''
            if line.startswith('FLOOR '):    # FLOOR n: what REG_67 reads where nothing is (60 unless said): the band's noise
                floor[0] = int(line[6:])
                line = ''
            if line.startswith('SKIRT '):    # SKIRT w level [jitter]: within w (10 Hz) of RX's frequency, but not on it, REG_67 reads
                skirt[:] = ([int(x) for x in line[6:].split()] + [0, 0, 0])[:3]   # level, less up to jitter; the squelch stays shut. SKIRT 0: none
                line = ''
            if line.startswith('SIG '):      # SIG f level width: one more signal, REG_67 reads level within width (10 Hz) of f
                w = [int(x) for x in line[4:].split()]   # and the squelch is open there; SIG 0: none of these
                if w[0]:
                    sigs.append(w)
                else:
                    sigs[:] = []
                line = ''
            if line.startswith('CLOSE'):     # CLOSE: how many REG_67 reads were 2.5 kHz off RX's frequency since the last
                print('#close %d' % close[0], flush=True)   # CLOSE, as "#close 4" (the looks of a close look, not a sweep's)
                close[0] = 0
                line = ''
            if line.startswith('BK '):       # BK 43: what was written last to that BK4819 register (hex), as "#bk 43 3028"
                n = int(line[3:], 16)
                print('#bk %02x %04x' % (n, bk.get(n, 0)), flush=True)
                line = ''
            if line.startswith('DRAWS'):     # DRAWS: with --lcd, how many rectangles and windows were drawn since the last
                print('#draws %d' % draws[0], flush=True)   # DRAWS, as "#draws 120" (what a screen costs to keep up)
                draws[0] = 0
                line = ''
            if line.startswith('FMFAIL '):   # FMFAIL 1: with --fmplay, FMRX_Open fails (an FM receiver that does not start); 0: it starts
                fm_fail[0] = int(line[7:])
                line = ''
            if line.startswith('TICKS'):            # the main loop's passes so far, the time, and the passes after which it went round, stopped, and rested
                print('#ticks %d %d %d %d %d' % (state['ticks'], clock[0], *waits), flush=True)
                line = ''
            if line.startswith('BATT '):     # BATT 694: the battery's ADC result, 10.875 mV a step. BATT 540 3000 600: 540 for 3000 looks, then 600
                batt = [int(x) for x in line[5:].split()] + [0, 0]
                def adc(base, b=batt):
                    if b[1]:
                        b[1] -= 1
                        if not b[1]:
                            b[0] = b[2]
                    return b[0]
                p.read_hooks[0x1E3104] = adc
                line = ''
            if line.startswith('DTMF '):     # DTMF D123D: heard, while there is a signal
                dtmf[:] = ['0123456789ABCD*#'.index(x) for x in line[5:].strip()]
                line = ''
            if line.startswith('LCD'):        # LCD: #lcd, SYSTEM_Ms's count, and 128x128 RGB565 hex, or same
                lcd = m.lcd
                px = b''.join(struct.pack('>128H', *lcd.ram[y][32:160]) for y in range(128))
                print('#lcd %d %s' % (clock[0], 'same' if px == lcd_last[0] else px.hex()), flush=True)
                lcd_last[0] = px
                line = ''
            if line.startswith('SAME '):     # SAME FILE [LEVEL]: with --listen --same, FILE is the received sound from the next sample on
                w = line[5:].split()
                import wave
                with wave.open(w[0], 'rb') as f:
                    assert f.getnchannels() == 1 and f.getsampwidth() == 2 and f.getframerate() == 24000, 'SAME: mono, 16 bits, 24 kHz'
                    raw = f.readframes(f.getnframes())
                same_air['x'] = struct.unpack('<%dh' % (len(raw) // 2), raw)
                same_air['i'] = 0
                same_air['level'] = float(w[1]) if len(w) > 1 else 150.0
                line = ''
            if line.startswith('FSK '):      # FSK hex: a packet at the BK4819's modem, as a transmitter's FIFO had it
                fsk[:] = [bytes.fromhex(line[4:]), -2]
                line = ''
            if a.ble_link and line.startswith('UART '):
                if not cable_paused:
                    waiting.extend(bytes.fromhex(line[5:]))
                return b''
            return line.strip().encode() + b'\r\n' if line.strip() else b''

        def uart_pause(c):
            nonlocal cable_paused
            cable_paused = bool(c.R[0])
            waiting.clear()
            ret()

        def uart_rx(c):
            if not waiting and not a.ble_link:
                waiting.extend(serve_line())
            n = min(c.R[1], len(waiting))
            if n:
                bus.write(c.R[0], bytes(waiting[:n]))
                del waiting[:n]
            ret(n)

        air = [float(x) for x in a.air.split(',')] if a.air else []
        air_now = {'credits': int(air[2]) if air else 0, 'queued': 0, 'done': 0, 'next': 0.0}

        def air_step():
            while clock[0] >= air_now['next']:
                n = min(int(air[1]), air_now['queued'])
                air_now['queued'] -= n
                air_now['done'] += n
                air_now['next'] = max(air_now['next'], clock[0] - 200.0) + air[0]

        def air_credits():
            if air:
                air_step()
                air_now['credits'] += air_now['done']
                air_now['done'] = 0

        def ble_pump(c):
            air_credits()
            ret()

        def ble_tick(c):
            air_credits()
            if not ble_in:
                ble_in.extend(serve_line())
            n = min(len(ble_in), 128)
            if not n:
                ret()
                return
            # Model one received packet, at BLE_IN: above the chip's RAM (it ends at 0x2C000), where nothing of the
            # firmware is. Not in gScratch: the rich picture keeps its pixels there (app/monpic.h), and "!pic s x"
            # in the packet itself filled them over the rest of it.
            at = BLE_IN
            bus.write(at, bytes(ble_in[:n]))
            del ble_in[:n]
            c.R[0], c.R[1] = at, n
            c.pc = sysm['MON_BtReceive']

        def ble_tx(c):
            n = c.R[1] & 0xFFFF
            sys.stdout.write(bus.read(c.R[0], n).decode('latin1'))
            ret(n)

        def ble_start(c):                        # BT_SendStart: one notification of up to 20 bytes, always room
            n = min(c.R[1] & 0xFFFF, 20)
            if air:
                air_step()
                if not air_now['credits']:
                    ret(0)
                    return
                air_now['credits'] -= 1
                air_now['queued'] += 1
            sys.stdout.write(bus.read(c.R[0], n).decode('latin1'))
            ret(n)

        def wired_output(at, n):
            data = bus.read(at, n)
            if a.ble_link:
                print('#uart-out ' + data.hex(), flush=True)
            else:
                sys.stdout.write(data.decode('latin1'))

        def uart_tx(c):
            wired_output(c.R[0], c.R[1])
            ret()

        wire_free = [0.0]

        def uart_start(c):
            n = c.R[1]                           # whole lines: "." above would land in the middle of one
            if a.baud:
                if clock[0] < wire_free[0]:
                    ret(0)
                    return
                n = min(n, 0x280)
                wire_free[0] = clock[0] + n * 10000 / a.baud
            wired_output(c.R[0], n)
            ret(n)

        if 'UART_Sending' in sysm:
            m.observe[sysm['UART_Sending']] = lambda c: ret(int(a.baud > 0 and clock[0] < wire_free[0]))
        if 'UART_PauseRx' in sysm:
            m.observe[sysm['UART_PauseRx']] = uart_pause
        if a.ble_link:
            m.observe[sysm['BTLE_Tick']] = ble_tick
            m.observe[sysm['BT_Send']] = ble_tx
            if 'BT_Room' in sysm:
                m.observe[sysm['BT_Room']] = lambda c: ret(air_now['credits'] if air else 20)
            if 'BTLE_Pump' in sysm:
                m.observe[sysm['BTLE_Pump']] = ble_pump
            if 'BT_SendStart' in sysm:
                m.observe[sysm['BT_SendStart']] = ble_start
        for n, f in (('EXTFLASH_Init', lambda c: ret()), ('EXTFLASH_ReadId', lambda c: ret(0xC46015)), ('EXTFLASH_Read', ext_read),
                     ('EXTFLASH_Erase4K', ext_erase), ('EXTFLASH_Program', ext_prog), ('EXTFLASH_ReadStatus', lambda c: ret()),
                     ('UART_Receive', uart_rx), ('UART_Send', uart_tx), ('UART_SendStart', uart_start), ('KEYBOARD_Poll', keys)):
            m.observe[sysm[n]] = f
        def menu(c):                             # what the menu says at the bottom, as an event line
            s = lambda a: bus.read(a, 22).split(b'\0')[0].decode('latin1') if a else ''
            print('#menu %s|%s' % tuple(s(int.from_bytes(bus.read(c.R[0] + o, 4), 'little')) for o in (92, 96)), flush=True)
        m.observe[sysm['UI_MenuDraw']] = menu
        def menu_sys(c):                         # the system's own menu (UiMenuSys_t: its value and note at 112, 116)
            s = lambda a: bus.read(a, 22).split(b'\0')[0].decode('latin1') if a else ''
            print('#menu %s|%s' % tuple(s(int.from_bytes(bus.read(c.R[0] + o, 4), 'little')) for o in (112, 116)), flush=True)
        for n in ('UI_MenuDrawSys', 'ISL_MenuDraw'):   # SCREEN STYLE CLASSIC and ISLAND
            if n in sysm:
                m.observe[sysm[n]] = menu_sys
        def adv_start(c):                        # Bluetooth advertising: what it would send, as an event line
            print('#adv %d %s' % (c.R[2] & 0xFFFF, bus.read(c.R[0], c.R[1] & 0xFF).hex()), flush=True)
            ret(1)

        def adv_stop(c):
            print('#adv off', flush=True)
            ret()
        for n, f in (('BT_LeAdvStart', adv_start), ('BT_LeAdvStop', adv_stop)):
            if n in sysm:
                m.observe[sysm[n]] = f
        bt = [0]

        def bt_init(c):                          # the serial link, or an app's own links
            if bool(c.R[0]) != bool(bt[0]):
                print('#bt %d' % bool(c.R[0]), flush=True)
            bt[0] = c.R[0]
            ret()
        if a.bt:                                 # no controller: on and off only
            for n, f in (('BT_Init', bt_init), ('BT_Raw', lambda c: (bt_init(c), ret(1))), ('BTLE_IsOn', lambda c: ret(int(bool(bt[0])))), ('BT_LeScanStart', lambda c: ret(1)), ('BT_LeScanStop', lambda c: ret()),
                         ('BT_LePoll', lambda c: ret(0)), ('BTLE_Tick', lambda c: ret()), ('malloc', lambda c: ret(0x4000)),
                         ('free', lambda c: ret())):
                m.observe[sysm[n]] = f
        bk = {}
        slept = [0]                              # ms waited with the transmitter on (REG_30) since the last packet
        if 'SYSTEM_DelayMs' in sysm:
            def delay_ms(c):
                slept[0] += c.R[0] if bk.get(0x30, 0) & 8 else 0
                ret()
            m.observe[sysm['SYSTEM_DelayMs']] = delay_ms
        bar, mark = [''], [0]

        def status(c):                           # what the top bar shows (UiStatus_t, ui/status.h), as an event line
            u = bus.read(sysm['gUiStatus'], 31)
            s = lambda b: b.split(b'\0')[0].decode('latin1')
            t = '%s|%s|%d|%d' % (s(u[12:29]), s(u[4:10]), u[10] | u[11] << 8, u[29])
            if t != bar[0]:
                bar[0] = t
                print('#bar ' + t, flush=True)
            if u[0] != mark[0]:                  # its place on the left: UI_F_
                mark[0] = u[0]
                print('#mark %d' % u[0], flush=True)
        m.observe[sysm['sleep_tick' if 'sleep_tick' in sysm else 'BATTERY_Level']] = status
        signal = [0]
        level = [180]
        sq_delay, sq_hold, sq_end = [0], [0], [-100000]
        sq_at = [0]                              # the clock at the last receiver start or signal change
        mic = [0]                                # MIC
        chip_ms, chip_at = [-1], [0, 0, 0]       # CHIP: how long until it opens; open or not, looked at until, for how long it is otherwise
        track, track_at = [], [[0, -1]]          # TRACK: the readings; when it began, and which one it is at
        noise = [0]
        skirt = [0, 0, 0]                        # SKIRT: how far from the signal, the level there, its jitter
        sigs = []                                # SIG: [f, level, width] each
        close = [0]                              # CLOSE
        fm_fail = [0]                            # FMFAIL
        draws = [0]                              # DRAWS
        floor = [60]                             # FLOOR
        css = []                             # what the chip's sub-audio scan reads (CSS): only with REG_51 = 0x0300
        count = [0]                          # what the frequency counter reads (COUNT): only while REG_32 = 0x4245
        noise_rng = __import__('random').Random(7)
        fsk, air, dtmf = [], [], []

        def fsk_there():
            return fsk and bk.get(0x59, 0) & 0x1000 and bk.get(0x3F, 0) & 0x1000

        def track_now():
            at = track_at[0]
            while at[1] + 1 < len(track) and track[at[1] + 1][0] <= clock[0] - at[0]:
                was = track[at[1]][5] if at[1] >= 0 else 0
                at[1] += 1
                if a.af and track[at[1]][5] != was:
                    print('#sig %d %d' % (at[0] + track[at[1]][0], track[at[1]][5]), flush=True)
            return track[max(at[1], 0)]

        def chip_bit():
            if sq_at[0] > chip_at[1]:
                chip_at[:] = [0, sq_at[0], 0]
            noise_, glitch_ = (bk.get(0x4F, 0) >> (8 if chip_at[0] else 0)) & 0x7F, bk.get(0x4D if chip_at[0] else 0x4E, 0) & 0xFF
            i = track_at[0][1]
            while chip_at[1] + 10 <= clock[0]:
                chip_at[1] += 10
                at = chip_at[1] - track_at[0][0]
                i = max([k for k in range(max(0, i - 40), min(len(track), i + 2)) if track[k][0] <= at] or [0])
                two = track[max(0, i - 1):i + 1]
                over = sum(x[2] for x in two) > noise_ * len(two) or sum(x[3] for x in two) > glitch_ * len(two)
                chip_at[2] = chip_at[2] + 10 if over == bool(chip_at[0]) else 0
                if chip_at[2] >= (80 if chip_at[0] else max(chip_ms[0], 10)):
                    chip_at[0], chip_at[2] = 1 - chip_at[0], 0
                    noise_, glitch_ = (bk.get(0x4F, 0) >> (8 if chip_at[0] else 0)) & 0x7F, bk.get(0x4D if chip_at[0] else 0x4E, 0) & 0xFF
            return chip_at[0]

        def bk_read(c):
            if c.R[0] == 0x64 and bk_tx[0]:
                return ret(mic[clock[0] // 10 % len(mic)])
            if track and bk.get(0x30, 0) and c.R[0] in (0x0C, 0x63, 0x65, 0x67):
                t = track_now()
                if c.R[0] == 0x0C and chip_ms[0] >= 0:
                    return ret(0x200 | 2 * chip_bit())   # bit 9: locked, or radio.c starts the receiver again
                return ret({0x0C: 2 * t[4], 0x67: t[1], 0x65: t[2], 0x63: t[3]}[c.R[0]])
            if a.lively and c.R[0] in (0x67, 0x6F) and signal[0] and bk.get(0x30, 0):
                up_ = clock[0] % 700 / 700
                return ret(int(level[0] - 60 * up_) if c.R[0] == 0x67 else int(20 + 90 * abs(1 - 2 * (clock[0] % 230 / 230))))
            if c.R[0] == 0x0C and (fsk_there() or bk.get(0x59, 0) & 0x800):
                return ret(1 | (2 if bk.get(0x30, 0) and signal[0] in (1, bk.get(0x38, 0) | bk.get(0x39, 0) << 16) else 0))   # the squelch's bit beside the interrupt's, as the chip has it
            if c.R[0] == 0x0C and dtmf and signal[0] == 1:
                return ret(3)
            if c.R[0] == 0x0C and not signal[0] and clock[0] - sq_end[0] < sq_hold[0]:
                return ret(2)                    # SQHOLD: the level is gone, the squelch's verdict comes late
            if c.R[0] in (0x0C, 0x67):
                f = bk.get(0x38, 0) | bk.get(0x39, 0) << 16
                heard = bk.get(0x30, 0) and signal[0] in (1, f)
                if c.R[0] == 0x67 and abs(f - signal[0]) == 250:
                    close[0] += 1
                if not heard and bk.get(0x30, 0):
                    best = max([g[1] for g in sigs if abs(f - g[0]) <= g[2]] or [0])
                    if best:
                        return ret({0x0C: 2, 0x67: best}[c.R[0]])
                if not heard and c.R[0] == 0x67 and noise[0] and noise_rng.randrange(noise[0]) == 0:
                    return ret(noise_rng.randrange(150, 176))   # a spike of static: over the squelch's level, no squelch
                if not heard and c.R[0] == 0x67 and skirt[0] and signal[0] > 1 and bk.get(0x30, 0) and abs(f - signal[0]) <= skirt[0]:
                    return ret(skirt[1] - (noise_rng.randrange(skirt[2] + 1) if skirt[2] else 0))
                if heard and c.R[0] == 0x0C and clock[0] - sq_at[0] < sq_delay[0]:
                    return ret(0)                # SQDELAY: the level is there at once, the squelch's verdict is not
                return ret({0x0C: 2, 0x67: level[0]}[c.R[0]] if heard else {0x0C: 0, 0x67: floor[0]}[c.R[0]])
            if c.R[0] in (0x68, 0x69, 0x6A):   # the sub-audio scan's result: bit 15 set is nothing
                f = bk.get(0x38, 0) | bk.get(0x39, 0) << 16
                on = css and bk.get(0x51, 0) == 0x0300 and bk.get(0x30, 0) and signal[0] in (1, f)
                if on and css[0] == 'C':
                    return ret({0x68: (css[1] * 206489 + 50000) // 100000, 0x69: 0x8000, 0x6A: 0}[c.R[0]])
                if on and css[0] == 'D':
                    return ret({0x68: 0x8000, 0x69: css[1] >> 12 & 0xFFF, 0x6A: css[1] & 0xFFF}[c.R[0]])
                return ret(0x8000 if c.R[0] != 0x6A else 0)
            if c.R[0] in (0x0D, 0x0E) and count[0] and bk.get(0x32, 0) == 0x4245:
                return ret(count[0] >> 16 & 0x7FF if c.R[0] == 0x0D else count[0] & 0xFFFF)
            if c.R[0] == 0x0D:
                return ret(0x8000)
            if c.R[0] == 0x5F and fsk:
                b, n = fsk
                fsk[1] = n + 2
                v = b[n] | b[n + 1] << 8 if n + 1 < len(b) else 0
                if n + 2 >= len(b):
                    fsk.clear()
                return ret(v)
            return ret(bk.get(c.R[0], 0))
        m.observe[sysm['BK4819_ReadRegister']] = bk_read

        bk_tx = [0]

        def bk_write(c):
            r, v = c.R[0], c.R[1]
            if a.af and r == 0x47 and (v ^ bk.get(r, 0)) & 0x0F00:
                print('#af %d %d' % (clock[0], v >> 8 & 15), flush=True)
            if a.af and r == 0x30 and v and (v >> 14 == 3) != (bk_tx[0] == 1):
                bk_tx[0] = int(v >> 14 == 3)
                print('#tx %d %d' % (clock[0], bk_tx[0]), flush=True)
            bk[r] = v
            if r == 0x30 and v:
                sq_at[0] = clock[0]
            if a.tones and r in (0x07, 0x24, 0x30, 0x51, 0x52, 0x70, 0x71, 0x72, 0x78):   # then the tuned frequency (REG_38/39, 10 Hz, with the trim)
                print('#tone %d %02X %04X %d' % (clock[0], r, v, bk.get(0x38, 0) | bk.get(0x39, 0) << 16), flush=True)
            if r == 0x59 and v & 0x8000:
                air.clear()
            if r == 0x5F:
                air.extend((v & 255, v >> 8 & 255))
            if r == 0x59 and v & 0x800:          # the modem sends what is in its FIFO, as an event line
                print('#fsk %d %d %s %d %d' % (bk.get(0x38, 0) | bk.get(0x39, 0) << 16, bk.get(0x36, 0), bytes(air).hex(), bk.get(0x72, 0), slept[0]), flush=True)
                slept[0] = 0
            if r == 0x02:                        # the flags that were there
                bk[2] = 0x8000 if bk.get(0x59, 0) & 0x800 else 0
                if dtmf and signal[0] == 1:
                    bk[2], bk[0x0B] = 0x800, dtmf.pop(0) << 8
                elif fsk_there():
                    k = (bk.get(0x5E, 0) & 7) * 2
                    bk[2] = 2 if fsk[1] < 0 else 0x1000 if fsk[1] + k < len(fsk[0]) else 0x3000
                    fsk[1] = max(fsk[1], 0)
            ret()
        m.observe[sysm['BK4819_WriteRegister']] = bk_write
        if a.tones and 'FMRX_Tone2' in sysm:
            def dac_tone(c):
                print('#dac %d %d %d %d' % (clock[0], c.R[0], c.R[1], c.R[2]), flush=True)
                ret(1)
            m.observe[sysm['FMRX_Tone2']] = dac_tone
        if a.tones and 'FMRX_Beep' in sysm:  # a beep on the MCU's DAC (the key beeps, END BEEP): reported, played
            def dac_beep(c):
                print('#beep %d %d %d' % (clock[0], c.R[0], c.R[1]), flush=True)
                ret(1)
            m.observe[sysm['FMRX_Beep']] = dac_beep
        for n in filter(None, a.calls.split(',')):   # --calls: when a function starts (it still runs), and the instructions so far
            if n not in sysm:
                print('#call-unknown %s' % n, flush=True)
                continue
            m.observe[sysm[n]] = (lambda name: lambda c: print('#call %s %d' % (name, m.cpu.steps), flush=True))(n)
        if a.fmplay:                     # broadcast FM without the FM block: on from BCAST_Start to BCAST_Stop
            fm_on = [0]
            def fm_start(c):
                fm_on[0] = 1
                print('#fm start %d' % c.R[0], flush=True)
                ret(1)
            def fm_stop(c):
                fm_on[0] = 0
                ret()
            def fm_peak(c):                # a sound that swells and fades over two seconds: 100..20000
                ph = clock[0] % 2000
                ret(fm_on[0] * (100 + (ph if ph < 1000 else 2000 - ph) * 20))
            if not a.bcast:
                m.observe[sysm['BCAST_Start']] = fm_start
                m.observe[sysm['BCAST_Stop']] = fm_stop
                m.observe[sysm['BCAST_On']] = lambda c: ret(fm_on[0])
                m.observe[sysm['BCAST_AudioPeak']] = fm_peak
            for n in ('BCAST_ClockCheck',) if a.bcast else ('BCAST_Tune', 'BCAST_Volume', 'BCAST_Tick', 'BCAST_ClockCheck'):
                if n in sysm:
                    m.observe[sysm[n]] = lambda c: ret()
            for n in ('BCAST_Level', 'BCAST_Bars', 'BCAST_Name'):
                if n in sysm and not a.bcast:
                    m.observe[sysm[n]] = lambda c: ret(0)
            # an app's own use of the FM receiver (SDR's WFM, personal build): opened, tuned and closed, reported
            def fmrx_open(c):
                print('#fmrx open %d%s' % (c.R[0], ' failed' if fm_fail[0] else ''), flush=True)
                station_on[0] = 0 if fm_fail[0] else c.R[1] >> 1 & 1
                ret(0 if fm_fail[0] else 1)
            def fmrx_tune(c):
                print('#fmrx tune %d' % c.R[0], flush=True)
                ret(1)
            def fmrx_close(c):
                print('#fmrx close', flush=True)
                station_on[0] = 0
                ret()
            for n, f in (('FMRX_Open', fmrx_open), ('FMRX_Tune', fmrx_tune), ('FMRX_Close', fmrx_close)):
                if n in sysm:
                    m.observe[sysm[n]] = f
            def fmrx_volume(c):
                print('#fmrx vol %d' % (c.R[0] & 255), flush=True)
                ret()
            if 'FMRX_Playing' in sysm:
                m.observe[sysm['FMRX_Playing']] = lambda c: ret(station_on[0])
            if 'FMRX_SetVolume' in sysm:
                m.observe[sysm['FMRX_SetVolume']] = fmrx_volume
            if 'FMRX_BeepPrepare' in sysm:
                m.observe[sysm['FMRX_BeepPrepare']] = lambda c: ret(1 if a.listen else 0)
            if a.rds and 's_info' in sysm:       # RdsInfo_t (radio/rds.h): the name at 4, the radio text at 13
                sent = [l.rstrip('\n').split(' ', 2) for l in open(a.rds)]
                began = [None]

                def rds_poll(c):
                    if began[0] is None:
                        began[0] = clock[0]
                        bus.write(sysm['s_info'], b'\1\1\x33\x7b' + b' ' * 8 + b'\0' + b' ' * 64 + b'\0')
                    n = 0
                    while sent and clock[0] - began[0] >= int(sent[0][0]):
                        _, k, s = (sent.pop(0) + [''])[:3]
                        if k == 'AT':
                            bus.write(sysm['s_info'] + int(s.split(':')[0]), bytes.fromhex(s.split(':')[1]))
                            n += 1
                            continue
                        w = 8 if k == 'PS' else 64
                        bus.write(sysm['s_info'] + (4 if k == 'PS' else 13), s.encode('latin1')[:w].ljust(w))
                        n += 1
                    ret(1 if n else 0)
                m.observe[sysm['RDS_Poll']] = rds_poll
            if 'FMRX_Rssi' in sysm:
                m.observe[sysm['FMRX_Rssi']] = lambda c: ret(-45 & 0xFFFFFFFF)   # a strong station
            if 'FMRX_TooFast' in sysm:
                m.observe[sysm['FMRX_TooFast']] = lambda c: ret(0)
        if a.calib:
            for n, v in (('CALIB_Present', lambda c: 1), ('CALIB_PaBias', lambda c: 40 if c.R[1] & 255 else 100), ('CALIB_PaGain', lambda c: 0x80)):
                m.observe[sysm[n]] = lambda c, v=v: ret(v(c))
        for n in sysm if not a.lcd else ():      # not drawn: it takes most of the time. The backlight is a pin: keep it real when pins are watched
            if (n.startswith('ST7735S_') and not (a.pins and n == 'ST7735S_SetBacklight')) or n in ('UI_PrintString', 'UI_MainDraw', 'UI_PrintPadded'):
                m.observe[sysm[n]] = lambda c: ret()
        if a.lcd:                                # DRAWS: counted, and drawn as ever
            def drawn(c):
                draws[0] += 1
            for n in ('ST7735S_FillRect', 'ST7735S_SetWindow'):
                m.observe[sysm[n]] = drawn
        if a.shown and not a.texts:              # what is written, and written as ever
            def shown(c):
                print('#shown %d %d %s' % (c.R[1] & 255, c.R[2] & 255, bus.read(c.R[0], 24).split(b'\0')[0].decode('latin1')), flush=True)
            m.observe[sysm['UI_PrintString']] = m.observe[sysm['UI_PrintPadded']] = shown
        if a.texts:
            def text(c):
                if sw[0] < 0 and bus.read(c.R[0], 7) == b'OFF NOW':
                    sw[0] = -sw[0]
                print('#text %d %d %s' % (c.R[2] & 255, c.R[1] & 255, bus.read(c.R[0], 24).split(b'\0')[0].decode('latin1')), flush=True)
                ret()

            def fill(c):
                if c.R[2] & 255 == 128 and c.R[3] & 255 == 128:
                    print('#cls', flush=True)
                ret()

            def latch(base, v):
                if v >> 10 & 1 != pb10[0]:
                    pb10[0] = v >> 10 & 1
                    print('#latch %d' % pb10[0], flush=True)
            m.observe[sysm['UI_PrintString']] = m.observe[sysm['UI_PrintPadded']] = text
            m.observe[sysm['ST7735S_FillRect']] = fill
            p.write_hooks[0x1E5040] = latch
            p.p33_restart = lambda: print('#restart', flush=True)
        ak, ad = [], []                          # the AES block (src/driver/aes.c)

        def aes_con(base, v):
            if v & 1 and len(ak) >= 4 and len(ad) >= 4:
                o = aes.encrypt(b''.join(ak[-4:]), b''.join(ad[-4:]))[::-1]
                if os.environ.get('EMU_AES_BAD'):
                    o = bytes(16)
                for i in range(4):
                    p.regs[0x1E430C + 4 * i] = int.from_bytes(o[4 * i:4 * i + 4], 'little')
            p.regs[0x1E4300] = 0
            ak[:-4] = []
            ad[:-4] = []
        p.write_hooks[0x1E4300] = aes_con
        p.write_hooks[0x1E4308] = lambda base, v: ak.append(v.to_bytes(4, 'little'))
        p.write_hooks[0x1E4304] = lambda base, v: ad.append(v.to_bytes(4, 'little'))
        if a.pins:                               # the panel put to sleep and woken; how often the main loop came round
            shown = [1]                          # DISPON/DISPOFF (Bandit 1.24): #panel ms show 0/1 when it changes

            def show(on):
                if on != shown[0]:
                    shown[0] = on
                    print('#panel %d show %d' % (clock[0], on), flush=True)
            for n in ('ST7735S_Sleep', 'ST7735S_Wake'):
                if n in sysm:
                    m.observe[sysm[n]] = lambda c, n=n: (print('#panel %d %s %d' % (clock[0], n[8:].lower(), c.R[0] & 1), flush=True),
                                                         show(int(not c.R[0] & 1) if n == 'ST7735S_Sleep' else shown[0] | (c.R[0] & 1)), ret())
            if 'ST7735S_Show' in sysm:
                m.observe[sysm['ST7735S_Show']] = lambda c: (show(c.R[0] & 1), ret())
                m.observe[sysm['ST7735S_Shown']] = lambda c: ret(shown[0])
            for n in ('FMRX_BeepOff', 'FMRX_BeepPrepare'):
                if n in sysm:
                    m.observe[sysm[n]] = lambda c, n=n: (print('#dac %d %s' % (clock[0], n[9:].lower()), flush=True), ret(1))
        if a.pins:                               # the lights an app drives: PB6 lamp, PB7 backlight, PB9 green; PR0 red
            pb_last = [None]
            pb_old = p.write_hooks.get(0x1E5040)

            def pb_watch(base, v):
                if pb_old:
                    pb_old(base, v)
                mask = (1 << 6) | (1 << 7) | (1 << 9)
                if pb_last[0] is None or (v ^ pb_last[0]) & mask:
                    pb_last[0] = v
                    print('#pb %04x' % (v & 0xFFFF), flush=True)
            p.write_hooks[0x1E5040] = pb_watch
            pr_last = [-1]

            def pr_watch(reg, v):
                if (v ^ pr_last[0]) & 1:
                    print('#pr %02x' % v, flush=True)
                pr_last[0] = v
            p.p33_watch = pr_watch
        seed = [1]

        def rand(base):
            seed[0] = seed[0] * 1103515245 + 12345 & 0xFFFFFFFF
            return seed[0]
        p.read_hooks[0x1E3B00] = p.read_hooks[0x1E3B04] = rand
        def power_switch(base):                  # PB11 low: the power switch is on. SWITCH 1: off while the latch is low; SWITCH -n: off for n looks once OFF NOW is printed
            if sw[0] < 0:
                return 0xF7FF
            if sw[0] > 1:
                sw[0] -= 1
                return 0xFFFF
            return 0xFFFF if sw[0] and not pb10[0] else 0xF7FF
        p.read_hooks[0x1E5044] = power_switch
        a.limit = 1 << 60
    m.observe[core['CORE_Main']] = note('the core')
    m.observe[core['UPDATE_Mode']] = note('the update mode', True)
    m.observe[sysm['_start']] = entered

    def tick(c):
        if a.ptt_no_pulls and not state['ticks']:   # APP_Init set the pulls before the first tick
            p.regs[pa_pull_up] = p.regs.get(pa_pull_up, 0) & ~ptt_pins
        state['ticks'] += 1
        if state['ticks'] > a.ticks and not a.serve:
            note('the main loop ran %d times' % a.ticks, True)(c)
    if not a.serve:                              # its flash is always busy: the radio's new name is not kept, without the wait
        m.observe[sysm['EXTFLASH_Program']] = lambda c: ret(0xFFFFFFFF)
    m.observe[sysm['APP_Init']] = note('APP_Init')
    m.observe[sysm['APP_Tick']] = tick
    # the system's own addresses may be another function's in the core's eyes: only the system area is observed there
    err = None
    try:
        m.run(a.limit)
        err = 'too many steps'
    except StopIteration:
        pass
    except Exception as e:      # noqa: BLE001
        err = repr(e)
    if err:
        s = state['sym']
        near = min(((n, cpu.pc - v) for n, v in s.items() if 0 <= cpu.pc - v < 0x4000), key=lambda t: t[1], default=('?', 0))
        print('stopped at pc %x (%s+%#x): %s' % (cpu.pc, near[0], near[1], err))
    ok = err is None and not outside
    if not a.held:
        # APP_Init's PC6 guard: the pin is an input with no pull-up, pull-down or digital input. The host executes the
        # guard itself; this is the boot sequence around it, on the real image.
        c = 0x1E5080
        bit = 1 << 6
        d, pu, pd, die = (p.regs.get(c + n, 0) for n in (8, 16, 20, 12))
        pc6 = bool(d & bit) and not (pu & bit or pd & bit or die & bit)
        print('PC6 after APP_Init: DIR %#x PU %#x PD %#x DIE %#x' % (d, pu, pd, die), flush=True)
        if not pc6:
            print('FAIL: PC6 is not an input with no pulls and no digital input after APP_Init', flush=True)
        ok &= pc6
    if outside:
        print('writes outside: ' + str(outside[:4]))
    if a.patch and not a.held:
        have = bytes(xip[0x6000:0x52000])
        print('the system in flash is the %s one' % ('new' if have == want else 'old' if have == old else 'DAMAGED'))
        ok &= have == want
    ok &= bytes(xip[0x100:0x6000]) == image[:0x5F00]
    ok &= state['what'] == ('the update mode' if a.held else 'the main loop ran %d times' % a.ticks)
    print('ok' if ok else 'FAIL')
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main())
