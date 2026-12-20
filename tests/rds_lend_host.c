/* Host test for the RDS ring lent as the store's sector buffer (src/radio/rds.c RDS_RingLend, RDS_RingReturn;
 * src/store/channels.c STORE_Sector on the radio). While the ring is lent the interrupt half must write none of its
 * 4096 bytes and the main-loop half must read none. Run by tests/rds_lend_host.py. */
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

	printf(bad ? "%d FAILED\n" : "ALL OK\n", bad);
	return bad != 0;
}
