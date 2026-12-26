#!/usr/bin/env python3
"""The roger on the air keeps its notes whole and in order, however long the main loop's passes are
(tests/toneseq_host.c).

    python tests/toneseq_host.py [--sanitize]

Cuts the real roger code out of src/radio/radio.c (its state, the note tables, RADIO_RogerAs to RADIO_TonePoll) into
build/toneseq-host/toneseq.inc and runs it over a model of the main loop: RADIO_TonePoll at the top of every pass and
after every block the LCD's driver sends while a pass draws, with a clock in microseconds.

Also checks in the source that app.c polls in both places, that RADIO_Tick no longer times the notes, and that the
400 ms tail is counted from the roger's end.
"""
from pathlib import Path
import os
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'build/toneseq-host'
OUT.mkdir(parents=True, exist_ok=True)
radio = (ROOT / 'src/radio/radio.c').read_text()
app = (ROOT / 'src/app/app.c').read_text()


def function(name, src):
    match = re.search(r'^.*\b' + name + r'\([^\n]*\)\s*(?:/\*.*\*/)?\n\{', src, re.M)
    assert match, name
    return src[match.start():src.index('\n}', match.end()) + 2] + '\n'


state = re.findall(r'^static uint8_t  s_roger;.*$|^static uint32_t s_roger_due;.*$|^static bool     s_roger_tail;.*$',
                   radio, re.M)
assert len(state) == 3, state
start = radio.index('typedef struct { uint16_t hz, ms; } RogerNote_t;')
poll = radio.index('void RADIO_TonePoll(void)\n{')
end = radio.index('\n}\n', poll) + 3
(OUT / 'toneseq.inc').write_text('\n'.join(state) + '\n' + radio[start:end])

# the notes are timed by RADIO_TonePoll alone, polled at the top of APP_Tick and in the LCD's hook
assert 'roger' not in function('tick_time', radio)
assert 'RADIO_TonePoll();' in function('APP_Tick', app)[:function('APP_Tick', app).index('key_beep_end();')]
assert 'RADIO_TonePoll();' in function('lcd_after', app)
assert app.count('RADIO_TonePoll()') == 2
# the tail: 400 ms from the roger's end, held while it plays
assert 's_tail_ms = RADIO_TX_TAIL_MS;' in function('tx_release', app)
assert 'if (s_tail_ms && RADIO_RogerBusy())\n\t\ts_tail_ms = RADIO_TX_TAIL_MS;' in function('APP_Tick', app)

flags = ['-fsanitize=address,undefined'] if '--sanitize' in sys.argv else []
exe = OUT / ('toneseq_host' + ('.exe' if os.name == 'nt' else ''))
subprocess.run([os.environ.get('CC', 'gcc'), '-std=c11', '-O1', '-g', '-Wall', '-Wextra', '-Werror',
                '-Wno-unused-function', *flags, '-I', str(OUT), '-I', str(ROOT / 'src'),
                str(ROOT / 'tests/toneseq_host.c'), '-o', str(exe)], check=True)
sys.exit(subprocess.run([str(exe)]).returncode)
