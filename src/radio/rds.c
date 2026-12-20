/* Open-UV5R-Mini: RDS receive. See radio/rds.h. Our own code, from the public RDS standard (IEC 62106). */
#include "radio/rds.h"
#include <stddef.h>

/* The modules read RdsInfo_t (RDS_Info): a field that moves, or a new size, is a new major in modules.def */
_Static_assert(sizeof(RdsInfo_t) == 160u && offsetof(RdsInfo_t, ct_state) == 127u
               && offsetof(RdsInfo_t, group_seen) == 128u && offsetof(RdsInfo_t, ptyn_state) == 130u
               && offsetof(RdsInfo_t, groups) == 132u && offsetof(RdsInfo_t, sync_lost) == 144u
               && offsetof(RdsInfo_t, good_s) == 146u && offsetof(RdsInfo_t, dropped) == 148u
               && offsetof(RdsInfo_t, win_drop) == 156u, "RdsInfo_t's layout is part of the modules' interface");

#if defined(__PI32V2__)
#define RDS_RAMFUNC __attribute__((section(".ramfunc.rds")))
#else
#define RDS_RAMFUNC
#endif

/* ------------------------------------------------------------------------------- the interrupt half */

enum { WAVE_QUARTER = 64, WAVE_PERIOD = 4 * WAVE_QUARTER };

/* The first quarter of the sine wave, scaled to 256. Include the endpoint to reflect it at reset. */
static const int16_t SIN8_QUARTER[WAVE_QUARTER + 1] = {
	0, 6, 12, 18, 25, 31, 37, 43, 49, 56, 62, 68, 74, 80, 86, 92,
	97, 103, 109, 115, 120, 126, 131, 136, 142, 147, 152, 157, 162, 167, 171, 176,
	181, 185, 189, 193, 197, 201, 205, 209, 212, 216, 219, 222, 225, 228, 231, 234,
	236, 238, 241, 243, 244, 246, 248, 249, 251, 252, 253, 254, 254, 255, 255, 255,
	256,
};
/* RDS_Reset fills this in RAM, next to the interrupt code that reads it. Repeating the first quarter at the
 * end lets cosine use the same table at a fixed offset, with no index wrap in the interrupt. */
static int16_t s_sin8[WAVE_PERIOD + WAVE_QUARTER];

/* 8 values a bit. The main loop reads every 10 ms, but on a radio it fell 54 ms behind at times and samples were
 * dropped (personal build, 2026-12-19: D on the RDS page); 1024 is 108 ms, 2.5 KB more RAM. */
#define RING       1024u

static volatile uint32_t s_wr, s_rd;
static volatile uint32_t s_drop;        /* samples not kept: the ring was full (personal build) */
/* Personal build: the last 5 s of reads (counted in samples, 9500 a second): the most samples waiting at a read, and
 * where the FM app was when the samples waiting reached LATE_NOTE (50 ms) */
#define LATE_NOTE  475u
#define WINDOW     (5u * 9500u)
RDS_AT_DEFINE;
static volatile uint8_t s_late_at;
static uint32_t s_win0, s_win_back, s_win_drop, s_win_lost;
static uint8_t  s_win_at;
/* The sums leave the interrupt scaled down by 12 bits, so each I/Q sample needs two signed 20-bit values.
 * Keep the two low halves in one word and their two high nibbles in one byte. */
#if APP_FMTX_ENABLE
/* FM transmit adds 1 KB of vendor buffers to .bss. Keep the word array in RAM2 as before. */
static uint32_t s_iq_lo[RING] __attribute__((section(".ram2.rds")));
#else
static uint32_t s_iq_lo[RING];
#endif
static uint8_t s_iq_hi[RING];
_Static_assert(sizeof s_iq_lo >= 4096u, "the ring's words are lent as the store's 4 KB sector buffer (RDS_RingLend)");
/* The ring's words lent for one sector rewrite: while set, the interrupt stores nothing. Its one store below is the
 * only writer of s_iq_lo and s_iq_hi; any new writer must test this too. */
static volatile bool s_lent;
static uint32_t s_lend_drop;             /* s_drop when it was lent: RDS_RingReturn counts the gap from it */

static uint32_t s_ph, s_inc, s_inc0;     /* pilot phase and step, 2^32 a cycle */
static uint32_t s_cyc, s_dumped;         /* pilot cycles, and the count at the last value handed on */
static int32_t  s_aI, s_aQ;              /* 57 kHz sums */
static int32_t  s_lockq;                 /* the pilot loop's phase error, smoothed (4096 = 1 radian) */
static volatile bool s_lock, s_fe_reset;
static uint32_t s_fs = 599552u;          /* 1171 FM interrupts a second x 512 (Sean's radio, 2026-11-26) */

/* The cost matters: this runs on 600 000 samples a second inside the FM interrupt. The first version (a sample at a
 * time, the pilot on every sample, a click filter) took about 0.65 ms of every 0.85 ms block on Sean's radio
 * (2026-11-26) and starved the main loop until the watchdog restarted the radio. Now: samples in pairs (their sum,
 * at the pair's middle; it loses about 0.4 dB at 57 kHz and lets in a little noise from near 243 kHz), the 57 kHz
 * carrier on every pair, the pilot on every 3rd pair (it is strong), no click filter (JieLi's demodulator, which
 * now runs, cut the clicks about 8 times). */
RDS_RAMFUNC void RDS_FeBlock(const volatile int32_t *x, uint32_t n)
{
	const int16_t *const cos8 = s_sin8 + WAVE_QUARTER;
	uint32_t ph, inc2, ph3, inc6, cyc, dumped, nph, half, k = 0;
	int32_t corr, aI, aQ, pI = 0, pQ = 0, e, ai;

	if (s_fe_reset) {
		s_fe_reset = false;
		s_ph = 0;
		s_inc = s_inc0;
		s_cyc = s_dumped = 0;
		s_aI = s_aQ = 0;
		s_lockq = 4096;
		s_lock = false;
	}
	ph = s_ph;
	half = s_inc >> 1;                   /* a pair's middle is half a sample on */
	inc2 = s_inc * 2u;
	ph3 = (ph + half) * 3u;              /* the 57 kHz carrier: 3 times the pilot's phase */
	inc6 = inc2 * 3u;
	cyc = s_cyc;
	dumped = s_dumped;
	aI = s_aI;
	aQ = s_aQ;
	for (uint32_t i = 0; i + 1u < n; i += 2u) {
		int32_t v = x[i] + x[i + 1u];
		uint32_t p3 = ph3 >> 24;

		aI += v * cos8[p3];
		aQ += v * s_sin8[p3];
		if (k-- == 0u) {                 /* the pilot, every 3rd pair: 100 000 a second, where nothing folds onto
		                                  * 19 kHz (every 4th, 75 000, folded the RDS at 57 kHz onto it) */
			k = 2u;
			uint32_t p = (ph + half) >> 24;
			pI += (v * cos8[p]) >> 4;
			pQ += (v * s_sin8[p]) >> 4;
		}
		ph3 += inc6;
		ph += inc2;
		/* every 2 pilot cycles: 8 values a bit (the bit is 16 cycles). A count already handed on is not handed on
		 * again: the loop's phase step can carry the phase back over a cycle boundary (below), and the same
		 * boundary is then crossed twice. */
		if (ph < inc2 && (++cyc & 1u) == 0u && cyc != dumped) {
			uint32_t w = s_wr;
			dumped = cyc;
			if (!s_lent && w - s_rd < RING) {
				uint32_t i_sum = (uint32_t)aI, q_sum = (uint32_t)aQ;
				uint32_t slot = w % RING;

				s_iq_lo[slot] = (i_sum >> 12 & 0xFFFFu) | (q_sum >> 12 << 16);
				s_iq_hi[slot] = (uint8_t)((i_sum >> 28) | (q_sum >> 24 & 0xF0u));
				s_wr = w + 1u;
				if (w + 1u - s_rd == LATE_NOTE)
					s_late_at = gRdsAt;  /* the main loop 50 ms late: note where it is (personal build) */
			} else
				s_drop++;
			aI = aQ = 0;
		}
	}
	/* the pilot loop, once a block (about 1170 a second): locked when pI > 0 and pQ = 0. The error is pQ / |pI| in
	 * 1/4096 radian (small angles); wide while it pulls in, narrow once locked. */
	ai = pI < 0 ? -pI : pI;
	if (ai < 4096)
		e = 0;                           /* no pilot to speak of */
	else if (pI < 0)
		e = pQ > 0 ? 4096 : -4096;       /* half a turn off: push round */
	else {
		e = pQ / (ai >> 12);
		if (e > 4096)
			e = 4096;
		else if (e < -4096)
			e = -4096;
	}
	if (s_lock) {
		corr = e * 6342;                 /* natural frequency about 5 Hz */
		s_inc -= (uint32_t)(e / 4);
	} else {
		corr = e * 37500;                /* about 30 Hz */
		s_inc -= (uint32_t)(e * 8);
	}
	nph = ph - (uint32_t)corr;           /* keep the cycle count right when the step crosses a cycle boundary */
	if (corr > 0 && nph > ph)
		cyc--;
	else if (corr < 0 && nph < ph)
		/* Forward over the boundary: stop just short of it, and the next pair crosses it in the loop above, where a
		 * value is handed on. Until 2026-12-20 the cycle was counted here, and when it was an even one its value was
		 * never handed on: the bit timing moved an eighth of a bit each time, and after eight of them (about 100 s
		 * on the made-up station of tests/rds_fields_host, with no noise) a bit was read twice and block sync was
		 * lost for a second or two. */
		nph = 0xFFFFFFFFu;
	ph = nph;
	if (s_inc - s_inc0 + (s_inc0 >> 7) > (s_inc0 >> 6))   /* more than 0.8% off: start again */
		s_inc = s_inc0;
	s_lockq += ((ai < 4096 ? 4096 : (e < 0 ? -e : e)) - s_lockq) >> 5;
	if (!s_lock && pI > 0 && s_lockq < 800)
		s_lock = true;
	else if (s_lock && s_lockq > 2000)   /* wide again only when really lost: a noisy pilot (it is measured on a
	                                      * third of the pairs) would flip it back and forth */
		s_lock = false;
	s_ph = ph;
	s_cyc = cyc;
	s_dumped = dumped;
	s_aI = aI;
	s_aQ = aQ;
}

/* ------------------------------------------------------------------------------- the main-loop half */

#define POLY 0x5B9u                      /* x^10 + x^8 + x^7 + x^5 + x^4 + x^3 + 1 */
static const uint16_t OFFSET[5] = { 0x0FC, 0x198, 0x168, 0x350, 0x1B4 };   /* A B C C' D */
static const uint8_t  SLOT[5] = { 0, 1, 2, 2, 3 };                         /* where each sits in a group */

/* the carrier phase is not known (it depends on the filters in the FM block): 8 angles over half a turn, and
 * 8 bit timings; the pair with the most energy wins (worst loss at 11.25 degrees: 0.2 dB) */
static const int16_t COS8[8] = { 256, 237, 181, 98, 0, -98, -181, -237 };
static const int16_t SIN8[8] = { 0, 98, 181, 237, 256, 237, 181, 98 };

static RdsInfo_t s_info;
static uint16_t s_syn1[26];              /* the syndrome of each single-bit error */
static int32_t  s_hist[8][8];            /* [angle][sample % 8] */
static int32_t  s_energy[8][8];          /* [angle][timing] */
static uint32_t s_n;
static uint8_t  s_ax, s_tk;
static uint8_t  s_prevb;
static uint32_t s_w, s_bits, s_last_pos;
static int      s_last_t;
static uint8_t  s_exp, s_nb;
static uint8_t  s_blk_n, s_blk_bad;     /* blocks in this window of 50 with sync, and how many were bad */
static uint16_t s_g[4];
static uint8_t  s_mask, s_clean;        /* blocks of this group heard, and heard with no bit corrected (bits 0-3);
                                         * bits 4-7: with one bit corrected (personal build, 2026-12-19) */
static uint16_t s_pi_cand, s_ps_cand[4];
static uint8_t  s_pty_cand, s_pty_runs;   /* the programme type heard, and how many groups running (personal build) */
static uint8_t  s_flag_cand, s_flag_runs[3];   /* TP, TA, MS as heard (a bit each), and how many groups running */
static uint8_t  s_ps_twice;             /* the name's pairs heard the same twice running, a bit each (personal build) */
static uint8_t  s_rt_ab;                /* bit 0: the radio text's A/B flag; bit 1: the other value seen once;
                                         * bits 4-7: the station name's pairs heard in this round (personal build) */
/* Personal build, 2026-12-20: what a station may leave out (rds.h) */
enum { OPT_AF = 1, OPT_4A = 2, OPT_10A = 4, OPT_LFMF = 8, OPT_4A_BAD = 0x40, OPT_4A_BAD3 = 0xC0 };
static uint8_t  s_opt;                  /* OPT_AF: an AF list's count code came; OPT_4A, OPT_10A: such a group came
                                         * (clean A with our PI, clean B); OPT_LFMF: the next AF code is an LF/MF one;
                                         * bits 6-7: clean 4A groups whose values were no time, up to 3 */
static uint16_t s_any_s[2];             /* good_s when a 4A, a 10A last came with a sure B (PI not asked for): weaker
                                         * than OPT_4A and OPT_10A, it only keeps "not sent" away */
static uint8_t  s_af_left;              /* codes still due in the AF list that is open (0: none is) */
static uint8_t  s_af_once[26];          /* AF codes 1-204 that came once in a list, a bit each */
static uint32_t s_ptyn_cand[2];         /* each PTYN segment's 4 characters as last heard */
static uint8_t  s_ptyn_st;              /* bits 0-1: the A/B flag each was heard with; 2: the flag of what is shown;
                                         * 4-5: the segment is shown; 6-7: it was heard at all */
static uint32_t s_ct_mjd, s_ct_bit;     /* the clock's day, and the bit count (s_bits) at its last minute */
static uint16_t s_sure_n;               /* groups with a sure B, for good_s: 57 are 5 s */
static bool     s_changed;

static uint16_t syndrome(uint32_t w)
{
	for (int i = 25; i >= 10; i--)
		if (w & (1u << i))
			w ^= POLY << (i - 10);
	return (uint16_t)(w & 0x3FFu);
}

/* the offset that block w carries (0..4), or -1 */
static int block_type(uint32_t w)
{
	uint16_t s = syndrome(w);

	for (int t = 0; t < 5; t++)
		if (s == OFFSET[t])
			return t;
	return -1;
}

/* correct w for offset t: one wrong bit, or two within 5 bits of each other; false if not */
static bool correct(uint32_t *w, int t)
{
	uint16_t want = (uint16_t)(syndrome(*w) ^ OFFSET[t]);

	if (!want)
		return true;
	for (int i = 0; i < 26; i++) {
		if (s_syn1[i] == want) {
			*w ^= 1u << i;
			return true;
		}
		for (int j = i + 1; j < 26 && j <= i + 4; j++)
			if ((uint16_t)(s_syn1[i] ^ s_syn1[j]) == want) {
				*w ^= 1u << i | 1u << j;
				return true;
			}
	}
	return false;
}

static char show(uint8_t c)
{
	return c >= 32u && c < 127u ? (char)c : ' ';
}

static void set_char(char *s, unsigned i, uint8_t c)
{
	char ch = show(c);

	if (s[i] != ch) {
		s[i] = ch;
		s_changed = true;
	}
}

static void af_add(uint8_t c)
{
	for (unsigned i = 0; i < s_info.naf; i++)
		if (s_info.af[i] == c)
			return;
	if (s_info.naf < sizeof s_info.af) {
		s_info.af[s_info.naf++] = c;
		s_changed = true;
	}
}

/* One AF code of a 0A group's block C (IEC 62106 3.2.1.6): 224 + n opens a list of n codes (method A: n frequencies;
 * method B: the list's own frequency, then pairs of it and another), 1-204 is 87.6 MHz + 0.1 MHz a step, 205 a
 * filler, 250 says the next code is an LF/MF frequency. Until 2026-12-20 every code from 1 to 204 was listed at
 * once: no count code needed, an LF/MF code shown as an FM frequency, and one wrong block put a frequency on the
 * page for good. Now a frequency is listed when it came twice, each time inside a list. */
static void af_code(uint8_t c)
{
	if (c >= 224u && c <= 249u) {
		s_af_left = (uint8_t)(c - 224u);
		s_opt &= (uint8_t)~OPT_LFMF;
		if (s_af_left)
			s_opt |= OPT_AF;
		return;
	}
	if (c == 250u && s_af_left) {
		s_opt |= OPT_LFMF;
		return;
	}
	if (!s_af_left || c < 1u || c > 204u)   /* no list open (a group was lost, or none is sent), filler, not assigned */
		return;
	s_af_left--;
	if (s_opt & OPT_LFMF) {
		s_opt &= (uint8_t)~OPT_LFMF;
		return;
	}
	if (s_af_once[c >> 3] & (1u << (c & 7u)))
		af_add(c);
	else
		s_af_once[c >> 3] |= (uint8_t)(1u << (c & 7u));
}

/* the clock's day (Modified Julian Day) as year, month, day (IEC 62106 annex G) */
static void ct_date(void)
{
	int32_t mjd = (int32_t)s_ct_mjd, y, m, day, k;

	y = (mjd * 100 - 1507820) / 36525;                   /* Y' = int((MJD - 15078.2) / 365.25) */
	m = (mjd * 10000 - 149561000 - (y * 36525 / 100) * 10000) / 306001;   /* M' */
	day = mjd - 14956 - y * 36525 / 100 - m * 306001 / 10000;
	k = (m == 14 || m == 15) ? 1 : 0;
	y += k;
	m = m - 1 - k * 12;
	s_info.ct_year = (uint16_t)(1900 + y);
	s_info.ct_month = (uint8_t)m;
	s_info.ct_day = (uint8_t)day;
}

/* 4A: Modified Julian Day (17 bits), UTC hour (its top bit in block C, the rest in D) and minute, local offset in
 * half hours with a sign. Only what can be a date and time: 2020 to 2099, 0-23, 0-59, at most 14 hours off. */
static bool ct(uint16_t b, uint16_t c, uint16_t d)
{
	uint32_t mjd = (uint32_t)(b & 3u) << 15 | c >> 1;
	uint8_t hour = (uint8_t)((c & 1u) << 4 | d >> 12), min = (uint8_t)((d >> 6) & 63u);
	int8_t off = (int8_t)(d & 31u);

	if (mjd < 58849u || mjd > 88068u || hour > 23u || min > 59u || off > 28)
		return false;
	if (d & 32u)
		off = (int8_t)-off;
	s_ct_mjd = mjd;
	s_ct_bit = s_bits;                   /* the group ends on the minute */
	ct_date();
	s_info.ct = true;
	s_info.ct_hour = hour;
	s_info.ct_min = min;
	s_info.ct_offset = off;
	s_changed = true;
	return true;
}

/* A minute of bits (1187.5 a second) since the clock's last one: the time shown goes on between two 4A groups, and
 * when the next ones are not received */
static void ct_minute(void)
{
	s_ct_bit += 71250u;
	if (++s_info.ct_min == 60u) {
		s_info.ct_min = 0;
		if (++s_info.ct_hour == 24u) {
			s_info.ct_hour = 0;
			s_ct_mjd++;
			ct_date();
		}
	}
	s_changed = true;
}

/* blocks of this group that came clean or with one bit put right: a 2-bit burst correction of a weak block is
 * sometimes a wrong guess, and a wrong B puts text in the wrong place, so the texts want these (bit per slot) */
static unsigned sure(void)
{
	return (s_clean | s_clean >> 4) & 15u;
}

/* A flag of block B (TP, TA, MS): shown only once a sure B gives the same three times running, as the type (personal
 * build: on a weak station the RDS page's tags went between TP and MUSIC) */
static void flag_seen(unsigned i, bool v, bool *shown)
{
	if ((bool)((s_flag_cand >> i) & 1u) != v) {
		s_flag_cand ^= (uint8_t)(1u << i);
		s_flag_runs[i] = 0;
	}
	if (s_flag_runs[i] < 3u && ++s_flag_runs[i] == 3u && *shown != v) {
		*shown = v;
		s_changed = true;
	}
}

static void group(void)
{
	uint16_t b = s_g[1];
	unsigned type = b >> 12, ver = (b >> 11) & 1u;
	bool own;

	s_info.groups++;
	s_info.group_seen |= (uint16_t)(1u << type);
	if (sure() & 2u) {                   /* PTY: from a sure B, the same three times running (a weak signal's wrong
	                                      * correction showed WEATHER, NEWS, OLDIES in turn: personal build) */
		uint8_t pty = (uint8_t)((b >> 5) & 31u);
		if (pty != s_pty_cand) {
			s_pty_cand = pty;
			s_pty_runs = 0;
		}
		if (s_pty_runs < 3u && ++s_pty_runs == 3u && s_info.pty != pty) {
			s_info.pty = pty;
			s_changed = true;
		}
	}
	if (sure() & 2u)
		flag_seen(0, (b >> 10) & 1u, &s_info.tp);
	if (s_mask & 1u) {                   /* PI: the same twice before it is shown */
		if (s_g[0] == s_pi_cand && s_info.pi != s_g[0]) {
			s_info.pi = s_g[0];
			s_changed = true;
		}
		s_pi_cand = s_g[0];
	}
	/* this station's group for certain: A and B without a bit corrected, A our PI */
	own = (s_clean & 3u) == 3u && s_info.pi && s_g[0] == s_info.pi;
	if (type == 0u) {                    /* 0A/0B: flags, two characters of the station name, two AFs (0A) */
		unsigned seg = b & 3u;
		if (sure() & 2u) {               /* the flags only from a sure B */
			flag_seen(1, (b >> 4) & 1u, &s_info.ta);
			flag_seen(2, (b >> 3) & 1u, &s_info.ms);
			if (b & 4u)                  /* DI: one bit a segment, segment 0 is the most significant */
				s_info.di |= (uint8_t)(8u >> seg);
			else
				s_info.di &= (uint8_t)~(8u >> seg);
		}
		if ((sure() & 10u) == 10u) {
			/* the whole name at once, from the four pairs of one round (personal build, 2026-12-19): many stations
			 * send the song a word at a time in the name ("scrolling PS"), and pairs shown as they came mixed two
			 * words ("HNN  OFM"). A round is pairs 0, 1, 2 and 3 in order; one missing starts it again.
			 * A name that stays (a weak station's) also comes from pairs each heard the same twice running, once all
			 * four are. */
			unsigned got = s_rt_ab >> 4;
			if (s_ps_cand[seg] == s_g[3])
				s_ps_twice |= (uint8_t)(1u << seg);
			else
				s_ps_twice = (uint8_t)(s_ps_twice & ~(1u << seg));
			s_ps_cand[seg] = s_g[3];
			s_rt_ab &= 0x0Fu;
			if (seg == 0u || got == (1u << seg) - 1u)
				s_rt_ab |= (uint8_t)(((seg == 0u ? 0u : got) | 1u << seg) << 4);
			if ((s_rt_ab & 0xF0u) == 0xF0u || (s_ps_twice == 15u && seg == 3u)) {
				for (unsigned k = 0; k < 4u; k++) {
					set_char(s_info.ps, 2u * k, (uint8_t)(s_ps_cand[k] >> 8));
					set_char(s_info.ps, 2u * k + 1u, (uint8_t)s_ps_cand[k]);
				}
				s_rt_ab &= 0x0Fu;
				s_ps_twice = 0;
			}
		}
		if (ver == 0u && (s_clean & 4u) && (sure() & 2u)) {   /* AF: a clean C, and a sure B says it is a 0A's */
			af_code((uint8_t)(s_g[2] >> 8));
			af_code((uint8_t)s_g[2]);
		}
	} else if (type == 1u && ver == 0u && (s_mask & 4u)) {   /* 1A: variant 0 carries the country code */
		if (((s_g[2] >> 12) & 7u) == 0u && s_info.ecc != (uint8_t)s_g[2]) {
			s_info.ecc = (uint8_t)s_g[2];
			s_changed = true;
		}
	} else if (type == 4u && ver == 0u) {   /* 4A: clock time, only from a group whose four blocks all came clean
		                                     * (until 2026-12-20 A was not asked for) */
		if (sure() & 2u)
			s_any_s[0] = s_info.good_s;
		if (own)
			s_opt |= OPT_4A;
		if (own && s_clean == 15u) {
			/* A station with no clock source sends the group with day 0 ("not valid"): 3 of those and no time
			 * is "not sent", not "receiving" for ever */
			if (ct(s_g[1], s_g[2], s_g[3]))
				s_opt &= (uint8_t)~OPT_4A_BAD3;
			else if ((s_opt & OPT_4A_BAD3) != OPT_4A_BAD3)
				s_opt += OPT_4A_BAD;
		}
	} else if (type == 10u && ver == 0u) {  /* 10A: programme type name, 4 characters a segment */
		unsigned seg = b & 1u, ab = (b >> 4) & 1u;
		uint32_t v = (uint32_t)s_g[2] << 16 | s_g[3];

		if (sure() & 2u)
			s_any_s[1] = s_info.good_s;
		if (own)
			s_opt |= OPT_10A;
		if ((sure() & 14u) != 14u)       /* from sure blocks */
			return;
		/* A segment is shown when it came the same twice running, with the same A/B flag (until 2026-12-20 each
		 * was shown as it came, and the flag was not read). A segment under the other flag is a new name: the
		 * half still shown from the old one goes. */
		if ((s_ptyn_st & (0x40u << seg)) && s_ptyn_cand[seg] == v && ((s_ptyn_st >> seg) & 1u) == ab) {
			if (((s_ptyn_st >> 2) & 1u) != ab) {
				s_ptyn_st = (uint8_t)((s_ptyn_st & ~(4u | 0x30u)) | ab << 2);
				for (unsigned i = 0; i < 4u; i++)
					set_char(s_info.ptyn, 4u * (seg ^ 1u) + i, ' ');
			}
			s_ptyn_st |= (uint8_t)(0x10u << seg);
			for (unsigned i = 0; i < 4u; i++)
				set_char(s_info.ptyn, 4u * seg + i, (uint8_t)(v >> (24u - 8u * i)));
		}
		s_ptyn_cand[seg] = v;
		s_ptyn_st = (uint8_t)((s_ptyn_st & ~(1u << seg)) | ab << seg | 0x40u << seg);
	} else if (type == 2u) {             /* 2A: four characters of radio text, 2B: two */
		unsigned seg = b & 15u, ab = (b >> 4) & 1u;
		if (!(sure() & 2u))              /* B not sure: where the text goes and its A/B are not known */
			return;
		if (ab != (s_rt_ab & 1u)) {      /* the text A/B flag flipped: new text, once it is seen twice */
			if (!(s_rt_ab & 2u)) {
				s_rt_ab |= 2u;
				return;
			}
			s_rt_ab = (uint8_t)((s_rt_ab & 0xF0u) | ab);
			for (unsigned i = 0; i < 64u; i++)
				s_info.rt[i] = ' ';
			s_changed = true;
		} else
			s_rt_ab &= (uint8_t)~2u;     /* the same as shown: a flip seen once was noise */
		if (ver == 0u && (sure() & 12u) == 12u) {
			set_char(s_info.rt, 4u * seg, (uint8_t)(s_g[2] >> 8));
			set_char(s_info.rt, 4u * seg + 1u, (uint8_t)s_g[2]);
			set_char(s_info.rt, 4u * seg + 2u, (uint8_t)(s_g[3] >> 8));
			set_char(s_info.rt, 4u * seg + 3u, (uint8_t)s_g[3]);
		} else if (ver == 1u && (sure() & 8u)) {
			set_char(s_info.rt, 2u * seg, (uint8_t)(s_g[3] >> 8));
			set_char(s_info.rt, 2u * seg + 1u, (uint8_t)s_g[3]);
		}
	}
}

/* since: good_s when its group last came on weaker evidence (0: never). "Not sent" is none_s seconds of good reception
 * with not even that: a station's own group that needed a bit put right is no value, but it is a sign of one
 * (until then two 4A groups missed in 125 s, 1 tuning in 6 at 1 bit in 100 wrong, showed NOT SENT). */
static void opt_state(uint8_t *st, bool heard, bool coming, unsigned since, unsigned none_s)
{
	uint8_t v = heard ? RDS_OPT_HEARD : coming ? RDS_OPT_COMING
	            : s_info.good_s - since >= none_s ? RDS_OPT_NONE : RDS_OPT_WAIT;

	if (*st != v) {
		*st = v;
		s_changed = true;
	}
}

static void group_done(void)
{
	if (!(s_mask & 2u))
		return;
	group();
	if ((sure() & 2u) && s_sure_n < 65535u)
		s_info.good_s = (uint16_t)(++s_sure_n * 5u / 57u);   /* 11.4 groups a second */
	if ((s_opt & OPT_4A_BAD3) == OPT_4A_BAD3 && !s_info.ct)
		opt_state(&s_info.ct_state, false, false, 0, 0);
	else
		opt_state(&s_info.ct_state, s_info.ct, s_opt & OPT_4A, s_any_s[0], RDS_NONE_CT_S);
	opt_state(&s_info.ptyn_state, (s_ptyn_st & 0x30u) == 0x30u, s_opt & OPT_10A, s_any_s[1], RDS_NONE_PTYN_S);
	opt_state(&s_info.af_state, s_info.naf != 0u, s_opt & OPT_AF, 0, RDS_NONE_AF_S);
}

/* a block for slot s (0 A .. 3 D) */
static void block(uint32_t w, unsigned slot)
{
	uint32_t was = w;
	bool ok;

	if (slot == 0u)
		s_mask = s_clean = 0;
	if (syndrome(w) == OFFSET[slot == 3u ? 4 : slot] || (slot == 2u && syndrome(w) == OFFSET[3]))
		s_clean |= (uint8_t)(1u << slot);
	if (slot == 2u)
		ok = correct(&w, 2) || correct(&w, 3);
	else
		ok = correct(&w, slot == 3u ? 4 : (int)slot);
	if (ok) {
		uint32_t x = w ^ was;
		if (x && !(x & (x - 1u)))        /* one bit put right */
			s_clean |= (uint8_t)(0x10u << slot);
		s_info.blocks_ok++;
		s_g[slot] = (uint16_t)(w >> 10);
		s_mask |= (uint8_t)(1u << slot);
	} else {
		s_info.blocks_bad++;
		s_blk_bad++;
	}
	/* Sync is lost when more than 35 of 50 blocks (about a second) are bad, as GNU Radio's gr-rds decides. Until
	 * 2026-12-19 a bad block counted 2 and a good one took 1 off, lost past 40: about 20 bad blocks in a row, half a
	 * second of fading, lost it (S on the RDS page with no samples dropped). A bad block's data is not used either
	 * way: each block must pass its check. */
	if (++s_blk_n == 50u) {
		if (s_blk_bad > 35u) {           /* lost: look for sync again */
			s_info.sync = false;
			s_info.sync_lost++;
			s_changed = true;
			s_last_t = -1;
		}
		s_blk_n = s_blk_bad = 0;
	}
	if (slot == 3u)
		group_done();
}

static void bit_in(uint8_t b)
{
	uint8_t d = b ^ s_prevb;             /* differential decoding */

	s_prevb = b;
	s_w = ((s_w << 1) | d) & 0x3FFFFFFu;
	s_bits++;
	if (s_info.sync) {
		if (++s_nb == 26u) {
			s_nb = 0;
			block(s_w, s_exp);
			s_exp = (uint8_t)((s_exp + 1u) & 3u);
		}
		return;
	}
	int t = block_type(s_w);             /* no sync: two right blocks 26 bits apart, in order */
	if (t < 0)
		return;
	if (s_last_t >= 0 && s_bits - s_last_pos == 26u && SLOT[t] == ((SLOT[s_last_t] + 1u) & 3u)) {
		s_info.sync = true;
		s_changed = true;
		s_blk_n = s_blk_bad = 0;
		s_nb = 0;
		s_mask = s_clean = 0;            /* the block before is not kept: the first whole group starts at the next A,
		                                  * and this one's blocks are not "clean" by the last group's flags */
		s_af_left = 0;                   /* nor the AF list that was open: its count code comes round again */
		block(s_w, SLOT[t]);
		s_exp = (uint8_t)((SLOT[t] + 1u) & 3u);
		return;
	}
	s_last_t = t;
	s_last_pos = s_bits;
}

static void sample(int32_t i, int32_t q)
{
	unsigned k = s_n & 7u;
	int32_t bitv = 0;

	for (unsigned a = 0; a < 8u; a++) {
		int32_t *h = s_hist[a], v, av;
		h[k] = (i * COS8[a] + q * SIN8[a]) >> 8;
		/* biphase: the first half of the bit minus the second (the last 8 values end at k) */
		v = h[(k + 1u) & 7u] + h[(k + 2u) & 7u] + h[(k + 3u) & 7u] + h[(k + 4u) & 7u]
		  - h[(k + 5u) & 7u] - h[(k + 6u) & 7u] - h[(k + 7u) & 7u] - h[k];
		av = v < 0 ? -v : v;
		s_energy[a][k] += (av - s_energy[a][k]) >> 5;
		if (a == s_ax && k == s_tk)
			bitv = v;
	}
	if (k == s_tk)
		bit_in(bitv > 0);
	if ((++s_n & 255u) == 0u) {          /* every 32 bits: the best angle and timing, with some hysteresis */
		int32_t best = s_energy[s_ax][s_tk];
		uint8_t ba = s_ax, bt = s_tk;
		for (unsigned a = 0; a < 8u; a++)
			for (unsigned t = 0; t < 8u; t++)
				if (s_energy[a][t] > best + (best >> 2)) {
					best = s_energy[a][t];
					ba = (uint8_t)a;
					bt = (uint8_t)t;
				}
		s_ax = ba;
		s_tk = bt;
	}
}

void RDS_Reset(uint32_t fs_mpx)
{
	uint32_t num = 19000u, inc = 0;

	if (fs_mpx)
		s_fs = fs_mpx;
	for (int i = 0; i < 32; i++) {       /* 19000 / fs * 2^32, without 64-bit division */
		num <<= 1;
		inc <<= 1;
		if (num >= s_fs) {
			num -= s_fs;
			inc |= 1u;
		}
	}
	for (unsigned i = 0; i < WAVE_QUARTER; i++) {
		int16_t rising = SIN8_QUARTER[i], falling = SIN8_QUARTER[WAVE_QUARTER - i];

		s_sin8[i] = s_sin8[WAVE_PERIOD + i] = rising;
		s_sin8[WAVE_QUARTER + i] = falling;
		s_sin8[2 * WAVE_QUARTER + i] = -rising;
		s_sin8[3 * WAVE_QUARTER + i] = -falling;
	}
	s_inc0 = inc;
	s_fe_reset = true;
	s_rd = s_wr;
	s_drop = 0;
	s_win0 = s_wr;
	s_win_back = s_win_drop = s_win_lost = 0;
	s_win_at = 0;
	for (int i = 0; i < 26; i++)
		s_syn1[i] = syndrome(1u << i);
	for (unsigned a = 0; a < 8u; a++)
		for (unsigned t = 0; t < 8u; t++)
			s_hist[a][t] = s_energy[a][t] = 0;
	s_n = 0;
	s_ax = s_tk = 0;
	s_prevb = 0;
	s_w = s_bits = s_last_pos = 0;
	s_last_t = -1;
	s_exp = s_nb = 0;
	s_blk_n = s_blk_bad = 0;
	s_mask = s_clean = 0;
	s_pi_cand = 0;
	for (int i = 0; i < 4; i++)
		s_ps_cand[i] = 0;
	s_ps_twice = 0;
	s_pty_cand = 0;
	s_pty_runs = 0;
	s_flag_cand = 0;
	for (int i = 0; i < 3; i++)
		s_flag_runs[i] = 0;
	s_rt_ab = 2;
	s_opt = s_af_left = 0;
	s_any_s[0] = s_any_s[1] = 0;
	for (unsigned i = 0; i < sizeof s_af_once; i++)
		s_af_once[i] = 0;
	s_ptyn_cand[0] = s_ptyn_cand[1] = 0;
	s_ptyn_st = 0;
	s_ct_mjd = s_ct_bit = 0;
	s_sure_n = 0;
	s_info = (RdsInfo_t){ 0 };
	for (int i = 0; i < 8; i++)
		s_info.ps[i] = ' ';
	for (int i = 0; i < 64; i++)
		s_info.rt[i] = ' ';
	for (int i = 0; i < 8; i++)
		s_info.ptyn[i] = ' ';
	s_changed = true;
}

/* Widen a pair's 20-bit signed value without relying on a signed right shift. */
static int32_t sign_extend20(uint32_t v)
{
	return (int32_t)(v ^ 0x80000u) - 0x80000;
}

uint8_t *RDS_RingLend(void)
{
	if (!s_lent)
		s_lend_drop = s_drop;            /* before s_lent: a sample between the two is kept or counted, never neither */
	s_lent = true;                       /* every FM interrupt from here on keeps nothing */
	return (uint8_t *)(void *)s_iq_lo;
}

/* What was waiting in the ring is a sector's bytes now, and the samples of the write were not kept: the decoder has
 * a gap. It skips the gap's samples in its bit timing (the interrupt goes on counting 8 a bit while it keeps none)
 * and looks for block sync again at once: two good blocks, about 50 to 100 ms. Left "in sync" it would read blocks at
 * the wrong bit until 36 of 50 were bad, a second or two with no name or text. S on the RDS page (sync_lost) is not
 * counted: it means reception, and D counts the gap. With no sample lost (FM off, or nothing waiting and none
 * arrived) nothing changes. */
void RDS_RingReturn(void)
{
	uint32_t gap;

	if (!s_lent)
		return;
	gap = s_wr - s_rd;                   /* s_wr stands still while lent */
	s_rd = s_wr;                         /* none of it is decoded */
	s_lent = false;
	gap += s_drop - s_lend_drop;         /* the ring is empty: the interrupt drops nothing more before this read */
	if (gap) {
		s_n += gap;
		if (s_info.sync) {
			s_info.sync = false;
			s_changed = true;
		}
		s_last_t = -1;
		s_blk_n = s_blk_bad = 0;
	}
}

bool RDS_Poll(void)
{
	uint32_t w = s_wr;

	if (s_lent)                          /* the ring holds a sector, not samples */
		return false;

	{                                     /* how late this read is: 9500 samples a second (8 a bit), and where */
		uint32_t late = w - s_rd > RING ? RING : w - s_rd;

		if (late > s_win_back) {
			s_win_back = late;
			s_win_at = late >= LATE_NOTE ? s_late_at : 0u;
		}
	}
	if (w - s_rd > RING)
		s_rd = w - RING;
	while (s_rd != w) {
		uint32_t slot = s_rd % RING;
		uint32_t lo = s_iq_lo[slot], hi = s_iq_hi[slot];
		int32_t i = sign_extend20((lo & 0xFFFFu) | ((hi & 15u) << 16));
		int32_t q = sign_extend20((lo >> 16) | ((hi >> 4) << 16));

		sample(i, q);
		s_rd++;
	}
	if (s_info.dropped != s_drop) {
		s_info.dropped = s_drop;
		s_changed = true;
	}
	if (w - s_win0 >= WINDOW) {           /* the last 5 s, shown (personal build) */
		uint32_t d = s_drop - s_win_drop;

		s_info.late_ms = (uint16_t)(s_win_back * 1000u / 9500u);
		s_info.late_at = s_win_at;
		s_info.win_drop = (uint16_t)(d > 65535u ? 65535u : d);
		s_info.win_lost = (uint8_t)(s_info.sync_lost - s_win_lost > 99u ? 99u : s_info.sync_lost - s_win_lost);
		s_win0 = w;
		s_win_back = 0;
		s_win_at = 0;
		s_win_drop = s_drop;
		s_win_lost = s_info.sync_lost;
		s_changed = true;
	}
	while (s_info.ct && s_bits - s_ct_bit >= 71250u)
		ct_minute();
	if (s_info.pilot != s_lock) {
		s_info.pilot = s_lock;
		s_changed = true;
	}
	bool c = s_changed;
	s_changed = false;
	return c;
}

const RdsInfo_t *RDS_Info(void)
{
	return &s_info;
}

/* RBDS programme types (NRSC-4-B), shortened to 8 characters */
const char *RDS_PtyName(uint8_t pty)
{
	static const char *const N[32] = {
		"NONE", "NEWS", "INFORM", "SPORTS", "TALK", "ROCK", "CLS ROCK", "ADLT HIT",
		"SOFT RCK", "TOP 40", "COUNTRY", "OLDIES", "SOFT", "NOSTALGA", "JAZZ", "CLASSICL",
		"R&B", "SOFT R&B", "LANGUAGE", "REL MUSC", "REL TALK", "PERSNLTY", "PUBLIC", "COLLEGE",
		"SPANISH", "SPAN MUS", "HIP HOP", "PTY 27", "PTY 28", "WEATHER", "TEST", "ALERT",
	};
	return N[pty & 31u];
}

/* US PI codes: 4096-21671 are K calls, 21672-39247 W calls (NRSC-4-B annex D), base 26 */
void RDS_CallSign(uint16_t pi, char out[5])
{
	uint32_t n;

	out[0] = 0;
	if (pi >= 4096u && pi <= 21671u) {
		out[0] = 'K';
		n = pi - 4096u;
	} else if (pi >= 21672u && pi <= 39247u) {
		out[0] = 'W';
		n = pi - 21672u;
	} else
		return;
	out[1] = (char)('A' + n / 676u);
	out[2] = (char)('A' + n / 26u % 26u);
	out[3] = (char)('A' + n % 26u);
	out[4] = 0;
}
