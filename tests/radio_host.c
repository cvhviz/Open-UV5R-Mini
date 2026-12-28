/* PC test of radio/radio.c with stand-in drivers (tests/radio_host.py builds it twice: transmit off and on).
 * Checks the transmit guard (amateur bands only, never airband or AM, never with RADIO_ENABLE_TX 0), the band switch
 * outputs, and the squelch opening and closing on the RSSI. */
#include <stdio.h>
#include <string.h>
#include "radio/radio.h"
#include "app/battery.h"
#include "store/calib.h"
#include "store/channels.h"
#include "radio/dualwatch.h"
#include "radio/dtmfseq.h"
#include "radio/scan.h"
#include "radio/vox.h"
#include "variant.h"
#include "radio/tones.h"
#include "radio/txlock.h"
#include "board.h"
#include "driver/bk4819.h"
#include "driver/io.h"

/* REG_13 as the init leaves it: NRF V0.27's, NRFB stock V0.04's */
#ifdef KIND_NRFB
#define AGC13 0x03DE
#else
#define AGC13 0x03BE
#endif

bool test_pins[128];
static uint16_t rssi = 100, reg33, reg30, reg36;
static int amp, led_rx, led_tx;
static BK4819_AF_t af;

static uint16_t regs[128] = { [0x3D] = 0x2AAB, [0x73] = 0x4691, [0x7E] = 0x302E, [0x13] = AGC13 };
static int gain_writes;
static unsigned reg_writes, beeps, cw_polls, beep_hook_calls;
void APP_ContactPoll(void) { cw_polls++; }   /* radio.c's weak call, during the CW waits */
static bool cw_beep(uint16_t hz, uint16_t ms) { (void)hz; (void)ms; beep_hook_calls++; return true; }
static int rssi_reads;                    /* so many more readings of rssi, then rssi_then; 0 = rssi for good */
static uint16_t rssi_then;
uint16_t BK4819_GetRSSI(void)
{
	if (rssi_reads && !--rssi_reads)
		rssi = rssi_then;
	return rssi;
}
uint16_t BK4819_GetVoiceLevel(void) { return 0; }
static uint16_t reg78;
/* the chip's squelch as REG_0C bit 1: opens at REG_78's high byte, closes below its low byte */
static bool chip_sq;
static bool noise;                       /* loud, but the chip's squelch hears no signal */
static int sq_reads;                     /* times the squelch bit was read from the chip */
/* the noise (REG_65) and the chip's squelch held open whatever the level: the end of a station whose RSSI says nothing */
static uint8_t noise_now;
static bool chip_open, chip_shut;
uint8_t BK4819_GetNoise(void) { return noise_now; }
static uint8_t glitch_now;
uint8_t BK4819_GetGlitch(void) { return glitch_now; }
uint8_t BK4819_NoiseClose(void) { return 0x29; }
uint8_t BK4819_NoiseOpen(void) { return 0x28; }
uint8_t BK4819_GlitchClose(void) { return 0x15; }
static uint16_t gate_reg[3] = { 0x2928, 0xA015, 0x5C10 };   /* REG_4F, 4D and 4E: the noise and glitch limits, as the driver writes them */
static unsigned gate_writes;
bool BK4819_SquelchGate(uint8_t noise_open, uint8_t noise_close, uint8_t glitch_open, uint8_t glitch_close)
{
	const uint16_t v[3] = { (uint16_t)(0x2928u + (noise_close << 8) + noise_open), (uint16_t)(0xA015u + glitch_close), (uint16_t)(0x5C10u + glitch_open) };

	gate_writes += memcmp(v, gate_reg, sizeof v) != 0;
	memcpy(gate_reg, v, sizeof v);
	return true;
}
bool BK4819_SquelchOpen(void)
{
	if (chip_open || chip_shut)
		return chip_open;
	sq_reads++;
	if (noise)
		return chip_sq = false;
	if (chip_sq ? rssi < (reg78 & 0xFFu) : rssi >= (reg78 >> 8))
		chip_sq = !chip_sq;
	return chip_sq;
}
static bool pll_off;                     /* REG_0C bit 9 low: the synthesizer missed its lock */
static int  cal_n;                       /* receive calibrations: REG_30 to 0xBFF1, or BK4819_RxOn */
void BK4819_WriteRegister(uint8_t r, uint16_t v) { if (r == 0x78) reg78 = v; cal_n += r == 0x30 && v == 0xBFF1; gain_writes += r == 0x13; reg_writes++; regs[r & 127] = v; }
void EXTFLASH_Read(uint32_t addr, uint8_t *buf, uint32_t len) { (void)addr; while (len--) *buf++ = 0xFF; }
int EXTFLASH_Erase4K(uint32_t addr) { (void)addr; return -1; }
int EXTFLASH_Program(uint32_t addr, const uint8_t *buf, uint32_t len) { (void)addr; (void)buf; (void)len; return -1; }
uint32_t tuned_freq;
void BK4819_SetFrequency(uint32_t f) { tuned_freq = f; }
static bool narrow_filter;
void BK4819_SetFilterBandwidth(bool n) { narrow_filter = n; }
void BK4819_SetVolume(uint8_t v) { (void)v; }
void BK4819_SetGpio(uint8_t m, bool on) { reg33 = (uint16_t)(on ? (reg33 | m) : (reg33 & ~m)); }
void BK4819_SetPa(uint8_t bias, uint8_t gain) { reg36 = bias ? (uint16_t)(bias << 8 | gain) : 0x7F; }
static uint16_t css_tenths, css_heard_mask;
static uint32_t css_word;
static int css_mode;     /* 0 off, 1 CTCSS, 2 DCS N, 3 DCS I */
void BK4819_SetCtcss(uint16_t t, uint8_t l) { (void)l; css_mode = 1; css_tenths = t; }
void BK4819_SetDcs(uint32_t w, bool inv, uint8_t l) { (void)l; css_mode = inv ? 3 : 2; css_word = w; }
void BK4819_CssOff(void) { css_mode = 0; regs[0x51] = 0; }
/* the sub-audio scan's result (RADIO_ToneSeen): a CTCSS in 0.1 Hz, else none */
static uint32_t css_scan_tenths;
BK4819_Tone_t BK4819_CssScanRead(uint32_t *v)
{
	*v = css_scan_tenths;
	return css_scan_tenths && regs[0x51] == 0x0300 ? BK4819_TONE_CTCSS : BK4819_TONE_OFF;   /* only while it scans */
}
static int css_scan_starts;
void BK4819_CssScanStart(void) { regs[0x51] = 0x0300; css_scan_starts++; }
static int dtmf_on, dtmf_code = -1;
void BK4819_DtmfRxOn(void) { dtmf_on = 1; }
void BK4819_DtmfRxOff(void) { dtmf_on = 0; }
int BK4819_DtmfTake(void) { int c = dtmf_code; dtmf_code = -1; return c; }
bool BK4819_CssHeard(BK4819_Tone_t k) { return (css_heard_mask >> k) & 1u; }
/* REG_0C in receive, as radio.c reads it once a step: the squelch bit and the sub-audio bits from the stand-ins above */
static uint16_t rx_0c(void)
{
	return (uint16_t)((BK4819_SquelchOpen() ? BK4819_REG0C_SQUELCH : 0u) | (BK4819_CssHeard(BK4819_TONE_CTCSS) ? 0x0400u : 0u)
	                  | (BK4819_CssHeard(BK4819_TONE_DCS_N) ? 0x4000u : 0u) | (BK4819_CssHeard(BK4819_TONE_DCS_I) ? 0x8000u : 0u));
}
bool BK4819_CssIn(uint16_t r, BK4819_Tone_t k)
{
	return k == BK4819_TONE_CTCSS ? (r & 0x0400u) != 0 : k == BK4819_TONE_DCS_N ? (r & 0x4000u) != 0
	       : k == BK4819_TONE_DCS_I ? (r & 0x8000u) != 0 : true;
}
static int rx_on, rx_retune, rx_retune_off;
void BK4819_RxOn(void) { reg30 = 0xBFF1; cal_n++; rx_on++; }
void BK4819_RxRetune(void) { rx_retune++; rx_retune_off += reg30 != 0xBFF1; reg30 = 0xBFF1; cal_n++; }
void BK4819_Sleep(void) { reg30 = 0; }
void SYSTEM_DelayUs(uint32_t us) { (void)us; }
/* the wake's wait (RADIO_Apply, RADIO_StartTx): how long, what REG_37 was then, and receive calibrations before it */
static uint32_t wait_us;
static uint16_t wait_r37;
static int wait_cal;
void SYSTEM_WaitUs(uint32_t us) { wait_us = us; wait_r37 = regs[0x37]; wait_cal = cal_n; }
uint16_t BK4819_ReadRegister(uint8_t r)
{
	if (r == BK4819_REG_33) return reg33;
	if (r == BK4819_REG_36) return reg36;
	if (r == BK4819_REG_0C)
		return (uint16_t)(regs[r] | rx_0c() | (!pll_off ? 1u << 9 : 0));   /* the PLL locks, unless told not to */
	return r == 0x63 ? 0 : regs[r & 127];
}
void BK4819_TxOn(void) { reg30 = 0xC1FE; }
void BK4819_TxPrepare(bool pulse_cal)
{
	BK4819_WriteRegister(BK4819_REG_52, 0x028F);
	BK4819_WriteRegister(BK4819_REG_30, pulse_cal ? BK4819_REG30_TX_PLL_ON : BK4819_REG30_TX_ON & ~BK4819_REG30_PA_GAIN);
}
void BK4819_TxMute(bool on) { BK4819_WriteRegister(BK4819_REG_50, on ? 0xBB20 : 0x3B20); }
static uint8_t mic_gain = 0xFF;
void BK4819_SetMicGain(uint8_t g) { mic_gain = g; }
static int tx_mon;
/* the BK4819's own monitor of a sent tone is off with its audio muted, REG_30 left (a roger's end keeps the mic out) */
void BK4819_SetAF(BK4819_AF_t a) { af = a; if (a == BK4819_AF_MUTE) tx_mon = 0; }
/* tones sent while transmitting: the pairs written, in order; tx_gain: faded in (BK4819_TxToneFade), heard.
 * fade_bad: a fade with another word than stock's gains, or the same way twice. */
static int fade_bad;
#define CHECK_FADE(c) do { if (!(c)) fade_bad++; } while (0)
static int tx_tones_on, tx_log_n, tx_gain, tx_fades;
static uint16_t tx_w1, tx_w2, tx_log[8][2];
static uint32_t delay_ms;
uint16_t BK4819_ToneWord(uint16_t hz) { return (uint16_t)(((uint32_t)hz * 1032444u + 50000u) / 100000u); }
void BK4819_TxTonesOn(bool dual) { tx_tones_on = dual ? 2 : 1; tx_gain = 1; }
uint16_t BK4819_TxTonesQuiet(bool dual) { tx_tones_on = dual ? 2 : 1; tx_gain = 0; return dual ? 0xE0E0u : 0xBC00u; }
void BK4819_TxToneFade(uint16_t w, bool up)
{
	CHECK_FADE(w == (tx_tones_on == 2 ? 0xE0E0u : 0xBC00u) && tx_gain == !up);
	tx_gain = up;
	tx_fades++;
}
void BK4819_TxTonePair(uint16_t a, uint16_t b)
{
	tx_w1 = a; tx_w2 = b;
	if (tx_log_n < 8) { tx_log[tx_log_n][0] = a; tx_log[tx_log_n][1] = b; tx_log_n++; }
}
void BK4819_TxTonesOff(void) { tx_tones_on = 0; tx_w1 = tx_w2 = 0; tx_gain = 0; }
void BK4819_TxMonitor(bool on) { tx_mon = on; reg30 = on ? 0xC3FA : 0xC1FE; }
void BK4819_TxToneMode(bool on) { reg30 = on ? 0xC3FA : 0xC1FE; }
/* the MCU's DAC for a sent tone heard locally (app.c's FMRX_Tone2): the last call, and whether it may play */
static int dac_ok, dac_n;
static uint16_t dac_hz1, dac_hz2, dac_ms;
static bool dac_tone(uint16_t a, uint16_t b, uint16_t ms)
{
	if (!dac_ok)
		return false;
	dac_hz1 = a; dac_hz2 = b; dac_ms = ms; dac_n++;
	return true;
}
void SYSTEM_DelayMs(uint32_t ms) { delay_ms += ms; }
static uint32_t raw_clock, raw_step = 50u;
static uint32_t raw_jump_at, raw_jump_by;
static bool     clock_frozen;
static uint32_t tps = 375000u;
uint32_t SYSTEM_Raw(void)
{
	if (!clock_frozen) {
		raw_clock += raw_step;
		if (raw_jump_by && raw_clock >= raw_jump_at) {
			raw_clock += raw_jump_by;
			raw_jump_by = 0;
		}
	}
	return raw_clock;
}
uint32_t SYSTEM_TicksPerSec(void) { return tps; }
static uint32_t ms_clock;
uint32_t SYSTEM_Ms(void) { return ms_clock; }
void SYSTEM_WatchdogClear(void) {}
static int tail_mode = -1;     /* -1 none, 0 55 Hz, 1 DCS */
void BK4819_TailTone(bool dcs, uint8_t level) { (void)level; tail_mode = dcs; }
void BK4819_Beep(uint16_t hz) { if (hz) { reg30 = 0x0302; beeps++; } }
void BK4819_BeepLevel(bool up) { (void)up; }
void IO_Init(void) {}
void IO_Amp(uint8_t who, bool on) { (void)who; amp = on; }
void IO_LedRx(bool on) { led_rx = on; }
void IO_LedTx(bool on) { led_tx = on; }

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

static void at(uint32_t f) { gVfo.freq = f; RADIO_Apply(); }
static uint32_t rxband_f, rxband_n;
void BK4819_RxBand(uint32_t f) { rxband_f = f; rxband_n++; }
static void ticks(int n) { while (n--) RADIO_Tick(); }
/* ms of the clock going by with RADIO_TonePoll in every one, as the main loop's 2 ms passes and the LCD's blocks call it */
static void tone_ms(uint32_t ms) { while (ms--) { ms_clock++; RADIO_TonePoll(); } }
/* one slow tick as app.c's loop gives it: n steps owed at once, only the last one reads the chip */
static void slow(int n) { while (--n > 0) RADIO_TickLate(); RADIO_Tick(); }

/* A made-up calibration with the shape of a real one (no radio's own data is kept in the repo). */
static uint8_t cal[CALIB_LEN];
static void make_cal(void)
{
	memset(cal, 0xFF, sizeof cal);
	for (int i = 0; i < 16; i++) {
		cal[0x000 + i] = 0xD2; cal[0x010 + i] = 0xD7; cal[0x020 + i] = 0x82; cal[0x030 + i] = 0;   /* High */
		cal[0x080 + i] = 0x96; cal[0x090 + i] = 0x95; cal[0x0A0 + i] = 0x96; cal[0x0B0 + i] = 0;   /* Low */
		cal[0x040 + i] = 0x91; cal[0x050 + i] = 0x82; cal[0x060 + i] = 0x64; cal[0x070 + i] = 0;   /* level 2 */
		cal[0x0E0 + i] = (uint8_t)(0x13 + i);   /* UHF squelch offsets */
		cal[0x0F0 + i] = (uint8_t)i;            /* VHF */
		cal[0x100 + i] = 0x1E;
		cal[0x110 + i] = 0x1E;
	}
	for (int l = 0; l < 10; l++) {
		cal[0xC0 + l] = l ? (uint8_t)(0x63 + 3 * l) : 0;   /* a table that separates the levels, as most radios' do */
		cal[0xD0 + l] = l ? (uint8_t)(0x62 + 3 * l) : 0;
	}
}

/* The lock watch (rx_lock_tick) on a radio that starts on a frequency that does not lock: REG_0C bit 9 has not yet
 * read locked in receive. Its state lasts until power-off, so each case is a run of its own (tests/radio_host.py):
 * "blind" = the bit never reads locked, "blind2" = it does after two tunings. Before 2026-12-20 the first tuning out
 * of tries switched the watch off for good and said nothing. */
static int blind(bool seen_later)
{
	RADIO_Init();
	gVfo.squelch = 3;
	rssi = 60;
	pll_off = true;
	for (int n = 0; n < 2; n++) {
		at(14552000u + (uint32_t)n * 2500u);
		cal_n = 0;
		ticks(100);
#ifdef KIND_NRFB
		CHECK(cal_n == 6 && RADIO_RxUnlocked(), "blind: tuning %d, never seen locked: six tries, then said (%d, %d)",
		      n + 1, cal_n, RADIO_RxUnlocked());
		ticks(100);
		CHECK(cal_n == 6 && RADIO_RxUnlocked(), "blind: no more tries on that tuning (%d)", cal_n);
		/* a key beep's end and RADIO_Apply on the same frequency start the tries again but are not new tunings:
		 * counted as such, two key presses on the deaf start channel switched the watch off, saying nothing */
		for (int k = 0; n == 0 && k < 6; k++) {
			cal_n = 0;
			if (k & 1)
				RADIO_Apply();
			else
				RADIO_Beep(1000, 40);
			ticks(100);
			/* 7: the calibration of the beep's end or of the retune, and the six tries */
			CHECK(cal_n == 7 && RADIO_RxUnlocked(), "blind: the same frequency again (%s %d): tried and still said (%d, %d)",
			      k & 1 ? "apply" : "beep", k / 2 + 1, cal_n, RADIO_RxUnlocked());
		}
		/* SCOPE VIEW's burst ends in RADIO_ProbeBack: one calibration to come back, and no new round of tries on the
		 * frequency the watch gave up on (2026-12-20; a round after every burst would say RX UNLOCKED again each time) */
		if (n == 1) {
			RADIO_ProbeBegin();
			(void)RADIO_ProbeRssi(14600000u, 100);
			cal_n = 0;
			RADIO_ProbeBack();
			CHECK(!RADIO_Probing() && RADIO_RxUnlocked(), "blind: back from a burst, still said");
			ticks(100);
			CHECK(cal_n == 1 && RADIO_RxUnlocked(), "blind: back from a burst: one calibration, no tries (%d)", cal_n);
		}
#else
		CHECK(cal_n == 0 && !RADIO_RxUnlocked(), "blind: not looked at on NRF (%d)", cal_n);
#endif
	}
	if (seen_later) {                        /* the bit works after all: the watch stays on for good */
		pll_off = false;
		at(14560000u);
		ticks(10);
		CHECK(!RADIO_RxUnlocked(), "blind2: locked, nothing said");
		pll_off = true;
		for (int n = 0; n < 4; n++) {
			at(14570000u + (uint32_t)n * 2500u);
			cal_n = 0;
			ticks(100);
#ifdef KIND_NRFB
			CHECK(cal_n == 6 && RADIO_RxUnlocked(), "blind2: once seen locked, tuning %d out of tries is said (%d, %d)",
			      n + 1, cal_n, RADIO_RxUnlocked());
#else
			CHECK(cal_n == 0 && !RADIO_RxUnlocked(), "blind2: not looked at on NRF (%d)", cal_n);
#endif
		}
	} else {
		at(14560000u);
		cal_n = 0;
		ticks(100);
#ifdef KIND_NRFB
		CHECK(cal_n == 6 && !RADIO_RxUnlocked(), "blind: the third tuning out of tries: the bit says nothing, no note (%d, %d)",
		      cal_n, RADIO_RxUnlocked());
		at(14570000u);
		cal_n = 0;
		ticks(100);
		CHECK(cal_n == 0 && !RADIO_RxUnlocked(), "blind: and the radio is left alone from then on (%d)", cal_n);
		pll_off = false;
		at(14580000u);
		cal_n = 0;
		ticks(100);
		CHECK(cal_n == 0 && !RADIO_RxUnlocked() && RADIO_RxRelocks() == 0, "blind: also when the bit reads locked later");
#else
		CHECK(cal_n == 0 && !RADIO_RxUnlocked(), "blind: not looked at on NRF (%d)", cal_n);
#endif
	}
	printf(fails ? "radio_host (TX %d, %s): %d FAILED\n" : "radio_host (TX %d, %s): all passed\n", RADIO_ENABLE_TX,
	       seen_later ? "blind2" : "blind", fails);
	return fails != 0;
}

int main(int argc, char **argv)
{
	if (argc > 1)
		return blind(!strcmp(argv[1], "blind2"));
	RADIO_Init();

	/* band switch outputs on receive */
	at(14552000u);
	CHECK(test_pins[PIN_RX_FRONT] && !(reg33 & BK4819_GPIO_RX_UHF), "VHF receive front end");
	CHECK(rxband_n && rxband_f == 14552000u, "the receive set-up sets REG_4F for the band (%u calls, %u)", rxband_n,
	      rxband_f);
	at(44600000u);
	CHECK(!test_pins[PIN_RX_FRONT] && (reg33 & BK4819_GPIO_RX_UHF), "UHF receive front end");
	CHECK(rxband_f == 44600000u, "and again for UHF (%u)", rxband_f);
	CHECK(!(reg33 & (BK4819_GPIO_TX_VHF | BK4819_GPIO_TX_UHF)), "no TX path on receive");

	/* squelch: closed on noise, opens on a strong signal, closes again */
	gVfo.squelch = 3;
	at(14552000u);
	rssi = 60;
	ticks(20);
	CHECK(RADIO_State() == RADIO_RX && !amp && af == BK4819_AF_MUTE, "closed on noise");
	rssi = 200;
	ticks(5);
	CHECK(RADIO_State() == RADIO_RX_OPEN && amp && led_rx && af == BK4819_AF_FM, "opens on signal");
	rssi = 60;
	ticks(30);
	CHECK(RADIO_State() == RADIO_RX && !amp, "closes again");

	/* the tone heard with no receive tone set: the scan from the opening until read twice, then off again */
	css_scan_tenths = 1000u;
	rssi = 200;
	ticks(5);
	CHECK(RADIO_State() == RADIO_RX_OPEN && regs[0x51] == 0x0300 && !RADIO_ToneSeen(), "looking for a tone (%04X)", regs[0x51]);
	ticks(30);
	CHECK(RADIO_ToneSeen() == TONE_FromCtcss(1000u) && regs[0x51] == 0, "100.0 Hz seen, the sub-audio off again (%u)",
	      RADIO_ToneSeen());
	rssi = 60;
	ticks(30);
	CHECK(RADIO_State() == RADIO_RX && !RADIO_ToneSeen(), "gone with the signal");
	css_scan_tenths = 0;
	rssi = 200;
	ticks(320);
	CHECK(RADIO_State() == RADIO_RX_OPEN && regs[0x51] == 0 && !RADIO_ToneSeen(), "none heard: given up after 3 s");
	rssi = 60;
	ticks(30);
	gRadioToneLook = false;
	rssi = 200;
	ticks(10);
	CHECK(RADIO_State() == RADIO_RX_OPEN && regs[0x51] == 0, "TONE SEEN off: no look");
	gRadioToneLook = true;
	rssi = 60;
	ticks(30);

	/* the tone scan (RADIO_Tscan*, the app's TONE SCAN): waits for a signal 50 ms, the chip scan started afresh on it,
	 * the tone kept once read 3 ticks running; the signal gone, it waits again; TONE SEEN's look keeps off it */
	css_scan_tenths = 0;                     /* a signal with no tone (yet) */
	css_scan_starts = 0;
	RADIO_TscanBegin();
	ticks(50);
	CHECK(RADIO_TscanState() == RADIO_TSCAN_WAIT && regs[0x51] == 0 && !css_scan_starts, "tone scan, no signal: waits, chip scan off");
	rssi = 200;
	ticks(12);                               /* the squelch opens in about 5, then 5 more */
	CHECK(RADIO_TscanState() == RADIO_TSCAN_LISTEN && css_scan_starts == 1, "a signal: the chip scan started (%d)", css_scan_starts);
	ticks(400);                              /* no tone: it keeps listening, TONE SEEN's look does not end it */
	CHECK(RADIO_TscanState() == RADIO_TSCAN_LISTEN && regs[0x51] == 0x0300, "no tone for 4 s: still listening (%04X)", regs[0x51]);
	rssi = 60;
	ticks(30);
	CHECK(RADIO_TscanState() == RADIO_TSCAN_WAIT, "the signal gone: waiting again");
	css_scan_tenths = 885u;
	rssi = 200;
	ticks(20);
	CHECK(RADIO_TscanState() == RADIO_TSCAN_FOUND && RADIO_TscanTone() == TONE_FromCtcss(885u) && css_scan_starts == 2,
	      "the next signal: restarted (%d), 88.5 found", css_scan_starts);
	RADIO_TscanEnd();
	CHECK(RADIO_TscanState() == RADIO_TSCAN_OFF && regs[0x51] == 0 && !RADIO_TscanTone(), "ended: the sub-audio as the VFO has it");
	css_scan_tenths = 0;
	rssi = 60;
	ticks(30);
	/* sleep mode (app.c sleep_tick): the receiver asleep hears nothing; RADIO_Apply wakes it */
	rssi = 200;
	RADIO_RxSleep();
	ticks(10);
	CHECK(RADIO_RxAsleep() && reg30 == 0 && RADIO_State() == RADIO_RX && !amp && !RADIO_Carrier(),
	      "asleep: receiver off, hears nothing");
	regs[0x37] = 0x1D00;                 /* what the real BK4819_Sleep leaves */
	wait_us = 0;
	{
		const int cal = cal_n;

		at(14552000u);
		CHECK(wait_us == 1000u && wait_r37 == gVariant.reg37 && wait_cal == cal && cal_n == cal + 1,
		      "waking: REG_37 first (%04X), 1 ms (%u us), then the calibration", wait_r37, (unsigned)wait_us);
		wait_us = 0;
		at(14552000u);
		CHECK(wait_us == 0, "tuned while awake: no wait");
	}
	ticks(3);
	CHECK(RADIO_State() == RADIO_RX && !RADIO_Carrier(), "just awake: the squelch isn't believed yet");
	ticks(6);
	CHECK(!RADIO_RxAsleep() && reg30 == 0xBFF1 && RADIO_State() == RADIO_RX_OPEN, "awake again, opens on signal");
	rssi = 60;
	ticks(30);
	/* parked (broadcast FM in the VFO, app.c): asleep, and RADIO_Apply, monitor, squelch 0 and TX leave it so */
	RADIO_Park(true);
	rssi = 200;
	at(10070000u);
	RADIO_Monitor(true);
	ticks(10);
	CHECK(RADIO_Parked() && RADIO_RxAsleep() && reg30 == 0 && !amp && af == BK4819_AF_MUTE && gVfo.freq == 10070000u,
	      "parked: retune and monitor keep the BK4819 asleep and muted");
	CHECK(!RADIO_StartTx() && RADIO_TxRefusal() && RADIO_State() != RADIO_TX, "parked: no transmit");
	RADIO_Monitor(false);
	RADIO_Park(false);
	at(14552000u);
	ticks(9);
	CHECK(!RADIO_Parked() && !RADIO_RxAsleep() && reg30 == 0xBFF1 && RADIO_State() == RADIO_RX_OPEN,
	      "unparked: awake on the VFO, opens on signal");
	rssi = 60;
	ticks(30);
	/* spectrum probe (app/spectrum.c): audio off and the squelch idle while the receiver is moved and read; the
	 * end tunes back to the VFO and the squelch works again */
	RADIO_ProbeBegin();
	rssi = 200;
	{
		uint16_t r = RADIO_ProbeRssi(43950000u, 100);
		ticks(10);
		CHECK(r == 200 && !amp && RADIO_State() == RADIO_RX && reg30 == 0xBFF1, "probe reads RSSI, stays muted");
		CHECK(test_pins[PIN_RX_FRONT] == 0 && (reg33 & BK4819_GPIO_RX_UHF), "probe sets the UHF front end");
	}
	RADIO_ProbeEnd();
	ticks(5);
	CHECK(RADIO_State() == RADIO_RX_OPEN && amp && test_pins[PIN_RX_FRONT], "after the probe: back on the VFO, open");
	rssi = 60;
	ticks(30);
	/* SCOPE VIEW's burst (app.c spec_tick): RADIO_ProbeBack puts the frequency alone back, with one calibration and
	 * no other register written, and the squelch opens as after RADIO_ProbeEnd */
	RADIO_ProbeBegin();
	(void)RADIO_ProbeRssi(43950000u, 100);
	{
		int cal0 = cal_n;
		unsigned w0 = reg_writes;
		RADIO_ProbeBack();
		CHECK(!RADIO_Probing() && cal_n == cal0 + 1 && reg_writes == w0 && tuned_freq == gVfo.freq && test_pins[PIN_RX_FRONT]
		      && RADIO_State() == RADIO_RX,
		      "back from a burst: the VFO's front end and frequency, one calibration, nothing else written (%d, %u)",
		      cal_n - cal0, reg_writes - w0);
	}
	rssi = 200;
	ticks(5);
	CHECK(RADIO_State() == RADIO_RX_OPEN && amp, "and a signal opens it");
	rssi = 60;
	ticks(30);
	/* The fast scan's level look (RADIO_ProbeHit) and its noise average (scan audit 2026-12-21: L2, INT-2, M2,
	 * FREQ-5). Hits stay out of the average, each band has its own, and a scan's start clears them. */
	{
		unsigned o, n, hits;
		uint32_t f0 = gVfo.freq;
		uint8_t sq0 = gVfo.squelch;
#define LOOK(f, lv) (gVfo.freq = (f), rssi = (uint16_t)(lv), RADIO_ProbeHit())
		gVfo.squelch = 3;
		at(14552000u);
		o = reg78 >> 8;
		RADIO_ProbeBegin();
		RADIO_ProbeFresh();
		for (n = 0; n < 10; n++)
			(void)LOOK(14500000u + n * 1250u, o - 28u);
		for (n = 0, hits = 0; n < 4; n++)                /* four busy channels in a row */
			hits += LOOK(14520000u + n * 1250u, o + 72u);
		CHECK(hits == 4 && RADIO_ProbeSure(), "look: strong signals are hits, and far over the open level");
		CHECK(LOOK(14530000u, o + 8u), "look: a signal 4 dB over the open level right after four busy channels is a hit");
		CHECK(!RADIO_ProbeSure(), "look: and it is not far over the open level");
		CHECK(LOOK(14530000u, o + 23u) && !RADIO_ProbeSure() && LOOK(14530000u, o + 24u) && RADIO_ProbeSure(),
		      "look: far over starts 12 dB over the open level");
		for (n = 0, hits = 0; n < 60; n++)               /* most of the list busy at a modest level */
			hits += LOOK(14540000u + n * 1250u, o + 4u);
		CHECK(hits == 60, "look: channels busy at a modest level stay hits lap after lap (%u of 60)", hits);
		CHECK(!LOOK(14500000u, o - 28u) && !LOOK(14500000u, o - 5u), "look: the noise, and a level more than 2 dB under the open level, are no hits");
		/* a band where the noise stands over the open level (issue 23): the hits there are left with no carrier
		 * (RADIO_ProbeMiss), a few of them teach the average, and the other band's average is not moved by it */
		for (n = 0; n < 40 && LOOK(44600000u + n * 1250u, o + 14u); n++)
			RADIO_ProbeMiss();
		CHECK(n > 0 && n < 12, "look: noise over the open level is learned from hits the squelch did not take (%u)", n);
		CHECK(!LOOK(44650000u, o + 14u) && LOOK(44650000u, o + 14u + 9u), "look: there a hit must stand out of that noise");
		CHECK(LOOK(14530000u, o + 4u), "look: the other band keeps its own noise (a weak VHF signal after noisy UHF is a hit)");
		RADIO_ProbeFresh();
		CHECK(LOOK(44650000u, o + 14u), "look: a scan's start forgets the noise");
		/* one strong reading the squelch did not take (a spur, static) moves the average by a step, not by its level */
		gVfo.squelch = 1;
		at(14552000u);
		o = reg78 >> 8;
		RADIO_ProbeBegin();
		RADIO_ProbeFresh();
		for (n = 0; n < 10; n++)
			(void)LOOK(14500000u + n * 1250u, o - 6u);
		CHECK(LOOK(14520000u, o + 100u), "look: a spike is a hit");
		RADIO_ProbeMiss();
		CHECK(LOOK(14521250u, o + 6u), "look: after a spike left as noise, a signal 6 dB over the noise is still a hit");
		RADIO_ProbeMiss();
		RADIO_ProbeMiss();                               /* a second call for the same look counts nothing */
		CHECK(LOOK(14522500u, o + 6u), "look: and so after that one");
		/* the open level 15 dB under the band's noise (issue 23, low squelch on noisy VHF): every look reads "far over
		 * the open level". Those looks are hits as ever, but they are sure hits (the whole 300 ms) only until the
		 * average has walked up to them; a signal that stands out of that noise is sure again (scan review) */
		RADIO_ProbeFresh();
		for (n = 0, hits = 0; n < 60; n++) {
			if (!LOOK(14500000u + n * 1250u, o + 30u + n % 3u))
				break;
			if (!RADIO_ProbeSure())
				break;
			hits++;
			RADIO_ProbeMiss();
		}
		CHECK(hits > 0 && hits < 30 && n < 60, "look: noise far over the open level stops being a sure hit once it is learned (%u looks)", hits);
		for (n = 0, hits = 0; n < 40; n++) {
			hits += LOOK(14500000u + n * 1250u, o + 30u + n % 3u) && RADIO_ProbeSure() && n >= 10u;
			RADIO_ProbeMiss();
		}
		CHECK(!hits, "look: and after the last of its spread it stays so (%u sure of 30)", hits);
		CHECK(LOOK(14520000u, o + 42u) && !RADIO_ProbeSure(), "look: a hit under 12 dB over that noise is not a sure one");
		CHECK(LOOK(14520000u, o + 60u) && RADIO_ProbeSure(), "look: a signal 12 dB over that noise is a sure hit");
		/* the same noise on every frequency, 39 dB over the open level (2026-12-22): learned after four looks, and then
		 * no hit at all; a signal 4 dB over it is one, and when the noise goes, weak signals are hits again soon */
		RADIO_ProbeFresh();
		for (n = 0, hits = 0; n < 60; n++)
			if (LOOK(14500000u + n * 1250u, o + 78u - n % 5u)) {
				hits++;
				RADIO_ProbeMiss();
			}
		CHECK(hits == 4, "look: flat strong noise is learned after four looks (%u hits of 60)", hits);
		CHECK(LOOK(14520000u, o + 88u), "look: a signal over the flat noise is a hit");
		/* a jump of the noise, gone by the second or the third reading (a look reads twice, then twice more) */
		for (n = 3; n <= 4; n++) {
			rssi_reads = (int)n;
			rssi_then = (uint16_t)(o + 76u);
			CHECK(!LOOK(14520000u, o + 100u), "look: a jump of loud noise gone at reading %u is no hit", n);
			rssi_reads = 0;
		}
		CHECK(LOOK(14520000u, o + 88u), "look: and a signal after them is still a hit");
		for (n = 0; n < 60; n++)
			(void)LOOK(14500000u + n * 1250u, o - 20u);
		CHECK(LOOK(14520000u, o + 2u), "look: with the noise gone, a weak signal is a hit again");
		/* signals the receiver opened on (no RADIO_ProbeMiss) never teach it, nor do hits with quiet between them */
		RADIO_ProbeFresh();
		for (n = 0, hits = 0; n < 40; n++)
			hits += LOOK(14500000u + n * 1250u, o + 60u);
		CHECK(hits == 40, "look: a list of strong signals stays hits (%u of 40)", hits);
		RADIO_ProbeFresh();
		for (n = 0, hits = 0; n < 40; n++) {
			(void)LOOK(14500000u, o - 20u);
			hits += LOOK(14510000u, o + 60u);
			RADIO_ProbeMiss();
		}
		CHECK(hits == 40, "look: a strong spur between quiet channels teaches nothing (%u of 40)", hits);
		/* a sure hit's level after the full tune (RADIO_ProbeStill): gone = it was a crack of static */
		RADIO_ProbeEnd();
		rssi = (uint16_t)(o - 10u);
		ticks(6);
		CHECK(!RADIO_ProbeStill(), "look: tuned in full, a level under the open level is no signal any more");
		rssi = (uint16_t)o;
		ticks(1);
		CHECK(RADIO_ProbeStill(), "look: and one at the open level still is");
		RADIO_TickLate();
		CHECK(RADIO_ProbeStill(), "look: a tick that did not read the chip gives nothing up");
		rssi = 60;
		ticks(30);
		/* squelch 0: the chip gets squelch 1's thresholds, so its squelch bit (RADIO_Carrier) still means a signal */
		{
			uint16_t one = reg78;
			gVfo.squelch = 0;
			at(14552000u);
			CHECK(reg78 == one && one >> 8, "squelch 0: REG_78 holds squelch 1's thresholds (%04X, %04X)", reg78, one);
			CHECK(RADIO_State() == RADIO_RX_OPEN && !RADIO_Carrier(), "squelch 0: open, and noise is no carrier");
			ticks(3);
			CHECK(!RADIO_Carrier(), "squelch 0: still none after the chip was read");
			rssi = (uint16_t)(one >> 8);
			ticks(1);
			CHECK(RADIO_Carrier(), "squelch 0: a signal at squelch 1's open level is a carrier");
			rssi = 60;
			ticks(30);
			gVfo.squelch = 1;
			at(14552000u);
			RADIO_ProbeBegin();
		}
#undef LOOK
		RADIO_ProbeEnd();
		gVfo.squelch = sq0;
		at(f0);
		rssi = 60;
		ticks(30);
	}
	gVfo.squelch = 0;
	at(14552000u);
	CHECK(RADIO_State() == RADIO_RX_OPEN && amp, "squelch 0 is open");
	{
		const uint16_t r31 = regs[0x31], r42 = regs[0x42], r2a = regs[0x2A], r2b = regs[0x2B];

		at(12000000u);
		ticks(2);
		if (gVariantRf.air_stock)            /* NRFB: stock V0.05's airband registers, REG_47 at FM */
			CHECK(af == BK4819_AF_FM && (regs[0x31] & 1u) && regs[0x42] == 0x6F5C && regs[0x2A] == 0x7434 &&
			      regs[0x2B] == 0x0500, "airband is AM, stock NRFB's way");
		else
			CHECK(af == BK4819_AF_AM && regs[0x31] == r31 && regs[0x2B] == r2b, "airband is AM");
		at(14552000u);
		ticks(2);
		CHECK(af == BK4819_AF_FM && regs[0x31] == r31 && regs[0x42] == r42 && regs[0x2A] == r2a && regs[0x2B] == r2b,
		      "back on FM: the four registers as before");
		at(12000000u);
		ticks(2);
	}
	gVfo.squelch = 3;

	/* tones: the stock encoding, the DCS word, tone squelch */
	{
		char b[8];
		CHECK(TONE_Golay(023) == 0x763813u, "D023 word %06lX", (unsigned long)TONE_Golay(023));
		CHECK(TONE_Kind(1) == TONE_DCS_N && TONE_DcsCode(1) == 023, "index 1 = D023N");
		CHECK(TONE_Kind(106) == TONE_DCS_I && TONE_DcsCode(106) == 023, "index 106 = D023I");
		CHECK(TONE_DcsCode(94) == 0645, "index 94 = D645");
		CHECK(!strcmp(TONE_Format(b, 106), "D023I") && !strcmp(TONE_Format(b, 885), "88.5")
		      && !strcmp(TONE_Format(b, 0xFFFF), "OFF"), "formats");
		CHECK(TONE_Kind(0xFFFF) == TONE_NONE && TONE_Kind(300) == TONE_NONE && TONE_Normalise(250) == 0, "none");
		CHECK(TONE_Step(0, 1) == 630 && TONE_Step(630, -1) == 0 && TONE_Step(2541, 1) == 1
		      && TONE_Step(105, 1) == 106 && TONE_Step(210, 1) == 0 && TONE_Step(0, -1) == 210, "tone steps");
		for (unsigned i = 0; i < TONE_DCS_COUNT; i++) {
			uint32_t w = TONE_Golay(TONE_DcsCodes[i]), r = w & 0xFFFu;   /* data in bits 0-11, check bits 12-22 */
			uint32_t v = r << 11 | (w >> 12);                               /* as a polynomial: data * x^11 + check */
			for (int bit = 22; bit >= 11; bit--)
				if (v & (1u << bit))
					v ^= 0xC75u << (bit - 11);
			if (v) {
				CHECK(0, "DCS %03o word not a code word", TONE_DcsCodes[i]);
				break;
			}
		}

		/* tone scan lookups */
		{
			uint32_t w = TONE_Golay(023), r = w;
			for (int i = 0; i < 5; i++)
				r = (r << 1 & 0x7FFFFFu) | (r >> 22 & 1u);
			CHECK(TONE_FromCtcss(886) == 885 && TONE_FromCtcss(894) == 885 && TONE_FromCtcss(900) == 0
			      && TONE_FromCtcss(630) == 630 && TONE_FromCtcss(500) == 0, "nearest CTCSS within 0.9 Hz");
			CHECK(TONE_FromDcsWord(w) == 1 && TONE_FromDcsWord(r) == 1, "D023 word, and rotated");
			/* inverted D023 is normal D047 rotated (a known DCS alias): normal codes are checked first, as stock */
			CHECK(TONE_DcsCode(TONE_FromDcsWord(r ^ 0x7FFFFFu)) == 047 && TONE_Kind(TONE_FromDcsWord(r ^ 0x7FFFFFu)) == TONE_DCS_N,
			      "inverted D023 found as D047N (%u)", TONE_FromDcsWord(r ^ 0x7FFFFFu));
			CHECK(TONE_FromDcsWord(0x123456) == 0 || TONE_Kind(TONE_FromDcsWord(0x123456)) != TONE_NONE, "junk");
			int miss = 0;
			for (unsigned i = 0; i < TONE_DCS_COUNT; i++)
				if (TONE_DcsCode(TONE_FromDcsWord(TONE_Golay(TONE_DcsCodes[i]))) == 0)
					miss++;
			CHECK(!miss, "every code's word found: %d missed", miss);
		}

		gVfo.squelch = 3;
		gVfo.rx_tone = 885;
		at(14552000u);
		CHECK(css_mode == 1 && css_tenths == 885, "CTCSS set for receive");
		rssi = 200;
		css_heard_mask = 0;
		ticks(10);
		CHECK(RADIO_State() == RADIO_RX && !amp, "carrier without the tone: stays shut");
		{	/* RADIO_Carrier between two steps of RADIO_Tick: the step's own read of REG_0C, the chip not asked again
			 * (app.c asks several times a tick); never what was read before a retune */
			int n = sq_reads;
			CHECK(RADIO_Carrier() && RADIO_Carrier() && sq_reads == n, "the carrier is answered from the step's read (%d more)",
			      sq_reads - n);
			rssi = 60;
			ticks(1);
			CHECK(sq_reads == n + 1 && !RADIO_Carrier() && sq_reads == n + 1, "gone at the next step, one read for it (%d)",
			      sq_reads - n);
			rssi = 200;
			ticks(1);
			CHECK(RADIO_Carrier(), "and back at the one after");
			rssi = 60;
			at(14552000u);
			n = sq_reads;
			CHECK(!RADIO_Carrier() && sq_reads == n + 1, "tuned again: the chip is asked, not the read from before (%d)",
			      sq_reads - n);
			RADIO_Beep(1000, 50);
			rssi = 200;
			ticks(2);
			n = sq_reads;
			CHECK(RADIO_Carrier() && sq_reads == n + 1, "while a beep plays no step reads: the chip is asked (%d)", sq_reads - n);
			ticks(10);                       /* the beep over */
			CHECK(RADIO_State() == RADIO_RX && !amp, "and as before: the carrier without its tone");
		}
		css_heard_mask = 1u << BK4819_TONE_CTCSS;
		ticks(5);
		CHECK(RADIO_State() == RADIO_RX_OPEN && amp, "tone heard: opens");
		css_heard_mask = 0;
		ticks(10);
		CHECK(RADIO_State() == RADIO_RX_OPEN, "short drop-out: still open");
		ticks(15);
		CHECK(RADIO_State() == RADIO_RX && !amp, "tone gone: shuts");
		gVfo.rx_tone = 106;
		at(14552000u);
		CHECK(css_mode == 3 && css_word == 0x763813u, "DCS 023 inverted set");
		css_heard_mask = 1u << BK4819_TONE_DCS_N;
		ticks(10);
		CHECK(RADIO_State() == RADIO_RX, "normal DCS heard, inverted wanted: shut");
		css_heard_mask = 1u << BK4819_TONE_DCS_I;
		ticks(5);
		CHECK(RADIO_State() == RADIO_RX_OPEN, "inverted DCS heard: open");
		gVfo.rx_tone = 0;
		at(14552000u);
		CHECK(css_mode == 0, "no tone: sub-audio off");
		rssi = 60;
		css_heard_mask = 0;
		ticks(30);
	}

	/* no calibration: never transmit */
	at(14552000u);
	CHECK(!RADIO_StartTx() && reg36 == 0x7F, "no TX without calibration");

	/* calibration: PA bias, squelch thresholds */
	make_cal();
	{                                        /* the receive level, REG_48: the calibrated AF gain, wide or narrow, as stock */
		uint8_t w = cal[0x213], n = cal[0x214];

		cal[0x213] = 0x2A;
		cal[0x214] = 0x3C;
		CALIB_Set(cal);
		gVfo.narrow = false;
		at(14552000u);
		CHECK(regs[0x48] == 0xB2AF, "wide: REG_48 from 0xF213 (%04X)", regs[0x48]);
		gVfo.narrow = true;
		at(14553000u);
		CHECK(regs[0x48] == 0xB3CF, "narrow: REG_48 from 0xF214 (%04X)", regs[0x48]);
		gVfo.narrow = false;
		cal[0x213] = w;
		cal[0x214] = n;
	}
	CALIB_Set(cal);
	CHECK(CALIB_PaBias(14552000u, POWER_LOW) == 0x95 && CALIB_PaBias(14552000u, POWER_HIGH) == 0xD7, "VHF PA rows");
	CHECK(CALIB_PaBias(44600000u, POWER_LOW) == 0x96 && CALIB_PaBias(44600000u, POWER_HIGH) == 0xD2, "UHF PA rows");
	CHECK(CALIB_PaBias(35500000u, POWER_HIGH) == 0, "350 MHz band uncalibrated");
	CHECK(CALIB_PaGain(POWER_LOW) == 0xD7 && CALIB_PaGain(POWER_HIGH) == 0xFF, "gain bytes");
	{
		uint8_t o, c;
		CALIB_Squelch(14552000u, 3, &o, &c);    /* VHF offset index (145 - 130) / 5 = 3 */
		CHECK(o == 0x6C - 3 && c == 0x6B - 3, "VHF squelch 3: %u %u", o, c);
		CALIB_Squelch(44600000u, 1, &o, &c);    /* UHF offset index 4 */
		CHECK(o == 0x66 - 0x17 && c == 0x65 - 0x17, "UHF squelch 1: %u %u", o, c);
		/* airband: the level set, less the first VHF offset, close = open - 3 (stock took level 9 whatever was set) */
		CALIB_Squelch(12000000u, 1, &o, &c);
		CHECK(o == cal[0xC1] - cal[0xF0] && c == o - 3 && o < 0x7E, "airband squelch 1: %u %u", o, c);
		CALIB_Squelch(12000000u, 9, &o, &c);
		CHECK(o == 0x7E && c == 0x7E - 3, "airband squelch 9, as stock: %u %u", o, c);
		CALIB_Squelch(18500000u, 1, &o, &c);    /* 180-199 MHz: the first VHF offset (0), not the indexed one (9) */
		CHECK(o == cal[0xC1] - cal[0xF0] && c == o - 3, "185 MHz squelch: %u %u", o, c);
		CALIB_Squelch(19500000u, 5, &o, &c);
		CHECK(o == cal[0xC5] - cal[0xF0] && c == o - 3, "195 MHz squelch: %u %u", o, c);
		{   /* the crystal trim, 0xF216 (RE-NOTES): vectors from the stock routine, in 10 Hz units */
			static const uint32_t F[3] = { 14500000u, 43500000u, 52000000u };
			static const struct { uint8_t i; uint32_t out[3]; } V[] = {
				{ 0,  { 14499942u, 43499826u, 51999792u } }, { 7,  { 14499993u, 43499979u, 51999974u } },
				{ 8,  { 14500000u, 43500000u, 52000000u } }, { 9,  { 14500007u, 43500021u, 52000026u } },
				{ 12, { 14500029u, 43500087u, 52000104u } }, { 16, { 14500058u, 43500174u, 52000208u } },
				{ 17, { 14500000u, 43500000u, 52000000u } }, { 255, { 14500000u, 43500000u, 52000000u } },
			};
			uint8_t t[CALIB_LEN];
			memcpy(t, cal, sizeof t);
			for (unsigned v = 0; v < sizeof V / sizeof V[0]; v++) {
				t[0x216] = V[v].i;
				CALIB_Set(t);
				for (int k = 0; k < 3; k++)
					CHECK(CALIB_TrimFreq(F[k]) == V[v].out[k], "trim %u at %u: %u", V[v].i, F[k], CALIB_TrimFreq(F[k]));
			}
			t[0x216] = 9;
			CALIB_Set(t);
			CHECK(CALIB_TrimFreq(14500000u) - 14500000u == 7 && CALIB_TrimFreq(43500000u) - 43500000u == 21,
			      "F216 = 9 moves 145 MHz by 70 Hz and 435 MHz by 210 Hz");
			t[0] = 0xFF;                        /* not calibrated at all: no trim, whatever 0xF216 holds */
			CALIB_Set(t);
			CHECK(CALIB_TrimFreq(43500000u) == 43500000u, "no trim without calibration");
			CALIB_Set(cal);
		}
		{   /* a calibration that steps one count a level, as the radio read on 2026-12-05 does (RE-NOTES) */
			uint8_t ramp[CALIB_LEN];
			memcpy(ramp, cal, sizeof ramp);
			for (int l = 0; l < 10; l++) {
				ramp[0xC0 + l] = l ? (uint8_t)(0x69 + l) : 0;
				ramp[0xD0 + l] = l ? (uint8_t)(0x68 + l) : 0;
			}
			CALIB_Set(ramp);
			CALIB_Squelch(16240000u, 1, &o, &c);
			CHECK(o == 76 && c == 70, "a one-count table: level 1 at the noise floor: %u %u", o, c);
			CALIB_Squelch(16240000u, 9, &o, &c);
			CHECK(o == 156 && c == 150, "and level 9 at -82 dBm: %u %u", o, c);
			CALIB_Squelch(16240000u, 0, &o, &c);
			CHECK(o == 0 && c == 0, "squelch 0 stays open: %u %u", o, c);
			CALIB_Set(cal);
		}
		gVfo.squelch = 3;
		at(14552000u);
		CHECK(reg78 == (uint16_t)((0x6C - 3) << 8 | (0x6B - 3)), "REG_78 written: %04X", reg78);
		rssi = 0x6C - 3;
		ticks(4);
		CHECK(RADIO_State() == RADIO_RX_OPEN, "opens at the calibrated level");
		rssi = 0x6B - 4;
		ticks(20);
		CHECK(RADIO_State() == RADIO_RX, "closes below the calibrated close level");

		/* the squelch tail: the audio goes at once, the squelch 150 ms later */
		rssi = 180;
		ticks(10);
		CHECK(RADIO_State() == RADIO_RX_OPEN && af == BK4819_AF_FM, "a strong signal is heard");
		rssi = 20;
		ticks(3);
		CHECK(RADIO_State() == RADIO_RX_OPEN && af == BK4819_AF_MUTE, "signal gone: muted within 30 ms");
		rssi = 180;
		ticks(1);
		CHECK(af == BK4819_AF_FM, "back before the squelch closed: heard again");
		rssi = 20;
		ticks(15);
		CHECK(RADIO_State() == RADIO_RX && af == BK4819_AF_MUTE, "then the squelch closes");

		/* a slow tick (the menu drawn after a key): the steps it owes are one reading of the chip, not 3 or 25 */
		rssi = 180;
		ticks(10);
		rssi = 20;                           /* the squelch bit closed and the level low, for that one instant */
		slow(5);
		CHECK(RADIO_State() == RADIO_RX_OPEN && af == BK4819_AF_FM, "a 50 ms tick on one closed reading: still heard");
		rssi = 180;
		ticks(2);
		rssi = 20;
		slow(25);
		CHECK(RADIO_State() == RADIO_RX_OPEN && af == BK4819_AF_FM && amp && led_rx,
		      "a 250 ms tick on one closed reading: the squelch stays open");
		rssi = 180;
		ticks(2);
		RADIO_MuteRx(100);                   /* the lengths still keep real time over a slow tick */
		slow(5);
		CHECK(af == BK4819_AF_MUTE, "a mute of 100 ms is still on 50 ms later");
		slow(5);
		CHECK(af == BK4819_AF_FM, "and over after one more tick of 50 ms");
		{
			unsigned b = beeps;
			bool (*hook)(uint16_t, uint16_t) = gRadioBeepHook;

			gRadioBeepHook = 0;              /* the DAC not free: only the BK4819 could play a beep */
			RADIO_KeyBeep();
			CHECK(beeps == b && !RADIO_Beeping() && af == BK4819_AF_FM, "a key beep on the chip: not over a station heard");
			RADIO_Beep(400, 120);
			CHECK(beeps == b + 1u && RADIO_Beeping(), "a warning beep still plays over it");
			slow(12);
			CHECK(!RADIO_Beeping(), "and is 120 ms long over a slow tick");
			ticks(5);
			CHECK(RADIO_State() == RADIO_RX_OPEN && af == BK4819_AF_FM, "the station is heard again after it");
			gRadioBeepHook = cw_beep;
			beep_hook_calls = 0;
			RADIO_KeyBeep();
			CHECK(beep_hook_calls == 1 && beeps == b + 1u, "the key beep on the DAC plays over a station");
			gRadioBeepHook = 0;
			rssi = 20;
			ticks(20);
			RADIO_KeyBeep();
			CHECK(beeps == b + 2u && RADIO_Beeping(), "with nothing received the chip plays the key beep as before");
			slow(4);
			CHECK(!RADIO_Beeping(), "40 ms long");
			gRadioBeepHook = hook;
		}
		rssi = 180;
		ticks(10);
		rssi = (uint16_t)(reg78 & 0xFFu);    /* a dip: under the open level, the chip's squelch still open */
		ticks(3);
		CHECK(af == BK4819_AF_FM, "a dip under the open level is not cut");
		rssi = 180;
		ticks(60);
		CHECK(RADIO_State() == RADIO_RX_OPEN && af == BK4819_AF_FM, "and a signal back is heard again");
		rssi = (uint16_t)(reg78 & 0xFFu);    /* a loss that lasts: the level stays down, the chip's squelch still open */
		ticks(9);
		CHECK(af == BK4819_AF_FM, "nine ticks under the open level are still a dip");
		ticks(2);
		CHECK(af == BK4819_AF_MUTE && RADIO_State() == RADIO_RX_OPEN,
		      "a loss that lasts mutes the audio while the chip's squelch is open");
		rssi = 180;
		ticks(1);
		CHECK(af == BK4819_AF_FM, "a signal back above the level is heard again");
		ticks(20);
		rssi = 110;                          /* far weaker and staying, but above the squelch: still a signal */
		ticks(70);
		CHECK(RADIO_State() == RADIO_RX_OPEN && af == BK4819_AF_FM, "a signal that stays weaker is heard after 600 ms");
		rssi = (uint16_t)(reg78 >> 8);        /* at the open level: the chip opens */
		ticks(5);
		rssi = (uint16_t)((reg78 >> 8) - 1);  /* a radio's RSSI read sat under that level with a strong signal (2026-12-05) */
		ticks(30);
		CHECK(RADIO_State() == RADIO_RX_OPEN && af == BK4819_AF_FM,
		      "a steady signal a step under the open level is heard (the two are not one scale)");
		rssi = 20;
		ticks(20);

		/* the noise decides when the level does not (2026-12-24, a radio close by): RSSI stays where it was */
		noise_now = 66;
		ticks(100);                          /* what it is with no station */
		rssi = 230;
		noise_now = 12;
		ticks(60);
		CHECK(RADIO_State() == RADIO_RX_OPEN && af == BK4819_AF_FM, "a strong station, quiet");
		RADIO_TailTrace(true);
		ticks(48);
		noise_now = 64;
		chip_open = true;
		ticks(3);
		CHECK(af == BK4819_AF_FM, "its noise for 30 ms is a dip");
		ticks(1);
		CHECK(af == BK4819_AF_MUTE && RADIO_State() == RADIO_RX_OPEN, "for 40 ms with the chip open: muted, whatever RSSI says");
		noise_now = 12;
		ticks(1);
		CHECK(af == BK4819_AF_FM, "the station back: heard at once");
		noise_now = 64;
		ticks(7);
		CHECK(af == BK4819_AF_FM, "it fades: now 70 ms are a dip");
		noise_now = 12;
		ticks(260);
		chip_open = false;
		chip_shut = true;
		ticks(10);
		CHECK(af == BK4819_AF_FM, "the chip shut, but the level there and no noise: heard");
		noise_now = 64;
		ticks(3);
		CHECK(af == BK4819_AF_MUTE && RADIO_State() == RADIO_RX_OPEN, "and noise for 30 ms: muted");
		ticks(2);
		CHECK(RADIO_State() == RADIO_RX, "the state closes 150 ms after the chip, as ever");
		{
			const TailTrace_t *t = RADIO_TailWaits();
			unsigned cut = 0, loud = 0;

			CHECK(t && t->what == TAIL_CLOSED && t->n == TAIL_READINGS && t->set[0] == reg78, "the readings before the closing wait");
			for (unsigned i = 0; t && i < t->n; i++) {
				cut += t->r[i][2] >> 7;
				loud += (t->r[i][1] & 0x7Fu) == 64u;
			}
			CHECK(cut == 3 && loud == 5, "with the noise and the cut in them: %u %u", loud, cut);
			RADIO_TailSent();
			CHECK(!RADIO_TailWaits(), "sent once");
		}
		ticks(505);
		CHECK(RADIO_TailWaits() && RADIO_TailWaits()->what == TAIL_QUIET && RADIO_TailWaits()->n == TAIL_READINGS, "a quiet second after 5 s");
		RADIO_TailTrace(false);
		CHECK(!RADIO_TailWaits(), "not asked for: none");
		chip_shut = false;
		CHECK(gate_reg[0] == 0x2D2A && gate_reg[1] == 0xA020 && gate_reg[2] == 0x5C16, "squelch 3 opens under noise 42, glitch 22, closes over 45, 32: %04X %04X %04X", gate_reg[0], gate_reg[1], gate_reg[2]);
		ticks(20);
		CHECK(RADIO_State() == RADIO_RX && !RADIO_Carrier(), "the chip open on noise of 64: not believed");
		gVfo.squelch = 1;
		RADIO_Apply();
		CHECK(gate_reg[0] == 0x322E && gate_reg[1] == 0xA02E && gate_reg[2] == 0x5C22, "squelch 1, on this frequency still: 46, 34, 50, 46 at once");
		rssi = 20;                           /* nothing there: this chip goes by the level alone */
		at(gVfo.freq + 100000u);
		CHECK(gate_reg[0] == 0x2928 && gate_reg[2] == 0x5C10, "another frequency: stock's");
		ticks(100);
		CHECK(gate_reg[0] == 0x322E, "until it is measured there");
		noise_now = 50;                      /* less noise there with no station */
		ticks(1500);
		CHECK((gate_reg[0] & 0x7F) == 44 && gate_reg[0] >> 8 == 47, "never nearer to it than 6, and 3: %04X", gate_reg[0]);
		{
			unsigned w = gate_writes;
			ticks(1000);
			CHECK(gate_writes == w, "and written only when it changes");
		}
		gVfo.squelch = 0;
		RADIO_Apply();
		CHECK(gate_reg[0] == 0x2928, "squelch 0: stock's");
		gVfo.squelch = 4;
		RADIO_Apply();
		CHECK(gate_reg[0] == 0x2928 && gate_reg[1] == 0xA015, "squelch 4: stock's");
		gVfo.squelch = 3;
		RADIO_Apply();
		noise_now = 12;
		rssi = 230;
		ticks(10);
		CHECK(RADIO_State() == RADIO_RX_OPEN, "open again");
		noise_now = 47;                      /* a station that is noisy all the time, over the chip's threshold: muted at most for a while */
		ticks(100);
		CHECK(af == BK4819_AF_FM, "it is how that station sounds");
		noise_now = 0;
		ticks(5);
		rssi = 20;
		ticks(20);
	}

	/* scan timing: hop every dwell, the three resume modes */
	{
		int hops = 0, i;
		SCAN_Start(+1, SCAN_RESUME_CARRIER, 10);
		for (i = 0; i < 60; i++)
			hops += SCAN_Tick(false) == SCAN_HOP;
		CHECK(hops == 10, "hops in 600 ms: %d", hops);
		SCAN_Found(false);                        /* a level hit: long enough for the squelch to open */
		for (i = 0, hops = 0; i < 29; i++)
			hops += SCAN_Tick(false) == SCAN_HOP;
		CHECK(!hops && SCAN_Tick(false) == SCAN_HOP, "a hit gets 300 ms");
		for (i = 0, hops = 0; i < 6; i++)
			hops += SCAN_Tick(false) == SCAN_HOP;
		CHECK(hops == 1, "then 60 ms again");
		CHECK(SCAN_Tick(true) == SCAN_NONE && SCAN_Holding(), "stops on a signal");
		for (i = 0, hops = 0; i < 1000; i++)
			hops += SCAN_Tick(true) == SCAN_HOP;
		CHECK(!hops && SCAN_Holding(), "CARRIER: stays while the signal is there");
		for (i = 0; i < 199; i++)
			hops += SCAN_Tick(false) == SCAN_HOP;
		CHECK(!hops, "CARRIER: still holding at 1.99 s");
		CHECK(SCAN_Tick(false) == SCAN_HOP && !SCAN_Holding(), "CARRIER: moves on 2 s after it goes");

		SCAN_Start(-1, SCAN_RESUME_TIME, 10);
		SCAN_Tick(true);
		for (i = 0, hops = 0; i < 499; i++)
			hops += SCAN_Tick(true) == SCAN_HOP;
		CHECK(!hops && SCAN_Dir() == -1, "TIME: holding until 5 s");
		CHECK(SCAN_Tick(true) == SCAN_HOP, "TIME: moves on at 5 s with the signal still there");

		SCAN_Start(+1, SCAN_RESUME_SEARCH, 10);
		SCAN_Tick(false);
		CHECK(SCAN_Tick(true) == SCAN_IDLE && !SCAN_Active(), "SEARCH: ends on the first signal");
		SCAN_Start(+1, SCAN_RESUME_TIME, 10);
		SCAN_Stop();
		CHECK(SCAN_Tick(false) == SCAN_IDLE, "stopped");
	}

	/* dual watch timing */
	{
		int i, begins = 0, ends = 0;
		DwAction_t a;
		DW_Reset();
		for (i = 0; i < 29; i++)
			begins += DW_Tick(true, false, false, 10) == DW_BEGIN;
		CHECK(!begins, "active side for 290 ms");
		CHECK(DW_Tick(true, false, false, 10) == DW_BEGIN && DW_Peeking(), "peek at 300 ms");
		for (i = 0; i < 19; i++)
			ends += DW_Tick(true, false, false, 10) == DW_END;
		CHECK(!ends && DW_Tick(true, false, false, 10) == DW_END && !DW_Peeking(), "back after 200 ms");
		for (i = 0; i < 100; i++)
			begins += DW_Tick(true, false, true, 10) == DW_BEGIN;
		CHECK(!begins, "never peeks while the active side has a signal");
		for (i = 0; i < 199; i++)
			DW_Tick(true, false, false, 10);
		CHECK(!DW_Peeking() && DW_Waiting(), "paused 1.99 s after a signal");
		DW_Tick(true, false, false, 10);
		CHECK(DW_Peeking() && !DW_Waiting(), "peeking again after 2 s");
		for (i = 0; i < 3; i++)
			a = DW_Tick(true, false, true, 10);
		CHECK(a == DW_NONE && !DW_Held(), "a signal in the first 40 ms after the retune is ignored (old side)");
		CHECK(DW_Tick(true, false, true, 10) == DW_HELD && DW_Held(), "the other side has a signal: held");
		for (i = 0; i < 300; i++)
			ends += DW_Tick(true, false, true, 10) == DW_END;
		for (i = 0; i < 199; i++)
			ends += DW_Tick(true, false, false, 10) == DW_END;
		CHECK(!ends && DW_Held(), "held while open and for 1.99 s after");
		CHECK(DW_Tick(true, false, false, 10) == DW_END, "back 2 s after it goes");
		for (i = 0; i < 30; i++)
			DW_Tick(true, false, false, 10);
		a = DW_Tick(true, true, false, 10);
		CHECK(a == DW_END && !DW_Peeking(), "busy (PTT, key): back at once");
		DW_Pause();
		for (i = 0, begins = 0; i < 49; i++)
			begins += DW_Tick(true, false, false, 10) == DW_BEGIN;
		CHECK(!begins && DW_Tick(true, false, false, 10) == DW_BEGIN, "0.5 s after a transmission");
		/* while the active side scans: a look once a second; a scan checking a level hit says so */
		DW_Reset();
		DW_SetActiveMs(DW_SCAN_ACTIVE_MS);
		for (i = 0, begins = 0; i < 97; i++)
			begins += DW_Tick(true, false, false, 10) == DW_BEGIN;
		CHECK(!DW_Due(), "a look is not due at 970 ms");
		begins += DW_Tick(true, false, false, 10) == DW_BEGIN;
		CHECK(DW_Due() && !DW_Peeking(), "due at 980 ms: the scan holds its next hop for it");
		begins += DW_Tick(true, false, false, 10) == DW_BEGIN;
		CHECK(!begins && DW_Tick(true, false, false, 10) == DW_BEGIN, "scanning: the other side looked at after 1 s");
		{                                    /* scanning: the other side kept 0.5 s after its signal ends, not 2 s */
			DW_SetHangMs(DW_SCAN_HANG_MS);
			for (i = 0; i < 5; i++)
				DW_Tick(true, false, true, 10);
			CHECK(DW_Held(), "scanning: the other side's signal holds it");
			for (i = 0, ends = 0; i < 49; i++)
				ends += DW_Tick(true, false, false, 10) == DW_END;
			CHECK(!ends && DW_Tick(true, false, false, 10) == DW_END, "scanning: back 0.5 s after it goes");
			DW_SetHangMs(DW_HANG_MS);
			DW_Reset();
			for (i = 0; i < 100; i++)
				DW_Tick(true, false, false, 10);
		}
		DW_Tick(true, false, false, 10);     /* the look ends; checks of level hits then come every 150 ms */
		for (i = 0; i < 25; i++)
			ends += DW_Tick(true, false, false, 10) == DW_END;
		CHECK(!DW_Peeking(), "the look ends");
		for (i = 0, begins = 0; i < 130; i++) {
			if (i % 15 < 12)
				DW_Defer(10);                /* a level hit checked: no look starts, the time goes on */
			else
				begins += DW_Tick(true, false, false, 10) == DW_BEGIN;
			if (begins)
				break;
		}
		CHECK(begins && i >= 99 && i < 99 + 15, "checks only delay the look: at the first tick after 1 s that is not a check (tick %d)", i);
		DW_SetActiveMs(DW_ACTIVE_MS);
		DW_Reset();
		SCAN_Start(1, SCAN_RESUME_CARRIER, 10);
		CHECK(SCAN_Active() && !SCAN_Checking(), "a moving scan is not checking");
		SCAN_Found(false);
		CHECK(SCAN_Checking() && !SCAN_Holding(), "a level hit is checked");
		SCAN_Skip();
		CHECK(!SCAN_Checking(), "and not after a skip");
		SCAN_Stop();
		CHECK(!SCAN_Checking(), "nor once stopped");
		DW_HoldOther();
		for (i = 0, ends = 0; i < 49; i++)
			ends += DW_Tick(true, false, false, 10) == DW_END;
		CHECK(!ends && DW_Held() && DW_Tick(true, false, false, 10) == DW_END, "0.5 s on the other side after sending there");
		DW_HoldOther();
		DW_Tick(true, false, true, 10);
		for (i = 0, ends = 0; i < 199; i++)
			ends += DW_Tick(true, false, false, 10) == DW_END;
		CHECK(!ends && DW_Tick(true, false, false, 10) == DW_END, "a reply there: 2 s after it");
		DW_Pause();
		DW_Tick(true, false, true, 10);
		for (i = 0, begins = 0; i < 199; i++)
			begins += DW_Tick(true, false, false, 10) == DW_BEGIN;
		CHECK(!begins && DW_Tick(true, false, false, 10) == DW_BEGIN, "a reply on the active side: 2 s after it");
		DW_Reset();
		CHECK(DW_Tick(false, false, false, 10) == DW_NONE, "off");
	}

	/* DTMF on receive: only with the squelch open, mapped as the BK4819 codes */
	{
		gVfo.squelch = 3;
		gVfo.rx_tone = 0;
		at(14552000u);
		CHECK(dtmf_on, "DTMF decoder on in receive");
		rssi = 60;
		ticks(20);
		dtmf_code = 5;
		CHECK(RADIO_DtmfPoll() == 0, "no DTMF while shut");
		rssi = 200;
		ticks(5);
		CHECK(RADIO_DtmfPoll() == 0, "a code from before the squelch opened is dropped");
		dtmf_code = 14;
		CHECK(RADIO_DtmfPoll() == '*', "code 14 = *");
		dtmf_code = 15;
		CHECK(RADIO_DtmfPoll() == '#' && RADIO_DtmfPoll() == 0, "code 15 = #, then nothing");
		dtmf_code = 10;
		CHECK(RADIO_DtmfPoll() == 'A', "code 10 = A");
		rssi = 60;
		ticks(30);
	}

	/* VOX: the stock thresholds, 8 lower while transmitting, hold (delay + 5) x 100 ms */
	{
		int i, stops = 0;
		VOX_Reset();
		CHECK(VOX_Tick(41, 2, 6, false, 10) == VOX_NONE, "level 2: 41 is not above 41");
		CHECK(VOX_Tick(42, 2, 6, false, 10) == VOX_START, "level 2: 42 starts");
		CHECK(VOX_Tick(34, 2, 6, true, 10) == VOX_NONE, "while TX: 34 holds (41 - 8)");
		for (i = 0; i < 109; i++)
			stops += VOX_Tick(0, 2, 6, true, 10) == VOX_STOP;
		CHECK(!stops, "held 1.09 s after the last sound (delay 6: 1.1 s)");
		CHECK(VOX_Tick(0, 2, 6, true, 10) == VOX_STOP, "stops at 1.1 s");
		/* VOX_Quiet, the wait before VOX may start again: against the start level, for the whole delay */
		VOX_Reset();
		CHECK(VOX_Quiet(41, 2, 6, 10), "quiet: nothing held, 41 at level 2 is quiet at once");
		CHECK(!VOX_Quiet(42, 2, 6, 10), "quiet: 42 is not");
		{
			int early = 0;
			for (int i = 0; i < 109; i++)
				early += VOX_Quiet(40, 2, 6, 10);   /* 34..41 held VOX_Tick's transmit hold for good */
			CHECK(!early && VOX_Quiet(40, 2, 6, 10), "quiet: 40 for 1.1 s ends the wait, not before (%d)", early);
		}
		/* a time-out of a VOX transmission: the hold the voice loaded is still there after the beep, so one low
		 * reading between two words does not end the wait */
		VOX_Reset();
		(void)VOX_Tick(90, 2, 6, false, 10);
		(void)VOX_Tick(90, 2, 6, true, 10);
		CHECK(!VOX_Quiet(0, 2, 6, 10) && !VOX_Quiet(90, 2, 6, 10) && !VOX_Quiet(0, 2, 6, 10),
		      "quiet: after a loud transmission one low reading is not quiet");
		VOX_Reset();
		CHECK(VOX_Tick(111, 9, 0, false, 10) == VOX_NONE && VOX_Tick(112, 9, 0, false, 10) == VOX_START,
		      "level 9: threshold 111");
	}

	/* battery: the stock scale and the calibrated thresholds (made up here) */
	{
		CHECK(BATTERY_Level() == 0xFF, "no battery thresholds: no level");
		for (int i = 0; i < 6; i++)
			cal[0x200 + i] = (uint8_t)(140 + 13 * i);     /* 140 153 166 179 192 205 */
		CALIB_Set(cal);
		BATTERY_Set(183u << 2);
		CHECK(BATTERY_Raw() == 183 && BATTERY_Tenths() == 79, "183 reads 7.9 V: %u", BATTERY_Tenths());
		CHECK(BATTERY_Level() == 4 && !BATTERY_Low(), "level 4: %u", BATTERY_Level());
		for (int i = 0; i < 30; i++)
			BATTERY_Set(153u << 2);
		CHECK(BATTERY_Raw() == 153 && BATTERY_Level() == 1 && BATTERY_Low(), "at the 2nd threshold: low (stock >)");
		for (int i = 0; i < 30; i++)
			BATTERY_Set(140u << 2);
		CHECK(BATTERY_Level() == 1, "at the 1st threshold: passed (stock >=)");
		for (int i = 0; i < 20; i++)
			BATTERY_Set(100u << 2);
		CHECK(BATTERY_Level() == 0 && BATTERY_Raw() < 102, "flat: %u", BATTERY_Raw());
		BATTERY_Set(0xFFFF);
		CHECK(BATTERY_Raw() < 100, "no reading pulls down");
	}

	/* receive audio held off after transmit (repeater tail clear) */
	gVfo.squelch = 0;
	at(14552000u);
	RADIO_MuteRx(300);
	ticks(2);
	CHECK(!amp && af == BK4819_AF_MUTE, "muted while the count runs");
	ticks(30);
	CHECK(amp && af == BK4819_AF_FM, "audio back after 300 ms");

	/* tones sent while transmitting: the stock DTMF table, one tones of 1000-2100 Hz, roger beep */
	gVfo.power = POWER_LOW;
	at(14552000u);
	CHECK(!RADIO_TxTone(1, false), "no tone sent unless transmitting");
	if (RADIO_StartTx()) {
		CHECK(RADIO_TxTone(1, false) && tx_tones_on == 2 && tx_w1 == 0x1C1C && tx_w2 == 0x30C2 && !tx_mon && tx_gain,
		      "DTMF 1 = 697 + 1209 Hz, words as stock (%04X %04X), faded in", tx_w1, tx_w2);
		CHECK(RADIO_TxTone(0, false) && tx_w1 == 0x25F3 && tx_w2 == 0x35E1, "DTMF 0 = 941 + 1336 Hz");
		CHECK(RADIO_TxTone(15, false) && tx_w1 == 0x25F3 && tx_w2 == 0x3B91, "DTMF # = 941 + 1477 Hz");
		CHECK(!RADIO_TxTone(16, false) && !RADIO_TxTone(21, false), "codes 16 and 21 are not sent");
		CHECK(RADIO_TxTone(19, true) && tx_tones_on == 1 && tx_w1 == 18067 && !tx_w2 && tx_mon &&
		      reg30 == 0xC3FA && amp, "tone 19 = 1750 Hz (stock 175 x 1032444 / 10000), heard locally, mic out");
		RADIO_TxToneOff();
		CHECK(!tx_tones_on && !tx_mon && reg30 == 0xC1FE && !RADIO_TxToneOn(), "tone off: back to the mic");
		RADIO_TxTone(1, true);
		tx_mon = 0;              /* would be set again if the monitor were switched for the next code */
		RADIO_TxToneSilence();
		CHECK(tx_tones_on == 2 && !tx_gain && tx_w1 == 0x1C1C && tx_w2 == 0x30C2,
		      "silence between codes: faded out, the generator and its words left on");
		CHECK(RADIO_TxTone(2, true) && tx_w1 == 0x1C1C && tx_w2 == 0x35E1 && !tx_mon && tx_gain,
		      "next code: the pair, faded in");
		RADIO_TxToneOff();
		tx_log_n = 0;
		delay_ms = 0;
		gVfo.tx_tone = 0;
		tail_mode = -1;
		CHECK(RADIO_Roger(true) && RADIO_RogerBusy() && delay_ms == 0 && tx_tones_on == 1 && tx_w1 == 0x2854 &&
		      !tx_w2 && reg30 == 0xC3FA && tx_gain, "roger: 1000 Hz at once (stock word 0x2854), mic out, faded in");
		ticks(30);
		CHECK(tx_w1 == 0x2854 && RADIO_RogerBusy(), "roger: RADIO_Tick does not time its notes");
		tone_ms(RADIO_ROGER_NOTE_MS + 2u);
		CHECK(tx_w1 == 0x2854 && RADIO_RogerBusy(), "roger: 1000 Hz for its whole note from the fade's middle (2 ms in)");
		tone_ms(1);
		CHECK(tx_w1 == 0x2248 && RADIO_RogerBusy() && tail_mode == -1, "roger: then 850 Hz (0x2248) 3 ms past it");
		tone_ms(RADIO_ROGER_NOTE_MS + 1u);
		CHECK(!RADIO_RogerBusy() && !tx_tones_on && !tx_mon && reg30 == 0xC3FA && !RADIO_TxToneOn() && tail_mode == 0,
		      "roger: done, then the tail tone with the mic left out until RADIO_EndTx");
		RADIO_Roger(false);
		ticks(3);
		RADIO_TxTone(1, false);
		CHECK(!RADIO_RogerBusy() && tx_tones_on == 2, "a key's tone cuts the roger short");
		RADIO_TxToneOff();
		/* the chirps (personal build): CHIRP 1 three bursts of 1760 Hz with gaps, CHIRP 2 911 and 1800 Hz in turn */
		CHECK(RADIO_RogerMs(RADIO_ROGER_STOCK) == 2u * RADIO_ROGER_NOTE_MS && RADIO_RogerMs(RADIO_ROGER_CHIRP1) == 150u
		      && RADIO_RogerMs(RADIO_ROGER_CHIRP2) == 200u, "roger lengths: stock 200 ms, CHIRP 1 150 ms, CHIRP 2 200 ms");
		tail_mode = -1;
		CHECK(RADIO_RogerAs(RADIO_ROGER_CHIRP1, true) && tx_w1 == BK4819_ToneWord(1760) && tx_tones_on == 1,
		      "CHIRP 1: 1760 Hz at once");
		tone_ms(31);
		CHECK(!tx_gain && tx_w1 == BK4819_ToneWord(1760) && tx_tones_on == 1 && RADIO_RogerBusy(),
		      "CHIRP 1: then 30 ms faded out, the generator and its word kept");
		tone_ms(31);
		CHECK(tx_gain && tx_w1 == BK4819_ToneWord(1760), "CHIRP 1: the second burst");
		tone_ms(62);
		CHECK(tx_w1 == BK4819_ToneWord(1760) && RADIO_RogerBusy() && tail_mode == -1, "CHIRP 1: the third burst");
		tone_ms(31);
		CHECK(!RADIO_RogerBusy() && !tx_tones_on && tail_mode == 0, "CHIRP 1: done after 150 ms, then the tail tone");
		/* a pass of 250 ms: one note on, none left out, and the next one has its whole length from there */
		CHECK(RADIO_RogerAs(RADIO_ROGER_CHIRP1, false), "CHIRP 1 again");
		ms_clock += 250u;
		RADIO_TonePoll();
		RADIO_TonePoll();
		CHECK(!tx_gain && RADIO_RogerBusy(), "CHIRP 1 late: the gap after the first burst, not later notes");
		tone_ms(30);
		CHECK(!tx_gain, "CHIRP 1 late: the gap lasts its 30 ms");
		tone_ms(1);
		CHECK(tx_gain && tx_w1 == BK4819_ToneWord(1760), "CHIRP 1 late: then the second burst");
		RADIO_TxToneOff();
		CHECK(RADIO_RogerAs(RADIO_ROGER_CHIRP2, false) && tx_w1 == BK4819_ToneWord(911), "CHIRP 2: 911 Hz first");
		tone_ms(43);
		CHECK(tx_w1 == BK4819_ToneWord(1800), "CHIRP 2: then 1800 Hz, 2 ms more after the fade in");
		tone_ms(4 * 41);
		CHECK(!RADIO_RogerBusy() && !tx_tones_on, "CHIRP 2: done after 200 ms");

		/* heard locally on the MCU's DAC when it can (issue 96), the BK4819 monitor when not */
		gRadioToneHook = dac_tone;
		dac_ok = 1;
		amp = 0;
		CHECK(RADIO_TxTone(5, true) && dac_hz1 == 770 && dac_hz2 == 1336 && dac_ms && !tx_mon && reg30 == 0xC3FA && !amp,
		      "DTMF 5 heard on the DAC (770 + 1336 Hz), the BK4819 monitor off, mic out");
		RADIO_TxToneSilence();
		CHECK(!dac_hz1 && !dac_hz2 && dac_ms, "between codes: the DAC silent, the amp kept on");
		CHECK(RADIO_TxTone(6, true) && dac_hz1 == 770 && dac_hz2 == 1477 && tx_w2 == BK4819_ToneWord(1477),
		      "the next code on the DAC too");
		RADIO_TxToneOff();
		CHECK(!dac_ms && reg30 == 0xC1FE && !tx_tones_on, "off: the DAC tone ended, the mic back");
		RADIO_Roger(false);
		CHECK(dac_hz1 == 1000 && !dac_hz2 && !tx_mon, "roger heard on the DAC");
		tone_ms(RADIO_ROGER_NOTE_MS + 3u);
		CHECK(dac_hz1 == 850, "roger's second note on the DAC");
		tone_ms(RADIO_ROGER_NOTE_MS + 1u);
		CHECK(!dac_ms && !RADIO_RogerBusy(), "roger's DAC tone ended");
		dac_ok = 0;                      /* the FM radio has the DAC */
		CHECK(RADIO_TxTone(19, true) && tx_mon && amp, "no DAC: the BK4819 monitor as before");
		RADIO_TxToneOff();
		CHECK(!tx_mon && !amp, "and off again");
		gRadioToneHook = 0;
		gVfo.tx_tone = 0;
		RADIO_TxTail();
		CHECK(tail_mode == 0, "tail with no tone: 55 Hz as stock");
		gVfo.tx_tone = TONE_Ctcss[12];
		RADIO_TxTail();
		CHECK(tail_mode == 0, "tail with CTCSS: 55 Hz");
		gVfo.tx_tone = 5;
		RADIO_TxTail();
		CHECK(tail_mode == 1, "tail with DCS: turn-off code");
		gVfo.tx_tone = 0;
		RADIO_Roger(false);
		tone_ms(2u * RADIO_ROGER_NOTE_MS + 3u);
		CHECK(!RADIO_RogerBusy() && reg30 == 0xC3FA, "after a roger the mic stays out");
		RADIO_EndTx();
		CHECK(reg30 == 0xBFF1 && RADIO_State() != RADIO_TX, "RADIO_EndTx after a roger: receive (%04X)", reg30);
		CHECK(RADIO_StartTx() && reg30 == 0xC1FE, "the next transmission with the mic (%04X)", reg30);
		RADIO_TxTone(5, true);
		RADIO_EndTx();
		tail_mode = -1;
		RADIO_TxTail();
		CHECK(tail_mode == -1, "no tail unless transmitting");
		CHECK(!tx_tones_on && !tx_mon && !RADIO_TxToneOn(), "transmit end stops a tone");
		CHECK(!fade_bad && tx_fades > 20, "every fade with stock's gains, in then out (%d bad of %d)", fade_bad, tx_fades);
	} else
		CHECK(!RADIO_ENABLE_TX, "TX at 145.52 MHz");

	/* transmit guard */
	gVfo.power = POWER_LOW;
	{
		static const struct { uint32_t f; int ok; } T[] = {
			{ 14400000u, 1 }, { 14552000u, 1 }, { 14799999u, 1 }, { 14800000u, 0 }, { 14399999u, 0 },
			{ 42000000u, 1 }, { 44600000u, 1 }, { 45000000u, 0 }, { 46256250u, 0 }, { 12000000u, 0 },
			{ 15600000u, 0 }, { 22300000u, 0 }, { 35000000u, 0 },
		};
		for (unsigned i = 0; i < sizeof T / sizeof T[0]; i++) {
			at(T[i].f);
			int want = RADIO_ENABLE_TX && T[i].ok;
			bool on = RADIO_StartTx();
			CHECK(on == want, "TX at %lu: %d, want %d", (unsigned long)T[i].f, on, want);
			if (on) {
				CHECK(reg30 == 0xC1FE && led_tx && reg36 == (uint16_t)(CALIB_PaBias(T[i].f, POWER_LOW) << 8 | 0xD7) && !amp,
				      "TX on at %lu: REG_36 %04X", (unsigned long)T[i].f, reg36);
				CHECK((T[i].f < 20000000u) == !!(reg33 & BK4819_GPIO_TX_VHF), "TX path at %lu", (unsigned long)T[i].f);
				CHECK(mic_gain == CALIB_MicGain(), "mic gain from calibration at TX: %u", mic_gain);
				RADIO_EndTx();
				CHECK(reg30 == 0xBFF1 && !led_tx && reg36 == 0x7F && !(reg33 & 0x18), "back to RX");
			} else
				CHECK(reg30 != 0xC1FE && reg36 == 0x7F, "stayed in RX at %lu", (unsigned long)T[i].f);
		}
		gVfo.mod = MOD_AM;
		at(14552000u);
		CHECK(!RADIO_StartTx(), "never TX in AM");
		gVfo.mod = MOD_AUTO;

		/* a channel: TX on its own frequency, and a receive-only channel never transmits */
		gVfo.freq = 14600000u;   /* RX outside the TX bands */
		gVfo.tx_freq = 14552000u;
		RADIO_Apply();
		CHECK(!!RADIO_TxRefusal() == !!RADIO_TxRefusalAt(14552000u) && RADIO_TxRefusalAt(10070000u),
		      "RADIO_TxRefusalAt: the same checks for a frequency the VFO is not on");
		CHECK(RADIO_StartTx() == RADIO_ENABLE_TX, "TX on the channel's TX frequency");
		RADIO_EndTx();
		/* PTT in a battery-save off phase: the chip's supplies on and 1 ms before the transmit set-up */
		RADIO_RxSleep();
		regs[0x37] = 0x1D00;
		wait_us = 0;
		CHECK(RADIO_StartTx() == RADIO_ENABLE_TX, "TX from asleep");
		CHECK(!RADIO_ENABLE_TX || (wait_us == 1000u && wait_r37 == gVariant.reg37 && !RADIO_RxAsleep()),
		      "TX from asleep: REG_37 first (%04X), then 1 ms (%u us)", wait_r37, (unsigned)wait_us);
		RADIO_EndTx();
		wait_us = 0;
		RADIO_Apply();
		gVfo.freq = 14552000u;
		gVfo.tx_freq = 15600000u;  /* TX outside */
		RADIO_Apply();
		CHECK(!RADIO_StartTx(), "no TX when the channel's TX frequency is outside");
		gVfo.tx_freq = 0;
		gVfo.rx_only = true;
		RADIO_Apply();
		CHECK(!RADIO_StartTx(), "no TX on a receive-only channel");
		gVfo.rx_only = false;
	}

	/* TX lock modes (radio/txlock.c): which frequencies each allows, and the local services' rules */
	{
		static const struct { TxLock_t m; Region_t r; uint32_t f; bool low, narrow; int ok; } L[] = {
			{ TXL_LOCKED,    REGION_US, 14552000u, true,  false, 0 },
			{ TXL_HAM,       REGION_US, 14700000u, true,  false, 1 },
			{ TXL_HAM,       REGION_EU, 14700000u, true,  false, 0 },   /* 2 m ends at 146 in Europe */
			{ TXL_HAM,       REGION_EU, 43500000u, true,  false, 1 },
			{ TXL_HAM,       REGION_EU, 44600000u, true,  false, 0 },
			{ TXL_HAM,       REGION_ITU, 14552000u, true, false, 1 },
			{ TXL_HAM,       REGION_ITU, 42500000u, true, false, 0 },
			{ TXL_LOCAL,     REGION_US, 46256250u, false, false, 1 },   /* GMRS 1 */
			{ TXL_LOCAL,     REGION_US, 46272500u, false, false, 1 },   /* GMRS 22 */
			{ TXL_LOCAL,     REGION_US, 46256000u, true,  true,  0 },   /* off channel */
			{ TXL_LOCAL,     REGION_US, 46756250u, false, true,  0 },   /* GMRS 8: high power */
			{ TXL_LOCAL,     REGION_US, 46756250u, true,  false, 0 },   /* GMRS 8: wide */
			{ TXL_LOCAL,     REGION_US, 46756250u, true,  true,  1 },
			{ TXL_LOCAL,     REGION_US, 46760000u, false, false, 1 },   /* repeater input */
			{ TXL_LOCAL,     REGION_US, 14552000u, true,  false, 0 },
			{ TXL_HAM_LOCAL, REGION_US, 14552000u, true,  false, 1 },
			{ TXL_HAM_LOCAL, REGION_US, 46255000u, false, false, 1 },
			{ TXL_HAM_LOCAL, REGION_US, 46000000u, false, false, 0 },
			{ TXL_LOCAL,     REGION_EU, 44600625u, true,  true,  1 },   /* PMR446 1 */
			{ TXL_LOCAL,     REGION_EU, 44619375u, true,  true,  1 },   /* PMR446 16 */
			{ TXL_LOCAL,     REGION_EU, 44620625u, true,  true,  0 },
			{ TXL_LOCAL,     REGION_EU, 44600625u, false, true,  0 },
			{ TXL_LOCAL,     REGION_AU, 47642500u, false, true,  1 },   /* UHF CB 1 */
			{ TXL_LOCAL,     REGION_AU, 47695000u, false, true,  0 },   /* 22: data */
			{ TXL_LOCAL,     REGION_AU, 47696250u, false, true,  0 },   /* 62: reserved */
			{ TXL_LOCAL,     REGION_AU, 47700000u, false, true,  1 },   /* 24 */
			{ TXL_LOCAL,     REGION_AU, 47741250u, false, true,  1 },   /* 80 */
			{ TXL_LOCAL,     REGION_AU, 47642500u, false, false, 0 },
			{ TXL_UNLOCKED,  REGION_US, 15600000u, false, false, 1 },
		};
		for (unsigned i = 0; i < sizeof L / sizeof L[0]; i++) {
			TXLOCK_Set(L[i].m, L[i].r);
			CHECK(TXLOCK_Mode() == L[i].m && TXLOCK_Region() == L[i].r, "lock %u set", i);
			const char *why = TXLOCK_Check(L[i].f, L[i].low, L[i].narrow);
			CHECK((why == 0) == (L[i].ok != 0), "lock %u (%s %s) at %lu: %s", i, TXLOCK_ModeName(L[i].m, L[i].r),
			      TXLOCK_RegionName(L[i].r), (unsigned long)L[i].f, why ? why : "ok");
		}
		TXLOCK_Set(TXL_LOCAL, REGION_ITU);
		CHECK(TXLOCK_Mode() == TXL_HAM, "no local service without a region: falls back to HAM");
		TXLOCK_Set(TXL_HAM, REGION_COUNT);
		CHECK(TXLOCK_Region() == REGION_DEFAULT, "bad region: default");

		/* through the radio: unlocked still needs a transmit path and calibration */
		TXLOCK_Set(TXL_UNLOCKED, REGION_US);
		gVfo.power = POWER_LOW;
		at(15600000u);
		CHECK(RADIO_StartTx() == RADIO_ENABLE_TX, "unlocked: TX at 156 MHz");
		RADIO_EndTx();
		at(22300000u);
		CHECK(!RADIO_StartTx(), "unlocked: no TX path at 223 MHz");
		at(12000000u);
		CHECK(!RADIO_StartTx(), "unlocked: no TX on airband");
		at(91500000u);
		CHECK(gVfo.freq == 91500000u && !RADIO_StartTx(), "unlocked: no TX at 915 MHz");
		at(129600000u);
		CHECK(gVfo.freq == 129600000u && !RADIO_StartTx(), "unlocked: no TX at 1296 MHz");
		at(44600000u);
		gVfo.tx_freq = 129600000u;
		CHECK(!RADIO_StartTx(), "unlocked: no TX there by a shift either");
		gVfo.tx_freq = 0;
		at(70000000u);
		CHECK(gVfo.freq == FREQ_GAP_LO, "in the gap: its nearer end");
		at(80000000u);
		CHECK(gVfo.freq == FREQ_GAP_HI, "in the gap: its nearer end");
		TXLOCK_Set(TXL_LOCKED, REGION_US);
		at(14552000u);
		CHECK(!RADIO_StartTx(), "locked: no TX at 145.52 MHz");
		TXLOCK_Set(TXL_HAM, REGION_US);
	}

	/* key beep: the receiver comes back when it ends, and PTT during a beep still transmits */
	{
		at(14552000u);
		RADIO_Beep(1000, 40);
		CHECK(reg30 == 0x0302, "beep: tone path on (%04X)", reg30);
		RADIO_Beep(1000, 400);
		RADIO_BeepCancel();
		CHECK(reg30 == 0xBFF1, "cancel: the beep ends now, receive back (%04X)", reg30);
		ticks(5);
		CHECK(reg30 == 0xBFF1, "beep over: receive back (%04X)", reg30);
		RADIO_Beep(1000, 400);
		CHECK(RADIO_StartTx() == RADIO_ENABLE_TX, "PTT during a beep");
		if (RADIO_ENABLE_TX) {
			ticks(50);
			CHECK(reg30 == 0xC1FE, "the beep's end leaves transmit alone (%04X)", reg30);
			RADIO_EndTx();
		}
	}

	/* PTT-ID sequence: wait, each code for the on time, silence for the off time, ends at 0xFF or 16 codes */
	{
		static const uint8_t up[16] = { 1, 2, 3, 0xFF };
		static const uint8_t full[16] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 };
		int seen[64], n = 0, c, t;
		CHECK(DTMFSEQ_TimeMs(0) == 50 && DTMFSEQ_TimeMs(1) == 100 && DTMFSEQ_TimeMs(5) == 500 &&
		      DTMFSEQ_TimeMs(9) == 100, "code times 50-500 ms, out of range = 100 ms");
		CHECK(DTMFSEQ_WaitMs(0) == 100 && DTMFSEQ_WaitMs(3) == 400, "wait 100 ms + 100 ms x setting 0x0C");
		CHECK(!DTMFSEQ_Start((const uint8_t[16]){ 0xFF }, 0, 100, 100) && !DTMFSEQ_Busy(), "empty code: nothing");
		CHECK(DTMFSEQ_Start(up, 200, 100, 50) && DTMFSEQ_Busy(), "up code starts");
		for (t = 10; t <= 2000 && n < 64; t += 10)
			if ((c = DTMFSEQ_Tick(10)) != DTMFSEQ_NONE)
				seen[n++] = c, seen[n++] = t;
		/* code 1 at 200 ms, gap at 300, code 2 at 350, gap 450, code 3 at 500, done at 600 */
		CHECK(n == 12 && seen[0] == 1 && seen[1] == 200 && seen[2] == DTMFSEQ_GAP && seen[3] == 300 &&
		      seen[4] == 2 && seen[5] == 350 && seen[8] == 3 && seen[9] == 500 && seen[10] == DTMFSEQ_DONE &&
		      seen[11] == 600 && !DTMFSEQ_Busy(), "up code timing (%d events)", n / 2);
		DTMFSEQ_Start(full, 0, 50, 50);
		for (n = 0, t = 0; t < 400 && DTMFSEQ_Busy(); t++)
			n += DTMFSEQ_Tick(10) >= 0;
		CHECK(n == 16 && !DTMFSEQ_Busy(), "16 codes at most (%d)", n);
		DTMFSEQ_Start(up, 0, 50, 50);
		DTMFSEQ_Stop();
		CHECK(!DTMFSEQ_Busy() && DTMFSEQ_Tick(10) == DTMFSEQ_NONE, "stop");
	}

	/* a call while an app has the receiver: not noise over the squelch's level (Sean's radio, 2026-11-28) */
	{
		gVfo.freq = 14600000u;
		gVfo.squelch = 3;
		noise = true;
		rssi = 250;
		RADIO_ProbeBegin();
		CHECK(!RADIO_ProbePeek() && !RADIO_ProbePeek() && !RADIO_ProbePeek(), "noise is no call");
		rssi = 255;
		noise = false;
		CHECK(!RADIO_ProbePeek(), "a little more of the same is none");
		rssi = 20;
		for (int i = 0; i < 20; i++)
			RADIO_ProbePeek();
		rssi = 300;
		CHECK(RADIO_ProbePeek() && RADIO_ProbePeek(), "a signal is one, also the second time");
		RADIO_ProbeEnd();
	}

	/* FM RADIO playing: the receiver stays on gVfo (RADIO_ProbeWatch) */
	{
		int n, k;
		gVfo.freq = 14610000u;
		gVfo.squelch = 3;
		gVfo.rx_tone = 0;
		noise = true;
		rssi = 250;
		RADIO_ProbeBegin();
		for (n = k = 0; n < 600; n++)
			k += RADIO_ProbeWatch();
		CHECK(!k && !amp, "watch: noise over the squelch's level is no call (%d)", k);
		noise = false;
		for (n = k = 0; n < 60; n++)
			k += RADIO_ProbeWatch();
		CHECK(!k, "watch: the same level is the floor, the squelch open or not (%d)", k);
		noise = true;
		rssi = 20;
		for (n = 0; n < 300; n++)
			RADIO_ProbeWatch();
		noise = false;
		rssi = 300;
		for (n = 0; n < 50 && !RADIO_ProbeWatch(); n++)
			;
		CHECK(n < 12, "watch: a signal is a call after %d0 ms", n + 1);
		noise = true;
		rssi = 20;
		for (n = k = 0; n < 200; n++)
			k += RADIO_ProbeWatch();
		CHECK(!k, "watch: none after it");
		for (n = k = 0; n < 200; n++) {          /* clicks of 50 ms */
			noise = n % 10 >= 5;
			rssi = noise ? 20 : 300;
			k += RADIO_ProbeWatch();
		}
		CHECK(!k, "watch: clicks are no call (%d)", k);
		noise = true;
		rssi = 20;
		rx_on = rx_retune = 0;
		for (n = 0; n < 150; n++) {              /* dual watch: the other side every 150 ms (each was a pop, Open-UV5R-Mini issue 245) */
			gVfo.freq = n / 15 & 1 ? 44600625u : 14610000u;
			RADIO_ProbeWatch();
		}
		CHECK(!rx_on && rx_retune == 9 && !rx_retune_off, "watch: the sides by turns, the audio output never off (%d, %d, %d)", rx_on, rx_retune, rx_retune_off);
		gVfo.freq = 14610000u;
		for (n = 0; n < 200; n++)
			RADIO_ProbeWatch();
		noise = false;
		rssi = 300;
		for (n = 0; n < 50 && !RADIO_ProbeWatch(); n++)
			;
		CHECK(n < 12, "watch: and a signal is still a call after %d0 ms", n + 1);
		noise = true;
		gVfo.squelch = 0;
		noise = false;
		rssi = 300;
		for (n = k = 0; n < 50; n++)
			k += RADIO_ProbeWatch();
		CHECK(!k, "watch: squelch 0 is none");
		gVfo.squelch = 3;
		gVfo.rx_tone = 885;
		noise = true;
		rssi = 20;
		for (n = 0; n < 200; n++)
			RADIO_ProbeWatch();
		gVfo.freq = 14620000u;
		for (n = 0; n < 200; n++)
			RADIO_ProbeWatch();
		noise = false;
		rssi = 300;
		for (n = k = 0; n < 60; n++)
			k += RADIO_ProbeWatch();
		CHECK(!k, "watch: a signal without the receive tone is no call (%d)", k);
		gVfo.rx_tone = 0;
		RADIO_ProbeEnd();
		CHECK(!RADIO_Probing(), "watch: ended");
	}

	/* The system menu over FM RADIO (RADIO_ProbeHold): a setting changed there must not put the BK4819's audio on
	 * under the app; it is applied when the app ends its probe */
	{
		gVfo.freq = 14610000u;
		gVfo.squelch = 3;
		noise = true;
		rssi = 20;
		RADIO_ProbeBegin();
		RADIO_ProbeHold(true);
		gVfo.squelch = 0;
		gVfo.freq = 14620000u;
		RADIO_Apply();
		CHECK(RADIO_Probing() && RADIO_State() == RADIO_RX && !amp && af == BK4819_AF_MUTE,
		      "hold: squelch 0 applied under the menu opens nothing");
		gVfo.freq = 4000000000u;
		RADIO_Apply();
		CHECK(gVfo.freq <= 130000000u, "hold: RADIO_Apply still clamps gVfo (%u)", (unsigned)gVfo.freq);
		gVfo.freq = 14620000u;
		RADIO_ProbeEnd();
		CHECK(!RADIO_Probing() && RADIO_State() == RADIO_RX_OPEN && amp && af == BK4819_AF_FM,
		      "hold: applied when the probe ends");
		gVfo.squelch = 3;
		RADIO_Apply();
		RADIO_ProbeBegin();
		gVfo.squelch = 0;
		RADIO_Apply();
		CHECK(RADIO_State() == RADIO_RX_OPEN, "hold: a new probe is not held (the spectrum's RADIO_Apply acts)");
		RADIO_ProbeEnd();
		gVfo.squelch = 3;
		RADIO_Apply();
	}

	/* USB and AM: the chip set up, and everything as it was afterwards */
	{
		regs[0x73] = 0x6681;                 /* what an NRFB has from the start-up, on either chip (bk4819.c) */
		const uint16_t r3d = regs[0x3D], r73 = regs[0x73];
		gVfo.squelch = 0;
		gVfo.tx_freq = 0;
		gVfo.rx_only = false;
		gVfo.mod = MOD_AUTO;
		at(14427000u);
		CHECK(!regs[0x43] || regs[0x43] != 0x3658, "FM: no narrow filter");
		gVfo.step = 4;
		CHECK(RADIO_Step() == 1250u, "FM step");
		gVfo.mod = MOD_USB;
		RADIO_Apply();
		CHECK(af == BK4819_AF_BB2 && regs[0x3D] == 0 && (regs[0x73] & 0x10u) && regs[0x43] == 0x3658, "USB set up");
		CHECK(regs[0x73] == 0x6691, "USB: only REG_73 bit 4 changes (%04X)", regs[0x73]);
		CHECK(RADIO_Step() == 50u, "USB step 500 Hz");
		{
			/* 8.33 kHz airband: step 0 on 118-137 MHz, three channels in each 25 kHz, shown by their names */
			Vfo_t keep = gVfo;
			gVfo.step = 0;
			gVfo.freq = 11800000u;
			CHECK(!RADIO_Air833(&gVfo), "not in USB");
			gVfo.mod = MOD_AM;
			CHECK(RADIO_Air833(&gVfo) && RADIO_Step() == 833u, "8.33 on airband with step 0");
			CHECK(RADIO_NextFreq(11800000u, 1) == 11800833u && RADIO_NextFreq(11800833u, 1) == 11801667u
			      && RADIO_NextFreq(11801667u, 1) == 11802500u, "up through a 25 kHz block");
			CHECK(RADIO_NextFreq(11802500u, -1) == 11801667u && RADIO_NextFreq(11800833u, -1) == 11800000u
			      && RADIO_NextFreq(11800100u, -1) == 11800000u, "down, and down from between channels");
			CHECK(RADIO_Air833Name(11800000u) == 11800500u && RADIO_Air833Name(11800833u) == 11801000u
			      && RADIO_Air833Name(11801667u) == 11801500u && RADIO_Air833Name(11802500u) == 11803000u
			      && RADIO_Air833Name(11802400u) == 11803000u, "names .005 .010 .015 .030, the nearest channel");
			CHECK(RADIO_Air833Freq(11801000u) == 11800833u && RADIO_Air833Freq(11803500u) == 11803333u
			      && RADIO_Air833Freq(11802500u) == 11802500u && RADIO_Air833Freq(14652000u) == 14652000u,
			      "a typed name tunes its channel; other frequencies as typed");
			gVfo.freq = 11795000u;
			CHECK(!RADIO_Air833(&gVfo) && RADIO_NextFreq(11795000u, 1) == 11795250u, "below 118 MHz: 2.5 kHz");
			gVfo.freq = 13697500u;
			gVfo.step = 4;
			CHECK(!RADIO_Air833(&gVfo) && RADIO_NextFreq(13697500u, 1) == 13698750u, "another step: as before");
			gVfo = keep;
		}
		CHECK(RADIO_TxRefusal() && !RADIO_StartTx(), "no transmit in USB");
		RADIO_Apply();
		RADIO_ProbeBegin();
		CHECK(regs[0x3D] == r3d && regs[0x73] == r73, "the spectrum gets the chip as usual");
		{
			/* a station heard from the spectrum: AM in the airband as the main receiver has it, stock NRFB's registers
			 * on NRFB with REG_47 at FM, and off again for the sweep's readings */
			const uint16_t r31 = regs[0x31], r42 = regs[0x42], r2a = regs[0x2A], r2b = regs[0x2B];
			const Modulation_t mod = gVfo.mod;

			gVfo.mod = MOD_AUTO;
			RADIO_ProbeListen(12000000u);
			if (gVariantRf.air_stock)
				CHECK(af == BK4819_AF_FM && (regs[0x31] & 1u) && regs[0x42] == 0x6F5C && regs[0x2A] == 0x7434 &&
				      regs[0x2B] == 0x0500, "listen, airband: AM stock NRFB's way");
			else
				CHECK(af == BK4819_AF_AM && regs[0x31] == r31 && regs[0x2B] == r2b, "listen, airband: AM");
			RADIO_ProbeListen(14552000u);
			CHECK(af == BK4819_AF_FM && regs[0x31] == r31 && regs[0x42] == r42 && regs[0x2A] == r2a && regs[0x2B] == r2b,
			      "listen, 2 m straight after: FM, the four registers as before");
			RADIO_ProbeListen(12000000u);
			(void)RADIO_ProbeRssi(14552000u, 0);
			CHECK(af == BK4819_AF_MUTE && regs[0x31] == r31 && regs[0x42] == r42 && regs[0x2A] == r2a && regs[0x2B] == r2b,
			      "the sweep after an airband listen: the four registers as before");
			RADIO_ProbeListen(12000000u);
			gVfo.mod = mod;
		}
		RADIO_ProbeEnd();
		CHECK(regs[0x31] == (regs[0x31] & ~1u) && !RADIO_ProbeListening(), "the spectrum left from an airband listen: REG_31 bit 0 off");
		CHECK(regs[0x3D] == 0 && regs[0x43] == 0x3658, "and USB is back after it");
		gVfo.mod = MOD_FM;
		RADIO_Apply();
		CHECK(af == BK4819_AF_FM && regs[0x3D] == r3d && regs[0x73] == r73 && !(regs[0x7E] & 0x8000u), "FM again as before");
		CHECK(regs[0x73] == 0x6681, "FM again: REG_73 back to 0x6681 (%04X)", regs[0x73]);

		gVfo.mod = MOD_AUTO;
		rssi = 60;
		at(12000000u);
		ticks(100);
		CHECK(af == (gVariantRf.air_stock ? BK4819_AF_FM : BK4819_AF_AM) && regs[0x73] == r73, "airband: AM, the AFC stays on");
		CHECK(!narrow_filter, "airband: the channel's wide filter, as stock");
		gain_writes = 0;
		for (int i = 0; i < 2000; i++) {         /* weak, strong, fading: the gain is the chip's own affair, as stock */
			rssi = (uint16_t)(60 + (i * 7919 % 41) + (i / 100 % 2 ? 200 : 0));
			RADIO_Tick();
		}
		CHECK(!gain_writes && !(regs[0x7E] & 0x8000u) && regs[0x13] == AGC13, "airband: the chip's own gain control");
		at(14552000u);
		CHECK(!(regs[0x7E] & 0x8000u) && regs[0x13] == AGC13 && regs[0x73] == r73, "FM after AM: as before");
		gVfo.squelch = 3;
	}

	/* channel records */
	{
		static const uint8_t rec[32] = {
			0x50, 0x62, 0x25, 0x46, 0x50, 0x62, 0x25, 0x46, 0x00, 0x00, 0x75, 0x03, 0x00, 0x00, 0x01, 0x44,
			0xFF, 0xFF, 0xFF, 0xFF, 'F', 'R', 'S', '1', 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
		};
		uint8_t r2[32];
		Channel_t ch;
		CHECK(CHANNEL_Decode(rec, &ch) && ch.rx == 46256250u && ch.tx == 46256250u, "BCD frequencies");
		CHECK(ch.tx_tone == 885 && ch.rx_tone == 0, "tones %u %u", ch.tx_tone, ch.rx_tone);
		CHECK(ch.ptt_id == 0, "PTT-ID off");
		memcpy(r2, rec, 32);
		r2[13] = 3;
		CHECK(CHANNEL_Decode(r2, &ch) && ch.ptt_id == 3, "PTT-ID from byte 13");
		memcpy(r2, rec, 32);
		r2[8] = 0x6A;            /* index 106 = D023I */
		r2[10] = 0x01;           /* index 1 = D023N */
		r2[11] = 0x00;
		CHECK(CHANNEL_Decode(r2, &ch) && ch.rx_tone == 106 && ch.tx_tone == 1, "DCS tones %u %u", ch.rx_tone, ch.tx_tone);
		CHECK(ch.narrow && ch.scan && ch.low_power && !strcmp(ch.name, "FRS1"), "flags and name '%s'", ch.name);
		memcpy(r2, rec, 32);
		memset(r2 + 4, 0xFF, 4);
		CHECK(CHANNEL_Decode(r2, &ch) && ch.tx == 0, "receive only");
		r2[0] = 0xFF;
		CHECK(!CHANNEL_Decode(r2, &ch), "empty slot");
		memcpy(r2, rec, 32);
		r2[1] = 0xA2;
		CHECK(!CHANNEL_Decode(r2, &ch), "bad BCD refused");
	}

	/* Both ends of the receiver's ranges still need a CW beat at a supported frequency. */
	{
		enum { CW_OFFSET = 70 };       /* 700 Hz in the driver's 10 Hz units */
		static const struct { uint32_t dial, lo; } edge[] = {
			{ FREQ_GAP_LO - CW_OFFSET, FREQ_GAP_LO },
			{ FREQ_GAP_LO, FREQ_GAP_LO - CW_OFFSET },
			{ FREQ_MAX - CW_OFFSET, FREQ_MAX },
			{ FREQ_MAX, FREQ_MAX - CW_OFFSET },
		};
		const uint32_t saved = gVfo.freq;

		RADIO_Overlay(true);
		for (unsigned i = 0; i < sizeof edge / sizeof edge[0]; i++) {
			at(edge[i].dial);
			CHECK(tuned_freq == edge[i].lo && gVfo.freq == edge[i].dial,
			      "CW edge dial %u: expected LO %u, got %u", edge[i].dial, edge[i].lo, tuned_freq);
		}
		RADIO_Overlay(false);
		CHECK(tuned_freq == FREQ_MAX, "leaving the CW overlay restores the VFO at the edge");
		at(saved);
	}

	/* CW keying (radio/radio.c RADIO_CwPrepare/RADIO_CwKeyTx, the p3 build's path; app/rf.c asks it as RF_MODE_CW). */
	if (!RADIO_ENABLE_TX) {
		CHECK(!RADIO_CwPrepare() && !RADIO_CwActive() && !RADIO_CwKeyTx(true),
		      "CW: a build without transmit refuses before any change");
	} else {
		uint8_t saved;

		raw_step = 1u;                  /* the ramp waits poll the timer's count */
		CALIB_Set(cal);
		at(14552000u);
		gVfo.power = POWER_LOW;
		gVfo.tx_freq = 0;
		gVfo.rx_only = false;
		rssi = 60;
		ticks(20);
		CHECK(!RADIO_CwKeyTx(true) && !RADIO_CwActive(), "CW: an edge with no prepared path is refused");
		CHECK(!RADIO_CwTxRefusalAt(14552000u), "CW: an amateur frequency with calibration is allowed");
		CHECK(RADIO_CwTxRefusalAt(12000000u) != 0, "CW: no transmit path in the airband");
		saved = cal[0x080 + 0x10 + 5];   /* 145 MHz, the LOW frame: the p3 build's erased endpoint */
		cal[0x080 + 0x10 + 5] = 0xFF;
		CALIB_Set(cal);
		CHECK(RADIO_CwTxRefusalAt(14552000u) && !strcmp(RADIO_CwTxRefusalAt(14552000u), "NO CW: CALIB FF"),
		      "CW: an erased calibration endpoint is refused");
		CHECK(!RADIO_TxRefusalAt(14552000u), "voice admits an erased endpoint, as before: the CW check only");
		cal[0x080 + 0x10 + 5] = 0;
		CALIB_Set(cal);
		CHECK(RADIO_CwTxRefusalAt(14552000u) && !strcmp(RADIO_CwTxRefusalAt(14552000u), "NO TX: CALIB 0"),
		      "CW: a zero calibration entry is refused");
		cal[0x080 + 0x10 + 5] = saved;
		cal[0] = 0xFF;
		CALIB_Set(cal);
		CHECK(RADIO_CwTxRefusalAt(14552000u) && !strcmp(RADIO_CwTxRefusalAt(14552000u), "NO TX: NO CALIB"),
		      "CW: absent calibration is refused");
		cal[0] = 0xD2;
		CALIB_Set(cal);
		gVfo.rx_only = true;
		CHECK(RADIO_CwTxRefusalAt(14552000u) && !strcmp(RADIO_CwTxRefusalAt(14552000u), "RX ONLY CHANNEL"),
		      "CW: an RX-only channel is refused");
		gVfo.rx_only = false;
		gVfo.tx_freq = 12000000u;
		CHECK(!RADIO_CwPrepare() && !RADIO_CwActive(),
		      "CW: the split TX frequency is checked, not the receive one");
		gVfo.tx_freq = 0;

		RADIO_Overlay(true);            /* the app asks for it with the CW grant (app/rf.c) */
		CHECK(tuned_freq == 14552000u + 70u, "overlay: 700 Hz beside the channel, not 70 kHz (%u)",
		      (unsigned)(tuned_freq - 14552000u));
		regs[0x40] = 0x1234;
		regs[0x50] = 0x5678;
		regs[0x58] = 0x9ABC;
		cw_polls = 0;
		CHECK(RADIO_CwPrepare() && RADIO_CwActive() && RADIO_State() == RADIO_TX && !led_tx && reg36 == 0x7F &&
		      regs[0x30] == (BK4819_REG30_TX_ON & ~BK4819_REG30_PA_GAIN) && regs[0x52] == 0x028F && cw_polls > 0,
		      "CW prepare: normal TX path with the PA gate closed, contacts polled in its waits");
		beep_hook_calls = 0;
		gRadioBeepHook = cw_beep;
		RADIO_Beep(700, 20);
		gRadioBeepHook = 0;
		CHECK(beep_hook_calls == 1, "CW prepared: the sidetone plays before the mark (the keyer asks first)");
		CHECK(!(regs[0x40] & BK4819_REG40_TX_DEVIATION) && regs[0x50] == 0xBB20 && regs[0x58] == 0x9ABC && css_mode == 0,
		      "CW prepare: TX audio muted, deviation and CSS off");
		RADIO_Apply();
		CHECK(RADIO_CwActive() && RADIO_State() == RADIO_TX, "CW prepared: a retune request does not disturb it");
		CHECK(RADIO_CwKeyTx(false), "CW: an up edge on an unkeyed path changes nothing");
		{
			uint32_t t0 = raw_clock;
			CHECK(RADIO_CwKeyTx(true) && led_tx && regs[0x30] == BK4819_REG30_TX_ON &&
			      regs[0x36] == (uint16_t)(CALIB_PaBias(14552000u, POWER_LOW) << 8 | CALIB_PaGain(POWER_LOW)),
			      "CW key: the gate opens and the bias ramps to the calibrated value (REG_36 %04X)", regs[0x36]);
			CHECK(raw_clock - t0 >= 1500u, "CW key: the requested 4 ms ramp is waited out (%u counts)",
			      (unsigned)(raw_clock - t0));
		}
		beeps = 0;
		RADIO_Beep(700, 20);
		CHECK(beeps == 0, "CW keyed: no BK4819 tone (it would go out on the carrier)");
		beep_hook_calls = 0;
		gRadioBeepHook = cw_beep;
		RADIO_Beep(700, 20);
		gRadioBeepHook = 0;
		CHECK(beep_hook_calls == 1, "CW keyed: the sidetone goes to the MCU DAC hook");
		CHECK(!RADIO_StartTx(), "CW keyed: the voice transmitter is refused");
		CHECK(!RADIO_TxTone(1, false), "CW keyed: no DTMF on the carrier");
		{
			uint32_t t0 = raw_clock;
			CHECK(RADIO_CwKeyTx(false) && !led_tx && reg36 == 0x7F && RADIO_State() == RADIO_RX_OPEN && amp,
			      "CW unkey: PA off, receive open again");
			CHECK(raw_clock - t0 >= 3750u, "CW unkey: the 4 ms fall, 1 ms dead time and 5 ms settle (%u counts)",
			      (unsigned)(raw_clock - t0));
		}
		CHECK(RADIO_CwActive() && !RADIO_CwReady(), "CW: the session stays up between marks, the transmitter is not");
		CHECK(tuned_freq == gVfo.freq + 70u, "CW receive gap: the overlay's 700 Hz beside the channel");
		CHECK(RADIO_CwPrepare() && RADIO_CwReady(), "CW: the next mark's PA-off prepare in the gap");
		CHECK(RADIO_CwKeyTx(true), "CW: keyed again");
		RADIO_EndTx();
		CHECK(!RADIO_CwActive() && RADIO_State() != RADIO_TX && !led_tx && reg36 == 0x7F &&
		      regs[0x40] == 0x1234 && regs[0x50] == 0x5678 && regs[0x58] == 0x9ABC,
		      "CW end: nothing keyed, and the receive registers back");
		RADIO_Overlay(false);
		CHECK(tuned_freq == gVfo.freq, "overlay off: the channel's own frequency back");
		raw_clock = 0xFFFFFF00u;
		CHECK(RADIO_CwPrepare() && RADIO_CwKeyTx(true) && RADIO_CwKeyTx(false),
		      "CW: a mark across the timer's wrap");
		RADIO_EndTx();
		CHECK(RADIO_StartTx(), "CW end: the voice transmitter is the radio's again");
		RADIO_EndTx();
		tps = 0;
		CHECK(!RADIO_CwPrepare() && !RADIO_CwActive(), "CW: an unusable timer rate refuses before any change");
		tps = 375000u;
		CHECK(RADIO_CwPrepare(), "CW: prepared before a frozen clock");
		clock_frozen = true;
		CHECK(!RADIO_CwKeyTx(true) && !RADIO_CwActive() && !led_tx,
		      "CW: a stopped timer fails closed, the PA off");
		clock_frozen = false;
		{
			uint32_t start;
			unsigned writes;

			RADIO_Overlay(true);
			CHECK(RADIO_CwPrepare(), "CW: PA-off path ready for the ramp delay test");
			start = raw_clock;
			writes = reg_writes;
			raw_jump_at = start + 1u + 375u;
			raw_jump_by = 210u;
			CHECK(RADIO_CwKeyTx(true) && led_tx && reg_writes - writes == 16u &&
			      raw_clock - start <= 1502u &&
			      regs[BK4819_REG_36] == (uint16_t)(CALIB_PaBias(14552000u, POWER_LOW) << 8 | CALIB_PaGain(POWER_LOW)),
			      "CW ramp: a delayed rise skips two expired steps and reaches calibrated power on schedule");
			start = raw_clock;
			raw_jump_at = start + 1501u;
			raw_jump_by = 194u;
			CHECK(RADIO_CwKeyTx(false) && !led_tx && reg36 == 0x7F && RADIO_State() == RADIO_RX_OPEN &&
			      tuned_freq == 14552070u && raw_clock - start <= 3947u,
			      "CW ramp: a 4.517 ms fall completes its PA-off and receive sequence");
			CHECK(RADIO_CwPrepare(), "CW: prepared before a longer ramp overrun");
			raw_step = 750u;
			CHECK(!RADIO_CwKeyTx(true) && !RADIO_CwActive() && reg36 == 0x7F && !led_tx,
			      "CW ramp: a longer delay still shuts the PA off");
			RADIO_Overlay(false);
		}
		raw_step = 50u;
		CHECK(RADIO_StartTx(), "CW: the voice path is back after the failure");
		RADIO_EndTx();

		gVfo.tx_freq = 14552000u;
		at(FREQ_GAP_LO);
		RADIO_Overlay(true);
		CHECK(RADIO_CwPrepare() && tuned_freq == gVfo.tx_freq && RADIO_CwKeyTx(true),
		      "CW split at a receive edge keys on its own TX frequency");
		CHECK(RADIO_CwKeyTx(false) && tuned_freq == FREQ_GAP_LO - 70u && gVfo.freq == FREQ_GAP_LO,
		      "CW split gap keeps the 700 Hz beat inside the receive range");
		RADIO_EndTx();
		RADIO_Overlay(false);
		gVfo.tx_freq = 0;

		gVfo.mod = MOD_FM;
		gVfo.narrow = false;
		gVfo.squelch = 3;
		gVfo.rx_tone = 885;
		css_heard_mask = 0;
		noise = false;
		rssi = 20;
		at(14552000u);
		ticks(10);
		CHECK(RADIO_CwPrepare() && RADIO_CwKeyTx(true) && RADIO_CwKeyTx(false) && RADIO_CwActive(),
		      "CW can key and return to receive without the overlay");
		CHECK(RADIO_State() == RADIO_RX && af == BK4819_AF_MUTE && !amp,
		      "CW gap without overlay starts with the configured squelch closed");
		CHECK(!narrow_filter, "CW gap restores the selected wide FM filter");
		CHECK(css_mode == 1 && css_tenths == 885 && dtmf_on, "CW gap restores receive CTCSS and DTMF");
		rssi = 180;
		ticks(5);
		CHECK(!amp, "CW gap waits for the configured receive tone");
		css_heard_mask = 1u << BK4819_TONE_CTCSS;
		ticks(5);
		CHECK(RADIO_CwActive() && RADIO_State() == RADIO_RX_OPEN && af == BK4819_AF_FM && amp,
		      "CW gap receives FM when a carrier with the right tone arrives");
		css_heard_mask = 0;
		ticks(20);
		CHECK(RADIO_State() == RADIO_RX && !amp, "CW gap closes receive when the tone drops");
		RADIO_EndTx();
	}

	{	/* fast scan: noise over the squelch's open level is not a signal (issue 23) */
		uint8_t o, c;
		int hits = 0;

		at(14552000u);
		gVfo.squelch = 1;
		CALIB_Squelch(gVfo.freq, 1, &o, &c);
		RADIO_ProbeBegin();
		RADIO_ProbeFresh();                          /* as app.c's scan_start */
		for (int i = 0; i < 40; i++) {
			bool hit;
			rssi = (uint16_t)(o + (i * 5) % 7);      /* noise, a few counts either way, above the level */
			hit = RADIO_ProbeHit();
			hits += i >= 8 && hit;
			if (hit)
				RADIO_ProbeMiss();                   /* as app.c's scan_tick when the squelch never opened on a hit */
		}
		CHECK(!hits, "fast scan: steady noise above the squelch level is not a hit (%d hits)", hits);
		rssi = (uint16_t)(o + 16);
		CHECK(RADIO_ProbeHit(), "fast scan: a signal over the noise is a hit");
		for (int i = 0; i < 40; i++) {
			rssi = (uint16_t)(o + 40);
			(void)RADIO_ProbeHit();
		}
		CHECK(RADIO_ProbeHit(), "fast scan: a signal far over the squelch level is a hit whatever came before");
		RADIO_ProbeEnd();
	}

	{	/* the synthesizer's lock in receive (rx_lock_tick): calibrated again while REG_0C bit 9 is low, NRFB only */
		uint16_t fixed = RADIO_RxRelocks();

		gVfo.squelch = 3;
		rssi = 60;
		at(14552000u);
		ticks(10);                           /* locked: the bit has been seen in receive */
		at(14565000u);
		pll_off = true;
		cal_n = 0;
		ticks(5);
#ifdef KIND_NRFB
		CHECK(cal_n == 1, "lock: missed, calibrated again after 50 ms (%d)", cal_n);
		pll_off = false;
		ticks(5);
		CHECK(RADIO_RxRelocks() == fixed + 1u && !RADIO_RxUnlocked(), "lock: the new calibration counted (%u)",
		      RADIO_RxRelocks() - fixed);
		at(14565000u);
		pll_off = true;
		cal_n = 0;
		ticks(100);
		CHECK(cal_n == 6 && RADIO_RxUnlocked(), "lock: six tries, then said (%d, %d)", cal_n, RADIO_RxUnlocked());
		ticks(100);
		CHECK(cal_n == 6, "lock: no more tries on this tuning (%d)", cal_n);
		pll_off = false;
		at(14552000u);
		ticks(10);
		CHECK(!RADIO_RxUnlocked() && RADIO_RxRelocks() == fixed + 1u, "lock: a new tuning starts again");
		/* back from SCOPE VIEW's burst: the bit is not looked at for three steps, low or not. app.c gives no steps for
		 * the burst's own time (s_spec_away), so on a radio those three are 20 to 30 ms after the calibration */
		RADIO_ProbeBegin();
		(void)RADIO_ProbeRssi(14565000u, 100);
		pll_off = true;
		cal_n = 0;
		RADIO_ProbeBack();
		ticks(3);
		pll_off = false;
		ticks(5);
		CHECK(cal_n == 1 && !RADIO_RxUnlocked() && RADIO_RxRelocks() == fixed + 1u,
		      "lock: back from a burst, the bit low for the first three steps: no new calibration, no note (%d, %u)",
		      cal_n, RADIO_RxRelocks() - fixed);
		cal_n = 0;                           /* a slow tick with the bit low at that instant: one low read, not two */
		pll_off = true;
		slow(5);
		pll_off = false;
		ticks(5);
		CHECK(cal_n == 0 && RADIO_RxRelocks() == fixed + 1u, "lock: a 50 ms tick on one low read: no new calibration (%d)", cal_n);
#else
		ticks(100);
		CHECK(cal_n == 0 && !RADIO_RxUnlocked() && RADIO_RxRelocks() == fixed, "lock: not looked at on NRF (%d)", cal_n);
		pll_off = false;
		at(14552000u);
#endif
	}

	{	/* the level before the knob (RADIO_SetLevel): 15 is REG_48 as stock writes it, 0 silent, and tuning keeps it */
		uint8_t was[2] = { cal[0x213], cal[0x214] };
		cal[0x213] = 45;
		cal[0x214] = 30;
		CALIB_Set(cal);
		gVfo.narrow = false;
		at(14552000u);
		CHECK(CALIB_Present() && RADIO_Level() == 15 && regs[0x48] == ((45u << 4 | 0xB00Fu) & 0xB3FFu), "level 15: %04X", regs[0x48]);
		RADIO_SetLevel(5);
		CHECK(regs[0x48] == ((15u << 4 | 0xB00Fu) & 0xB3FFu), "level 5, wide: %04X", regs[0x48]);
		gVfo.narrow = true;
		at(14650000u);
		CHECK(RADIO_Level() == 5 && regs[0x48] == ((10u << 4 | 0xB00Fu) & 0xB3FFu), "level 5, tuned and narrow: %04X", regs[0x48]);
		RADIO_SetLevel(0);
		CHECK(regs[0x48] == 0xB00Fu, "level 0: %04X", regs[0x48]);
		RADIO_SetLevel(200);
		CHECK(RADIO_Level() == 15 && regs[0x48] == ((30u << 4 | 0xB00Fu) & 0xB3FFu), "over 15 is 15: %04X", regs[0x48]);
		gVfo.narrow = false;
		cal[0x213] = was[0];
		cal[0x214] = was[1];
		CALIB_Set(cal);
		at(14552000u);
	}

	printf(fails ? "radio_host (TX %d): %d FAILED\n" : "radio_host (TX %d): all passed\n", RADIO_ENABLE_TX, fails);
	return fails != 0;
}
