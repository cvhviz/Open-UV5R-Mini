// SOUND PINS: the received sound measured by the processor with no wire added (docs/RX-WIRE.md is the wire). The radio chip's audio
// and the processor's own (its DAC: beeps, broadcast FM) are mixed before the volume knob, and the SAR converter's channel 15 can be
// put on the DAC's right output from inside (JieLi's adc_api.h: AD_CH_F_VOUTR; ADA_CON3 bits 24-30, as adc_mux in
// platform/jl_sdk/fm_glue.c). With the DAC on its output holds the pin still; let go of, the received sound comes back onto it.
//   1.0, 1.1 on one radio (2026-12-24): with the DAC closed the pin rests at 0 and the receiver's hiss swings it 0 to 312 of 1023,
//   66 rms, half that 6 dB lower: the received sound, its lower half cut off at 0. The left output, not wired, shows none of it.
// 1.2 looks for a way to let go of it that leaves it resting higher, so that both halves are there: 8 ways, each only bits that
// JieLi's own audio_dac.c turns off and on (its mute of one output, its analog close), put back after each. The DAC itself stays
// open, so Bluetooth may be on (closing the DAC under it restarted a radio: FMRX_BeepOff's note).
//   MENU  the test, about 20 s: each way is read with the audio quiet, with the receiver's hiss and with a 1 kHz tone (2400 samples
//         at 24 000 a second each), on an empty frequency. A key pressed meanwhile beeps through the DAC: that way is tried again.
//   UP, DOWN  the pages: the 8 ways (where the pin rests, the lowest and highest with the hiss, the strength of the hiss and of the
//         tone, rms), the wave of the best one (5 ms of the hiss, 5 of the tone), the DAC's registers as they were
// Receive only: the tone is the radio chip's own, on the speaker, as BK4819_Beep makes it. No pin is made an output or pulled.
// Not part of the firmware.
#define APP_VERSION "1.2"
#include "app/userapp.h"
#include "bsp/ac695n.h"
#include "driver/bk4819.h"
#include "driver/gpio.h"
#include "platform/jl_sdk/bt_le.h"
#include "platform/jl_sdk/fmrx.h"

#define ADC_CON   REG32(0x001E3100u)
#define ADC_RES   REG32(0x001E3104u)
#define ADA_CON3  REG32(0x001E19ECu)      // bits 24-30: the DAC outputs' switches to channel 15 (0x73 = all off)
#define DAA       ((volatile uint32_t *)0x001E19C0u)   // the DAC's analog side, DAA_CON0-3
#define PLL_CON1  REG32(0x001E0044u)      // bit 18, WLA_CON25 bit 19, WLA_CON4 bit 6, P33 4 bit 0: the channel's other sources
#define WLA_CON4  REG32(0x001E1910u)
#define WLA_CON25 REG32(0x001E1964u)
#define MUX(v)    (ADA_CON3 = (ADA_CON3 & ~(0x7Fu << 24)) | (uint32_t)(v) << 24)

enum { WAYS = 8, KINDS = 3, SAMPLES = 2400, BLOCK = 240, WAVE = 124, STEPS = WAYS * KINDS, PAGES = 3 };
enum { QUIET, HISS, TONE };
// what each turns off. DAA_CON1: the right output bits 21 and 25, the left 20 and 24, the middle level given out 22 and 26 (23, 27:
// the fourth). DAA_CON0: bits 1 and 21 on last and 0 on first (audio_dac.c dac_analog_init), 23 the supply
static const struct { uint32_t c1, c0; uint8_t close; } WAY[WAYS] = {
	{ 1u << 25, 0, 0 },
	{ 1u << 21, 0, 0 },
	{ 1u << 25 | 1u << 21, 0, 0 },
	{ 1u << 25 | 1u << 21, 1u << 21 | 1u << 1, 0 },
	{ 1u << 25 | 1u << 21, 1u << 0, 0 },
	{ 0xFFu << 20, 0, 0 },
	{ 0xFFu << 20, 1u << 23 | 1u << 21 | 3u, 1 },                    // dac_analog_close
	{ 0xFFu << 20, 1u << 23 | 1u << 21 | 3u, 2 },                    // the same before its last step
};

static struct { uint16_t rest, lo, hi, hiss, tone; } s_r[WAYS];
static uint16_t s_now[2][WAVE], s_wave[2][WAVE];
static uint8_t  s_step, s_page, s_row, s_best, s_put;                // s_step: 0 not started, 1..STEPS running, STEPS + 1 done
static int32_t  s_top;
static uint32_t s_at, s_freq, s_ada, s_pll, s_w4, s_w25, s_daa[4];
static uint8_t  s_p33;
static bool     s_run, s_tone, s_busy, s_away;

static uint32_t root(uint32_t v)
{
	uint32_t r = 0;

	for (uint32_t b = 1u << 30; b; b >>= 2) {
		if (v >= r + b) {
			v -= r + b;
			r = (r >> 1) + b;
		} else
			r >>= 1;
	}
	return r;
}

static void tone_off(void)
{
	if (!s_tone)
		return;
	s_tone = false;
	BK4819_WriteRegister(0x70, 0);
	BK4819_WriteRegister(0x50, 0x3B20);
}

// the radio chip's 1 kHz on the speaker, as BK4819_Beep: its transmitter's modulation muted, no carrier
static void tone_on(void)
{
	uint16_t af = BK4819_ReadRegister(0x47);

	BK4819_WriteRegister(0x50, 0xBB20);
	BK4819_WriteRegister(0x47, (uint16_t)((af & ~0x0F00u) | BK4819_AF_BEEP << 8));
	BK4819_WriteRegister(0x70, 0x8000u | 96u << 8);
	BK4819_WriteRegister(0x71, 10324);
	BK4819_WriteRegister(0x30, 0x0000);
	BK4819_WriteRegister(0x30, 0x0302);
	s_tone = true;
}

static void let_go(unsigned w)                                       // the order of dac_analog_close
{
	s_away = true;
	if (WAY[w].close) {
		DAA[3] |= 1u << 10;
		DAA[2] |= 1u << 21;
	}
	DAA[0] &= ~(WAY[w].c0 & 3u);
	DAA[1] &= ~WAY[w].c1;
	DAA[0] &= ~WAY[w].c0;
	if (WAY[w].close == 1)
		DAA[3] &= ~(1u << 10);
}

static void take_back(void)                                          // the order of dac_analog_init
{
	if (!s_away)
		return;
	s_away = false;
	DAA[2] = s_daa[2];
	DAA[3] = s_daa[3] | 1u << 10;
	DAA[1] = s_daa[1];
	DAA[0] |= s_daa[0] & ~(1u << 21 | 1u << 1);
	SYSTEM_DelayUs(1000);
	DAA[0] = s_daa[0];
	SYSTEM_DelayUs(1000);
	DAA[3] = s_daa[3];
}

static void begin(void)
{
	(void)FMRX_BeepPrepare();
	for (unsigned i = 0; i < 4u; i++)
		s_daa[i] = DAA[i];
	s_p33 = P33_Read(4);
	s_ada = ADA_CON3;
	s_pll = PLL_CON1;
	s_w4 = WLA_CON4;
	s_w25 = WLA_CON25;
	if (s_p33 & 1u) P33_Write(4, (uint8_t)(s_p33 & ~1u));
	if (s_pll & 1u << 18) PLL_CON1 = s_pll & ~(1u << 18);
	if (s_w4 & 1u << 6) WLA_CON4 = s_w4 & ~(1u << 6);
	if (s_w25 & 1u << 19) WLA_CON25 = s_w25 & ~(1u << 19);
	s_freq = gVfo.freq >= 8750000u && gVfo.freq <= 10800000u ? 14550000u : gVfo.freq;   // not broadcast FM: the other receiver's
	RADIO_ProbeBegin();
	s_run = true;
	uint32_t f = s_freq;
	uint16_t least = 0xFFFF;
	for (unsigned i = 0; i < 8u; i++) {                              // the emptiest of 8, 325 kHz apart: a signal would quiet the hiss
		uint16_t v = RADIO_ProbeRssi(f + i * 32500u, 5000);
		if (v < least) {
			least = v;
			s_freq = f + i * 32500u;
		}
	}
	s_top = -1;
	s_best = 0;
	s_put = 0;
	s_at = gAppsUptimeMs + 300u;
}

static void end(void)
{
	if (!s_run)
		return;
	s_run = false;
	tone_off();
	take_back();
	RADIO_ProbeEnd();
	MUX(s_ada >> 24 & 0x7Fu);
	if (s_pll & 1u << 18) PLL_CON1 |= 1u << 18;
	if (s_w4 & 1u << 6) WLA_CON4 |= 1u << 6;
	if (s_w25 & 1u << 19) WLA_CON25 |= 1u << 19;
	if (s_p33 & 1u) P33_Write(4, s_p33);
}

static void measure(unsigned w, unsigned kind)                       // about 0.1 s
{
	uint32_t step = SYSTEM_TicksPerSec() * 4u / 375u, next = 0, t0, var = 0, sum = 0, a;   // step: 1/256 ticks at 24 000 a second
	int      lo = 1023, hi = 0, rest = 0;

	MUX(0x73u & ~(1u << 1));
	ADC_CON = 0x0F4Au;                                               // channel 15, 4 us a conversion, as driver/wire.c
	ADC_CON |= 0x10u;
	ADC_CON |= 0x40u;
	SYSTEM_DelayUs(1000);
	t0 = SYSTEM_Raw();
	for (unsigned k = 0; k < SAMPLES / BLOCK; k++) {
		int32_t s1 = 0;
		uint32_t s2 = 0;
		for (unsigned j = 0; j < BLOCK; j++) {
			uint32_t g = 0;
			next += step;
			while ((SYSTEM_Raw() - t0) << 8 < next && ++g < 20000u)
				;
			for (g = 0; !(ADC_CON & 0x80u) && ++g < 20000u;)
				;
			int v = (int)(ADC_RES & 0x3FFu);
			ADC_CON |= 0x40u;
			if (!j)
				rest = v;                                            // sums from here, so that they stay small
			s1 += v - rest;
			s2 += (uint32_t)((v - rest) * (v - rest));
			sum += (uint32_t)v;
			if (v < lo) lo = v;
			if (v > hi) hi = v;
			if (!k && j < WAVE && kind != QUIET)
				s_now[kind == TONE][j] = (uint16_t)v;
		}
		a = (uint32_t)(s1 < 0 ? -s1 : s1);
		if (a > 65535u) a = 65535u;
		var += s2 - a * a / BLOCK;
	}
	SYSTEM_WatchdogClear();
	a = (root(var / 24u) + 5u) / 10u;                                // rms, converter steps
	if (kind == QUIET)
		s_r[w].rest = (uint16_t)(sum / SAMPLES);
	else if (kind == HISS) {
		s_r[w].hiss = (uint16_t)a;
		s_r[w].lo = (uint16_t)lo;
		s_r[w].hi = (uint16_t)hi;
	} else
		s_r[w].tone = (uint16_t)a;
}

static void judge(unsigned w)                                        // the best has the most room both ways from where the pin rests
{
	int32_t down = (int32_t)s_r[w].rest - s_r[w].lo, up = (int32_t)s_r[w].hi - s_r[w].rest, v = down < up ? down : up;

	if (s_r[w].lo == 0 || s_r[w].hi >= 1023u || v < 0)
		v = 0;                                                       // cut off
	v = v * 1000 + s_r[w].hiss;
	if (v <= s_top)
		return;
	s_top = v;
	s_best = (uint8_t)w;
	for (unsigned i = 0; i < 2u * WAVE; i++)
		s_wave[0][i] = s_now[0][i];
}

// s_put: 0 take the output back, 1 let go of it, 2 quiet, then the reads
static void work(void)
{
	unsigned w = (s_step - 1u) / KINDS, kind = (s_step - 1u) % KINDS;

	if (gAppsUptimeMs < s_at)
		return;
	if (s_put == 0) {
		tone_off();
		RADIO_ProbeListen(0);
		take_back();
		s_at = gAppsUptimeMs + 300u;
		s_put = 1;
	} else if (s_put == 1) {
		let_go(w);
		s_at = gAppsUptimeMs + 800u;
		s_put = 2;
	} else {
		measure(w, kind);
		if (kind == QUIET) {
			RADIO_ProbeListen(s_freq);
			s_at = gAppsUptimeMs + 500u;
		} else if (kind == HISS) {
			tone_on();
			s_at = gAppsUptimeMs + 300u;
		} else {
			judge(w);
			s_put = 0;
		}
		if (++s_step > STEPS) {
			end();
			s_page = 0;
		}
	}
}

static void enter(void) { APP_HoldSaves(true); }

static void leave(void)
{
	end();
	APP_HoldSaves(false);
}

static AppsResult_t key(KEY_Code_t k)
{
	if (k == KEY_ACT_EXIT)
		return APPS_EXIT;
	if (k == KEY_ACT_MENU && (!s_step || s_step > STEPS)) {
		s_busy = WIRE_On() || RADIO_State() == RADIO_TX;
		if (!s_busy) {
			s_step = 1;
			begin();
		}
	} else if (s_step && s_step <= STEPS) {
		s_step = (uint8_t)((s_step - 1u) / KINDS * KINDS + 1u);      // the key's beep may be in what was read: again
		s_put = 0;
	}
	if (s_step > STEPS && k == KEY_ACT_DOWN)
		s_page = (uint8_t)((s_page + 1u) % PAGES);
	if (s_step > STEPS && k == KEY_ACT_UP)
		s_page = (uint8_t)((s_page + PAGES - 1u) % PAGES);
	s_row = 0;
	return APPS_STAY;
}

static char *right(char *o, unsigned v, unsigned w)                  // v in w characters, at the right
{
	char n[8];
	unsigned l = (unsigned)(PutInt(n, (int)v) - n);

	while (l++ < w)
		*o++ = ' ';
	return Put(o, n);
}

static char *hex(char *o, uint32_t v)
{
	for (int i = 28; i >= 0; i -= 4)
		*o++ = "0123456789ABCDEF"[v >> i & 15u];
	*o = 0;
	return o;
}

static void wave(unsigned y, const uint16_t *v, uint16_t c)          // 32 rows, from the lowest to the highest seen
{
	unsigned lo = 1023, hi = 0, was = 0;

	for (unsigned x = 0; x < WAVE; x++) {
		if (v[x] < lo) lo = v[x];
		if (v[x] > hi) hi = v[x];
	}
	if (hi - lo < 8u)
		hi = lo + 8u;                                                // a still pin is a flat line
	for (unsigned x = 0; x < WAVE; x++) {
		unsigned p = y + 31u - (v[x] - lo) * 31u / (hi - lo), a = x && was < p ? was : p, b = x && was > p ? was : p;
		ST7735S_FillRect((uint8_t)(2u + x), (uint8_t)a, 1, (uint8_t)(b - a + 1u), c);
		was = p;
	}
}

static void row(uint8_t r)
{
	char b[32], *o = b;
	uint16_t c = COLOR_TEXT;

	b[0] = 0;
	if (r == 3)
		ST7735S_FillRect(0, 16 + 11 * 3, LCD_WIDTH, LCD_HEIGHT - 16 - 11 * 3, COLOR_BG);   // the wave leaves nothing between the lines
	if (!s_step) {
		if (r == 0) Put(b, s_busy ? "THE RADIO IS BUSY" : "MENU: START");
		if (r == 2) Put(b, "UNPLUG THE CABLE");
		if (r == 3) Put(b, "ABOUT 20 SECONDS OF");
		if (r == 4) Put(b, "HISS AND TONES");
		if (r == 0) c = s_busy ? COLOR_WARN : COLOR_ACCENT;
	} else if (s_step <= STEPS) {
		if (r == 0) PutInt(Put(PutInt(Put(b, "TESTING "), s_step), " OF "), STEPS);
		c = COLOR_ACCENT;
	} else if (r == 0) {
		bool both = s_top >= 20000;
		o = PutInt(Put(b, both ? "WHOLE WAVE: " : "HALF WAVE: "), s_best + 1);
		while (o < b + 15)
			*o++ = ' ';
		PutInt(Put(PutInt(o, s_page + 1), " OF "), PAGES);
		c = both ? COLOR_RX : COLOR_WARN;
	} else if (s_page == 0u) {
		if (r == 1)
			Put(b, "  REST LOW HIGH  H  T");
		else {
			unsigned w = r - 2u;
			o = PutInt(o, (int)w + 1);
			o = right(o, s_r[w].rest, 5);
			o = right(o, s_r[w].lo, 4);
			o = right(o, s_r[w].hi, 5);
			o = right(o, s_r[w].hiss, 3);
			right(o, s_r[w].tone, 3);
			if (w == s_best)
				c = COLOR_RX;
		}
	} else if (s_page == 1u) {
		if (r == 2) {
			o = PutInt(Put(o, "HISS "), s_r[s_best].lo);
			PutInt(Put(o, " TO "), s_r[s_best].hi);
		}
		if (r == 6) Put(b, "TONE");
	} else if (r >= 2u && r <= 5u) {
		hex(Put(PutInt(Put(o, "CON"), r - 2), "  "), s_daa[r - 2u]);
	} else if (r == 7u)
		Put(b, gBtLe.step ? "BLUETOOTH ON" : "BLUETOOTH OFF");
	Print(r, b, c);
	if (s_step > STEPS && s_page == 1u && r == 9u) {
		wave(16 + 11 * 3, s_wave[0], COLOR_RX);
		wave(16 + 11 * 7, s_wave[1], COLOR_ACCENT);
	}
}

static AppsResult_t tick(bool full)
{
	if (full) {
		Clear("SOUND PINS", "");
		s_row = 0;
	}
	if (s_row < 10)
		row(s_row++);
	else if (s_step && s_step <= STEPS) {
		uint8_t was = s_step;
		work();
		if (s_step > STEPS)
			s_row = 0;
		else if (s_step != was)
			row(0);
	}
	return APPS_STAY;
}

USER_APP_RX("SOUND PINS", enter, key, tick, leave, "MENU  START\nUP DOWN  PAGES\nEXIT  LEAVE\nRECEIVE ONLY");
