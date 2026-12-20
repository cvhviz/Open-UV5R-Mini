/* Host test for what an RDS station may leave out (src/radio/rds.c): the programme type name (PTYN, group 10A), the
 * clock (CT, group 4A) and the alternative frequencies (AF, group 0A block C). Made-up stations as
 * tests/rds_lend_host.c builds them (pilot, RDS on 57 kHz, a little noise), but with the groups a real station sends
 * and at a real station's pace: the clock once a minute on the minute, the type name's two segments every 4 s, AF
 * lists by method A (with an LF/MF frequency) and by method B, and one station that sends none of the three. Each is
 * run with no bit errors and with some (a wrong bit on the air is two wrong bits after differential decoding).
 * Prints how long each field took from tuning, and checks that nothing the station did not send was ever shown.
 * Run by tests/rds_fields_host.py.
 *
 * It also builds against a decoder before RdsInfo_t had the states (no RDS_NONE_CT_S), to compare:
 *   git show af0e45f:src/radio/rds.c > old/radio/rds.c; git show af0e45f:src/radio/rds.h > old/radio/rds.h
 *   gcc -std=c11 -O2 -Iold tests/rds_fields_host.c old/radio/rds.c -lm */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "radio/rds.h"

static int bad;
#define CHECK(c, what) do { int ok_ = (c); printf("  %s %s\n", ok_ ? "ok  " : "BAD ", what); bad += !ok_; } while (0)

#define FS_TOLD 599552u
#define PI      0x7B33u
#define BASE_H  7u                       /* the station's clock at the start: 2026-12-31 23:58 UTC, so two minutes */
#define MJD0    61405u                   /* in the day and the year change (MJD 61406 is 2027-01-01) */
#define MIN_BITS 71250ul                 /* a minute of bits */

typedef struct {
	const char *name;
	unsigned    seconds;
	double      ber;                     /* wrong bits on the air */
	int         af;                      /* 0 none ("no AF" and a filler), 1 method A, 2 method B */
	int         ptyn;                    /* 0 none, 1 "COUNTRY!", 2 the same, then "CLASSICS" from PTYN_NEW_S on */
	int         ct;                      /* 0 none, 1 every minute, 2 the first minute only, 3 every minute with
	                                      * day 0 and 00:00 (an encoder with no clock source: "not valid") */
	unsigned    first_min_s;             /* the first minute edge, seconds after tuning */
	int         rds;                     /* 0: pilot and noise only */
} Station_t;

#define PTYN_NEW_S 40u

static const Station_t *st;
static uint32_t s_seed;

static unsigned rnd16(void)
{
	s_seed = s_seed * 1664525u + 1013904223u;
	return s_seed >> 16;
}

static uint16_t crc10(uint16_t d)
{
	uint32_t reg = (uint32_t)d << 10;

	for (int i = 25; i >= 10; i--)
		if (reg & (1u << i))
			reg ^= 0x5B9u << (i - 10);
	return (uint16_t)(reg & 0x3FFu);
}

/* the minute the station's clock is in at bit k (0 before the first edge) */
static unsigned long minute_at(unsigned long k)
{
	unsigned long first = (unsigned long)(st->first_min_s * 1187.5);

	return k < first ? 0ul : 1ul + (k - first) / MIN_BITS;
}

/* AF codes: 136 is 101.1 MHz (the station itself in method B), 158 103.3, 111 98.6, 170 104.5, 9 88.4 */
static const uint16_t AF_A[] = {         /* method A: 5 follow; one of them an LF/MF frequency (code 20) */
	(224 + 5) << 8 | 158, 111 << 8 | 170, 250 << 8 | 20, 9 << 8 | 205 };
static const uint16_t AF_B[] = {         /* method B: 101.1's list (7 codes), then 103.3's (3) */
	(224 + 7) << 8 | 136, 136 << 8 | 158, 136 << 8 | 111, 136 << 8 | 170, (224 + 3) << 8 | 158, 136 << 8 | 158 };
static const uint8_t AF_A_SET[] = { 158, 111, 170, 9 }, AF_B_SET[] = { 136, 158, 111, 170 };

static uint16_t s_grp[4];
static void group_make(unsigned long g)
{
	static const char PS[] = "WOPN    ", RT[] = "OPEN-UV5R-MINI RDS FIELDS TEST\r ";
	static unsigned n0, n2;              /* 0A and 2A groups sent */
	static const Station_t *was;
	const uint16_t flags = (1u << 10) | (10u << 5);
	unsigned long m = minute_at(g * 104ul), m1 = minute_at((g + 1ul) * 104ul);
	unsigned slot = (unsigned)(g % 48ul);

	if (was != st) {
		was = st;
		n0 = n2 = 0;
	}
	s_grp[0] = PI;
	if (m1 != m && st->ct && !(st->ct == 2 && m1 > 1ul)) {   /* 4A: the group that ends on the minute */
		unsigned long t = BASE_H * 60ul + 58ul + (m1 - 1ul) + (23ul - BASE_H) * 60ul;   /* minutes from 00:00 */
		unsigned long mjd = MJD0 + t / 1440ul;
		unsigned h = (unsigned)(t % 1440ul / 60ul), mi = (unsigned)(t % 60ul);

		if (st->ct == 3)
			mjd = h = mi = 0;

		s_grp[1] = (uint16_t)((4u << 12) | flags | (mjd >> 15));
		s_grp[2] = (uint16_t)((mjd & 0x7FFFu) << 1 | h >> 4);
		s_grp[3] = (uint16_t)((h & 15u) << 12 | mi << 6 | 1u << 5 | 10u);   /* local time 5 hours behind */
	} else if (st->ptyn && (slot == 10u || slot == 34u)) {   /* 10A: a segment every 2.1 s, the name every 4.2 s */
		unsigned seg = slot == 34u, late = st->ptyn == 2 && g * 104ul >= (unsigned long)(PTYN_NEW_S * 1187.5);
		const char *nm = late ? "CLASSICS" : "COUNTRY!";

		s_grp[1] = (uint16_t)((10u << 12) | flags | late << 4 | seg);
		s_grp[2] = (uint16_t)((unsigned)nm[4u * seg] << 8 | (unsigned)nm[4u * seg + 1u]);
		s_grp[3] = (uint16_t)((unsigned)nm[4u * seg + 2u] << 8 | (unsigned)nm[4u * seg + 3u]);
	} else if (slot % 3u != 2u) {        /* 0A: two in three */
		unsigned seg = n0 & 3u;

		s_grp[1] = (uint16_t)(flags | (1u << 3) | seg);
		s_grp[2] = st->af == 1 ? AF_A[n0 % 4u] : st->af == 2 ? AF_B[n0 % 6u] : (uint16_t)(224u << 8 | 205u);
		s_grp[3] = (uint16_t)((unsigned)PS[2u * seg] << 8 | (unsigned)PS[2u * seg + 1u]);
		n0++;
	} else {                             /* 2A */
		unsigned seg = n2 & 7u;

		s_grp[1] = (uint16_t)((2u << 12) | flags | seg);
		s_grp[2] = (uint16_t)((unsigned)RT[4u * seg] << 8 | (unsigned)RT[4u * seg + 1u]);
		s_grp[3] = (uint16_t)((unsigned)RT[4u * seg + 2u] << 8 | (unsigned)RT[4u * seg + 3u]);
		n2++;
	}
}

static unsigned data_bit(unsigned long k)    /* called once for each k, in order */
{
	static const uint16_t OFFS[4] = { 0x0FC, 0x198, 0x168, 0x1B4 };
	unsigned slot = (unsigned)(k / 26ul & 3ul);
	uint32_t b;

	if (k % 104ul == 0ul)
		group_make(k / 104ul);
	b = (uint32_t)s_grp[slot] << 10 | (uint32_t)(crc10(s_grp[slot]) ^ OFFS[slot]);
	return b >> (25u - (unsigned)(k % 26ul)) & 1u;
}

static unsigned long long s_n;           /* samples sent */
static long s_kd;                        /* the last bit coded */
static unsigned s_e, s_tx;               /* its differential value, and what is on the air */

static void station(void)                /* one FM interrupt of it */
{
	static int32_t blk[512];
	const double fs = FS_TOLD * (1.0 + 300e-6), two_pi = 6.283185307179586;
	const unsigned ber = (unsigned)(st->ber * 65536.0);

	for (unsigned i = 0; i < 512u; i++, s_n++) {
		double th = two_pi * 19000.0 * (double)s_n / fs + 0.7;
		double tb = th / two_pi / 16.0;
		long k = (long)tb;

		while (s_kd < k) {
			s_e ^= data_bit((unsigned long)++s_kd);
			s_tx = s_e ^ (rnd16() < ber);
		}
		blk[i] = (int32_t)lrint(3600.0 * cos(th)
		                        + (!st->rds ? 0.0 : (tb - (double)k < 0.5) == (s_tx == 1u) ? 1600.0 : -1600.0)
		                          * cos(3.0 * th + 1.1))
		         + (int32_t)(rnd16() & 0x3FFu) - 0x200;
	}
	RDS_FeBlock(blk, 512);
}

static int in_set(const uint8_t *set, unsigned n, uint8_t c)
{
	for (unsigned i = 0; i < n; i++)
		if (set[i] == c)
			return 1;
	return 0;
}

static void run(const Station_t *s)
{
	const RdsInfo_t *r = RDS_Info();
	const uint8_t *set = s->af == 2 ? AF_B_SET : AF_A_SET;
	const int has_ct = s->ct && s->ct != 3;      /* a time is sent */
	unsigned long blocks = (unsigned long)(s->seconds * 1171.0), b;
	double t_ps = -1, t_ptyn = -1, t_ptyn2 = -1, t_ct = -1, t_af1 = -1, t_af = -1;
	int wrong_ptyn = 0, wrong_af = 0, wrong_ct = 0, cts = 0;
	unsigned ct_seen = 0xFFFFu;
#ifdef RDS_NONE_CT_S
	double t_none[3] = { -1, -1, -1 }, t_come[3] = { -1, -1, -1 };
#endif

	st = s;
	s_seed = 12345u;
	s_n = 0;
	s_kd = -1;
	s_e = s_tx = 0;
	RDS_Reset(FS_TOLD);
	for (b = 0; b < blocks; b++) {
		double t = (double)(b + 1ul) / 1171.0;

		station();
		if (!RDS_Poll())
			continue;
		if (t_ps < 0 && !memcmp(r->ps, "WOPN    ", 8))
			t_ps = t;
		for (unsigned i = 0; i < 8u; i++)    /* a character of neither name where it stands */
			wrong_ptyn += r->ptyn[i] != ' ' && r->ptyn[i] != "COUNTRY!"[i] && !(s->ptyn == 2 && r->ptyn[i] == "CLASSICS"[i]);
		wrong_ptyn += !s->ptyn && memcmp(r->ptyn, "        ", 8);
		if (t_ptyn < 0 && !memcmp(r->ptyn, "COUNTRY!", 8))
			t_ptyn = t;
		if (t_ptyn2 < 0 && !memcmp(r->ptyn, "CLASSICS", 8))
			t_ptyn2 = t;
		for (unsigned i = 0; i < r->naf; i++)
			wrong_af += !s->af || !in_set(set, 4, r->af[i]);
		if (t_af1 < 0 && r->naf)
			t_af1 = t;
		if (t_af < 0 && r->naf == 4u)
			t_af = t;
		if (r->ct) {
			unsigned now = r->ct_hour * 60u + r->ct_min;

			if (t_ct < 0)
				t_ct = t;
			if (now != ct_seen) {            /* each time shown: the station's, give or take the edge it came on */
				unsigned long m = minute_at((unsigned long)s_kd);
				unsigned want = (unsigned)((23ul * 60ul + 58ul + (m ? m - 1ul : 0ul)) % 1440ul);

				ct_seen = now;
				cts++;
				wrong_ct += !has_ct || r->ct_offset != -10 || (now != want && now != (want + 1u) % 1440u
				                                              && (now + 1u) % 1440u != want);
			}
		}
#ifdef RDS_NONE_CT_S
		{
			const uint8_t stt[3] = { r->ptyn_state, r->ct_state, r->af_state };

			for (unsigned i = 0; i < 3u; i++) {
				if (t_none[i] < 0 && stt[i] == RDS_OPT_NONE)
					t_none[i] = t;
				if (t_come[i] < 0 && stt[i] == RDS_OPT_COMING)
					t_come[i] = t;
			}
		}
#endif
	}
	printf("%s: %u s, bit errors %.4f; groups %u, blocks good %u bad %u, sync lost %u\n", s->name, s->seconds, s->ber,
	       (unsigned)r->groups, (unsigned)r->blocks_ok, (unsigned)r->blocks_bad, r->sync_lost);
	printf("  name %.1f s | PTYN [%s] %.1f s", t_ps, r->ptyn, t_ptyn);
	if (s->ptyn == 2)
		printf(", the new one %.1f s after it changed", t_ptyn2 < 0 ? -1.0 : t_ptyn2 - PTYN_NEW_S);
	printf(" | TIME %04u-%02u-%02u %02u:%02u %+d %.1f s", r->ct_year, r->ct_month, r->ct_day, r->ct_hour, r->ct_min,
	       r->ct_offset, t_ct);
	if (has_ct)
		printf(" (%.1f s after the first minute edge; %d times shown)", t_ct < 0 ? -1.0 : t_ct - s->first_min_s, cts);
	printf(" | AF");
	for (unsigned i = 0; i < r->naf; i++)
		printf(" %u.%u", (875u + r->af[i]) / 10u, (875u + r->af[i]) % 10u);
	printf(" first %.1f s, all %.1f s\n", t_af1, t_af);
#ifdef RDS_NONE_CT_S
	printf("  states PTYN %u TIME %u AF %u after %u s of good groups; coming at %.1f %.1f %.1f s, not sent at %.1f %.1f %.1f s\n",
	       r->ptyn_state, r->ct_state, r->af_state, r->good_s, t_come[0], t_come[1], t_come[2], t_none[0], t_none[1],
	       t_none[2]);
#endif
	CHECK(!wrong_ptyn, "no type name character the station did not send");
	CHECK(!wrong_af, "no frequency the station did not list (not the LF/MF one either)");
	CHECK(!wrong_ct, "no time the station's clock did not have");
	if (!s->rds || s->ber >= 0.1) {
		CHECK(!r->ct && !r->naf && !memcmp(r->ptyn, "        ", 8), "nothing shown from noise");
		return;
	}
	if (s->ber == 0.0)                   /* the bit timing stays: until 2026-12-20 it slipped a bit about every 100 s */
		CHECK(!r->sync_lost && !r->blocks_bad, "with no bit errors no block is bad and sync is never lost");
	if (s->ber <= 0.011) {               /* in the time given, the fields that are sent come */
		CHECK(s->ptyn ? !memcmp(r->ptyn, s->ptyn == 2 ? "CLASSICS" : "COUNTRY!", 8) : 1, "the type name is shown");
		CHECK(s->af ? r->naf == 4u : 1, "all four alternative frequencies are listed");
		CHECK(has_ct ? r->ct && t_ct - s->first_min_s < (s->ber > 0.0 ? 600.0 : 1.0) : 1,
		      s->ber > 0.0 ? "the clock is shown" : "the clock is shown from the first 4A group");
		if (has_ct) {                    /* and it is right at the end: counted on when no 4A came for that minute */
			unsigned long m = minute_at((unsigned long)s_kd);
			unsigned want = (unsigned)((23ul * 60ul + 58ul + m - 1ul) % 1440ul);

			CHECK(r->ct_hour * 60u + r->ct_min == want, "the time at the end is the station's");
			CHECK(m < 3ul || (r->ct_year == 2027u && r->ct_month == 1u && r->ct_day == 1u), "and the date, past midnight");
		}
	}
#ifdef RDS_NONE_CT_S
	if (s->ber <= 0.011) {
		CHECK(r->ptyn_state == (s->ptyn ? RDS_OPT_HEARD : RDS_OPT_NONE), "PTYN's state: heard, or not sent");
		CHECK(r->ct_state == (has_ct ? RDS_OPT_HEARD : RDS_OPT_NONE), "the clock's state: heard, or not sent");
		CHECK(r->af_state == (s->af ? RDS_OPT_HEARD : RDS_OPT_NONE), "AF's state: heard, or not sent");
		CHECK((s->ptyn || (t_none[0] > RDS_NONE_PTYN_S - 1 && t_none[0] < RDS_NONE_PTYN_S * 1.5 + 5))
		      && (s->ct || (t_none[1] > RDS_NONE_CT_S - 1 && t_none[1] < RDS_NONE_CT_S * 1.5 + 5))
		      && (s->af || (t_none[2] > RDS_NONE_AF_S - 1 && t_none[2] < RDS_NONE_AF_S * 1.5 + 5)),
		      "'not sent' comes after its time of good groups, not before");
		CHECK((!s->ptyn || t_none[0] < 0) && (!has_ct || t_none[1] < 0) && (!s->af || t_none[2] < 0),
		      "and never for a field that is sent");
		if (s->ct == 3)                  /* 4A groups with no time in them: "receiving", then "not sent" at the third */
			CHECK(!r->ct && t_come[1] > 0 && t_none[1] > s->first_min_s + 119.0 && t_none[1] < s->first_min_s + 122.0,
			      "clock groups with no valid time: not sent, from the third such group");
	}
#endif
}

int main(int argc, char **argv)
{
	static const Station_t ST[] = {
		/* name                              s    errors  af ptyn ct first rds */
		{ "all three, method A",            150, 0.0,    1, 2,   1, 20,   1 },
		{ "all three, method B",             80, 0.0,    2, 1,   1, 50,   1 },
		{ "all three, method A, weak",      200, 0.001,  1, 2,   1, 20,   1 },
		{ "all three, method B, weaker",    400, 0.01,   2, 1,   1, 50,   1 },
		{ "the clock once, then counted on", 200, 0.0,   1, 1,   2, 20,   1 },
		{ "none of the three",              220, 0.0,    0, 0,   0, 20,   1 },
		{ "none of the three, weaker",      300, 0.01,   0, 0,   0, 20,   1 },
		{ "the clock's group with no time", 160, 0.0,    1, 1,   3, 20,   1 },
		{ "all three, mostly errors",        90, 0.1,    1, 1,   1, 20,   1 },
		{ "no RDS at all",                   30, 0.0,    0, 0,   0, 20,   0 },
	};

	for (unsigned i = 0; i < sizeof ST / sizeof ST[0]; i++)
		if (argc < 2 || strstr(ST[i].name, argv[1]))
			run(&ST[i]);
	printf(bad ? "%d FAILED\n" : "ALL OK\n", bad);
	return bad != 0;
}
