"""SDR (UV-5R-Mini-Apps/sdr, personal build): the close look, where a signal really is, against modeled signals.

The emulator has a signal on one frequency only; a real one is kHz wide, and one close by fills the level reading
flat over tens of kHz (on 443.3775 AUTO listened on 443.345, its low edge). Here refine() is built on the PC from
sdr.c itself, with RADIO_ProbeRssi answering from a model: a flat top (saturated), skirts falling to the floor, and
noise on every look. It has to find the signal within 1.25 kHz wherever the columns put the range it is given.
(refine() and peak_freq() until 1.7. From 1.8 the close look is a few looks a tick, so that a key is not lost in it:
close_begin(), then close_step() until it says done. The part of sdr.c between its two marks is built here, and run
to its end as the app's ticks do.)

The columns are answered here. Two kinds of range: on columns under 25 kHz the columns
the signal stands in and half a column out either side; on wider ones (1.7), which the sweep does not look at all
over, 25 kHz either side of the look that saw the signal (a look anywhere the signal reads over the squelch), and
100 kHz either side only when what is found there goes on to an end of that. The last cases have a second, stronger
station 50 kHz off: the one looked at has to be found, not that one.

    python tests/sdr_refine_host.py
"""
import os
import re
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
APPS = os.environ.get('UV5R_APPS') or os.path.join(os.path.dirname(ROOT), 'UV-5R-Mini-Apps')
src = open(os.path.join(APPS, 'sdr', 'sdr.c'), encoding='utf-8').read()
m = re.search(r"^/\* ---- the close look \(.*?^/\* ---- the close look's end \*/\n", src, re.S | re.M)
if not m:
    sys.exit('the close look (between its marks) not found in sdr.c')

HARNESS = r'''
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#define FREQ_OK(f) ((f) >= 1800000u && (f) <= 130000000u)
#define SETTLE_US 3200u
static struct { uint8_t sq; } s_c = { 60 };   /* the squelch, dBm + 160: -100 dBm */
static uint32_t SIG, FLAT, SKIRT, PEAK;       /* 10 Hz; PEAK raw (dBm * 2 + 320) */
static uint32_t SIG2;                         /* a second station, 220 raw (-50 dBm), its skirt 6 kHz; 0: none */
static unsigned looks;
static bool s_edge;

/* the columns, for close_begin(): column 8 is the one looked at, its low edge BASE; the signal's top stands in LEFT
 * columns under it and RIGHT over it */
#define N 128u
#define LIST_N 7u
#define DIST(a, b) ((a) > (b) ? (a) - (b) : (b) - (a))
static uint32_t COL, BASE;
static unsigned LEFT, RIGHT;
static struct { uint8_t off[N]; uint16_t v[48]; struct { uint32_t f; } list[LIST_N]; } Bs, *B = &Bs;
static uint32_t step_w(void) { return COL; }
static uint32_t freq_at(unsigned i) { return BASE + COL * i - COL * 8u; }
static unsigned hump(unsigned i, unsigned *hi) { *hi = i + RIGHT; return i - LEFT; }

static uint16_t RADIO_ProbeRssi(uint32_t f, uint32_t us)
{
	uint32_t d = f > SIG ? f - SIG : SIG - f, floor_ = 60u + (uint32_t)(rand() % 7);   /* -130 dBm and noise */
	uint32_t lvl;

	(void)us;
	looks++;
	if (d <= FLAT)
		lvl = PEAK - (uint32_t)(rand() % 4);       /* the flat top: saturated, 0 to 1.5 dB of jitter */
	else if (d < FLAT + SKIRT)
		lvl = PEAK - (PEAK - 60u) * (d - FLAT) / SKIRT + (uint32_t)(rand() % 5);
	else
		lvl = floor_;
	d = f > SIG2 ? f - SIG2 : SIG2 - f;
	if (SIG2 && d < 600u && 220u - 160u * d / 600u > lvl)
		lvl = 220u - 160u * d / 600u;
	return (uint16_t)(lvl > floor_ ? lvl : floor_);
}

%CLOSE%

/* the close look of column i to its end, as the ticks run it */
static uint32_t peak_freq(unsigned i)
{
	close_begin(i);
	while (!close_step())
		;
	return s_cl_at;
}

int main(void)
{
	/* name, half the flat top, the skirt, the top (raw), the column width (10 Hz) */
	static const struct { const char *name; uint32_t flat, skirt, peak, col, sig2; } C[] = {
		{ "a radio close by, saturated 30 kHz either side", 3000u, 2000u, 220u, 1250u },
		{ "the same on a wide span (312.5 kHz columns)",    3000u, 2000u, 220u, 31250u },
		{ "a strong station, 12.5 kHz columns",               300u,  600u, 180u, 1250u },
		{ "a weak station, just over the squelch",              0u,  600u, 130u, 1250u },
		{ "a strong station, 1 kHz columns",                  300u,  600u, 180u, 100u },
		{ "a strong station, 25 kHz columns",                 300u,  600u, 180u, 2500u },
		{ "a strong station, 2.5 MHz columns",                300u,  600u, 180u, 250000u },
		{ "a weak station, 250 kHz columns",                    0u,  600u, 130u, 25000u },
		{ "a station, a stronger one 50 kHz up, 25 kHz columns",   300u,  600u, 180u, 2500u, 5000u },
		{ "a weak station, a strong one 50 kHz up, 100 kHz columns", 0u,  600u, 130u, 10000u, 5000u },
	};
	int bad = 0;

	srand(1);
	for (unsigned c = 0; c < sizeof C / sizeof C[0]; c++) {
		int fails = 0, worst = 0;
		unsigned most = 0;
		FLAT = C[c].flat;
		SKIRT = C[c].skirt;
		PEAK = C[c].peak;
		for (int t = 0; t < 400; t++) {
			/* a station on the 2.5 kHz grid, 430 to 450 MHz; the range as close_begin gives it: the columns the
			 * signal stands in, from wherever the column grid falls, and half a column out either side */
			uint32_t col = C[c].col, sig = 43000000u + 250u * (uint32_t)(rand() % 8000);
			uint32_t grid = sig - (uint32_t)(rand() % col);         /* a column edge at or under the signal */
			uint32_t reach = FLAT + SKIRT / 2u;
			uint32_t l = grid - (reach + col - 1u) / col * col, r = grid + (reach + col - 1u) / col * col;
			uint32_t got;
			int err;

			SIG = sig;
			SIG2 = C[c].sig2 ? sig + C[c].sig2 : 0u;
			looks = 0;
			COL = col;
			if (col >= 2500u) {             /* a wide column: the look that saw it, as far off as the skirt is over the squelch */
				uint32_t far = FLAT + SKIRT * (PEAK - 120u) / (PEAK - 60u) * 3u / 4u;
				uint32_t lk = sig - far + (uint32_t)(rand() % (2u * far + 1u));
				Bs.off[8] = (uint8_t)(rand() % 64);
				BASE = lk - col * Bs.off[8] / 64u;
				LEFT = RIGHT = 0;
			} else {                        /* the columns the signal stands in */
				BASE = l;
				LEFT = 0;
				RIGHT = (r - l) / col;
			}
			got = peak_freq(8);
			if (!got)
				got = grid;
			err = (int)got - (int)sig;
			if (err < 0)
				err = -err;
			if (err > worst)
				worst = err;
			if (looks > most)
				most = looks;
			fails += err > 125;
		}
		printf("%s  %-48s worst %5.2f kHz, at most %u looks (%u ms)\n", fails ? "FAIL" : "ok  ", C[c].name,
		       worst / 100.0, most, most * 32u / 10u);
		bad += fails;
	}
	return bad != 0;
}
'''

with tempfile.TemporaryDirectory() as d:
    c, exe = os.path.join(d, 'refine.c'), os.path.join(d, 'refine')
    open(c, 'w').write(HARNESS.replace('%CLOSE%', m.group(0)))
    subprocess.run(['cc', '-std=c11', '-O1', '-Wall', '-o', exe, c], check=True)
    r = subprocess.run([exe])
print('sdr_refine_host: ' + ('all passed' if r.returncode == 0 else 'FAILED'))
sys.exit(r.returncode)
