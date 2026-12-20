#!/usr/bin/env python3
r"""Build and run tests/monitor_host.c: the remote link's line reader (feed() in src/app/monitor.c) and its "@err"
answer, with the commands stood in for. Then check in the source that every reason src/app/remset.c gives fits the
answer whole.

    python tests/monitor_host.py

Needs a host gcc (MSYS2 mingw64 on Windows: put C:\msys64\mingw64\bin on PATH).
"""
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, 'src')


def read(*p):
    with open(os.path.join(ROOT, *p), encoding='utf-8') as f:
        return f.read().replace('\r\n', '\n')


def main():
    rc = 0

    def ok(cond, what):
        print('%s %s' % ('ok  ' if cond else 'FAIL', what))
        return 0 if cond else 1

    mon = read('src', 'app', 'monitor.c')
    m = re.search(r'#define MON_WHY_MAX (\d+)u', mon)
    if not m:
        print('FAIL: MON_WHY_MAX not found in src/app/monitor.c')
        return 1
    most = int(m.group(1))
    rc |= ok('char b[MON_WHY_MAX + 6u];' in mon and 'n < sizeof b - 1u' in mon,
             'monitor.c: the answer\'s buffer is the longest reason, "@err " and the 0, and the copy stops at its end')

    out = os.path.join(ROOT, 'build', 'host')
    os.makedirs(out, exist_ok=True)
    exe = os.path.join(out, 'monitor_host.exe' if os.name == 'nt' else 'monitor_host')
    env = dict(os.environ, TMPDIR=out, TEMP=out, TMP=out)
    r = subprocess.run(['gcc', '-std=c11', '-O1', '-Wall', '-Wextra', '-Werror', '-DREMOTE_ENABLE=1',
                        '-DPROGRAM_ENABLE=1', '-DSETTINGS_ENABLE_SAVE=1', '-DPROGRAM_HOST_TEST',
                        '-DMON_WHY_MAX_TEST=%d' % most, '-I', SRC,
                        os.path.join(ROOT, 'tests', 'monitor_host.c'), os.path.join(SRC, 'app', 'monitor.c'),
                        '-o', exe], env=env, capture_output=True, text=True)
    if r.returncode != 0:
        print(r.stdout + r.stderr)
        print('FAIL: monitor_host.c did not build')
        return 1
    sys.stdout.flush()
    rc |= subprocess.run([exe]).returncode

    # every reason of the settings, picture and font commands: a string on a line that returns
    reasons = []
    for line in read('src', 'app', 'remset.c').split('\n'):
        if re.search(r'\breturn\b', line):
            reasons += re.findall(r'"((?:[^"\\]|\\.)*)"', line)
    longest = max(reasons, key=len) if reasons else ''
    rc |= ok(len(reasons) >= 30, 'remset.c: its reasons found (%d)' % len(reasons))
    rc |= ok(len(longest) <= most, 'remset.c: the longest reason is %d characters, the answer takes %d: "%s"'
             % (len(longest), most, longest))
    if rc:
        print('FAIL')
    return 1 if rc else 0


if __name__ == '__main__':
    sys.exit(main())
