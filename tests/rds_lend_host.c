/* Host test for the RDS ring lent as the store's sector buffer (src/radio/rds.c RDS_RingLend, RDS_RingReturn;
 * src/store/channels.c STORE_Sector on the radio). While the ring is lent the interrupt half must write none of its
 * 4096 bytes and the main-loop half must read none. Then, with a made-up station (pilot, RDS on 57 kHz, a little
 * noise): after a write that lost samples the decoder finds block sync again at once, and a lend that lost none
 * leaves it alone. Run by tests/rds_lend_host.py. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "radio/rds.h"

static int bad;
#define CHECK(c, what) do { int ok_ = (c); printf("  %s %s\n", ok_ ? "ok  " : "BAD ", what); bad += !ok_; } while (0)

static uint32_t s_seed = 12345u;
static void feed(unsigned blocks)        /* noise: every value the interrupt keeps is some number, seldom 0 */
{
	static int32_t blk[512];

	for (unsigned b = 0; b < blocks; b++) {
		for (unsigned i = 0; i < 512u; i++) {
			s_seed = s_seed * 1664525u + 1013904223u;
			blk[i] = (int32_t)(s_seed >> 16 & 0x3FFFu) - 0x2000;
		}
		RDS_FeBlock(blk, 512);
	}
}

/* A made-up station as tests/rds_host.py builds it, without the audio: 0A groups, PI 7B33, the name WOPN. */
#define FS_TOLD 599552u
static uint16_t crc10(uint16_t d)
{
	uint32_t reg = (uint32_t)d << 10;

	for (int i = 25; i >= 10; i--)
		if (reg & (1u << i))
			reg ^= 0x5B9u << (i - 10);
	return (uint16_t)(reg & 0x3FFu);
}

static unsigned data_bit(unsigned long k)
{
	static const uint16_t OFFS[4] = { 0x0FC, 0x198, 0x168, 0x1B4 };
	static const char PS[] = "WOPN    ";
	unsigned long blk = k / 26u, grp = blk / 4u;
	unsigned slot = (unsigned)(blk & 3u), seg = (unsigned)(grp & 3u);
	uint16_t w = slot == 0u ? 0x7B33u
	           : slot == 1u ? (uint16_t)((1u << 10) | (10u << 5) | (1u << 3) | seg)
	           : slot == 2u ? 0xE288u
	           : (uint16_t)((unsigned)PS[2u * seg] << 8 | (unsigned)PS[2u * seg + 1u]);
	uint32_t b = (uint32_t)w << 10 | (uint32_t)(crc10(w) ^ OFFS[slot]);

	return b >> (25u - (unsigned)(k % 26u)) & 1u;
}

static void station(unsigned blocks)     /* that many FM interrupts of it */
{
	static int32_t blk[512];
	static unsigned long long n;
	static long kd = -1;                 /* the last bit coded, and its differential value */
	static unsigned e;
	const double fs = FS_TOLD * (1.0 + 300e-6), two_pi = 6.283185307179586;

	for (unsigned b = 0; b < blocks; b++) {
		for (unsigned i = 0; i < 512u; i++, n++) {
			double th = two_pi * 19000.0 * (double)n / fs + 0.7;
			double tb = th / two_pi / 16.0;
			long k = (long)tb;

			while (kd < k)
				e ^= data_bit((unsigned long)++kd);
			s_seed = s_seed * 1664525u + 1013904223u;
			blk[i] = (int32_t)lrint(3600.0 * cos(th)
			                        + ((tb - (double)k < 0.5) == (e == 1u) ? 1600.0 : -1600.0) * cos(3.0 * th + 1.1))
			         + (int32_t)(s_seed >> 16 & 0x3FFu) - 0x200;
		}
		RDS_FeBlock(blk, 512);
	}
}

static void resync(void)
{
	static const unsigned GAP[] = { 7, 60, 61, 93, 140 };   /* FM interrupts a write takes: 6 to 120 ms */
	uint8_t *p;
	unsigned t;
	uint32_t bad0, lost0;
	int at_once = 1, kept_s = 1, fast = 1, few_bad = 1;
	unsigned slowest = 0;

	RDS_Reset(FS_TOLD);
	for (t = 0; t < 3000u && !RDS_Info()->sync; t++) {
		station(1);
		(void)RDS_Poll();
	}
	CHECK(RDS_Info()->sync, "the made-up station gives block sync");
	for (t = 0; t < 1200u; t++) {
		station(1);
		(void)RDS_Poll();
	}
	CHECK(!memcmp(RDS_Info()->ps, "WOPN    ", 8), "and its name");
	bad0 = RDS_Info()->blocks_bad;
	lost0 = RDS_Info()->sync_lost;

	(void)RDS_RingLend();                /* nothing waiting, no interrupt during it: no sample lost */
	RDS_RingReturn();
	CHECK(RDS_Info()->sync && !RDS_Poll(), "a lend that lost no sample leaves sync alone and repaints nothing");

	for (unsigned g = 0; g < sizeof GAP / sizeof GAP[0]; g++) {
		station(1);                      /* samples waiting when the ring is taken */
		p = RDS_RingLend();
		memset(p, 0xA5, 4096);
		station(GAP[g]);
		RDS_RingReturn();
		at_once &= !RDS_Info()->sync;
		for (t = 0; t < 1200u && !RDS_Info()->sync; t++) {
			station(1);
			(void)RDS_Poll();
		}
		if (t > slowest)
			slowest = t;
		fast &= t <= 176u;               /* 150 ms; left in sync it took a second or two */
		for (t = 0; t < 600u; t++) {
			station(1);
			(void)RDS_Poll();
		}
		kept_s &= RDS_Info()->sync_lost == lost0;
		few_bad &= RDS_Info()->blocks_bad - bad0 <= 2u && RDS_Info()->sync;
		bad0 = RDS_Info()->blocks_bad;
	}
	printf("  (sync again after at most %u FM interrupts, %u ms)\n", slowest, slowest * 1000u / 1171u);
	CHECK(at_once, "a lend that lost samples drops block sync at the return");
	CHECK(fast, "sync is back within 150 ms of each return");
	CHECK(few_bad, "with at most 2 bad blocks after it, none read at the wrong bit");
	CHECK(kept_s, "and it is not counted as a loss of reception (S)");
	CHECK(!memcmp(RDS_Info()->ps, "WOPN    ", 8), "the name shown stays");
}

int main(void)
{
	static uint8_t want[4096];
	uint8_t *p;
	uint32_t dropped;

	RDS_Reset(599552u);
	feed(20);
	(void)RDS_Poll();
	dropped = RDS_Info()->dropped;
	CHECK(dropped == 0, "nothing dropped while the main loop reads");

	feed(8);                             /* samples waiting when the ring is taken */
	p = RDS_RingLend();
	CHECK(p != 0, "the ring is lent");
	for (unsigned i = 0; i < sizeof want; i++)
		p[i] = want[i] = (uint8_t)(i * 7u + (i >> 8) + 3u);
	feed(200);                           /* 200 FM interrupts: more than the ring holds */
	CHECK(!memcmp(p, want, sizeof want), "200 FM interrupts write none of the 4096 bytes");
	CHECK(!RDS_Poll(), "RDS_Poll does nothing while it is lent");
	CHECK(!memcmp(p, want, sizeof want), "and reads none of them as samples");
	CHECK(RDS_Info()->groups == 0 && RDS_Info()->blocks_ok == 0, "no block decoded from the sector's bytes");
	RDS_RingReturn();
	(void)RDS_Poll();
	CHECK(RDS_Info()->dropped > dropped, "the samples of that time count as dropped");
	CHECK(!memcmp(p, want, sizeof want), "the first read after the return decodes nothing that was in the ring");
	feed(200);
	CHECK(memcmp(p, want, sizeof want) != 0, "after the return the interrupt keeps samples again");
	dropped = RDS_Info()->dropped;
	(void)RDS_Poll();
	feed(4);
	(void)RDS_Poll();
	CHECK(RDS_Info()->dropped - dropped <= 1024u, "and a read empties the ring");

	/* taken and given back with nothing between, twice: the state is as before */
	(void)RDS_RingLend();
	RDS_RingReturn();
	(void)RDS_RingLend();
	RDS_RingReturn();
	dropped = RDS_Info()->dropped;
	feed(4);
	(void)RDS_Poll();
	CHECK(RDS_Info()->dropped == dropped, "lend and return with nothing between drop nothing later");

	resync();

	printf(bad ? "%d FAILED\n" : "ALL OK\n", bad);
	return bad != 0;
}
