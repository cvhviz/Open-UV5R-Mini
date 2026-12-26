#!/usr/bin/env python3
"""The tones sent on the air, register by register (tests/txfade_host.c): radio.c's real tone code over the real
src/driver/bk4819.c, its serial bus driving a model of the chip that logs every write with the time.

    python tests/txfade_host.py [--sanitize]
    python tests/txfade_host.py --src DIR --print

Cuts pitch_off and the "tones over the air" part of src/radio/radio.c (to the end of RADIO_TonePoll) into
build/txfade-host/txfade.inc. The default run checks the raised-cosine edges and that what is heard (the words and
levels while a tone is in, REG_30, the registers left at the end) is what the code sent before the edges came in
(2026-12-22), from a golden list in the .c. --src DIR builds the same from another source tree (DIR/radio/radio.c,
DIR/driver/bk4819.c and .h, the rest from src/) without the edge checks, and --print shows its lists: that is how
the golden list was taken, from the sources before the change.
"""
from pathlib import Path
import os
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'build/txfade-host'
OUT.mkdir(parents=True, exist_ok=True)
args = sys.argv[1:]
src = Path(args[args.index('--src') + 1]).resolve() if '--src' in args else ROOT / 'src'
radio = (src / 'radio/radio.c').read_text()

pitch = radio.index('static void pitch_off(void)\n{')
pitch_end = radio.index('\n}\n', pitch) + 3
start = radio.index('/* ------------------------------------------------------------------------------------------- '
                    'tones over the air */')
poll = radio.index('void RADIO_TonePoll(void)\n{')
end = radio.index('\n}\n', poll) + 3
(OUT / 'txfade.inc').write_text(radio[pitch:pitch_end] + '\n' + radio[start:end])

flags = ['-fsanitize=address,undefined'] if '--sanitize' in args else []
if '--src' in args:
    flags.append('-DBEFORE')
if '--print' in args:
    flags.append('-DPRINT_SIG')
exe = OUT / ('txfade_host' + ('.exe' if os.name == 'nt' else ''))
subprocess.run([os.environ.get('CC', 'gcc'), '-std=c11', '-O1', '-g', '-Wall', '-Wextra', '-Werror',
                '-Wno-unused-function', *flags, '-include', str(ROOT / 'tests/trim_wire_gpio.h'),
                '-I', str(OUT), '-I', str(src), '-I', str(ROOT / 'tests/stubs'), '-I', str(ROOT / 'src'),
                str(ROOT / 'tests/txfade_host.c'), str(src / 'driver/bk4819.c'), str(ROOT / 'src/store/calib.c'),
                str(ROOT / 'src/variant/nrf.c'), '-o', str(exe)], check=True)
sys.exit(subprocess.run([str(exe)]).returncode)
