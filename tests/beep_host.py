#!/usr/bin/env python3
"""The key beep on the MCU's DAC plays whole, however long the key's own pass of the main loop takes.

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
(OUT / 'beep.inc').write_text(fmrx[start:fmrx.index('\n', end) + 1])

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
    # the hook is set where the tone starts, and nowhere else but the pump that takes it off; the pump runs for as
    # long as the amp is held, and the guard against a DAC that takes nothing is in the tick
    assert 'if (s_bhold && s_open && s_beep && !s_pcm_on)\n\t\tbeep_feed();' in function('beep_pump', fmrx)
    assert 's_bstall >= BEEP_STALL_MS' in function('FMRX_BeepTick', fmrx)
    assert 'gLcdAfter = beep_pump;' in function('beep_start', fmrx)
    assert fmrx.count('gLcdAfter = ') == 2 and 'gLcdAfter = 0;' in function('beep_pump', fmrx)
    # SCOPE VIEW: no burst while a beep or its tail plays on the DAC
    assert re.search(r'if \(!want \|\| busy [^\n]*RADIO_Beeping\(\) \|\| dac_beeping\(\)', function('spec_tick', app))
    assert 'return FMRX_Beeping();' in function('dac_beeping', app)
    # one key beep a pass: RADIO_KeyBeep only from key_beep, its flag cleared at the top of every pass
    assert app.count('RADIO_KeyBeep()') == 1 and 'RADIO_KeyBeep();' in function('key_beep', app)
    assert 's_key_beeped' in function('key_beep', app)
    tick = function('APP_Tick', app)
    assert 's_key_beeped = false;' in tick[:tick.index('return;')]

exe = OUT / ('beep.exe' if os.name == 'nt' else 'beep')
flags = ['-fsanitize=address,undefined'] if '--sanitize' in sys.argv else []
subprocess.run([os.environ.get('CC', 'gcc'), '-std=c11', '-O1', '-g', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function',
                *flags, '-I', str(OUT), str(ROOT / 'tests/beep_host.c'), '-o', str(exe)], check=True)
sys.exit(subprocess.run([str(exe)]).returncode)
