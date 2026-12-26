#!/usr/bin/env python3
"""The key beep on the MCU's DAC plays whole, however long the key's own pass of the main loop takes, and every DAC
sound plays without clicks, clean and at its length and pitch (tests/beep_sound_host.c).

    python tests/beep_host.py [--sanitize] [--src some/fmrx.c]

Compiles the real beep code of src/platform/jl_sdk/fmrx.c (from the "key beeps" heading to FMRX_Beeping) with
tests/beep_host.c's model of the DAC's ring and of the main loop. --src tests another copy of fmrx.c (an older one,
to see the test fail on it) and leaves the checks of the other sources out.

Also checks in the source that the LCD's driver calls gLcdAfter after each block, that SCOPE VIEW's burst waits for
a beep on the DAC, and that one pass of the main loop starts one key beep.
"""
from pathlib import Path
import os
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'build/beep-host'
OUT.mkdir(parents=True, exist_ok=True)
other = sys.argv[sys.argv.index('--src') + 1] if '--src' in sys.argv else None
fmrx = Path(other).read_text() if other else (ROOT / 'src/platform/jl_sdk/fmrx.c').read_text()

start = fmrx.index('key beeps */\n') + len('key beeps */\n')
end = fmrx.index('bool FMRX_Beeping(void)')
beep = fmrx[start:fmrx.index('\n', end) + 1]
# the model sees which note each sample is of (tests/beep_host.c BEEP_SEEN): one line put in after the sample is made
made = '\t\t\t\tb[i] = beep_sample(false);\n'
if made not in beep:
    made = '\t\t\t\tb[i] = beep_sample();\n'   # an fmrx.c before the beeps over FM (2026-12-23)
assert made in beep or other, 'the marker line is not in beep_fill'
if made in beep:
    assert beep.count(made) == 1
    beep = '#define BEEP_MARKS 1\n' + beep.replace(made, made + '\t\t\t\tBEEP_SEEN(i);\n')
if 'bool FMRX_BeepSeq(' in beep:
    beep = '#define BEEP_SEQ 1\n' + beep
# the FM interrupt's mix sits in its RAM code (fm_mix): no section on the host, where Mach-O wants another form
beep = beep.replace('__attribute__((section(".ramfunc.fm"), noinline))', '__attribute__((noinline))')
(OUT / 'beep.inc').write_text(beep)

if not other:
    app = (ROOT / 'src/app/app.c').read_text()
    lcd = (ROOT / 'src/driver/st7735s.c').read_text()

    def function(name, src):
        match = re.search(r'^.*\b' + name + r'\([^\n]*\)\s*(?:/\*.*\*/)?\n\{', src, re.M)
        assert match, name
        return src[match.start():src.index('\n}', match.end()) + 2] + '\n'

    # every block to the panel goes through send(): the pixels' buffer, a filled rectangle's, the commands
    assert 'gLcdAfter();' in function('send', lcd)
    # the system's only: the core (power-on, the cable update mode) has neither the pointer nor the call
    assert lcd.count('gLcdAfter') == 3
    assert re.search(r'^#if !CORE_BUILD[^\n]*\nvoid \(\*gLcdAfter\)\(void\);\n#endif\n', lcd, re.M)
    assert '#if !CORE_BUILD\n\tif (gLcdAfter)\n\t\tgLcdAfter();' in function('send', lcd)
    assert '#if !CORE_BUILD\n' in (ROOT / 'src/driver/st7735s.h').read_text().split('extern void (*gLcdAfter)(void);')[0][-400:]
    assert lcd.count('SPI1_Send(') == 1 and lcd.count('bang(p, n)') == 1
    # app.c owns the hook (lcd_after, set once); the pump feeds the ring for as long as the amp is held, and the guard
    # against a DAC that takes nothing is in the tick
    assert 'if (s_bhold && s_open && s_beep && !s_pcm_on)\n\t\tbeep_feed();' in function('FMRX_Pump', fmrx)
    assert 's_bstall >= BEEP_STALL_MS' in function('FMRX_BeepTick', fmrx)
    assert 'gLcdAfter =' not in fmrx and 'gLcdAfter()' not in fmrx
    # SCOPE VIEW: no burst while a beep or its tail plays on the DAC
    assert re.search(r'if \(!want \|\| busy [^\n]*RADIO_Beeping\(\) \|\| dac_beeping\(\)', function('spec_tick', app))
    assert 'return FMRX_Beeping();' in function('dac_beeping', app)
    # one key beep a pass: key_beep asks, its flag cleared at the top of every pass; RADIO_KeyBeep only from
    # key_beep_end, which runs at the top of the pass and after the keys and =, and leaves the beep out when a tone
    # went through beep_hook (every RADIO_Beep does) since the last time
    assert app.count('RADIO_KeyBeep()') == 1 and 'RADIO_KeyBeep();' in function('key_beep_end', app)
    assert 's_key_beeped' in function('key_beep', app) and 's_key_due = true;' in function('key_beep', app)
    assert 'if (s_key_due && !s_toned)' in function('key_beep_end', app)
    # a key whose work draws at once: its beep at the LCD's first block (lcd_after, the LCD's hook, set once at
    # power-on and by nothing else), which also feeds the DAC
    assert app.count('gLcdAfter = ') == 1 and 'gLcdAfter = lcd_after;' in function('APP_Init', app)
    assert 'if (s_key_due)\n\t\tkey_beep_end();' in function('lcd_after', app)
    assert 'FMRX_Pump();' in function('lcd_after', app)
    assert 's_toned = true;' in function('beep_hook', app)
    assert app.count('gRadioBeepHook = ') == 1 and 'gRadioBeepHook = beep_hook;' in function('APP_Init', app)
    # END BEEP: the DAC plays its notes (RADIO_BeepSeq), the main loop does not time them; a sound started this way
    # also leaves a key beep of the same pass out
    assert 'RADIO_BeepSeq(s_eb, N[k]);' in function('end_beep_start', app) and 'end_beep_tick' not in app
    assert 'RADIO_BeepSeqStop(s_eb);' in function('rx_end_tick', app)
    assert 'gRadioBeepSeqHook = beep_seq_hook;' in function('APP_Init', app)
    assert 's_toned = s_toned || count;' in function('beep_seq_hook', app)
    tick = function('APP_Tick', app)
    head = tick[:tick.index('return;')]
    assert head.index('key_beep_end();') < head.index('s_key_beeped = false;')
    assert 'eq_tick(ptt);\n\tkey_beep_end();' in tick

# app.c's key beep, for tests/beep_sound_host.c: beep_hook and its flag, key_beep, key_beep_end and their flags, and
# the LCD's hook
app = (ROOT / 'src/app/app.c').read_text()
keybeep = ''
for name in ('beep_hook', 'key_beep', 'key_beep_end', 'lcd_after'):
    match = re.search(r'^static \w+ ' + name + r'\([^\n]*\)\n\{', app, re.M)
    assert match, name
    keybeep += app[match.start():app.index('\n}', match.end()) + 3]
flags_ = re.findall(r'^static bool s_toned;$|^static bool s_key_beeped, s_key_due;$', app, re.M)
assert len(flags_) == 2, flags_
(OUT / 'keybeep.inc').write_text('\n'.join(flags_) + '\n' + keybeep)

flags = ['-fsanitize=address,undefined'] if '--sanitize' in sys.argv else []
codes = 0
for test in ('beep_host', 'beep_sound_host'):
    exe = OUT / (test + ('.exe' if os.name == 'nt' else ''))
    subprocess.run([os.environ.get('CC', 'gcc'), '-std=c11', '-O1', '-g', '-Wall', '-Wextra', '-Werror',
                    '-Wno-unused-function', *flags, '-I', str(OUT), str(ROOT / 'tests' / (test + '.c')), '-o', str(exe),
                    '-lm'], check=True)
    codes |= subprocess.run([str(exe)]).returncode
sys.exit(codes)
