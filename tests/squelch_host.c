/* What each SQUELCH level becomes in REG_78 (store/calib.c), on every band and for the three kinds of calibration: a
 * table with levels far enough apart, one that is a staircase of single counts (one radio's, docs/RE-NOTES.md), and
 * none. Each level must open at a stronger signal than the one before, and close under where it opens.
 *   gcc -std=c11 -Isrc -o build/squelch_host tests/squelch_host.c src/store/calib.c && build/squelch_host */
#include <stdio.h>
#include <string.h>
#include "store/calib.h"
#include "variant.h"

const Variant_t gVariant;                 /* only its microphone mask is read here, by no test */

static int bad;

static void run(const char *name, const uint8_t *cal)
{
	static const uint32_t MHZ[] = { 118, 127, 132, 146, 162, 185, 195, 223, 245, 320, 351, 399, 446, 462, 520 };

	CALIB_Set(cal);
	printf("%s: open level in dBm, SQUELCH 1 to 9\n", name);
	for (unsigned f = 0; f < sizeof MHZ / sizeof MHZ[0]; f++) {
		int last = -1, ok = 1;
		printf("  %3u MHz ", (unsigned)MHZ[f]);
		for (unsigned l = 1; l <= 9u; l++) {
			uint8_t o, c;
			CALIB_Squelch(MHZ[f] * 100000u, (uint8_t)l, &o, &c);
			printf(" %4d", o / 2 - 160);
			ok = ok && (int)o > last && c < o;
			last = o;
		}
		printf("  %s\n", ok ? "ok" : "FAIL");
		bad += !ok;
	}
}

int main(void)
{
	static uint8_t cal[CALIB_LEN];

	memset(cal, 0xFF, sizeof cal);
	for (unsigned l = 0; l < 10u; l++)
		cal[0xC0 + l] = (uint8_t)(l ? 72u + 6u * l : 0u), cal[0xD0 + l] = (uint8_t)(l ? 68u + 6u * l : 0u);
	memset(cal + 0xE0, 4, 0x40);
	run("a table with 3 dB a level", cal);
	for (unsigned l = 0; l < 10u; l++)
		cal[0xC0 + l] = (uint8_t)(l ? 105u + l : 0u), cal[0xD0 + l] = (uint8_t)(l ? 104u + l : 0u);
	memset(cal + 0xE0, 0, 0x40);
	run("a staircase of single counts", cal);
	puts(bad ? "FAILED" : "all ok");
	return bad != 0;
}
