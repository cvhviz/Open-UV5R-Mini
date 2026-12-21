/* The app's scan_map and scan_next with the radio's step functions, over a flash in memory. See scan_next_host.py. */
#include <stdio.h>
#include <string.h>
#include "radio/radio.h"
#include "radio/scan.h"
#include "radio/scanskip.h"
#include "store/channels.h"
#include "store/zones.h"
#include "ui/theme.h"

void zones_host_read(void (*read)(uint32_t, uint8_t *, uint32_t));
void zones_host_write(int (*erase)(uint32_t), int (*prog)(uint32_t, const uint8_t *, uint32_t));
static uint8_t fl[0x10000];
static void rd(uint32_t a, uint8_t *b, uint32_t n) { memcpy(b, fl + a, n); }
static int er(uint32_t a) { memset(fl + a, 0xFF, 4096); return 0; }
static int pr(uint32_t a, const uint8_t *b, uint32_t n) { for (uint32_t i = 0; i < n; i++) fl[a + i] &= b[i]; return 0; }

Vfo_t gVfo;
static bool s_mr, s_on, s_scan_fallback, ranged;
static int s_ch, s_dir = 1;
static uint8_t s_active, s_zones, s_zone[2];
static uint8_t s_scan_map[CHANNEL_COUNT / 8u + 1u], s_scan_zone[CHANNEL_COUNT / 8u + 1u];
static ScanSkip_t s_skip;
static unsigned beeps, stops;
static uint32_t range_lo, range_hi;
static char message[32];

static unsigned zone_of(unsigned side) { return s_zone[side] <= s_zones ? s_zone[side] : 0u; }
uint32_t SYSTEM_Ms(void) { return 0; }
void RADIO_Beep(uint16_t hz, uint16_t ms) { (void)hz; (void)ms; beeps++; }
static void note(const char *s, uint16_t color) { (void)color; snprintf(message, sizeof message, "%s", s); }
static bool channel_set(int n)
{
	Channel_t ch;
	if (n < 0 || !CHANNEL_Load((uint16_t)n, &ch))
		return false;
	s_ch = n;
	return true;
}
static bool scan_range(uint32_t *lo, uint32_t *hi) { *lo = range_lo; *hi = range_hi; return ranged; }
static bool skipped(uint32_t f)
{
	for (unsigned i = 0; i < s_skip.n; i++)
		if (s_skip.f[i] == f)
			return true;
	return false;
}
static void vfo_retune(uint32_t f) { gVfo.freq = f; }
void SCAN_Stop(void) { s_on = false; stops++; }
bool SCAN_Active(void) { return s_on; }
int  SCAN_Dir(void) { return s_dir; }
#include "app_scan_next.inc"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void channel(unsigned n, bool scan)       /* 145.250, SCAN ADD on or off */
{
	uint8_t *r = fl + n * 32u;
	memset(r, 0, 32);
	r[1] = 0x50; r[2] = 0x25; r[3] = 0x14;
	r[5] = 0x50; r[6] = 0x25; r[7] = 0x14;
	r[15] = scan ? 4 : 0;
}

static void zone_table(const unsigned *members, unsigned n)   /* one zone with these channels */
{
	static uint8_t sec[4096];
	memset(sec, 0, sizeof sec);
	sec[5] = 1;
	memcpy(sec + 0x200, "ZONE", 4);
	for (unsigned i = 0; i < n; i++)
		sec[0x400 + (members[i] >> 3)] |= (uint8_t)(1u << (members[i] & 7u));
	if (!ZONES_Write(sec))
		CHECK(false, "the zone table was not written");
	s_zones = (uint8_t)ZONES_Check();
}

static void skip(unsigned n) { SCANSKIP_Channel(&s_skip, n, 0, 0); }

/* a VFO scan's hops from f: what is tuned, n of them */
static void hops(uint32_t f, uint8_t step, int dir, uint32_t *out, unsigned n)
{
	s_mr = false; s_on = true; s_dir = dir;
	gVfo.freq = f; gVfo.step = step; gVfo.mod = MOD_FM;
	for (unsigned i = 0; i < n; i++) {
		scan_next();
		out[i] = gVfo.freq;
	}
}

int main(void)
{
	uint32_t f[12];

	zones_host_read(rd);
	zones_host_write(er, pr);
	memset(fl, 0xFF, sizeof fl);
	memset(s_scan_map, 0xFF, sizeof s_scan_map);     /* .ram2 is not cleared at power-on */
	memset(s_scan_zone, 0xFF, sizeof s_scan_zone);
	SCANSKIP_Clear(&s_skip, 0);

	/* ---- a VFO scan's steps (FREQ-7, FREQ-4) */
	hops(14652300u, 4, -1, f, 3);                    /* 12.5 kHz, down from between two points of the grid */
	CHECK(f[0] == 14651250u && f[1] == 14650000u && f[2] == 14648750u,
	      "down from 146.523 in 12.5 kHz: 146.5125 first, then 146.500 (%u %u %u)", (unsigned)f[0], (unsigned)f[1], (unsigned)f[2]);
	hops(14652300u, 4, +1, f, 2);
	CHECK(f[0] == 14652500u && f[1] == 14653750u, "up from 146.523: 146.525, 146.5375 (%u %u)", (unsigned)f[0], (unsigned)f[1]);
	hops(14652500u, 4, -1, f, 2);
	CHECK(f[0] == 14651250u && f[1] == 14650000u, "down from a point of the grid: the next one (%u %u)", (unsigned)f[0], (unsigned)f[1]);
	hops(14652500u, 4, +1, f, 1);
	CHECK(f[0] == 14653750u, "up from a point of the grid: the next one (%u)", (unsigned)f[0]);
	for (unsigned st = 0; st < RADIO_StepCount; st++) {   /* every step: one hop from just over a point, then the grid */
		uint32_t g = 43000000u, s = RADIO_Steps[st];
		hops(g + 30u, (uint8_t)st, -1, f, 2);
		CHECK(f[0] == g && f[1] == g - s, "step %u: down from 30 Hz over a point is that point (%u %u)", (unsigned)s, (unsigned)f[0], (unsigned)f[1]);
		hops(g + 30u, (uint8_t)st, +1, f, 2);
		CHECK(f[0] == g + s && f[1] == g + 2u * s, "step %u: up from there is the next point (%u %u)", (unsigned)s, (unsigned)f[0], (unsigned)f[1]);
	}
	hops(11801667u, 0, -1, f, 8);                    /* the 8.33 kHz airband, down across 118 MHz */
	CHECK(f[0] == 11800833u && f[1] == 11800000u, "airband: 118.01667 down is 118.00833, 118.000 (%u %u)", (unsigned)f[0], (unsigned)f[1]);
	CHECK(f[2] == 11799750u && f[3] == 11799500u && f[4] == 11799250u && f[5] == 11799000u && f[6] == 11798750u,
	      "down out of the airband: every 2.5 kHz point under 118 MHz (%u %u %u %u %u)", (unsigned)f[2], (unsigned)f[3],
	      (unsigned)f[4], (unsigned)f[5], (unsigned)f[6]);
	hops(11799500u, 0, +1, f, 4);
	CHECK(f[0] == 11799750u && f[1] == 11800000u && f[2] == 11800833u && f[3] == 11801667u,
	      "and up into it: 117.9975, 118.000, 118.00833 (%u %u %u %u)", (unsigned)f[0], (unsigned)f[1], (unsigned)f[2], (unsigned)f[3]);
	hops(13699167u, 0, +1, f, 2);
	CHECK(f[0] == 13700000u && f[1] == 13700250u, "up out of the airband at 137 MHz (%u %u)", (unsigned)f[0], (unsigned)f[1]);
	hops(13700250u, 0, -1, f, 3);
	CHECK(f[0] == 13700000u && f[1] == 13699750u, "down to 137 MHz, which is outside it (%u %u)", (unsigned)f[0], (unsigned)f[1]);
	SCANSKIP_Frequency(&s_skip, 11799750u, 0, 0);     /* the first point under 118 MHz is skipped: the one after it */
	hops(11800000u, 0, -1, f, 2);
	CHECK(f[0] == 11799500u && f[1] == 11799250u, "down out of the airband past a skipped frequency (%u %u)", (unsigned)f[0], (unsigned)f[1]);
	SCANSKIP_Clear(&s_skip, 0);
	ranged = true; range_lo = 14400000u; range_hi = 14600000u;   /* SCAN FROM / SCAN TO: both ends, and the wrap */
	hops(14400300u, 6, -1, f, 3);
	CHECK(f[0] == 14400000u && f[1] == 14600000u && f[2] == 14597500u, "in a range, down from just over its low end (%u %u %u)",
	      (unsigned)f[0], (unsigned)f[1], (unsigned)f[2]);
	hops(14599000u, 6, +1, f, 2);
	CHECK(f[0] == 14600000u && f[1] == 14400000u, "in a range, up to its high end and round (%u %u)", (unsigned)f[0], (unsigned)f[1]);
	hops(30000000u, 6, -1, f, 2);
	CHECK(f[0] == 14600000u && f[1] == 14597500u, "from outside a range, down: in at its high end (%u %u)", (unsigned)f[0], (unsigned)f[1]);
	ranged = false;

	/* ---- channels: a zone, temporary skips (W1, W2, W3) */
	s_mr = true;
	channel(2, true); channel(3, false); channel(4, true); channel(9, true);   /* 3, 4 (SCAN ADD off), 5; 10 not in the zone */
	{
		static const unsigned in[] = { 2, 3, 4 };
		zone_table(in, 3);
	}
	s_zone[0] = 1;
	s_on = true; s_dir = 1; s_ch = 2;
	scan_map();
	CHECK(scan_next() && s_ch == 4 && !s_scan_fallback, "zone: after channel 3 comes 5, its other SCAN ADD channel (%d)", s_ch + 1);
	skip(2);
	CHECK(scan_next() && s_ch == 4 && scan_next() && s_ch == 4, "zone: channel 3 skipped for now: only 5 (%d)", s_ch + 1);
	/* both skipped: not the zone's SCAN ADD OFF channel 4. The skips are dropped, with a note, and the scan goes on. */
	skip(4); message[0] = 0; beeps = stops = 0;
	CHECK(scan_next() && s_on && s_ch == 2 && !s_scan_fallback, "zone: every SCAN ADD channel skipped for now: on with channel 3, not channel 4 (%d, fallback %d)",
	      s_ch + 1, s_scan_fallback);
	CHECK(!map_any(s_skip.map) && !strcmp(message, NOTE_UNSKIP) && !beeps && !stops, "and the skips are dropped, with a note (\"%s\")", message);
	CHECK(scan_next() && s_ch == 4 && scan_next() && s_ch == 2, "then both are scanned again");
	/* the only channel of the list skipped: the scan goes on with it, the skip dropped */
	s_zone[0] = 0; s_zones = 0;
	channel(4, false); channel(9, false);
	scan_map();
	s_ch = 2; skip(2); message[0] = 0;
	CHECK(scan_next() && s_on && s_ch == 2 && !skip_has(2) && !strcmp(message, NOTE_UNSKIP), "one channel, skipped: the scan stays on, the skip dropped");
	/* a zone with no SCAN ADD channel at all still scans all of its channels, and skips work there */
	channel(2, false);
	{
		static const unsigned in[] = { 2, 3, 4 };
		zone_table(in, 3);
	}
	s_zone[0] = 1; s_ch = 2;
	scan_map();
	CHECK(scan_next() && s_ch == 3 && s_scan_fallback, "zone with no SCAN ADD channel: all of its channels (%d)", s_ch + 1);
	skip(4);
	CHECK(scan_next() && s_ch == 2 && scan_next() && s_ch == 3 && s_scan_fallback, "and one of them skipped for now");
	SCANSKIP_Clear(&s_skip, 0);
	/* nothing to scan and nothing skipped: the scan ends with the beep, as before */
	s_zone[0] = 0; s_zones = 0;
	scan_map();
	beeps = stops = 0; s_on = true; message[0] = 0;
	CHECK(!scan_next() && !s_on && beeps == 1 && !message[0], "no SCAN ADD channel and no skip: the scan ends");
	/* a skip of a channel that is not in the list does not keep an empty list alive */
	skip(9); s_on = true; beeps = 0;
	CHECK(!scan_next() && !s_on && beeps == 1, "nothing to scan with a skip elsewhere: it ends");

	printf(fails ? "scan_next_host: %d FAILED\n" : "scan_next_host: all passed\n", fails);
	return fails != 0;
}
