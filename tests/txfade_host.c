/* The tones sent on the air, register by register: radio.c's tone code (tests/txfade_host.py cuts it out into
 * txfade.inc) over the real src/driver/bk4819.c, whose bit-banged bus drives a model of the chip here. Every write is
 * logged with the time: the bus's bit delays and SYSTEM_WaitUs move a clock in microseconds. Rogers, DTMF codes with
 * gaps, one tone, AFSK, a key over a roger and RADIO_TxPitch, each as the main loop drives them (RADIO_TonePoll
 * every 250 us). Checked:
 * - what is heard, sampled after each call: REG_70 and the words while a tone is in, REG_30, and the registers at
 *   the end, the same as the code sent before the edges came in (GOLDEN, taken with --src from those sources), but
 *   for REG_30 after a roger: the mic stays out (0xC3FA) until RADIO_EndTx, not back at 0xC1FE;
 * - the edges (not with --src): REG_70 moves at most a raised-cosine step at a time (32/128 of a gain), in runs
 *   of 6 writes 0.5 ms apart that end on stock's word or on gain 0, both gains together; no word is written
 *   mid-run, and none to 0 with its gain up; REG_30 and the squelch tail (REG_51, 07, 52) only at gain 0; at a
 *   start the words and REG_30 go in at gain 0 before the fade; RADIO_TxPitch has no fades, as before;
 * - each roger note lasts its length at least, at most 2 ms and a poll more, from the middle of its edge (a fade's
 *   third step, or a word with the tone in) to the next one's;
 * - BK4819_TxTonesQuiet gives the word BK4819_TxTonesOn writes, (REG_70 | 0xBC00) & 0xFCFF read once for one tone,
 *   0xE0E0 for DTMF, from any REG_70 before, and the fades end on it exactly; for one tone only tone 1's gain moves,
 *   REG_70's low byte (0x00E0 with APRS receive armed) held as it was. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "board.h"
#include "driver/bk4819.h"
#include "driver/io.h"
#include "radio/ax25.h"
#include "radio/radio.h"
#include "store/calib.h"

static int fails;
static const char *s_name = "";
#define CHECK(c, ...) \
	do { if (!(c)) { fails++; printf("FAIL %s: ", s_name); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ---- the clock */
static uint32_t s_us;
void SYSTEM_DelayUs(uint32_t us) { s_us += us; }
void SYSTEM_WaitUs(uint32_t us) { s_us += us; }
uint32_t SYSTEM_Ms(void) { return s_us / 1000u; }
uint32_t SYSTEM_Raw(void) { return s_us; }
uint32_t SYSTEM_TicksPerSec(void) { return 1000000u; }
void SYSTEM_WatchdogClear(void) {}

/* ---- the chip: registers behind the bus (16-bit words, MSB first, SCN low = selected), as nrfb_regs_host.c */
static bool pin[256];
static uint16_t regs[128];
static int edges, rd_bit;
static uint8_t cmd;
static uint16_t shift;
static bool sdata_in;
#define LOG_MAX 4096u
static struct { uint32_t us; uint8_t reg; uint16_t v; } s_log[LOG_MAX];
static unsigned s_nlog;

static void clock_rise(void)
{
	if (pin[PIN_BK4819_SCN])
		return;
	edges++;
	if (edges <= 8) {
		cmd = (uint8_t)(cmd << 1 | pin[PIN_BK4819_SDATA]);
	} else if (cmd & 0x80u) {
		if (edges == 9) rd_bit = 15;
		sdata_in = (((cmd & 0x7Fu) ? regs[cmd & 0x7Fu] : 0x4819u) >> rd_bit) & 1u;
		rd_bit--;
	} else
		shift = (uint16_t)(shift << 1 | pin[PIN_BK4819_SDATA]);
}

static void pin_set(uint8_t p, bool v)
{
	bool was = pin[p];

	pin[p] = v;
	if (p == PIN_BK4819_SCN && v && !was) {
		if (edges == 24 && !(cmd & 0x80u)) {
			regs[cmd & 0x7Fu] = shift;
			if (s_nlog < LOG_MAX) {
				s_log[s_nlog].us = s_us;
				s_log[s_nlog].reg = cmd & 0x7Fu;
				s_log[s_nlog].v = shift;
			}
			s_nlog++;
		}
		edges = 0;
	}
	if (p == PIN_BK4819_SCN && !v && was) { edges = 0; shift = 0; cmd = 0; }
	if (p == PIN_BK4819_SCK && v && !was) clock_rise();
}

void GPIO_SetBit(uint8_t p)             { pin_set(p, true); }
void GPIO_ClearBit(uint8_t p)           { pin_set(p, false); }
void GPIO_Write(uint8_t p, bool on)     { pin_set(p, on); }
bool GPIO_CheckBit(uint8_t p)           { return p == PIN_BK4819_SDATA ? sdata_in : pin[p]; }
void GPIO_SetInput(uint8_t p)           { (void)p; }
void GPIO_SetOutput(uint8_t p)          { (void)p; }
void GPIO_SetPullUp(uint8_t p, bool on) { (void)p; (void)on; }
void GPIO_ConfigOutput(uint8_t p, bool v) { (void)p; (void)v; }
void GPIO_ConfigInput(uint8_t p, bool v) { (void)p; (void)v; }

/* ---- the rest of radio.c the cut-out needs */
static RadioState_t s_state = RADIO_TX;
static struct { bool active, pitch; } s_cw_tx;
Vfo_t gVfo;
static bool s_amp;
static void rx_level(bool narrow) { (void)narrow; }
void IO_Amp(uint8_t who, bool on) { (void)who; s_amp = on; }
void AX25_TxStart(Ax25Tx_t *t, const uint8_t *frame, unsigned len, unsigned pre, unsigned post)
{
	(void)t; (void)frame; (void)len; (void)pre; (void)post;
}
int AX25_TxNext(Ax25Tx_t *t) { (void)t; return -1; }
void RADIO_TxTail(void) { BK4819_TailTone(false, CALIB_CtcssLevel()); }   /* radio.c's, with CTCSS */

#include "txfade.inc"

/* ---- what is heard, after each call */
static char s_audio[1024], s_mic[256], s_last[32];
static uint16_t s_last30;

/* the louder gain of the generators REG_70 turns on */
static unsigned level(uint16_t v)
{
	unsigned g1 = v & 0x8000u ? v >> 8 & 0x7Fu : 0u, g2 = v & 0x80u ? v & 0x7Fu : 0u;

	return g1 > g2 ? g1 : g2;
}

static void rest(void)
{
	char a[32];
	uint16_t v = regs[0x70];
	bool heard = ((v & 0x8000u) && (v >> 8 & 0x7Fu) && regs[0x71]) || ((v & 0x80u) && (v & 0x7Fu) && regs[0x72]);

	if (heard)
		snprintf(a, sizeof a, " %04X:%04X/%04X", v, regs[0x71], regs[0x72]);
	else
		snprintf(a, sizeof a, " -");
	if (strcmp(a, s_last) && strlen(s_audio) + strlen(a) < sizeof s_audio) {
		strcat(s_audio, a);
		strcpy(s_last, a);
	}
	if (regs[0x30] != s_last30 && strlen(s_mic) + 6 < sizeof s_mic) {
		snprintf(a, sizeof a, " %04X", regs[0x30]);
		strcat(s_mic, a);
		s_last30 = regs[0x30];
	}
}

/* ms of the main loop: RADIO_TonePoll every 250 us */
static void run_ms(uint32_t ms)
{
	uint32_t end = s_us + ms * 1000u;

	while (s_us < end) {
		RADIO_TonePoll();
		rest();
		s_us += 250u;
	}
}

static void until_roger_done(void)
{
	for (int i = 0; i < 4000 && RADIO_RogerBusy(); i++)
		run_ms(1);
	run_ms(5);
}

/* ---- the edges, over one scenario's log */
#ifndef BEFORE
static const uint8_t RISE[7] = { 0, 9, 32, 64, 96, 119, 128 };

/* v with each gain it turns on scaled by w / 128, rounded: the driver's raised-cosine steps */
static uint16_t scaled(uint16_t v, unsigned w)
{
	if (v & 0x8000u)
		v = (uint16_t)((v & 0x80FFu) | ((v >> 8 & 0x7Fu) * w + 64u) >> 7 << 8);
	if (v & 0x80u)
		v = (uint16_t)((v & 0xFF80u) | ((v & 0x7Fu) * w + 64u) >> 7);
	return v;
}

static void check_edges(uint16_t r70, bool pitch, const RogerNote_t *note, unsigned n)
{
	uint16_t cur = r70, run_from = 0;
	unsigned run = 0, nedge = 0, words_at_start = 0;
	uint32_t run_at[6] = { 0 }, edge[16];
	uint16_t run_v[6] = { 0 };
	bool run_up = false, started = false, mic_out = false, zeroed = false, faded = false;

	CHECK(s_nlog <= LOG_MAX, "log full");
	for (unsigned i = 0; i <= s_nlog && i < LOG_MAX; i++) {
		bool end = i == s_nlog;
		uint8_t reg = end ? 0 : s_log[i].reg;
		uint16_t v = end ? 0 : s_log[i].v;
		bool moves = !end && reg == 0x70 && level(v) != level(cur) && !pitch, up = level(v) > level(cur);

		if (run && (!moves || up != run_up || s_log[i].us - run_at[(run < 6u ? run : 6u) - 1u] > 700u)) {
			/* a run of gain steps ended: 6 of them, 0.5 ms apart, on the table, from or to the tone's word */
			uint16_t word = run_up ? run_v[(run < 6u ? run : 6u) - 1u] : run_from;

			CHECK(run == 6, "a gain run of %u writes, not 6 (at %u us)", run, (unsigned)run_at[0]);
			for (unsigned k = 0; k < run && k < 6u; k++) {
				unsigned w = RISE[run_up ? k + 1u : 5u - k];
				CHECK(run_v[k] == scaled(word, w), "step %u: REG_70 %04X, not %04X (%u/128 of %04X)", k + 1u, run_v[k],
				      scaled(word, w), w, word);
				if (k)
					CHECK(run_at[k] - run_at[k - 1] >= 500u && run_at[k] - run_at[k - 1] <= 600u,
					      "step %u: %u us after the last", k + 1u, (unsigned)(run_at[k] - run_at[k - 1]));
			}
			if (note && run >= 3 && nedge < 16)
				edge[nedge++] = run_at[2];  /* the middle: the third step */
			run = 0;
		}
		if (end)
			break;
		if (reg == 0x70) {
			unsigned d1, d2, a1 = cur & 0x8000u ? cur >> 8 & 0x7Fu : 0u, b1 = v & 0x8000u ? v >> 8 & 0x7Fu : 0u;
			unsigned a2 = cur & 0x80u ? cur & 0x7Fu : 0u, b2 = v & 0x80u ? v & 0x7Fu : 0u;

			d1 = a1 > b1 ? a1 - b1 : b1 - a1;
			d2 = a2 > b2 ? a2 - b2 : b2 - a2;
			if (!pitch)
				CHECK(d1 <= 32u && d2 <= 32u, "REG_70 %04X to %04X at %u us: more than a step", cur, v,
				      (unsigned)s_log[i].us);
			if (!started && !pitch) {
				CHECK(!level(v), "the first REG_70 write %04X: not at gain 0", v);
				started = true;
			}
			if (moves) {
				if (!run) {
					run_from = cur;
					run_up = up;
				}
				if (run < 6u) {
					run_at[run] = s_log[i].us;
					run_v[run] = v;
				}
				run++;
				faded = true;
			}
			if (!v)
				zeroed = true;
			cur = v;
			continue;
		}
		if (reg == 0x71 || reg == 0x72) {
			unsigned g = reg == 0x71 ? (cur & 0x8000u ? cur >> 8 & 0x7Fu : 0u) : (cur & 0x80u ? cur & 0x7Fu : 0u);
			if (!pitch) {
				CHECK(!run, "REG_%02X written in the middle of a fade", reg);
				CHECK(v || !g, "REG_%02X = 0 with its gain at %u", reg, g);
				if (!faded)
					words_at_start++;
			}
			if (note && reg == 0x71 && g && v && nedge < 16)
				edge[nedge++] = s_log[i].us;   /* a new pitch with the tone in, heard at once */
			continue;
		}
		if (reg == 0x30 && !pitch) {
			CHECK(!level(cur), "REG_30 = %04X with the tone in (REG_70 %04X)", v, cur);
			if (v == 0xC3FA && !faded)
				mic_out = true;
			if (v == BK4819_REG30_TX_ON)
				CHECK(zeroed, "the mic back before REG_70 = 0");
		}
		if ((reg == 0x51 || reg == 0x07 || reg == 0x52) && !pitch)
			CHECK(!level(cur) && zeroed, "REG_%02X (the squelch tail) with REG_70 %04X", reg, cur);
	}
	if (!pitch)
		CHECK(words_at_start && mic_out, "the words and REG_30 not in at gain 0 before the fade");
	if (note) {
		CHECK(nedge == n + 1u, "%u edges, not %u", nedge, n + 1u);
		for (unsigned k = 0; k < n && k + 1u < nedge; k++) {
			uint32_t len = edge[k + 1u] - edge[k], nom = note[k].ms * 1000u;
			CHECK(len >= nom && len <= nom + 2250u, "note %u: %u us, not %u to %u", k + 1u, (unsigned)len,
			      (unsigned)nom, (unsigned)(nom + 2250u));
		}
	}
}
#endif

/* ---- the scenarios */
typedef struct { const char *name, *audio, *mic, *end; } Golden_t;

/* taken with --src from the sources before the edges (2026-12-22, steps 1-3 of the audio plan) */
static const Golden_t GOLDEN[] __attribute__((unused)) = {
	{ "roger STOCK, tail", " BC00:2854/0000 BC00:2248/0000 -",
	  " C3FA C1FE", "0000 0000 0000 8A5F C1FE" },
	{ "roger CHIRP 1, tail", " BC00:46FB/0000 - BC00:46FB/0000 - BC00:46FB/0000 -",
	  " C3FA C1FE", "0000 0000 0000 8A5F C1FE" },
	{ "roger CHIRP 2", " BC00:24BE/0000 BC00:4898/0000 BC00:24BE/0000 BC00:4898/0000 BC00:24BE/0000 -",
	  " C3FA C1FE", "0000 0000 0000 8A5F C1FE" },
	{ "DTMF 1 2 3 with gaps", " E0E0:1C1C/30C2 - E0E0:1C1C/35E1 - E0E0:1C1C/3B91 -",
	  " C3FA C1FE", "0000 0000 0000 8A5F C1FE" },
	{ "DTMF 5 then 6", " E0E0:1F0E/35E1 E0E0:1F0E/3B91 -",
	  " C3FA C1FE", "0000 0000 0000 8A5F C1FE" },
	{ "tone 1750 Hz over REG_70 4321", " FC21:4693/0000 -",
	  " C3FA C1FE", "0000 0000 0000 8A5F C1FE" },
	{ "DTMF key over a roger", " BC00:2854/0000 E0E0:225C/30C2 -",
	  " C3FA C1FE", "0000 0000 0000 8A5F C1FE" },
	{ "AFSK start and end", " -",
	  "", "0000 0000 0000 8A5F C1FE" },
	{ "RADIO_TxPitch", " E0E0:2854/3C7F E0E0:0000/2044 -",
	  " C3FA C1FE", "0000 0000 0000 8A5F C1FE" },
};

static uint16_t s_r70;

static void begin(const char *name, uint16_t r70)
{
	s_name = name;
	memset(regs, 0, sizeof regs);
	regs[0x24] = 0x8A5F;                 /* the DTMF decoder's word, its bit 5 clear */
	regs[0x30] = BK4819_REG30_TX_ON;
	regs[0x52] = 0x014A;
	regs[0x70] = s_r70 = r70;
	s_nlog = 0;
	s_audio[0] = s_mic[0] = s_last[0] = 0;
	s_last30 = regs[0x30];
	s_us = (s_us / 1000u + 7u) * 1000u + 130u;   /* never on a whole ms */
}

static void finish(bool pitch, const RogerNote_t *note, unsigned n)
{
	char end[48];

	snprintf(end, sizeof end, "%04X %04X %04X %04X %04X", regs[0x70], regs[0x71], regs[0x72], regs[0x24], regs[0x30]);
#ifdef PRINT_SIG
	printf("\t{ \"%s\", \"%s\", \"%s\", \"%s\" },\n", s_name, s_audio, s_mic, end);
#else
	const Golden_t *g = 0;

	for (unsigned i = 0; i < sizeof GOLDEN / sizeof GOLDEN[0]; i++)
		if (!strcmp(GOLDEN[i].name, s_name))
			g = &GOLDEN[i];
	CHECK(g, "not in the golden list");
	if (g) {
		char mic[sizeof s_mic], left[48];

		/* the one change on purpose: after a roger the mic stays out until RADIO_EndTx (radio.c RADIO_TonePoll) */
		snprintf(mic, sizeof mic, "%s", g->mic);
		snprintf(left, sizeof left, "%s", g->end);
#ifndef BEFORE
		if (!strncmp(s_name, "roger ", 6) && strlen(mic) == 10u && strlen(left) == 24u) {
			mic[5] = 0;                  /* " C3FA C1FE": " C3FA" */
			memcpy(left + 20, "C3FA", 4);
		}
#endif
		CHECK(!strcmp(g->audio, s_audio), "heard\n  %s\n  not as before\n  %s", s_audio, g->audio);
		CHECK(!strcmp(mic, s_mic), "REG_30\n  %s\n  not\n  %s", s_mic, mic);
		CHECK(!strcmp(left, end), "left at the end %s, not %s", end, left);
	}
#endif
#ifndef BEFORE
	check_edges(s_r70, pitch, note, n);
#else
	(void)pitch; (void)note; (void)n;
#endif
}

static void roger(const char *name, uint8_t style, bool tail)
{
	begin(name, 0);
	CHECK(RADIO_RogerAs(style, tail), "no roger");
	rest();
	until_roger_done();
	finish(false, ROGERS[style].note, ROGERS[style].n);
}

int main(void)
{
	roger("roger STOCK, tail", RADIO_ROGER_STOCK, true);
	roger("roger CHIRP 1, tail", RADIO_ROGER_CHIRP1, true);
	roger("roger CHIRP 2", RADIO_ROGER_CHIRP2, false);

	/* PTT-ID: codes 1 2 3 with gaps, as DTMFSEQ_Tick and app.c's ptt_id_tick send them */
	begin("DTMF 1 2 3 with gaps", 0);
	for (uint8_t c = 1; c <= 3; c++) {
		CHECK(RADIO_TxTone(c, false), "code %u", c);
		rest();
		run_ms(100);
		RADIO_TxToneSilence();
		rest();
		run_ms(100);
	}
	RADIO_TxToneOff();
	rest();
	finish(false, 0, 0);

	/* a code held, the next one straight after it (a word change, no gap) */
	begin("DTMF 5 then 6", 0);
	RADIO_TxTone(5, true);
	rest();
	run_ms(80);
	RADIO_TxTone(6, true);
	rest();
	run_ms(80);
	RADIO_TxToneOff();
	rest();
	finish(false, 0, 0);

	/* one tone heard on the BK4819's own monitor (no DAC hook), over an odd REG_70: stock's level logic */
	begin("tone 1750 Hz over REG_70 4321", 0x4321);
	RADIO_TxTone(19, true);
	rest();
	run_ms(300);
	RADIO_TxToneOff();
	rest();
	finish(false, 0, 0);

	/* a key's DTMF tone over a roger cuts it */
	begin("DTMF key over a roger", 0);
	RADIO_RogerAs(RADIO_ROGER_STOCK, true);
	rest();
	run_ms(30);
	RADIO_TxTone(7, false);
	rest();
	run_ms(60);
	RADIO_TxToneOff();
	rest();
	finish(false, 0, 0);

	/* AFSK: its start and end (no frame bits here) */
	begin("AFSK start and end", 0);
	CHECK(RADIO_SendAfsk((const uint8_t *)"", 0, 0), "no AFSK");
	rest();
	finish(false, 0, 0);

	/* RADIO_TxPitch is left as it was: hard steps */
	begin("RADIO_TxPitch", 0);
	RADIO_TxPitch(1000, 1500);
	rest();
	run_ms(20);
	RADIO_TxPitch(0, 800);
	rest();
	run_ms(20);
	pitch_off();
	rest();
	finish(true, 0, 0);

#ifndef BEFORE
	/* the level logic and the tables, straight on the driver */
	{
		static const uint16_t PRIOR[] = { 0x0000, 0x8000, 0x80E0, 0x4321, 0xFFFF, 0x7F7F, 0x0302 };
		static const uint16_t UP1[6] = { 0x8400, 0x8F00, 0x9E00, 0xAD00, 0xB800, 0xBC00 };
		static const uint16_t UP2[6] = { 0x8787, 0x9898, 0xB0B0, 0xC8C8, 0xD9D9, 0xE0E0 };
		char name[48];

		for (unsigned i = 0; i < sizeof PRIOR / sizeof PRIOR[0]; i++) {
			uint16_t want, w;

			snprintf(name, sizeof name, "one tone over REG_70 %04X", PRIOR[i]);
			s_name = name;
			regs[0x70] = PRIOR[i];
			BK4819_TxTonesOn(false);
			want = regs[0x70];
			CHECK(want == (uint16_t)((PRIOR[i] | 0xBC00u) & 0xFCFFu), "BK4819_TxTonesOn wrote %04X", want);
			regs[0x70] = PRIOR[i];
			s_nlog = 0;
			w = BK4819_TxTonesQuiet(false);
			/* tone 1 alone at gain 0; REG_70's low byte (tone 2's bit and gain, 0x00E0 with APRS receive armed)
			 * as it was, through every step of the fades */
			CHECK(w == want && s_nlog == 1u && regs[0x70] == (want & 0x80FFu),
			      "quiet: %04X written, %04X given, not %04X", regs[0x70], w, want & 0x80FFu);
			BK4819_TxToneFade(w, true);
			CHECK(regs[0x70] == want && s_nlog == 7u, "faded in to %04X, not %04X", regs[0x70], want);
			BK4819_TxToneFade(w, false);
			CHECK(regs[0x70] == (want & 0x80FFu) && s_nlog == 13u, "faded out to %04X", regs[0x70]);
			for (unsigned k = 0; k < s_nlog; k++)
				CHECK(s_log[k].reg == 0x70 && (s_log[k].v & 0x80FFu) == (want & 0x80FFu),
				      "write %u: %04X, not tone 1 alone moving", k + 1u, s_log[k].v);
		}
		for (unsigned dual = 0; dual < 2u; dual++) {
			uint16_t w, r24, r3f;

			s_name = dual ? "DTMF generator" : "one tone from 0";
			memset(regs, 0, sizeof regs);
			BK4819_TxTonesOn(dual);
			w = regs[0x70];
			r24 = regs[0x24];
			r3f = regs[0x3F];
			memset(regs, 0, sizeof regs);
			s_nlog = 0;
			CHECK(BK4819_TxTonesQuiet(dual) == w && regs[0x24] == r24 && regs[0x3F] == r3f,
			      "quiet: REG_24 %04X REG_3F %04X, not %04X %04X", regs[0x24], regs[0x3F], r24, r3f);
			s_nlog = 0;
			BK4819_TxToneFade(w, true);
			for (unsigned k = 0; k < 6u; k++)
				CHECK(s_log[k].reg == 0x70 && s_log[k].v == (dual ? UP2 : UP1)[k], "step %u in: %04X", k + 1u,
				      s_log[k].v);
			s_nlog = 0;
			BK4819_TxToneFade(w, false);
			for (unsigned k = 0; k < 6u; k++)
				CHECK(s_log[k].reg == 0x70
				      && s_log[k].v == (k < 5u ? (dual ? UP2 : UP1)[4u - k] : (dual ? 0x8080u : 0x8000u)),
				      "step %u out: %04X", k + 1u, s_log[k].v);
		}
	}
#endif
#ifndef PRINT_SIG
	printf(fails ? "txfade_host: %d FAILED\n" : "txfade_host: all passed\n", fails);
#endif
	return fails ? 1 : 0;
}
