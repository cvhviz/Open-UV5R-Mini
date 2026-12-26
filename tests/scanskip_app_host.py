#!/usr/bin/env python3
"""Exercise actual app skip, persistence, dispatch and side-button gesture functions with hardware stubs."""
from pathlib import Path
import re
import os
import sys
import subprocess

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'build/scanskip-host'
OUT.mkdir(parents=True, exist_ok=True)
app = (ROOT / 'src/app/app.c').read_text()

def function(name):
    match = re.search(r'^.*\b' + name + r'\([^\n]*\)\s*(?:/\*.*\*/)?\n\{', app, re.M)
    assert match, name
    return app[match.start():app.index('\n}', match.end()) + 2] + '\n'

# Menu wiring and stable action IDs. Exercise the extracted real action dispatcher below.
assert 'KA_TEMP_SKIP = 18' in app and 'KA_APP0 = 23' in app
assert '"SESSION", "5 MIN", "10 MIN", "15 MIN"' in app
assert re.search(r'CHOICES\("SKIP TIME",\s*&s_skip_time,\s*4, L_SKIP_TIME\)', app)
assert re.search(r'SEC_SCAN\[\].*SI\(34\)', app)
assert re.search(r'else if \(k == KEY_0\).*?temp_skip\(\);', app, re.S)
assert 'case KA_TEMP_SKIP: temp_skip(); break;' in app
assert 'SCANSKIP_Tick' not in function('scan_next') + function('scan_hop') + function('skipped')
assert 'skip_has((unsigned)n)' in function('scan_next') and 's_skip.map[ch >> 3]' in function('skip_has')

start = app.index('enum { KA_NONE')
end = app.index('static const char *const L_BATT', start)
key_defs = app[start:end]
notes = '\n'.join(re.findall(r'^static const char NOTE_\w+\[\] = .*$', app, re.M)) + '\n'
assert 'NOTE_SKIPPED' in notes and 'NOTE_UNSKIP' in notes
for text in re.findall(r'"([^"]*)"', notes):
    assert len(text) <= 19, text                 # the note line: no longer than the longest note there was
# the SKIP tag also marks a channel skipped for now, in another color
assert 'skip[i] || zskip[i] == 1u ? 1u : skip_has((unsigned)ch) || zskip[i] ? 2u : 0u' in app
assert 's->scan_skip == 2u ? COLOR_INFO : COLOR_DIM' in (ROOT / 'src/ui/screen_main.c').read_text()
# the note that names key 1 ends with the scan (APP_Tick), whatever ended it
assert re.search(r'if \(!SCAN_Active\(\)\) \{\n\t\tsweep_end\(\);\n\t\tif \(s_note == NOTE_SKIPPED\)[^\n]*\n\t\t\ts_note_ms = 0;', app)
parts = [key_defs, notes] + [function(n) for n in ('mode_save', 'keys_load', 'mode_load', 'skip_clear', 'map_any', 'skipped', 'skip_this',
                                             'temp_skip', 'scan_moving', 'scan_end', 'APP_Step', 'APP_TuneChannel', 'APP_TuneFreq',
                                             'key_action', 'key_do', 'eq_tick')]
(OUT / 'app_scanskip.inc').write_text('\n'.join(parts))
exe = OUT / ('scanskip_app.exe' if os.name == 'nt' else 'scanskip_app')
flags = ['-fsanitize=address,undefined'] if '--sanitize' in sys.argv else []
subprocess.run([os.environ.get('CC', 'gcc'), '-std=c11', '-O1', '-g', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function',
                '-Wno-unused-variable', *flags, '-I', str(ROOT / 'src'), '-I', str(OUT),
                str(ROOT / 'tests/scanskip_app_host.c'), str(ROOT / 'src/radio/scanskip.c'),
                str(ROOT / 'src/radio/scan.c'), '-o', str(exe)], check=True)
subprocess.run([str(exe)], check=True)
