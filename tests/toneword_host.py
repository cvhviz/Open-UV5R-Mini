#!/usr/bin/env python3
"""BK4819_ToneWord (src/driver/bk4819.c): Hz x 10.32444 rounded in 32 bits, for every uint16_t.

    python tests/toneword_host.py

Needs a host gcc (MSYS2 mingw64 on Windows: put C:\\msys64\\mingw64\\bin on PATH).
"""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

MAIN = r'''
#include <stdint.h>
#include <stdio.h>
%s
int main(void)
{
	for (uint32_t hz = 0; hz <= 0xFFFFu; hz++) {
		uint64_t want = ((uint64_t)hz * 1032444u + 50000u) / 100000u;

		if (want > 0xFFFFu)
			want = 0xFFFFu;
		if (BK4819_ToneWord((uint16_t)hz) != want) {
			printf("FAIL %%u Hz: %%u, want %%u\n", (unsigned)hz, BK4819_ToneWord((uint16_t)hz), (unsigned)want);
			return 1;
		}
	}
	puts("toneword_host: all passed");
	return 0;
}
'''


def main():
    out = os.path.join(ROOT, 'build', 'host')
    os.makedirs(out, exist_ok=True)
    with open(os.path.join(ROOT, 'src', 'driver', 'bk4819.c'), encoding='utf-8') as f:
        src = f.read().replace('\r\n', '\n')
    i = src.index('uint16_t BK4819_ToneWord(')
    j = src.index('\n}\n', i) + 3
    c = os.path.join(out, 'toneword_host.c')
    with open(c, 'w', encoding='utf-8') as f:
        f.write(MAIN % src[i:j])
    exe = os.path.join(out, 'toneword_host' + ('.exe' if os.name == 'nt' else ''))
    subprocess.run(['gcc', '-std=c11', '-O1', '-Wall', '-Wextra', '-Werror', c, '-o', exe], check=True)
    return subprocess.run([exe]).returncode


if __name__ == '__main__':
    sys.exit(main())
