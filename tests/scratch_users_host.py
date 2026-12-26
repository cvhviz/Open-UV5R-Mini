#!/usr/bin/env python3
"""Who uses gScratch (src/app/scratch.h): the remote's rich picture (src/app/monpic.h) keeps its pixels there while
nobody else has it, so whoever takes it must call PIC_ScratchLost() first. Read from the source:

1. The files under src/ that name gScratch, SCRATCH_Get, SCRATCH_ForProgram or SCRATCH_ForPicture are the known ones.
   A new one fails here until it calls PIC_ScratchLost() (or takes gScratch through SCRATCH_Get) and is added below.
2. src/app/app.c: SCRATCH_Get and SCRATCH_ForProgram call PIC_ScratchLost() first.
3. src/app/updater.c: every "PROGRAM_SectorDrop();" (gScratch becomes the update's) is followed by PIC_ScratchLost(),
   and unit_write, which writes there, calls it too.

    python tests/scratch_users_host.py
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, 'src')
KNOWN = {
    'app/app.c': 'SCRATCH_Get, SCRATCH_ForProgram, SCRATCH_ForPicture; power-on (splash, calibration) before the remote',
    'app/monitor.c': 'asks SCRATCH_ForPicture for the rich picture',
    'app/monpic.h': 'comments',
    'app/program.c': 'SCRATCH_ForProgram (its PC stand-in)',
    'app/program.h': 'comments',
    'app/scratch.c': 'gScratch itself',
    'app/scratch.h': 'the declarations',
    'app/updater.c': 'PIC_ScratchLost at each PROGRAM_SectorDrop and in unit_write',
    'app/zonekit.h': 'SCRATCH_Get, for ZONES and CHANNELS',
    'app/zones.c': 'SCRATCH_Get',
    'core/core.c': 'before the app runs',
    'update/update.c': 'the cable update mode, instead of the app',
    'module/api.ld': 'SCRATCH_Get for the apps',
    'module/api.S': 'SCRATCH_Get for the apps',
    'module/modules.def': 'SCRATCH_Get for the apps',
}


def read(rel):
    with open(os.path.join(SRC, rel), encoding='utf-8', errors='replace') as f:
        return f.read()


def body(text, head):
    i = text.find(head)
    if i < 0:
        return ''
    j = text.find('\n}', i)
    return text[i:j]


def main():
    fails = 0

    def ok(cond, what):
        nonlocal fails
        print('%s %s' % ('ok  ' if cond else 'FAIL', what))
        fails += not cond

    users = set()
    for d, _, files in os.walk(SRC):
        for f in files:
            rel = os.path.relpath(os.path.join(d, f), SRC).replace(os.sep, '/')
            if re.search(r'\b(gScratch|SCRATCH_Get|SCRATCH_ForProgram|SCRATCH_ForPicture)\b', read(rel)):
                users.add(rel)
    new = sorted(users - set(KNOWN))
    ok(not new, 'the users of gScratch are the known ones%s' % (': new ' + ', '.join(new) if new else ''))

    app = read('app/app.c')
    for fn in ('uint8_t *SCRATCH_Get(uint32_t *len)', 'uint8_t *SCRATCH_ForProgram(void)'):
        b = body(app, fn + '\n{')
        first = b.split('\n')[2].strip() if b.count('\n') > 2 else ''
        ok(first.startswith('PIC_ScratchLost();'), 'app.c: %s calls PIC_ScratchLost() first' % fn.split('(')[0].split('*')[1])

    upd = read('app/updater.c')
    drops = [m.end() for m in re.finditer(r'PROGRAM_SectorDrop\(\);[^\n]*\n', upd)]
    ok(len(drops) >= 4, 'updater.c: the places where gScratch becomes the update\'s (%d)' % len(drops))
    ok(all(upd[i:].lstrip().startswith('PIC_ScratchLost();') for i in drops),
       'updater.c: each PROGRAM_SectorDrop() is followed by PIC_ScratchLost()')
    ok('PIC_ScratchLost();' in body(upd, 'static bool unit_write('), 'updater.c: unit_write calls PIC_ScratchLost()')

    print('scratch_users_host: %s' % ('FAIL' if fails else 'all passed'))
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main())
