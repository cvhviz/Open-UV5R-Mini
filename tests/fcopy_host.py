#!/usr/bin/env python3
"""Run FREQ COPY (fcopy/fcopy.c of UV-5R-Mini-Apps, cloned next to this one or in UV5R_APPS) on the PC against a made-up BK4819 (tests/fcopy_host.c),
and write the screens it draws as PNGs (4x) into build/fcopy/."""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, 'build', 'fcopy_host.exe')
os.makedirs(os.path.dirname(OUT), exist_ok=True)
subprocess.check_call(['gcc', '-std=c11', '-Wall', '-Wextra', '-Wno-attributes', '-DAPP_FCOPY_ENABLE=1',
                       '-DSETTINGS_ENABLE_SAVE=1', '-DTHEME_DYNAMIC', '-I' + os.path.join(ROOT, 'src'),
                       os.path.join(ROOT, 'tests', 'fcopy_host.c'), os.path.join(os.environ.get('UV5R_APPS') or os.path.join(os.path.dirname(ROOT), 'UV-5R-Mini-Apps'), 'fcopy', 'fcopy.c'),
                       os.path.join(ROOT, 'src', 'radio', 'tones.c'), os.path.join(ROOT, 'src', 'ui', 'font.c'), '-o', OUT])
PICS = os.path.join(ROOT, 'build', 'fcopy')
os.makedirs(PICS, exist_ok=True)
rc = subprocess.call([OUT, PICS])
sys.path.insert(0, os.path.join(ROOT, 'tests'))
from ui_preview import ppm_to_png  # noqa: E402
for fn in sorted(os.listdir(PICS)):
    if fn.endswith('.ppm'):
        ppm_to_png(os.path.join(PICS, fn), os.path.join(PICS, fn[:-4] + '.png'))
        os.remove(os.path.join(PICS, fn))
sys.exit(rc)
