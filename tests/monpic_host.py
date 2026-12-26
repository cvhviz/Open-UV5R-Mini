#!/usr/bin/env python3
"""The remote control's picture: src/app/monpic.c's lines read by web/lib/remote.js must give the same pixels.

    python tests/monpic_host.py            the old lines and the rich ones ("!pic s x"), and the Island screens
    python tests/monpic_host.py --themes   the Island screens in all 7 presets of the THEME app, and its other screens

1. tests/monpic_host.c: the old lines ("!pic", "!pic s"), checked by tests/monpic_host.mjs, and byte for byte against
   the lines of the encoder before the rich picture (8cdaff0): old pages and apps read them as before.
2. tests/monpicx_host.c: the rich lines of made-up scenes, checked by tests/monpicx_host.mjs pixel for pixel.
3. tests/island_preview.c built with -DPIC_HOOK and tests/monpicx_island.c: every Island scene drawn into the rich
   picture in the real drawing order, the page's picture checked against the radio's shadow, and the shadow against
   what was drawn; once more with the ends of frames ("!pic s x2").
4. Without frames (a plain "!pic s x" client, the Mac app of 2026-12-22) the rich lines of 2 and 3 are byte for byte
   those of before the frames (RICH_LINES_SHA256, ISLAND_LINES_SHA256).
5. tests/monpicx_frames.c and tests/monpicx_frames.mjs: frames on a link slower than the screen moves (a name that
   scrolls, a meter), by cable (11 bytes a ms, 241 characters a line) and Bluetooth (4, 113), with a line lost and
   without: every picture shown at an end of frame is the screen at that draw, a frame goes top to bottom. And made-up
   draws ("fuzz SEED COLORS RATE LINE": windows and fills of any size, 5 to 400 colors) with the same checks, the
   palette's tables checked at every tick. And a waterfall that keeps most of the screen moving ("starve"): every
   tile still goes out, the bottom too.
6. Moves ("!pic s x3", PIC_Scroll and the record "82"): the scrolling name of 5 moved first, by cable and Bluetooth,
   with a line lost and without: the same checks, and nearly a frame a step (at least 1500 and 300 ends where x2 has
   115 and 39); made-up draws with moves mixed in (rectangles moved and drawn again, now and then with other pixels,
   x2 <-> x3, every tile again, the 16 KB lost and given back), heavy and light; moves that add up while a slow first
   frame is on its way ("merge"); a move that leaves a tile of the open frame as it is but brings it a column the remote
   has otherwise ("after": that tile goes again after its frame); two rectangles that share tiles moving by turns, so
   none may add to an older move ("meet"); and the Island scenes once more with moves on.
Needs a host gcc and node.
"""
import hashlib
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, 'src')
OUTDIR = os.path.join(ROOT, 'build', 'monpic')
# tests/monpic_host.c's output with src/app/monpic.c of 8cdaff0: the old lines may not change
OLD_LINES_SHA256 = '7d07c0633fcbb9f6386baa8c8986c5d0bbfa30e8ee3ca4ba25702fec0010547f'
# tests/monpicx_host.c's output and theme 0's Island lines with src/app/monpic.c before the frames (2026-12-22): a client
# that does not ask for frames gets the same lines
RICH_LINES_SHA256 = '92ac6d7a558846bb69af1cbcd498c39b5cd45f8b807a14885f1c667eb073ddff'
ISLAND_LINES_SHA256 = 'effefd9910f608e781336114c9d81926ad06e0e7affb9fc95a90ee5d1f2dfbea'
ISLAND = ['ui/screen_main.c', 'ui/screen_menu.c', 'ui/screen_apps.c', 'ui/screen_fm.c', 'ui/status.c', 'ui/screen_help.c', 'ui/helper.c',
          'ui/font.c', 'ui/userfont.c', 'ui/icons.c', 'ui/screen_copy.c', 'ui/island.c', 'ui/island_text.c',
          'ui/island_gfx.c', 'app/weather.c', 'app/heard.c', 'app/monpic.c']


def gcc(out, files, *flags):
    subprocess.check_call(['gcc', '-std=c11', '-O1', '-Wall', '-Wextra', '-Werror', '-I' + SRC] + list(flags) + files
                          + ['-o', out])


def node(script, data):
    sys.stdout.flush()
    return subprocess.run(['node', os.path.join(ROOT, 'tests', script)], input=data).returncode


def main():
    os.makedirs(OUTDIR, exist_ok=True)
    rc = 0

    exe = os.path.join(OUTDIR, 'monpic_host.exe')
    gcc(exe, [os.path.join(ROOT, 'tests', 'monpic_host.c'), os.path.join(SRC, 'app', 'monpic.c')])
    lines = subprocess.check_output([exe])
    rc |= node('monpic_host.mjs', lines)
    same = hashlib.sha256(lines).hexdigest() == OLD_LINES_SHA256
    print('%s the old lines are byte for byte those of 8cdaff0' % ('ok  ' if same else 'FAIL'))
    rc |= 0 if same else 1

    exe = os.path.join(OUTDIR, 'monpicx_host.exe')
    gcc(exe, [os.path.join(ROOT, 'tests', 'monpicx_host.c'), os.path.join(SRC, 'app', 'monpic.c')], '-DPIC_TEST')
    r = subprocess.run([exe], stdout=subprocess.PIPE)
    rc |= r.returncode
    rc |= node('monpicx_host.mjs', r.stdout)
    same = hashlib.sha256(r.stdout).hexdigest() == RICH_LINES_SHA256
    print('%s the rich lines without frames are byte for byte those of before them' % ('ok  ' if same else 'FAIL'))
    rc |= 0 if same else 1

    exe = os.path.join(OUTDIR, 'monpicx_island.exe')
    gcc(exe, [os.path.join(ROOT, 'tests', 'island_preview.c'), os.path.join(ROOT, 'tests', 'monpicx_island.c')]
        + [os.path.join(SRC, f) for f in ISLAND], '-Wno-attributes', '-DPIC_HOOK', '-DPIC_TEST', '-DTHEME_DYNAMIC',
        '-I' + os.path.join(ROOT, 'tests', 'stubs'),
        '-U_FORTIFY_SOURCE', '-D_FORTIFY_SOURCE=0')   # the preview's "MOUNT MITCHELL" is cut after its strcpy (macOS)
    runs = [('0', False, False), ('0', False, True), ('0', False, 'moves')]
    if '--themes' in sys.argv[1:]:
        runs += [(str(t), False, False) for t in range(1, 7)] + [('0', True, False)]
    for theme, apps, frames in runs:
        pics = os.path.join(OUTDIR, 'apps' if apps else 'island')
        os.makedirs(pics, exist_ok=True)
        out = os.path.join(OUTDIR, 'theme%s%s%s.txt' % (theme, '-apps' if apps else '',
                                                       '-moves' if frames == 'moves' else '-frames' if frames else ''))
        env = dict(os.environ, THEME=theme, PICX_OUT=out)
        if frames:
            env['PICX_FRAMES'] = '1'
        else:
            env.pop('PICX_FRAMES', None)
        if frames == 'moves':
            env['PICX_MOVES'] = '1'
        else:
            env.pop('PICX_MOVES', None)
        args = [exe, OUTDIR, pics] if apps else [exe, pics]
        r = subprocess.run(args, env=env, stdout=subprocess.DEVNULL)
        if r.returncode:
            print('FAIL theme %s%s: a picture differs from what was drawn (or the preview failed)'
                  % (theme, ', the other screens' if apps else ''))
            rc |= 1
        print('theme %s%s%s: ' % (theme, ', the other screens' if apps else '',
                                   ', moves' if frames == 'moves' else ', frames' if frames else ''), end='')
        with open(out, 'rb') as f:
            data = f.read()
        rc |= node('monpicx_host.mjs', data)
        if theme == '0' and not apps and not frames:
            same = hashlib.sha256(data).hexdigest() == ISLAND_LINES_SHA256
            print('%s the Island lines without frames are byte for byte those of before them' % ('ok  ' if same else 'FAIL'))
            rc |= 0 if same else 1

    exe = os.path.join(OUTDIR, 'monpicx_frames.exe')
    gcc(exe, [os.path.join(ROOT, 'tests', 'monpicx_frames.c'), os.path.join(SRC, 'app', 'monpic.c')], '-DPIC_TEST')
    for rate, line, frames, gap, moves, least, name in (
            ('11', '241', '1', '0', '0', '1', 'cable'), ('4', '113', '1', '0', '0', '1', 'bluetooth'),
            ('11', '241', '1', '1', '0', '1', 'cable, a line lost'), ('4', '113', '1', '1', '0', '1', 'bluetooth, a line lost'),
            ('11', '241', '0', '0', '0', '1', 'cable, no frames'),
            ('11', '241', '1', '0', '1', '1500', 'cable, moves'), ('4', '113', '1', '0', '1', '300', 'bluetooth, moves'),
            ('11', '241', '1', '1', '1', '1500', 'cable, moves, a line lost'),
            ('4', '113', '1', '1', '1', '300', 'bluetooth, moves, a line lost')):
        r = subprocess.run([exe, rate, line, frames, gap, moves], stdout=subprocess.PIPE)
        if r.returncode:
            print('FAIL monpicx_frames %s: the shadow or its tables' % name)
            rc |= 1
        sys.stdout.flush()
        rc |= subprocess.run(['node', os.path.join(ROOT, 'tests', 'monpicx_frames.mjs'), frames, name, least],
                             input=r.stdout).returncode
    bad = []
    for seed in range(1, 9):
        for colors in ('5', '12', '60', '400'):
            for rate, line in (('6', '241'), ('4', '113'), ('1', '113')):
                name = 'fuzz %d %s %s %s' % (seed, colors, rate, line)
                r = subprocess.run([exe, 'fuzz', str(seed), colors, rate, line], stdout=subprocess.PIPE, stderr=subprocess.PIPE)
                c = subprocess.run(['node', os.path.join(ROOT, 'tests', 'monpicx_frames.mjs'), '1', name],
                                   input=r.stdout, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
                if r.returncode or c.returncode:
                    bad.append(name)
    print('%s made-up draws with frames: 96 runs%s' % ('FAIL' if bad else 'ok  ', ', failed: ' + ', '.join(bad) if bad else ''))
    rc |= 1 if bad else 0
    bad = []
    for seed in range(1, 9):
        for colors in ('5', '12', '60', '400'):
            for rate, line in (('6', '241'), ('4', '113'), ('1', '113')):
                every = '1' if seed % 2 else '100'   # heavy, or light with the name scrolling (frames end often)
                name = 'fuzz %d %s %s %s moves %s' % (seed, colors, rate, line, every)
                r = subprocess.run([exe, 'fuzz', str(seed), colors, rate, line, '1', '1', every], stdout=subprocess.PIPE,
                                   stderr=subprocess.PIPE)
                c = subprocess.run(['node', os.path.join(ROOT, 'tests', 'monpicx_frames.mjs'), '1', name],
                                   input=r.stdout, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
                if r.returncode or c.returncode:
                    bad.append(name)
    print('%s made-up draws with moves: 96 runs%s' % ('FAIL' if bad else 'ok  ', ', failed: ' + ', '.join(bad) if bad else ''))
    rc |= 1 if bad else 0
    for rate, line in (('0.5', '113'), ('1', '113')):
        r = subprocess.run([exe, 'merge', rate, line], stdout=subprocess.PIPE)
        if r.returncode:
            print('FAIL monpicx_frames merge %s %s: the shadow, its tables, or no moves added up' % (rate, line))
            rc |= 1
        sys.stdout.flush()
        rc |= subprocess.run(['node', os.path.join(ROOT, 'tests', 'monpicx_frames.mjs'), '1', 'merge %s %s' % (rate, line)],
                             input=r.stdout).returncode
    for kind, rate, line in (('after', '0.3', '113'), ('after', '1', '113'), ('after', '6', '241'), ('after', '11', '241'),
                             ('meet', '0.5', '113'), ('meet', '1', '113')):
        r = subprocess.run([exe, kind, rate, line], stdout=subprocess.PIPE)
        if r.returncode:
            print('FAIL monpicx_frames %s %s %s: the shadow, its tables, or the moves' % (kind, rate, line))
            rc |= 1
        sys.stdout.flush()
        rc |= subprocess.run(['node', os.path.join(ROOT, 'tests', 'monpicx_frames.mjs'), '1', '%s %s %s' % (kind, rate, line)],
                             input=r.stdout).returncode
    for rate, line, top, every in (('11', '241', '40', '100'), ('4', '113', '96', '200'), ('11', '241', '0', '50')):
        r = subprocess.run([exe, 'starve', rate, line, top, every], stdout=subprocess.PIPE, universal_newlines=True)
        print('%s %s' % ('FAIL' if r.returncode else 'ok  ', r.stdout.strip()))
        rc |= 1 if r.returncode else 0
    if rc:
        print('FAIL')
    return 1 if rc else 0


if __name__ == '__main__':
    sys.exit(main())
