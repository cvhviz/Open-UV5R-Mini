#!/usr/bin/env python3
"""Which channel or frequency a scan takes next: the app's own scan_map and scan_next (src/app/app.c) and the
radio's own step functions (src/radio/radio.c), with the real channel, zone and skip stores over a flash in memory.

    python tests/scan_next_host.py [--sanitize]

Also checks, in the source, that the paths that change a channel's SCAN ADD, a zone or the channels under a running
scan rebuild the scan's channel list (scan audit 2026-12-21, W4).
"""
from pathlib import Path
import os
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'build/scan-next-host'
OUT.mkdir(parents=True, exist_ok=True)
app = (ROOT / 'src/app/app.c').read_text()
radio = (ROOT / 'src/radio/radio.c').read_text()


def function(name, src=app):
    match = re.search(r'^.*\b' + name + r'\([^\n]*\)\s*(?:/\*.*\*/)?\n\{', src, re.M)
    assert match, name
    return src[match.start():src.index('\n}', match.end()) + 2] + '\n'


REMAP = 'if (s_mr && SCAN_Active()) scan_map();'
# a zone table written by an app, a channel put in or out of a zone, a channel deleted
assert REMAP in function('APP_ZoneWrite')
for case, end in (('case M_CHZONES:                      /* MENU: choose', 'case M_SLEEPNOW:'),
                  ('case M_CHDEL:\n\t\tif (!s_mr', 'case M_SCANADD: {')):
    at = app.index(case)
    assert REMAP in app[at:app.index(end, at)], case
# SCAN ADD from the menu
at = app.index('c.scan = !c.scan;')
assert REMAP in app[at:app.index('#else', at)]
# (over the link SCAN ADD is refused while a scan runs: set_put's "the radio is scanning")
assert 'return "the radio is scanning";' in app
# new channels from an app (BT CHIRP), as after a cable upload
assert re.search(r'r == APPS_RELOAD\) \{[^\n]*\n\t\tstart_from_stock\(\);\n\t\t' + re.escape(REMAP), app)
assert app.count(REMAP) >= 9

notes = '\n'.join(re.findall(r'^static const char NOTE_\w+\[\] = .*$', app, re.M)) + '\n'
steps = radio[radio.index('const uint16_t RADIO_Steps[]'):radio.index('uint8_t  RADIO_StepN(void)')]
(OUT / 'app_scan_next.inc').write_text(steps + notes + ''.join(function(n) for n in ('skip_clear', 'skip_has', 'map_any', 'scan_map', 'scan_next')))
exe = OUT / ('scan_next.exe' if os.name == 'nt' else 'scan_next')
flags = ['-fsanitize=address,undefined'] if '--sanitize' in sys.argv else []
subprocess.run([os.environ.get('CC', 'gcc'), '-std=c11', '-O1', '-g', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function',
                *flags, '-DCHANNELS_HOST_TEST', '-DSETTINGS_ENABLE_SAVE=1', '-I', str(ROOT / 'src'), '-I', str(OUT),
                str(ROOT / 'tests/scan_next_host.c'), str(ROOT / 'src/store/channels.c'), str(ROOT / 'src/store/zones.c'),
                str(ROOT / 'src/radio/scanskip.c'), str(ROOT / 'src/radio/tones.c'), '-o', str(exe)], check=True)
sys.exit(subprocess.run([str(exe)]).returncode)
