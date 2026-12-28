/* Open-UV5R-Mini: what the radio hears, to the phone. See app/audiolink.h. */
#include "app/audiolink.h"
#include "driver/adc.h"
#include "driver/wire.h"
#include "radio/radio.h"
#ifndef APP_FM_ENABLE
#define APP_FM_ENABLE 0
#endif
#if APP_FM_ENABLE
#include "platform/jl_sdk/fmrx.h"
#else                                    /* no DAC code: the wire only */
#define FMRX_OutFree(on) false
#define FMRX_IsOpen()    false
#define FMRX_Playing()   false
#define FMRX_Listen(f)   ((void)0)
#endif

#define FRAME_B (AUDIO_FRAME / 2u)       /* bytes a line */
#define FRAMES 12u                      /* 240 ms at 6 kHz, 180 at 8 */
#define OUT_REST 402                     /* where the output rests of 1023 (fmrx.c out_drive) */
#define RING (FRAMES * FRAME_B)           /* ADPCM bytes */

static volatile uint32_t s_in, s_out;    /* bytes of s_ring; s_in written in the wire's interrupt or the main loop */
static uint8_t  s_ring[RING];
static bool     s_on, s_wire;            /* s_wire: the converter is ours, on the wire or the output */
static bool     s_free;                  /* this radio has no wire: the DAC's output, let go of (FMRX_OutFree) */
static uint8_t  s_half, s_byte;          /* a byte's first sample waiting */
static int16_t  s_pred;
static uint8_t  s_index;
static struct { int16_t pred; uint8_t index; } s_st[FRAMES];   /* the encoder at each frame's start */
static bool     s_fm;                    /* a station's sound comes (FMRX_Listen) */
static bool     s_fast;                  /* 8 kHz */
static int32_t  s_dc;                    /* the wire's rest, taken out */
#define TAPS6 10u                        /* of pairs of samples */
#define TAPS8 14u
static int16_t  s_hist[TAPS8 - 1u + WIRE_BLOCK];   /* the end of the block before, and this one */
static uint8_t  s_from;                  /* 8 kHz: where in it the next one's samples begin */
static uint8_t  s_at, s_slot;            /* the byte of its line and the line of the ring that come next */
static uint16_t s_put;                   /* and where in the ring */
static uint8_t  s_phase;                 /* a mode's 8 kHz to 6: 3 of every 4 */

static const int16_t STEP[89] = {
	7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118,
	130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060,
	1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484,
	7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767,
};

/* One sample to 4 bits (IMA ADPCM) */
static inline __attribute__((always_inline)) uint32_t encode(int32_t v, int32_t *pred, uint32_t *index)
{
	int32_t step = STEP[*index], d = (v > 32767 ? 32767 : v < -32768 ? -32768 : v) - *pred, diff = step >> 3;
	uint32_t c = 0;

	if (d < 0) {
		c = 8;
		d = -d;
	}
	if (d >= step) { c |= 4; d -= step; diff += step; }
	step >>= 1;
	if (d >= step) { c |= 2; d -= step; diff += step; }
	step >>= 1;
	if (d >= step) { c |= 1; diff += step; }
	d = *pred + (c & 8 ? -diff : diff);
	*pred = d > 32767 ? 32767 : d < -32768 ? -32768 : d;
	if (c & 4) {
		*index += 2u * (c & 3u) + 2u;
		if (*index > 88u)
			*index = 88;
	} else if (*index)
		--*index;
	return c;
}

/* Samples (at most 16) into the ring, two a byte. What it goes on from is loaded once for all of them and there is no division: it is
 * called in the wire's interrupt */
static void put(const int32_t *x, uint32_t n)
{
	const int32_t *const end = x + n;
	int32_t pred = s_pred;
	uint32_t index = s_index, half = s_half, c = s_byte, at = s_at, w = s_put, in = 0;

	if (s_in - s_out > RING - 8u)        /* the phone is behind: the oldest goes */
		s_out = s_out + FRAME_B;
	while (x < end) {
		if (!half) {
			if (!at) {                   /* a frame's first: the decoder starts from here */
				s_st[s_slot].pred = (int16_t)pred;
				s_st[s_slot].index = (uint8_t)index;
			}
			c = encode(*x++, &pred, &index);
			half = 1;
			if (x == end)
				break;
		}
		half = 0;
		s_ring[w] = (uint8_t)(c | encode(*x++, &pred, &index) << 4);
		if (++w == RING)
			w = 0;
		if (++at == FRAME_B) {
			at = 0;
			if (++s_slot == FRAMES)
				s_slot = 0;
		}
		in++;
	}
	s_pred = (int16_t)pred;
	s_index = (uint8_t)index;
	s_half = (uint8_t)half;
	s_byte = (uint8_t)c;
	s_at = (uint8_t)at;
	s_put = (uint16_t)w;
	s_in = s_in + in;                    /* last: from here on the main loop may read them */
}

/* what the filter gave, each as large as 4 samples together (about the range of 16 bits) after the shift, without the wire's rest */
static void level(int32_t *y, uint32_t n)
{
	int32_t dc = s_dc;
	const uint32_t half = !(s_free || s_fm);   /* the output swings at most 300 counts either way: twice as loud, put() holds the ends */

	for (uint32_t i = 0; i < n; i++) {
		int32_t v = y[i] >> 12;

		dc += (v - dc) >> 7;             /* slowly */
		y[i] = (v - dc) >> half;
	}
	s_dc = dc;
	put(y, n);
}

/* The wire or the output, 24 kHz, a block of 32 in its interrupt. It lets nothing in while it runs (the output's: driver/wire.c), Bluetooth
 * neither, so it is kept short: 24 taps did the same a little better and took more than twice as long.
 *
 * To 6 kHz: the sums of pairs, 12 kHz, through 10 taps, two on for each. Level to 2.5 kHz (the pairs' own loss is made good), and what
 * is above 4 kHz comes back at least 26 dB weaker; the mean of four, until 1.13, lost 2.5 dB there, and 4 kHz came back 7 dB weaker.
 * To 8 kHz: 14 taps, three on for each. Level to 3.4 kHz (-1.4 dB), and nothing comes back under 2.5 kHz by more than -25 dB.
 * Both are symmetric, least squares; the coefficients of one side's taps add up to 8192, or to 8192 for half of the samples. */
static void tap(const int16_t *x, uint32_t n)
{
	int32_t y[WIRE_BLOCK / 3u + 1u], *o = y;

	(void)n;                             /* always WIRE_BLOCK */
	if (!s_fast) {
		enum { KEEP = TAPS6 - 2u, NEW = WIRE_BLOCK / 2u };
		int16_t *h = s_hist;

		for (unsigned i = 0; i < NEW; i++, x += 2)
			h[KEEP + i] = (int16_t)(x[0] + x[1]);
		for (const int16_t *a = h, *end = h + NEW; a < end; a += 2)
			*o++ = 303 * (a[0] + a[9]) - 217 * (a[1] + a[8]) - 824 * (a[2] + a[7]) + 918 * (a[3] + a[6]) + 3916 * (a[4] + a[5]);
		for (unsigned i = 0; i < KEEP; i++)
			h[i] = h[NEW + i];
	} else {
		enum { KEEP = TAPS8 - 1u };
		int16_t *h = s_hist;
		unsigned from = s_from;

		for (unsigned i = 0; i < WIRE_BLOCK; i++)
			h[KEEP + i] = x[i];
		for (; from < WIRE_BLOCK; from += 3u) {
			const int16_t *a = h + from;
			*o++ = 368 * (a[0] + a[13]) - 122 * (a[1] + a[12]) - 863 * (a[2] + a[11]) - 837 * (a[3] + a[10]) + 745 * (a[4] + a[9])
			      + 3408 * (a[5] + a[8]) + 5493 * (a[6] + a[7]);
		}
		s_from = (uint8_t)(from - WIRE_BLOCK);
		for (unsigned i = 0; i < KEEP; i++)
			h[i] = h[WIRE_BLOCK + i];
	}
	level(y, (uint32_t)(o - y));
}

void AUDIO_Pcm8k(const int16_t *x, uint32_t n)
{
	if (!s_on)
		return;
	for (uint32_t i = 0; i < n; i++)
		if (s_fast || (++s_phase & 3u)) {   /* 3 of 4: 6 kHz (the voice is narrower than 3 kHz) */
			int32_t v = x[i];
			put(&v, 1);
		}
}

/* What came before the first sample, as the filter has it: known, so there is no thump at each opening of the squelch */
static void from_rest(int16_t rest)
{
	for (unsigned i = 0; i < TAPS8 - 1u; i++)
		s_hist[i] = (int16_t)(s_fast ? rest : 2 * rest);   /* 6 kHz: of pairs */
	s_dc = rest * 4;
	s_from = 0;
}

static void wire(bool on)
{
	if (on == s_wire)
		return;
	if (on) {
		from_rest(s_free ? (OUT_REST - 512) * 16 : 0);
		s_wire = s_free ? WIRE_StartOut(tap) : WIRE_Start(tap);
	} else {
		WIRE_Stop();
		s_wire = false;
	}
}

static void station(bool on)
{
	if (on == s_fm)
		return;
	FMRX_Listen(0);
	s_fm = on;
	if (on) {
		from_rest(0);
		FMRX_Listen(tap);
	}
}

/* The wire holds PC6 at about 470 and swings it 285 to 697 at most; without one the pin drifts up (967 on the user's radio,
 * 2026-12-24) or is anywhere near an end */
static bool has_wire(void)
{
	uint16_t v = ADC_Read(11, 16);

	return v >= 200u && v <= 800u;
}

/* ---- HEAR: the same sound for an app (app/audiolink.h, SYS_FEATURE_HEAR) */
static const void *s_hcur, *s_hby;       /* whose code runs now; the app that hears (0: none) */
static HearTap_t volatile s_htap;
static volatile uint32_t s_hcount;
static uint8_t s_hsrc;                   /* HEAR_WIRE or HEAR_OUT */
static volatile bool s_share;            /* Listen takes the same sound while an app hears (AUDIO_Tick) */

static void hear_tap(const int16_t *x, uint32_t n)   /* in the wire's interrupt */
{
	HearTap_t t = s_htap;

	s_hcount += n;
	if (t)
		t(x, n);
	if (s_share)
		tap(x, n);                       /* and to the PC, as WEATHER's sound went (Bandit 1.25) */
}

static void hear_end(void)
{
	if (!s_hby)
		return;
	s_share = false;
	WIRE_Stop();
	s_htap = 0;
	if (s_hsrc == HEAR_OUT)
		FMRX_OutFree(false);             /* the DAC's again: the beeps as before */
	s_hby = 0;
	s_hsrc = 0;
}

uint8_t HEAR_Start(HearTap_t t)
{
	uint8_t src;

	if (!t || !s_hcur || s_hby)
		return 0;                        /* no app's code runs, or one hears already */
	AUDIO_Release();                     /* Listen yields, as to an app that takes the wire */
	if (WIRE_On())
		return 0;                        /* an app's WIRE_Start, or the pins' stream (app/io.c) */
	src = has_wire() ? HEAR_WIRE : APP_FM_ENABLE ? HEAR_OUT : 0;
	if (!src || (src == HEAR_OUT && !FMRX_OutFree(true)))
		return 0;                        /* no DAC code, or the DAC is the FM radio's or an app's sound's */
	s_htap = t;
	s_hcount = 0;
	s_hby = s_hcur;
	s_hsrc = src;
	if (!(src == HEAR_WIRE ? WIRE_Start(hear_tap) : WIRE_StartOut(hear_tap))) {
		hear_end();
		return 0;
	}
	return src;
}

void HEAR_Stop(void)
{
	if (s_hby && s_hby == s_hcur)
		hear_end();
}

uint8_t HEAR_Source(void) { return s_hby && s_hby == s_hcur ? s_hsrc : 0u; }
uint32_t HEAR_Count(void) { return s_hby && s_hby == s_hcur ? s_hcount : 0u; }
void HEAR_Running(const void *app) { s_hcur = app; }
const void *HEAR_Whose(void) { return s_hcur; }
bool HEAR_On(void) { return s_hby != 0; }

void HEAR_Reset(const void *app)
{
	if (app && s_hby == app)
		hear_end();
}

/* every tick: true while an app hears. The output let go of again after a beep took it; the wire stopped under it (an
 * app's own WIRE_Stop) ends it */
static bool hear_tick(void)
{
	if (!s_hby)
		return false;
	if (!WIRE_On()) {
		s_share = false;
		s_htap = 0;
		if (s_hsrc == HEAR_OUT)
			FMRX_OutFree(false);
		s_hby = 0;
		s_hsrc = 0;
		return false;
	}
	if (s_hsrc == HEAR_OUT)
		(void)FMRX_OutFree(true);
	return true;
}

void AUDIO_Release(void)
{
	wire(false);
	station(false);
	if (s_free && !s_hby)                /* an app that hears from the output keeps it */
		FMRX_OutFree(false);
}

void AUDIO_Tick(bool may_wire)
{
	if (hear_tick()) {
		/* an app hears (HEAR): Listen's own wire and station were let go at HEAR_Start, and it takes the app's sound
		 * instead, while it would have listened itself (Bandit 1.25: the sound of WX ALERT, as of WEATHER before) */
		bool share = s_on && may_wire && (RADIO_State() == RADIO_RX_OPEN || RADIO_ProbeListening());

		if (share && !s_share)
			from_rest(s_hsrc == HEAR_OUT ? (OUT_REST - 512) * 16 : 0);
		s_share = share;
		return;
	}
	bool fm = s_on && may_wire && FMRX_Playing(), open = RADIO_State() == RADIO_RX_OPEN || RADIO_ProbeListening();

	if (fm) {                            /* the DAC and the converter are the station's */
		if (!s_fm)
			AUDIO_Release();
		station(true);
		return;
	}
	station(false);
	if (s_free && !FMRX_OutFree(s_on && may_wire && (FMRX_IsOpen() || open)))
		may_wire = false;                /* a sleeping radio's DAC is not opened for a quiet channel */
	wire(s_on && may_wire && open && (s_wire || !WIRE_On()));
}

void AUDIO_Start(void)
{
	if (!s_on)
		AUDIO_StartAt(false);
}

void AUDIO_StartAt(bool fast)
{
	if (s_on && fast == s_fast)
		return;
	if (s_on)
		AUDIO_Stop();
	s_fast = fast;
	s_in = s_out = 0;
	s_put = 0;
	s_half = s_at = s_slot = 0;
	s_pred = 0;
	s_index = 0;
	s_free = APP_FM_ENABLE && (s_hby ? s_hsrc == HEAR_OUT : !WIRE_On() && !has_wire());   /* an app's HEAR has the converter */
	s_on = true;
	RADIO_TailTrace(true);
}

void AUDIO_Stop(void)
{
	AUDIO_Release();
	s_on = false;
	RADIO_TailTrace(false);
}

bool AUDIO_On(void) { return s_on; }
bool AUDIO_Fast(void) { return s_on && s_fast; }
unsigned AUDIO_Waits(void) { return s_on ? (s_in - s_out) / FRAME_B : 0u; }
bool AUDIO_FromOut(void) { return s_on && s_free; }

bool AUDIO_Line(char *out)
{
	uint32_t at = s_out;

	if (!s_on || (s_in - at) < FRAME_B)
		return false;
	*out++ = s_fast ? '&' : '%';
	*out++ = "0123456789ABCDEF"[at / FRAME_B & 15u];   /* the frame's own number: one that was dropped (put) is missed at the other end */
	{
		uint16_t f = (uint16_t)(at / FRAME_B % FRAMES);
		uint32_t v = (uint16_t)s_st[f].pred | (uint32_t)s_st[f].index << 16;
		for (unsigned j = 0; j < 4u; j++, v >>= 6)
			*out++ = (char)('0' + (v & 63u));
	}
	for (unsigned k = 0; k < FRAME_B; k += 3u) {   /* 3 bytes, 4 characters */
		uint32_t v = s_ring[(at + k) % RING] | (uint32_t)s_ring[(at + k + 1u) % RING] << 8 | (uint32_t)s_ring[(at + k + 2u) % RING] << 16;
		for (unsigned j = 0; j < 4u; j++, v >>= 6)
			*out++ = (char)('0' + (v & 63u));
	}
	*out = 0;
	if (s_out == at)                         /* else put() was behind meanwhile and has let this one go */
		s_out = at + FRAME_B;
	return true;
}
