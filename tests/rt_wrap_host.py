#!/usr/bin/env python3
"""The RDS page's radio text on its 3 lines of 21 (rt_wrap in src/app/fmradio.c) on the PC. The function's own text is
taken from the source and compiled with a stand-in for the page's lines. Checked: a text that fits is broken at
spaces, and one that does not fit that way is cut every 21 characters, so that no more than its 64th character is
lost (FM RADIO 2.10 dropped the end of such a text).

    python tests/rt_wrap_host.py
"""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, 'build', 'host')
MAIN = r'''
#include <stdio.h>
#include <string.h>
static struct { char line[12][22]; } s_r;
%s
int main(int argc, char **argv)
{
	char rt[65];

	(void)argc;
	memset(rt, ' ', 64);
	rt[64] = 0;
	memcpy(rt, argv[1], strlen(argv[1]));
	rt_wrap(rt);
	printf("%%s\n%%s\n%%s\n", s_r.line[2], s_r.line[3], s_r.line[4]);
	return 0;
}
'''
CASES = [
    # the text, its 3 lines
    ('NOW PLAYING: SOME SONG BY SOMEONE ON WOPN 101.1', ['NOW PLAYING: SOME ', 'SONG BY SOMEONE ON ', 'WOPN 101.1']),
    ('KQAV 88.1 THE VALLEY', ['KQAV 88.1 THE VALLEY', '', '']),
    ('', ['', '', '']),
    # 62 and 63 characters: broken at spaces the end would not fit, so plain cuts
    ('LYNYRD SKYNYRD - SWEET HOME ALABAMA ON CLASSIC ROCK 101.5 WOPN',
     ['LYNYRD SKYNYRD - SWEE', 'T HOME ALABAMA ON CLA', 'SSIC ROCK 101.5 WOPN ']),
    ('NOW PLAYING: FLEETWOOD MAC - GO YOUR OWN WAY ON 101.5 THE RIVER',
     ['NOW PLAYING: FLEETWOO', 'D MAC - GO YOUR OWN W', 'AY ON 101.5 THE RIVER']),
    # no spaces at all: 63 of the 64
    ('ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ01',
     ['ABCDEFGHIJKLMNOPQRSTU', 'VWXYZ0123456789ABCDEF', 'GHIJKLMNOPQRSTUVWXYZ0']),
    # 60 characters that do fit when broken at spaces
    ('THE MORNING SHOW WITH ANNA AND BEN UNTIL TEN ON RADIO ONE FM',
     ['THE MORNING SHOW WITH', 'ANNA AND BEN UNTIL ', 'TEN ON RADIO ONE FM']),
]


def main():
    src = open(os.path.join(ROOT, 'src', 'app', 'fmradio.c'), encoding='utf-8').read()
    at = src.index('static void rt_wrap(')
    fn = src[at:src.index('\n}\n', at) + 3]
    os.makedirs(OUT, exist_ok=True)
    c, exe = os.path.join(OUT, 'rt_wrap_host.c'), os.path.join(OUT, 'rt_wrap_host.exe')
    with open(c, 'w', encoding='utf-8') as f:
        f.write(MAIN % fn)
    subprocess.run(['gcc', '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', c, '-o', exe], check=True)
    bad = 0
    for text, want in CASES:
        got = subprocess.run([exe, text], capture_output=True, text=True, check=True).stdout.split('\n')[:3]
        shown = ''.join(got).replace(' ', '')
        ok = got == want and (shown == text.replace(' ', '') or shown == text[:63].replace(' ', ''))
        bad += not ok
        print(('ok    ' if ok else 'FAIL  ') + repr(text) + ' -> ' + repr(got))
    print(f'{bad} failed' if bad else 'all passed')
    sys.exit(1 if bad else 0)


if __name__ == '__main__':
    main()
