/* The roger on the air: the real roger code of src/radio/radio.c (tests/toneseq_host.py cuts it out into
 * toneseq.inc) over a model of the main loop while transmitting. RADIO_TonePoll runs at the top of every pass, as
 * APP_Tick calls it, and after every block the LCD's driver sends while a pass draws (app.c lcd_after, a block every
 * third of a millisecond). The clock counts microseconds; SYSTEM_Ms is its whole ms. Checked for STOCK, CHIRP 1 and
 * CHIRP 2, at passes of 1, 2, 10, 20 and 65 ms and a mix of them, drawing or not, from several points within a ms:
 * - every note is sent, in order, none twice;
 * - each lasts at least its length and at most 2 ms (the clock's step, roger_due's whole ms) and the poll gap more,
 *   as a receiver hears it: from the middle of its edge to the middle of the next. A fade in or out (radio.c
 *   tone_edge) blocks for its 2.9 ms here as on the radio, its middle 1.18 ms in; a gap is the fade out, logged as
 *   word 0; a new pitch with the tone in is heard at its word;
 * - the roger ends with the tail tone, the mic left out for it, and the 400 ms tail is counted from there (APP_Tick
 *   holds s_tail_ms while RADIO_RogerBusy). */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "radio/radio.h"

#define TX_LOCAL_MS 60000u
#define BLOCK_US    333u                 /* the LCD's blocks while a pass draws */

static RadioState_t s_state = RADIO_TX;
static struct { bool active; } s_cw_tx;
static bool s_txbk;
bool (*gRadioToneHook)(uint16_t hz1, uint16_t hz2, uint16_t ms);

static uint32_t s_us;                    /* the clock */
uint32_t SYSTEM_Ms(void) { return s_us / 1000u; }
uint16_t BK4819_ToneWord(uint16_t hz) { return (uint16_t)(((uint32_t)hz * 1032444u + 50000u) / 100000u); }

/* what went to the chip: each word with its time, the end, the tail */
#define LOG_MAX 32u
static uint16_t s_word[LOG_MAX];
static uint32_t s_at[LOG_MAX];
static unsigned s_n;
static uint32_t s_end_at, s_tail_at;
static bool     s_ended, s_tailed;
static unsigned s_local;                 /* notes heard locally (gRadioToneHook) */

static void sent(uint16_t w)
{
	if (s_n < LOG_MAX) {
		s_word[s_n] = w;
		s_at[s_n] = s_us;
	}
	s_n++;
}
void BK4819_TxTonePair(uint16_t a, uint16_t b) { (void)b; sent(a); }
#define FADE_US 2900u                    /* BK4819_TxToneFade: 6 writes of about 60 us, 0.5 ms apart */
#define HALF_US 1180u                    /* its third step, the middle: 2 waits and 3 writes in */
static bool s_txquiet;
static void tone_edge(bool up)
{
	if (s_txquiet != up)
		return;
	s_txquiet = !up;
	if (!up)
		sent(0);
	if (s_n && s_n <= LOG_MAX)
		s_at[s_n - 1] = s_us + HALF_US;  /* the word just written, or the gap, is heard from the fade's middle */
	s_us += FADE_US;
}
static void tx_tone_begin(bool dual, uint16_t hz1, uint16_t hz2, uint16_t w1, uint16_t w2, bool monitor, bool dac)
{
	(void)dual; (void)hz1; (void)hz2; (void)w2; (void)monitor; (void)dac;
	sent(w1);
	s_txquiet = true;
}
void RADIO_TxToneOff(void);
static bool s_mic_back;
static void tx_tone_off(bool mic)       /* radio.c's with the mic back or left out: RADIO_TxToneOff's model */
{
	RADIO_TxToneOff();
	s_mic_back = mic;
}
static bool local(uint16_t hz1, uint16_t hz2, uint16_t ms) { (void)hz1; (void)hz2; (void)ms; s_local++; return true; }

#include "toneseq.inc"

void RADIO_TxToneOff(void)
{
	uint32_t at = s_us + (s_txquiet ? 0u : HALF_US);

	s_roger = 0;
	if (!s_ended)
		s_end_at = at;
	s_ended = true;
	if (!s_txquiet)
		s_us += FADE_US;
	s_txquiet = true;
}
void RADIO_TxTail(void)
{
	s_tail_at = s_us;
	s_tailed = true;
}

static int s_fail;
#define CHECK(c, ...) do { if (!(c)) { s_fail++; printf("FAIL %s: ", name); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* one pass of `ms`: the poll at its top, then its work, drawing (a poll after each block) or not. A fade's 3 ms are
 * part of the pass: one that fades lasts that much at least. */
static void pass(uint32_t ms, bool lcd)
{
	uint32_t end = s_us + ms * 1000u;

	RADIO_TonePoll();
	while (lcd && s_us + BLOCK_US < end) {
		s_us += BLOCK_US;
		RADIO_TonePoll();
	}
	if (s_us < end)
		s_us = end;
}

static const uint32_t MIX[] = { 2, 2, 65, 2, 10, 2, 20, 2, 2, 65, 65, 2 };

/* the passes after PTT is let go: `pass_ms` each, or 0 for MIX; *gap the longest time between two polls */
static void run(uint8_t style, uint32_t pass_ms, bool lcd, uint32_t from_us, uint32_t *gap, uint32_t *tail_from)
{
	unsigned k = 0;
	uint32_t g = 0;

	s_us = 1000000u + from_us;
	s_n = 0;
	s_ended = s_tailed = false;
	s_local = 0;
	*tail_from = 0;
	RADIO_RogerAs(style, true);
	for (int i = 0; i < 1000 && (RADIO_RogerBusy() || !*tail_from); i++) {
		uint32_t ms = pass_ms ? pass_ms : MIX[k++ % (sizeof MIX / sizeof MIX[0])];

		pass(ms, lcd);
		g = lcd ? BLOCK_US : (ms * 1000u > g ? ms * 1000u : g);
		/* app.c's tail after the pass's poll: held at 400 ms while the roger plays, counted from there */
		if (!RADIO_RogerBusy() && !*tail_from)
			*tail_from = s_us;
	}
	*gap = g;
}

int main(void)
{
	static const char *const STYLE[] = { "STOCK", "CHIRP 1", "CHIRP 2" };
	static const uint32_t PASS[] = { 1, 2, 10, 20, 65, 0 };
	static const uint32_t FROM[] = { 0, 1, 100, 250, 500, 820, 999 };
	char name[80];

	gRadioToneHook = local;
	for (uint8_t st = 0; st < RADIO_ROGER_STYLES; st++)
		for (unsigned p = 0; p < sizeof PASS / sizeof PASS[0]; p++)
			for (unsigned lcd = 0; lcd < 2u; lcd++)
				for (unsigned f = 0; f < sizeof FROM / sizeof FROM[0]; f++) {
					const RogerNote_t *note = ROGERS[st].note;
					unsigned n = ROGERS[st].n;
					uint32_t gap, tail_from, worst = 0;

					snprintf(name, sizeof name, "%s, %s passes%s, from %u us", STYLE[st], PASS[p] ? "" : "mixed",
					         lcd ? " drawing" : "", (unsigned)FROM[f]);
					if (PASS[p])
						snprintf(name, sizeof name, "%s, %u ms passes%s, from %u us", STYLE[st], (unsigned)PASS[p],
						         lcd ? " drawing" : "", (unsigned)FROM[f]);
					run(st, PASS[p], lcd != 0, FROM[f], &gap, &tail_from);
					CHECK(s_n == n, "%u words sent, not %u", s_n, n);
					CHECK(s_local == n - 1u, "%u notes heard locally after the first, not %u", s_local, n - 1u);
					CHECK(s_ended && s_tailed && s_tail_at >= s_end_at, "no end, or the tail tone before it");
					CHECK(!s_mic_back, "the mic back at the roger's end, not kept out until RADIO_EndTx");
					CHECK(tail_from >= s_end_at, "the 400 ms tail counted before the roger's end");
					for (unsigned k = 0; k < n && k < s_n; k++) {
						uint16_t want = note[k].hz ? BK4819_ToneWord(note[k].hz) : 0u;
						uint32_t len = (k + 1u < s_n ? s_at[k + 1u] : s_end_at) - s_at[k], nom = note[k].ms * 1000u;

						CHECK(s_word[k] == want, "note %u: word %04X, not %04X", k + 1u, s_word[k], want);
						CHECK(len >= nom, "note %u: %u us, short of %u", k + 1u, (unsigned)len, (unsigned)nom);
						CHECK(len <= nom + 2000u + gap, "note %u: %u us, more than %u + 2 ms + the poll gap %u", k + 1u,
						      (unsigned)len, (unsigned)nom, (unsigned)gap);
						if (len - nom > worst)
							worst = len - nom;
					}
					if (!f && (PASS[p] == 65u || PASS[p] == 2u))
						printf("%-48s %u notes, longest %.2f ms over\n", name, n, worst / 1000.0);
				}

	/* not transmitting, or in a CW session: no roger */
	{
		const char *name2 = "no roger outside transmit";

		s_state = RADIO_RX;
		s_n = 0;
		snprintf(name, sizeof name, "%s", name2);
		CHECK(!RADIO_RogerAs(RADIO_ROGER_STOCK, true) && !RADIO_RogerBusy() && !s_n, "a roger started");
		s_state = RADIO_TX;
	}
	printf(s_fail ? "%d FAILED\n" : "toneseq_host: all passed\n", s_fail);
	return s_fail ? 1 : 0;
}
