#!/usr/bin/env python3
"""FMRX_PcmPump (src/platform/jl_sdk/fmrx.c, cut out) with the wire's interrupt arriving while the main loop is inside
it: the interrupt leaves the ring alone and no sample is taken twice.

    python tests/pcm_host.py

Needs a host gcc.
"""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

HEAD = r'''
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#define PCM_LEN 1024u
static int16_t s_pcm[PCM_LEN];
static volatile uint32_t s_pin, s_pout;
static int32_t s_pprev;
static bool s_pcm_on = true, s_open = true, s_beep = true;
static unsigned DAC_SWN, inside, nested;
void FMRX_PcmPump(void);
static void dac_put(const int16_t *b, unsigned n)
{
	(void)b;
	DAC_SWN -= n;
	if (!inside) {                       /* the interrupt, here */
		uint32_t was = s_pout;
		inside = 1;
		FMRX_PcmPump();
		inside = 0;
		nested += s_pout - was;
	}
}
'''
MAIN = r'''
int main(void)
{
	bool ok;

	s_pin = 20;
	DAC_SWN = 4 * 48;
	FMRX_PcmPump();
	ok = !nested && s_pout == 20 && DAC_SWN == 0;
	DAC_SWN = 48;
	s_pin = 28;
	FMRX_PcmPump();                      /* and the next call pumps again */
	ok = ok && s_pout == 28;
	printf(ok ? "pcm_host: all passed\n" : "pcm_host: FAILED\n");
	return !ok;
}
'''


def main():
    out = os.path.join(ROOT, 'build', 'host')
    os.makedirs(out, exist_ok=True)
    with open(os.path.join(ROOT, 'src', 'platform', 'jl_sdk', 'fmrx.c'), encoding='utf-8') as f:
        src = f.read().replace('\r\n', '\n')
    i = src.index('static volatile bool s_pumping')
    j = src.index('\n}\n', src.index('void FMRX_PcmPump(void)\n{', i)) + 3
    c = os.path.join(out, 'pcm_host.c')
    with open(c, 'w', encoding='utf-8') as f:
        f.write(HEAD + src[i:j] + MAIN)
    exe = os.path.join(out, 'pcm_host' + ('.exe' if os.name == 'nt' else ''))
    flags = ['-Dsection(x)=unused'] if sys.platform == 'darwin' else []
    subprocess.run(['gcc', '-std=c11', '-O1', '-Wall', '-Wextra', '-Werror', *flags, c, '-o', exe], check=True)
    return subprocess.run([exe]).returncode


if __name__ == '__main__':
    sys.exit(main())
