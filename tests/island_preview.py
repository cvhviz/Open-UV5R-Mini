#!/usr/bin/env python3
"""Build and run tests/island_preview.c (src/ui/island.c with a stand-in LCD) on the PC, and write the screens it draws
as PNGs (4x size) into build/island/, with one picture of them all.

  python tests/island_preview.py
  python tests/island_preview.py --screenshots     # also copy them to docs/island/ (README pictures)
"""
import os
import shutil
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ui_preview import ROOT, SRC, ppm_to_png  # noqa: E402

OUT = os.path.join(ROOT, 'build', 'island')


def main():
    os.makedirs(OUT, exist_ok=True)
    exe = os.path.join(OUT, 'island_preview.exe')
    files = ['ui/screen_main.c', 'ui/screen_menu.c', 'ui/screen_apps.c', 'ui/screen_fm.c', 'ui/status.c', 'ui/screen_help.c', 'ui/helper.c', 'ui/font.c',
             'ui/userfont.c', 'ui/icons.c', 'ui/screen_copy.c', 'ui/island.c', 'ui/island_text.c', 'ui/island_gfx.c', 'app/weather.c', 'app/heard.c']
    subprocess.run(['gcc', '-std=c11', '-O1', '-Wall', '-Wextra', '-Werror', '-Wno-attributes', '-fsanitize=address,undefined',
                    '-I', os.path.join(ROOT, 'tests', 'stubs'), '-I', SRC, os.path.join(ROOT, 'tests', 'island_preview.c')]
                   + [os.path.join(SRC, f) for f in files] + ['-o', exe], check=True)
    r = subprocess.run([exe, OUT])
    apps = os.path.join(OUT, 'apps')                       # the other screens, in the ISLAND letters
    os.makedirs(apps, exist_ok=True)
    subprocess.run([exe, OUT, apps], stdout=subprocess.DEVNULL, check=True)
    for f in sorted(os.listdir(apps)):
        if f.endswith('.ppm'):
            ppm_to_png(os.path.join(apps, f), os.path.join(apps, f[:-4] + '.png'))
            os.remove(os.path.join(apps, f))
    names = sorted(f[:-4] for f in os.listdir(OUT) if f.endswith('.ppm'))
    for n in names:
        ppm_to_png(os.path.join(OUT, n + '.ppm'), os.path.join(OUT, n + '.png'))
        os.remove(os.path.join(OUT, n + '.ppm'))
    if '--screenshots' in sys.argv[1:] and r.returncode == 0:
        shots = os.path.join(ROOT, 'docs', 'island')
        os.makedirs(shots, exist_ok=True)
        for n in names:
            shutil.copy(os.path.join(OUT, n + '.png'), shots)
        for n in ('app_weather', 'app_heard', 'app_fm_change', 'app_fcopy'):
            shutil.copy(os.path.join(apps, n + '.png'), shots)
    sys.exit(r.returncode)


main()
