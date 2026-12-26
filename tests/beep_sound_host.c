/* What the key beeps and the local tones sound like: the real beep code of src/platform/jl_sdk/fmrx.c (beep.inc) and
 * app.c's key beep (keybeep.inc), both cut out by tests/beep_host.py, over a model of the DAC's ring that keeps the
 * sample values: 1024 samples played at 48 000 a second, one FMRX_BeepTick a pass of the main loop, the calls made at
 * the start of the pass their time falls in (as the audit's sim did, 2026-12-22). The played stream is gated by the
 * speaker amp. Checked:
 * - no click: the largest step from one sample to the next, over the whole sound, note changes and ends included,
 *   is no more than the steepest part of its highest tone's own wave;
 * - the tone is clean: a steady 1000 Hz and 1800 Hz less a fitted sine leaves less than -45 dBc in all;
 * - no thump where a DTMF pair hands over to one pitch: the mean under a 10 ms window stays near 0 (the pair's
 *   second pitch fades out as a tone, not held);
 * - the tone is clean: a steady 1000 Hz and 1800 Hz less a fitted sine leaves less than -45 dBc in all;
 * - the lengths and pitches are those asked for, and a stop fades out within the edge, END BEEP's at any block;
 * - a key beep after a DTMF is the key beep alone;
 * - a key that starts a warning in the same pass plays the warning alone, and a key whose work draws beeps at the
 *   LCD's first block. */
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DAC_RATE   48000
#define FMRX_DAC   1u
#define AUDIO_FM   1u
#define AUDIO_BEEP 2u
#define RING       1024u
#define MS         48u
#define MAXLEN     (4u * DAC_RATE)

static int16_t  s_ring[RING];
static uint32_t s_head, s_fill;
static int16_t  s_out[MAXLEN];           /* the played stream */
static uint32_t s_n;                     /* samples played */
static uint32_t s_put;                   /* samples put into the ring since the start */
static bool     s_open, s_beep, s_amp;
static int      s_fail;

#define DAC_SWN (RING - s_fill)
void (*gLcdAfter)(void);

static void dac_put(const int16_t *d, uint32_t n)
{
	for (uint32_t i = 0; i < n && s_fill < RING; i++) {
		s_ring[(s_head + s_fill) % RING] = d[i];
		s_fill++;
		s_put++;
	}
}
static void IO_Amp(uint8_t who, bool on) { if (who == AUDIO_BEEP) s_amp = on; }
static bool FMRX_Open(uint32_t khz, uint32_t mode) { (void)khz; (void)mode; s_open = true; return true; }
static void FMRX_Close(void) { s_open = false; s_beep = false; }
static bool bt_on(void) { return false; }
static void out_drive(bool on) { (void)on; }   /* the output let go of for Listen (tests/listen_emu.mjs) */
static void FMRX_PcmPump(void) { }
typedef struct BeepNote { uint16_t hz, ms; } BeepNote_t;
/* fmrx.c's FM radio, never on here: the beeps have the DAC (FMRX_Beep's mix over a station: tests/fmmix_host.c) */
#define FMRX_RX            2u
#define RADIO_KEY_BEEP_HZ  1000u
#define RADIO_KEY_BEEP_MS  40u
static uint32_t s_mode = FMRX_DAC;
static uint8_t  s_vol = 10;
static uint32_t IRQ_Save(void) { return 0; }
static void IRQ_Restore(uint32_t was) { (void)was; }
#define BEEP_SEEN(i) ((void)0)

#include "beep.inc"

#ifndef BEEP_EDGE
#define BEEP_EDGE 0u                     /* an older fmrx.c (--src) */
#endif

/* app.c's key beep, with radio.c's beep() reduced to what it does here: the hook first, every time */
#define APP_FM_ENABLE 1
#define SET_BEEP      0
static struct { uint8_t raw[4]; } gStock = { { 1 } };
static unsigned s_key_beeps;
static bool beep_hook(uint16_t hz, uint16_t ms);
static void RADIO_KeyBeep(void) { s_key_beeps++; (void)beep_hook(1000, 40); }
static void RADIO_Beep(uint16_t hz, uint16_t ms) { (void)beep_hook(hz, ms); }
static void RADIO_TonePoll(void) { }   /* the roger on the air: tests/toneseq_host.c */

#include "keybeep.inc"

/* ------------------------------------------------------------------------------------------- the model */
typedef struct { uint32_t ms; char k; uint16_t a, b, c; } Ev_t;   /* 'B' hz ms | 'T' hz1 hz2 ms | 'K' key | 'W' hz ms
                                                                    * | 'D' ms: a draw in the key's work, a block a ms
                                                                    * | 'P' / 'Q': the phase kept / set again
                                                                    * | 'S' k: END BEEP's sound k as a note list */
#if BEEP_SEQ
static const BeepNote_t EB_BEEP[] = { { 880, 60 } };
static const BeepNote_t EB_TWO[] = { { 1000, 70 }, { 750, 90 } };
static const BeepNote_t EB_CHIRP[] = { { 700, 20 }, { 900, 20 }, { 1100, 20 }, { 1300, 40 } };
static const BeepNote_t *const EB[3] = { EB_BEEP, EB_TWO, EB_CHIRP };
static const uint8_t EB_N[3] = { 1, 2, 4 };
#endif

static uint32_t s_pass = 10;
static uint32_t s_ph;                    /* a phase kept by 'P', set again by 'Q' */

static void reset_all(void)
{
	FMRX_BeepCancel();
	gLcdAfter = lcd_after;               /* as APP_Init */
	s_open = s_beep = false;
	s_head = s_fill = s_n = s_put = 0;
	s_bph = s_bph2 = 0;
	memset(s_out, 0, sizeof s_out);
	FMRX_BeepPrepare();                  /* the ring full of silence, as the radio keeps it */
	s_fill = RING;
	memset(s_ring, 0, sizeof s_ring);
	s_put = 0;
}

static void play(uint32_t n)
{
	while (n-- && s_n < MAXLEN) {
		int16_t v = 0;

		if (s_fill) {
			v = s_ring[s_head];
			s_head = (s_head + 1u) % RING;
			s_fill--;
		}
		s_out[s_n++] = s_amp ? v : 0;
	}
}

/* the calls of ev[] at the start of the pass their time falls in; *stop_at: where in the stream a Tone2 end was
 * asked (the ring's write point then: what is already in the ring plays first) */
static void run(const Ev_t *ev, unsigned n, uint32_t until_ms, uint32_t *stop_at)
{
	unsigned i = 0;

	reset_all();
	for (uint32_t ms = 0; ms < until_ms; ms += s_pass) {
		bool keys = false;

		key_beep_end();                  /* the top of APP_Tick */
		s_key_beeped = false;
		for (; i < n && ev[i].ms <= ms; i++) {
			switch (ev[i].k) {
			case 'B': FMRX_Beep(ev[i].a, ev[i].b); break;
			case 'T':
				if (!ev[i].c && stop_at)
					*stop_at = s_put;
				FMRX_Tone2(ev[i].a, ev[i].b, ev[i].c);
				break;
			case 'K': key_beep(); keys = true; break;
			case 'W': RADIO_Beep(ev[i].a, ev[i].b); keys = true; break;
#if BEEP_SEQ
			case 'S': FMRX_BeepSeq(EB[ev[i].a], EB_N[ev[i].a]); break;
#endif
			case 'P': s_ph = s_bph; break;
			case 'Q': s_bph = s_ph; break;
			case 'D':                    /* the LCD's blocks, the ring playing meanwhile */
				for (unsigned k = 0; k < ev[i].a; k++) {
					if (gLcdAfter)
						gLcdAfter();
					play(MS);
				}
				keys = true;
				break;
			}
		}
		if (keys)
			key_beep_end();              /* after the keys' work, as APP_Tick */
		FMRX_BeepTick((uint16_t)s_pass);
		play(s_pass * MS);
	}
}

static uint32_t max_jump(uint32_t *at)
{
	uint32_t m = 0;

	for (uint32_t i = 1; i < s_n; i++) {
		uint32_t d = (uint32_t)abs(s_out[i] - s_out[i - 1]);
		if (d > m) {
			m = d;
			*at = i;
		}
	}
	return m;
}

/* What a speaker hears as a thump: the largest mean under a 10 ms Hann window, one every ms. The window passes
 * nothing of a steady tone at a multiple of 100 Hz and less than -55 dB of any above 650 Hz. */
#define DC_W (10u * MS)
static double max_dc(uint32_t *at)
{
	static double w[DC_W];
	double m = 0, ws = 0;

	for (uint32_t k = 0; k < DC_W; k++)
		ws += w[k] = 0.5 - 0.5 * cos(2.0 * M_PI * (k + 0.5) / DC_W);
	for (uint32_t i = 0; i + DC_W <= s_n; i += MS) {
		double v = 0;

		for (uint32_t k = 0; k < DC_W; k++)
			v += w[k] * s_out[i + k];
		if (fabs(v / ws) > m) {
			m = fabs(v / ws);
			*at = i + DC_W / 2u;
		}
	}
	return m;
}

/* the steepest step of a 12000 peak sine of hz between two samples, and a little for the straight lines */
static uint32_t slope(uint16_t hz) { return (uint32_t)(12000.0 * 2.0 * sin(M_PI * hz / DAC_RATE)) + 40u; }

static void span(uint32_t *first, uint32_t *last)
{
	*first = *last = 0;
	for (uint32_t i = 0; i < s_n; i++)
		if (s_out[i]) {
			if (!*first)
				*first = i;
			*last = i;
		}
}

#define CHECK(c, ...) do { if (!(c)) { s_fail++; printf("FAIL %s: ", name); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ------------------------------------------------------------------------------------------- the sounds */
typedef struct { const char *name; Ev_t ev[24]; unsigned n; uint16_t top_hz; uint32_t len; bool dc; } Sound_t;
/* len: ms of one beep; dc: the mean under 10 ms checked */

static const Sound_t SOUNDS[] = {
	{ "key beep 1000/40", { { 0, 'B', 1000, 40, 0 } }, 1, 1000, 40, false },
	{ "error 400/120", { { 0, 'B', 400, 120, 0 } }, 1, 400, 120, false },
	{ "END BEEP 880/60", { { 0, 'B', 880, 60, 0 } }, 1, 880, 60, false },
	{ "END BEEP TWO-TONE", { { 0, 'B', 1000, 70, 0 }, { 60, 'B', 750, 90, 0 } }, 2, 1000, 0, false },
	{ "END BEEP CHIRP", { { 0, 'B', 700, 20, 0 }, { 10, 'B', 900, 20, 0 }, { 20, 'B', 1100, 20, 0 },
	                      { 30, 'B', 1300, 40, 0 } }, 4, 1300, 0, false },
#if BEEP_SEQ
	/* as app.c plays them: a note list, its length the notes' own at any pass */
	{ "END BEEP list BEEP", { { 0, 'S', 0, 0, 0 } }, 1, 880, 60, false },
	{ "END BEEP list TWO-TONE", { { 0, 'S', 1, 0, 0 } }, 1, 1000, 160, false },
	{ "END BEEP list CHIRP", { { 0, 'S', 2, 0, 0 } }, 1, 1300, 100, false },
#endif
	{ "a key beep over a key beep", { { 0, 'B', 1000, 40, 0 }, { 20, 'B', 1000, 40, 0 } }, 2, 1000, 0, false },
	{ "roger STOCK local", { { 0, 'T', 1000, 0, 60000 }, { 100, 'T', 850, 0, 60000 }, { 200, 'T', 0, 0, 0 } },
	  3, 1000, 0, false },
	{ "roger CHIRP 1 local", { { 0, 'T', 1760, 0, 60000 }, { 30, 'T', 0, 0, 60000 }, { 60, 'T', 1760, 0, 60000 },
	                           { 90, 'T', 0, 0, 60000 }, { 120, 'T', 1760, 0, 60000 }, { 150, 'T', 0, 0, 0 } },
	  6, 1760, 0, false },
	{ "roger CHIRP 2 local", { { 0, 'T', 911, 0, 60000 }, { 40, 'T', 1800, 0, 60000 }, { 80, 'T', 911, 0, 60000 },
	                           { 120, 'T', 1800, 0, 60000 }, { 160, 'T', 911, 0, 60000 }, { 200, 'T', 0, 0, 0 } },
	  6, 1800, 0, false },
	/* PTT-ID: codes 1 2 3 with silences, the end, then the down code 4 5 and the roger STOCK in the same pass */
	{ "PTT-ID and roger", { { 0, 'T', 697, 1209, 60000 }, { 100, 'T', 0, 0, 60000 }, { 200, 'T', 697, 1336, 60000 },
	                        { 300, 'T', 0, 0, 60000 }, { 400, 'T', 697, 1477, 60000 }, { 500, 'T', 0, 0, 0 },
	                        { 800, 'T', 770, 1209, 60000 }, { 900, 'T', 0, 0, 60000 }, { 1000, 'T', 770, 1336, 60000 },
	                        { 1100, 'T', 0, 0, 0 }, { 1100, 'T', 1000, 0, 60000 }, { 1200, 'T', 850, 0, 60000 },
	                        { 1300, 'T', 0, 0, 0 } }, 13, 1477, 0, true },
	{ "DTMF 1 held", { { 0, 'T', 697, 1209, 60000 }, { 300, 'T', 0, 0, 0 } }, 2, 1209, 0, true },
	{ "1750 burst", { { 0, 'T', 1750, 0, 60000 }, { 500, 'T', 0, 0, 0 } }, 2, 1750, 0, false },
	{ "CW sidetone", { { 0, 'B', 700, 60, 0 }, { 120, 'B', 700, 180, 0 }, { 360, 'B', 700, 60, 0 },
	                   { 480, 'B', 700, 60, 0 } }, 4, 700, 0, false },
	{ "key, then a warning next pass", { { 0, 'K', 0, 0, 0 }, { 20, 'W', 400, 120, 0 } }, 2, 1000, 0, false },
	/* an app's key that draws, then warns: the key beep from the first block, the warning on from it */
	{ "key, a 10 ms draw, then a warning", { { 0, 'K', 0, 0, 0 }, { 0, 'D', 10, 0, 0 }, { 0, 'W', 400, 120, 0 } }, 3,
	  1000, 0, false },
	{ "DTMF, then a key beep", { { 0, 'T', 697, 1209, 60000 }, { 100, 'T', 0, 0, 0 }, { 200, 'B', 1000, 40, 0 } }, 3,
	  1209, 0, true },
};

static void sounds(void)
{
	static const uint32_t PASSES[] = { 2, 10, 20 };

	for (unsigned p = 0; p < 3u; p++) {
		s_pass = PASSES[p];
		for (unsigned i = 0; i < sizeof SOUNDS / sizeof SOUNDS[0]; i++) {
			const Sound_t *s = &SOUNDS[i];
			char name[80];
			uint32_t at = 0, dat = 0, first, last, end = s->ev[s->n - 1].ms + 600u, jump;
			double dc;

			snprintf(name, sizeof name, "%s, %u ms pass", s->name, (unsigned)s_pass);
			run(s->ev, s->n, end, 0);
			jump = max_jump(&at);
			CHECK(jump <= slope(s->top_hz), "a step of %u at %.2f ms (the wave's own steepest: %u)", (unsigned)jump,
			      at / 48.0, (unsigned)slope(s->top_hz));
			/* checked where a pair hands over to one pitch: the notes' own changes and ends leave up to ~200 too
			 * (a 400 Hz note ends within its own cycle), so elsewhere the step and the spur checks hold */
			dc = max_dc(&dat);
			CHECK(dc < 120.0 || !s->dc, "a mean of %.0f at %.2f ms", dc, dat / 48.0);
			span(&first, &last);
			/* the length of one beep: from the first sound to the last, within 4 samples of the length asked (its
			 * first and last samples are on the edge, at 0). Where notes follow on, the main loop's pass sets when
			 * each starts. */
			if (s->len)
				CHECK(last - first + 1u <= s->len * MS && last - first + 5u >= s->len * MS,
				      "%u samples long, not %u", (unsigned)(last - first + 1u), (unsigned)(s->len * MS));
			if (s_pass == 10u)
				printf("%-44s largest step %5u (limit %4u), mean %3.0f\n", name, (unsigned)jump,
				       (unsigned)slope(s->top_hz), dc);
		}
	}
	s_pass = 10;
}

/* a steady tone: what is left after the best sine at its own pitch is taken off, in dB of the tone; and its pitch
 * from the zero crossings */
static void clean(uint16_t hz)
{
	char name[48];
	Ev_t ev[1] = { { 0, 'B', hz, 1500, 0 } };
	const uint32_t from = 200u * MS, n = 1000u * MS;
	double f = (double)beep_step(hz) * DAC_RATE / 4294967296.0, sc = 0, cc = 0, ss = 0, sx = 0, cx = 0, sig, err = 0;
	int32_t peak = 0;
	uint32_t z = 0, z0 = 0, z1 = 0;

	snprintf(name, sizeof name, "%u Hz steady", (unsigned)hz);
	run(ev, 1, 1300, 0);
	for (uint32_t i = from; i < from + n; i++) {
		double w = 2.0 * M_PI * f * i / DAC_RATE, s = sin(w), c = cos(w);
		ss += s * s;
		cc += c * c;
		sc += s * c;
		sx += s * s_out[i];
		cx += c * s_out[i];
		if (abs(s_out[i]) > peak)
			peak = abs(s_out[i]);
	}
	{
		double det = ss * cc - sc * sc, a = (sx * cc - cx * sc) / det, b = (cx * ss - sx * sc) / det;

		for (uint32_t i = from; i < from + n; i++) {
			double w = 2.0 * M_PI * f * i / DAC_RATE, r = s_out[i] - a * sin(w) - b * cos(w);
			err += r * r;
		}
		sig = (a * a + b * b) / 2.0 * n;
	}
	for (uint32_t i = from + 1u; i < from + n; i++)
		if (s_out[i - 1] < 0 && s_out[i] >= 0) {
			if (!z)
				z0 = i;
			z1 = i;
			z++;
		}
	{
		double db = 10.0 * log10(err / sig), pitch = (z - 1u) * (double)DAC_RATE / (z1 - z0);

		CHECK(db < -45.0, "%.1f dBc of everything but the tone", db);
		CHECK(fabs(pitch - hz) < 0.05, "plays %.3f Hz", pitch);
		CHECK(peak >= 11990 && peak <= 12000, "peak %d, not 12000", (int)peak);
		printf("%-44s all but the tone %.1f dBc, pitch %.3f Hz, peak %d\n", name, db, pitch, (int)peak);
	}
}

/* Tone2(0, 0, 0) at any point: the tone is out within BEEP_EDGE samples of where the ring was then */
static void stop_fade(void)
{
	const char *name = "Tone2 end fades within the edge";

	for (uint32_t t = 100; t < 160; t += 10) {
		Ev_t ev[2] = { { 0, 'T', 1750, 0, 60000 }, { t, 'T', 0, 0, 0 } };
		uint32_t stop = 0, first, last, jump, at;

		s_pass = 10;
		run(ev, 2, t + 300u, &stop);
		span(&first, &last);
		jump = max_jump(&at);
		/* the stream runs RING samples behind what goes in: the ring was full of silence at the start */
		CHECK(last < stop + RING + BEEP_EDGE, "sound %u samples after the end", (unsigned)(last - stop - RING));
		CHECK(last + 24u >= stop + RING + BEEP_EDGE, "cut %u samples early", (unsigned)(stop + RING + BEEP_EDGE - last));
		CHECK(jump <= slope(1750), "a step of %u", (unsigned)jump);
		if (t == 100u)
			printf("%-44s out %u samples after the ring's point at the end\n", name, (unsigned)(last + 1u - stop - RING));
	}
}

#if BEEP_SEQ
/* RADIO_BeepSeqStop (a new signal) at every 32-sample block of END BEEP TWO-TONE and CHIRP: out over the edge with
 * no step. Until 2026-12-23 a stop in the last 2 ms of a note that goes on into the next one cut it near full level:
 * a step of 9480 (TWO-TONE) and 6127 (CHIRP). Here the DAC takes one block between the calls, and each run starts
 * at another phase. */
static void seq_stop(void)
{
	for (unsigned l = 1; l < 3u; l++) {
		char name[48];
		uint32_t total = 0, worst = 0, worst_at = 0, late = 0;
		uint16_t top = l == 1u ? 1000 : 1300;    /* the highest pitch of the list */

		for (uint8_t k = 0; k < EB_N[l]; k++)
			total += EB[l][k].ms * MS;
		snprintf(name, sizeof name, "END BEEP %s stopped", l == 1u ? "TWO-TONE" : "CHIRP");
		for (uint32_t stop = 32; stop < total; stop += 32u) {
			uint32_t at = 0, jump, first, last, put;

			reset_all();
			s_bph = stop * 2654435761u;   /* the phase a sound before left: the notes' whole cycles end anywhere */
			FMRX_BeepSeq(EB[l], EB_N[l]);
			while (s_put < stop) {
				play(32);
				FMRX_BeepTick(1);
			}
			put = s_put;
			FMRX_BeepSeq(EB[l], 0);
			for (int i = 0; i < 200 && (s_amp || FMRX_Beeping()); i++) {
				play(32);
				FMRX_BeepTick(1);
			}
			jump = max_jump(&at);
			if (jump > worst) {
				worst = jump;
				worst_at = stop;
			}
			span(&first, &last);
			/* the stream runs RING samples behind what goes in */
			if (last + 1u > put + RING + BEEP_EDGE && last + 1u - put - RING - BEEP_EDGE > late)
				late = last + 1u - put - RING - BEEP_EDGE;
		}
		CHECK(worst <= slope(top), "a step of %u, stopped at sample %u (limit %u)", (unsigned)worst,
		      (unsigned)worst_at, (unsigned)slope(top));
		CHECK(late == 0u, "sound %u samples after the edge", (unsigned)late);
		printf("%-44s largest step %5u (limit %4u) at any block\n", name, (unsigned)worst, (unsigned)slope(top));
	}
}
#endif

/* A key beep after a DTMF heard locally (PTT-ID, a DTMF key in TX with SIDETONE): the key beep alone, sample for
 * sample, started at the same phase ('P' keeps it, 'Q' sets it). Until the review of 2026-12-22 the pair's second
 * pitch stood still and its share faded over the beep's attack: up to 2143 off, a mean of +442 over 4 ms. */
static void after_dtmf(void)
{
	const char *name = "key beep after a DTMF";
	static const Ev_t AFTER[4] = { { 0, 'T', 697, 1209, 60000 }, { 100, 'T', 0, 0, 0 }, { 200, 'P', 0, 0, 0 },
	                               { 200, 'B', 1000, 40, 0 } };
	static const Ev_t ALONE[2] = { { 200, 'Q', 0, 0, 0 }, { 200, 'B', 1000, 40, 0 } };
	static int16_t after[70u * MS];
	const uint32_t from = 200u * MS;
	uint32_t worst = 0;

	run(AFTER, 4, 400, 0);
	memcpy(after, &s_out[from], sizeof after);
	run(ALONE, 2, 400, 0);
	for (uint32_t i = 0; i < 70u * MS; i++)
		if ((uint32_t)abs(after[i] - s_out[from + i]) > worst)
			worst = (uint32_t)abs(after[i] - s_out[from + i]);
	CHECK(worst <= 1u, "%u off the key beep alone", (unsigned)worst);
	printf("%-44s within %u of the key beep alone\n", name, (unsigned)worst);
}

/* the key beep and a warning that the key started: the warning alone */
static void blip(void)
{
	static const struct { const char *name; Ev_t ev[3]; unsigned n; unsigned key_beeps; uint16_t hz; } CASES[] = {
		{ "key then error, one pass", { { 0, 'K', 0, 0, 0 }, { 0, 'W', 400, 120, 0 } }, 2, 0, 400 },
		{ "error then key, one pass", { { 0, 'W', 400, 120, 0 }, { 0, 'K', 0, 0, 0 } }, 2, 0, 400 },
		{ "key then FREQ COPY's 1200", { { 0, 'K', 0, 0, 0 }, { 0, 'W', 1200, 80, 0 } }, 2, 0, 1200 },
		{ "key alone", { { 0, 'K', 0, 0, 0 } }, 1, 1, 1000 },
		{ "key twice, one pass", { { 0, 'K', 0, 0, 0 }, { 0, 'K', 0, 0, 0 } }, 2, 1, 1000 },
		{ "key in an app that draws 30 ms", { { 0, 'K', 0, 0, 0 }, { 0, 'D', 30, 0, 0 } }, 2, 1, 1000 },
	};
	uint32_t alone = 0;

	for (unsigned i = 0; i < sizeof CASES / sizeof CASES[0]; i++) {
		const char *name = CASES[i].name;
		uint32_t first, last, z = 0;

		s_key_beeps = 0;
		run(CASES[i].ev, CASES[i].n, 400, 0);
		span(&first, &last);
		CHECK(s_key_beeps == CASES[i].key_beeps, "%u key beeps, not %u", s_key_beeps, CASES[i].key_beeps);
		if (CASES[i].n == 1u)
			alone = first;
		if (CASES[i].ev[CASES[i].n - 1u].k == 'D')   /* at the first block, not after the draw */
			CHECK(first <= alone + MS, "%.1f ms later than a key beep alone", (first - alone) / 48.0);
		/* the first 10 ms heard: the pitch of the sound that should be heard first */
		for (uint32_t k = first + 1u; k < first + 10u * MS; k++)
			z += s_out[k - 1] < 0 && s_out[k] >= 0;
		CHECK(z * 100u >= CASES[i].hz - 100u && z * 100u <= CASES[i].hz + 100u, "%u Hz in its first 10 ms, not %u",
		      (unsigned)(z * 100u), CASES[i].hz);
		printf("%-44s %u key beep(s), %u Hz first\n", name, s_key_beeps, (unsigned)(z * 100u));
	}
}

int main(void)
{
	sounds();
	clean(1000);
	clean(1800);
	clean(697);
	stop_fade();
#if BEEP_SEQ
	seq_stop();
#endif
	after_dtmf();
	blip();
	printf(s_fail ? "%d FAILED\n" : "beep_sound_host: all passed\n", s_fail);
	return s_fail ? 1 : 0;
}
