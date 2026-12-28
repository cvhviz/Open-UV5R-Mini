/* Open-UV5R-Mini: the radio core. See radio/radio.h. */
#include "radio/ax25.h"
#include "radio/radio.h"
#if APP_FM_ENABLE
#include "platform/jl_sdk/fmrx.h"
#endif
#include "store/calib.h"
#include "radio/tones.h"
#include "radio/txlock.h"
#include "board.h"
#include "driver/bk4819.h"
#include "driver/gpio.h"
#include "driver/io.h"
#include "driver/system.h"
#include "module/feature.h"
#include "module/map.h"
#include "variant.h"

Vfo_t gVfo;

const uint16_t RADIO_Steps[] = { 250, 500, 625, 1000, 1250, 2000, 2500, 5000, 10000 };
const uint8_t  RADIO_StepCount = sizeof RADIO_Steps / sizeof RADIO_Steps[0];
uint16_t RADIO_StepAt(uint8_t i) { return RADIO_Steps[i < RADIO_StepCount ? i : 0]; }
uint16_t RADIO_Step(void)
{
	if (RADIO_Air833(&gVfo))
		return 833u;
	return gVfo.mod == MOD_USB ? (uint16_t)(RADIO_Steps[gVfo.step] / 25u) : RADIO_Steps[gVfo.step];
}

/* ---- 8.33 kHz airband (radio.h). A 25 kHz block of 2500 (10 Hz units) holds channels at 0, 833 and 1667. */
#define AIR_BLOCK 2500u
static const uint16_t AIR_AT[3] = { 0u, 833u, 1667u };

bool RADIO_Air833(const Vfo_t *v)
{
	return v->step == 0 && v->mod != MOD_USB && v->freq >= AIR833_LO && v->freq < AIR833_HI;
}

uint32_t RADIO_Air833Name(uint32_t f)
{
	uint32_t pos = f % AIR_BLOCK, base = f - pos;
	unsigned i = pos < 417u ? 0u : pos < 1250u ? 1u : pos < 2083u ? 2u : 3u;   /* the nearest channel */

	if (i == 3u) {
		base += AIR_BLOCK;
		i = 0;
	}
	return base + (i + 1u) * 500u;       /* +5, +10, +15 kHz */
}

uint32_t RADIO_Air833Freq(uint32_t name)
{
	uint32_t pos = name % AIR_BLOCK, base = name - pos;

	if (name < AIR833_LO || name >= AIR833_HI)
		return name;
	if (pos == 500u || pos == 1000u || pos == 1500u)
		return base + AIR_AT[pos / 500u - 1u];
	return name;
}

uint32_t RADIO_NextFreq(uint32_t f, int dir)
{
	if (RADIO_Air833(&gVfo)) {
		uint32_t pos = f % AIR_BLOCK, base = f - pos;

		if (dir > 0) {
			for (unsigned i = 0; i < 3u; i++)
				if (AIR_AT[i] > pos)
					return base + AIR_AT[i];
			return base + AIR_BLOCK;
		}
		for (unsigned i = 3u; i-- > 0u;)
			if (AIR_AT[i] < pos)
				return base + AIR_AT[i];
		return base - AIR_BLOCK + AIR_AT[2];
	}
	uint32_t st = RADIO_Step(), g = f - f % st;

	return dir > 0 ? g + st : g == f ? g - st : g;
}
uint8_t  RADIO_StepN(void) { return RADIO_StepCount; }

static RadioState_t s_state;
static uint16_t s_rssi;
/* CW keying (RADIO_CwPrepare, below): the registers receive needs back, the calibrated bias and gain, and whether the
 * tagged session is up or a mark is on. In .ram2: the image has no free bss. */
typedef struct {
	uint16_t r40, r50, r58;
	uint8_t bias, gain;
	bool active : 1;
	bool keyed : 1;
	bool pll_fault : 1;
	bool pitch : 1;            /* RADIO_TxPitch has the tone generators (here for the free bit) */
} CwTx_t;
_Static_assert(sizeof(CwTx_t) == 10, "CW keeps its existing RAM budget");
static CwTx_t s_cw_tx __attribute__((section(".ram2.cwtx")));
static uint8_t s_open_count, s_close_count;
static uint8_t s_open_steps;                  /* 10 ms steps since the first of s_open_count's readings, the late ones too */
static uint16_t s_beep_ms;
static uint8_t s_tone_count, s_tone_miss;     /* debounce of the receive tone */
static bool s_tone_heard;
static void squelch_levels(bool look);
static void still_tune(void);
/* the end of a transmission (squelch tail): the audio cut ahead of the squelch closing, see tail_cut() */
static bool     s_cut;
static uint16_t s_sig_avg;                    /* the RSSI of what is being heard, 8ths */
static uint8_t  s_gone;                       /* 10 ms steps it has looked gone (under the open level, the chip open: a dip) */
static uint16_t s_noise_avg;                  /* REG_65 of what is being heard, 8ths */
static uint16_t s_noise_slow;                 /* the same over the last 0.6 s, 64ths */
/* What the receiver reads with no station: the noise (REG_65) and the RSSI, 8ths, 0 not known. Of the last two frequencies, for dual
 * watch goes to and fro, and as last read in each band, for one that is new */
typedef struct { uint16_t noise, rssi; } Empty_t;
static struct {
	uint32_t f;
	Empty_t  e;
	uint16_t noises, rssis;                   /* the readings of the half second under way, and how many (idle_tick) */
	uint8_t  k;
	uint8_t  n;                               /* 10 ms steps spent there, up to STILL */
	bool     read;                            /* e is this frequency's */
} s_still[2];
static Empty_t  s_band_empty[5];
static uint8_t  s_gate_open;                  /* the noise the chip opens under when that is more than stock's, else 0 */
static uint8_t  s_strict;                     /* stock's limits for now: 1 only noise is left (noise_gone), 2 until it closes */
static uint8_t  s_hiss;                       /* how sure it is that only noise is left, see noise_gone() */
static uint8_t  s_hiss_held, s_fading;        /* 10 ms steps the noise alone has muted; and left of a time the station counts as fading */
static TailTrace_t s_trace;                   /* the readings before a closing (radio.h) */
static bool     s_trace_on;
static uint16_t s_quiet;                      /* 10 ms steps since the last quiet second was said */

/* ------------------------------------------------------------------------------------------- bands
 * The stock app sorts a frequency into five bands (sub_01E3F682 / sub_01E3F6AA) and switches the front end by band
 * (sub_01E41382): below 300 MHz PC7 high and BK4819 GPIO5 off, 300 MHz and up PC7 low and GPIO5 on; transmit
 * through GPIO3 (VHF) or GPIO4 (UHF); 108-136 MHz and 200-300 MHz have no transmit path. */
typedef enum { BAND_VHF = 0, BAND_UHF = 1, BAND_220 = 2, BAND_350 = 3, BAND_AIR = 4 } Band_t;

static Band_t band_of(uint32_t f)
{
	if (f >= 10800000u && f < 13600000u)
		return BAND_AIR;
	if (f < 20000000u)
		return BAND_VHF;
	if (f < 30000000u)
		return BAND_220;
	if (f < 40000000u)
		return BAND_350;
	return BAND_UHF;
}

static uint8_t  s_settle;      /* 10 ms steps the squelch isn't believed for: the receiver just woke up */
/* The chip's squelch bit as RADIO_Tick last read it (REG_0C bit 1), for RADIO_Carrier: 0 not known, 1 closed, 2 open.
 * A read is about 50 bus delays, bit-banged, and the app asked four to six times in each 2 ms tick. Known only from
 * a step of RADIO_Tick that read the register until the next step: every step forgets it first, and so does all
 * that moves the receiver (tuning, sleep, probe, transmit, beep, a new calibration). Not known, RADIO_Carrier reads
 * the chip as it always did. */
static uint8_t  s_sq_seen;

/* The receiver read in the middle of a draw (RADIO_Sample, 2026-12-25). With BLUETOOTH off the CPU runs at the bootloader's clock and a
 * pass of the main loop with SCOPE VIEW or Listen takes about 50 ms, where the squelch opens and closes on counts of readings 10 ms
 * apart: a weak station opened late or, beside the spectrum or dual watch, never, and the hiss after a station was heard for four
 * readings, 200 ms, the channel held for fifteen, 750 (one NRFB radio, beside one with its own firmware). So a draw takes the
 * readings where they are due, and the steps the pass owes afterwards have them (RADIO_TickLate). Nothing is decided in the draw. */
typedef struct { uint16_t r0c, rssi; uint8_t noise, glitch; } Sample_t;
#define SAMPLES 8u
static Sample_t        s_sample[SAMPLES];
static uint8_t         s_samples;             /* waiting, the oldest first */
static const Sample_t *s_with;                /* the one this step goes by; 0: the chip itself */
static uint32_t        s_read_ms;             /* when a draw read the chip last, or began after a step that did (s_stepped) */
static bool            s_stepped;

static void unread(void)                 /* what was read before it says nothing now */
{
	s_sq_seen = 0;
	s_samples = 0;
}

static uint8_t read_noise(void) { return s_with ? s_with->noise : BK4819_GetNoise(); }
static uint8_t read_glitch(void) { return s_with ? s_with->glitch : BK4819_GetGlitch(); }

/* no receive path: stock's idle mode of the same switch (sub_01E41382): PC7 high and GPIO5 set, so neither of the
 * two front ends is on (VHF needs GPIO5 clear, UHF PC7 low); the UV-K5 turns its receive amplifier off too */
static void front_end_off(void)
{
	BK4819_SetGpio(BK4819_GPIO_TX_VHF, false);
	BK4819_SetGpio(BK4819_GPIO_TX_UHF, false);
	GPIO_Write(PIN_RX_FRONT, true);
	BK4819_SetGpio(BK4819_GPIO_RX_UHF, true);
}

static void front_end(Band_t band, bool tx)
{
	bool uhf_rx = band == BAND_UHF || band == BAND_350;

	if (tx) {
		BK4819_SetGpio(BK4819_GPIO_TX_VHF, band == BAND_VHF);
		BK4819_SetGpio(BK4819_GPIO_TX_UHF, band == BAND_UHF || band == BAND_350);
	} else {
		BK4819_SetGpio(BK4819_GPIO_TX_VHF, false);
		BK4819_SetGpio(BK4819_GPIO_TX_UHF, false);
		GPIO_Write(PIN_RX_FRONT, !uhf_rx);
		BK4819_SetGpio(BK4819_GPIO_RX_UHF, uhf_rx);
	}
}

bool RADIO_IsAm(void)
{
	return gVfo.mod == MOD_AM || (gVfo.mod == MOD_AUTO && band_of(gVfo.freq) == BAND_AIR);
}

/* ------------------------------------------------------------------------------------------- sub-audio */
static void css_set(uint16_t tone)
{
	switch (TONE_Kind(tone)) {
	case TONE_CTCSS:
		BK4819_SetCtcss(tone, CALIB_CtcssLevel());
		break;
	case TONE_DCS_N:
	case TONE_DCS_I:
		BK4819_SetDcs(TONE_Golay(TONE_DcsCode(tone)), TONE_Kind(tone) == TONE_DCS_I, CALIB_DcsLevel());
		break;
	default:
		BK4819_CssOff();
		break;
	}
}

static BK4819_Tone_t css_kind(uint16_t tone)
{
	switch (TONE_Kind(tone)) {
	case TONE_CTCSS: return BK4819_TONE_CTCSS;
	case TONE_DCS_N: return BK4819_TONE_DCS_N;
	case TONE_DCS_I: return BK4819_TONE_DCS_I;
	default:         return BK4819_TONE_OFF;
	}
}

bool RADIO_ToneHeard(void) { return s_tone_heard; }

/* ------------------------------------------------------------------------------------------- receive */
static uint16_t s_mute_ms;     /* receive audio held off after transmit (repeater tail) */
static bool     s_monitor;     /* squelch held open (RADIO_Monitor) */
static bool     s_overlay __attribute__((section(".ram2.overlay")));  /* APP_RF: USB, 700 Hz beat, monitor held */
static bool     s_overlay_monitor __attribute__((section(".ram2.overlay")));  /* monitor before the overlay */
static bool     s_parked;      /* RADIO_Park: the BK4819 asleep while the MCU's FM receiver has the VFO */
static bool     s_rx_asleep;   /* the BK4819 is asleep (RADIO_RxSleep) until RADIO_Apply or transmit */
static uint16_t s_cw_wait_ms;            /* just retuned or woken: the level is still settling */
static uint16_t s_cw_sig_ms;             /* left of the time the chip's squelch counts as open */
static void beep_end(void);
static bool     s_probe;       /* the spectrum has the receiver (RADIO_ProbeBegin) */
static bool     s_probe_hold;  /* RADIO_ProbeHold: the system menu is over the app that probes */
static uint32_t s_watch_f;     /* RADIO_ProbeWatch: what it is tuned to, 0 = not */

/* ---- the tone heard (RADIO_ToneSeen): with no receive tone set, the chip's sub-audio scan (REG_51 = 0x0300, as the
 * tone scan, without its receiver restart) runs from the squelch opening until the same tone is read twice 100 ms
 * apart, or for 3 s, then the sub-audio is off again as before. Kept until the signal ends. Never with a receive
 * tone (its squelch needs REG_51), squelch 0 or MONITOR (noise would read as tones). */
uint8_t gRadioToneLook = 1;
#define LOOK_MS 3000u
static uint8_t  s_look;                  /* 0 not yet on this signal, 1 looking, 2 done */
static uint8_t  s_look_same;
static uint16_t s_look_ms, s_look_last, s_seen;
static uint8_t  s_ts, s_ts_n, s_ts_same;   /* the tone scan (RADIO_Tscan*, below) */
static uint16_t s_ts_last, s_ts_tone;
#define TSCAN_TICKS 5u                   /* 50 ms with or without a signal before it starts or waits again */
#define TSCAN_SAME  3u

static void tone_look_end(void)
{
	if (s_look == 1)
		BK4819_CssOff();
	s_look = 2;
}

static void tone_look(void)
{
	uint32_t v;
	uint16_t t = 0;

	if (s_state != RADIO_RX_OPEN) {
		if (s_look == 1)
			BK4819_CssOff();
		s_look = 0;
		s_seen = 0;
		return;
	}
	if (s_ts) {                          /* the tone scan has the chip's sub-audio scan */
		s_look = 2;
		return;
	}
	if (!gRadioToneLook || gVfo.rx_tone || !gVfo.squelch || s_monitor) {
		tone_look_end();
		return;
	}
	if (s_look == 2)
		return;
	if (s_look == 0) {
		BK4819_WriteRegister(BK4819_REG_51, 0x0300);
		s_look = 1;
		s_look_ms = 0;
		s_look_same = 0;
		s_look_last = 0;
		return;
	}
	s_look_ms = (uint16_t)(s_look_ms + 10u);
	if (s_look_ms % 100u == 0u) {
		switch (BK4819_CssScanRead(&v)) {
		case BK4819_TONE_CTCSS: t = TONE_FromCtcss(v); break;
		case BK4819_TONE_DCS_N: t = TONE_FromDcsWord(v); break;
		default: break;
		}
		s_look_same = t && t == s_look_last ? (uint8_t)(s_look_same + 1u) : t ? 1u : 0u;
		s_look_last = t;
		if (s_look_same >= 2u) {
			s_seen = t;
			tone_look_end();
			return;
		}
	}
	if (s_look_ms >= LOOK_MS)
		tone_look_end();
}

uint16_t RADIO_ToneSeen(void) { return s_state == RADIO_RX_OPEN ? s_seen : 0u; }

/* ---- the tone scan (radio.h). Stock V0.05's (the 10 ms task near 0x01E4FF0A): state 1 waits for the chip's squelch
 * (REG_0C bit 1) 5 ticks running, then REG_30 off, REG_51 = 0x0300, REG_30 on; state 2 reads the result (sub_01E4EEF8)
 * while the signal lasts, back to 1 after 5 ticks without it; a result is state 3, kept until MENU saves it. Here the
 * squelch is ours (RX_OPEN, with no receive tone), and a tone counts once read the same 3 ticks running. Before
 * 2026-12-17 the app read the chip scan with or without a signal, and tone_look turned it off between signals. */

void RADIO_TscanBegin(void)
{
	if (s_look == 1)
		BK4819_CssOff();
	s_look = 2;                          /* no tone_look while it runs */
	s_seen = 0;
	s_ts = RADIO_TSCAN_WAIT;
	s_ts_n = s_ts_same = 0;
	s_ts_last = s_ts_tone = 0;
	css_set(gVfo.rx_tone);               /* the chip scan off until a signal */
}

void RADIO_TscanEnd(void)
{
	if (!s_ts)
		return;
	s_ts = RADIO_TSCAN_OFF;
	s_ts_tone = 0;
	css_set(gVfo.rx_tone);
}

RadioTscan_t RADIO_TscanState(void) { return (RadioTscan_t)s_ts; }
uint16_t RADIO_TscanTone(void) { return s_ts == RADIO_TSCAN_FOUND ? s_ts_tone : 0u; }

static void tscan_tick(void)
{
	bool sig = s_state == RADIO_RX_OPEN;
	uint32_t v;
	uint16_t t = 0;

	if (s_ts == RADIO_TSCAN_WAIT) {
		s_ts_n = sig ? (uint8_t)(s_ts_n + 1u) : 0u;
		if (s_ts_n >= TSCAN_TICKS) {
			BK4819_CssScanStart();
			s_ts = RADIO_TSCAN_LISTEN;
			s_ts_n = s_ts_same = 0;
			s_ts_last = 0;
		}
		return;
	}
	if (s_ts != RADIO_TSCAN_LISTEN)
		return;
	if (!sig) {
		if (++s_ts_n >= TSCAN_TICKS) {
			s_ts = RADIO_TSCAN_WAIT;
			s_ts_n = 0;
		}
		return;
	}
	s_ts_n = 0;
	switch (BK4819_CssScanRead(&v)) {
	case BK4819_TONE_CTCSS: t = TONE_FromCtcss(v); break;
	case BK4819_TONE_DCS_N: t = TONE_FromDcsWord(v); break;
	default: break;
	}
	s_ts_same = t && t == s_ts_last ? (uint8_t)(s_ts_same + 1u) : t ? 1u : 0u;
	s_ts_last = t;
	if (s_ts_same >= TSCAN_SAME) {
		s_ts_tone = t;
		s_ts = RADIO_TSCAN_FOUND;
		css_set(gVfo.rx_tone);
	}
}

static void rx_squelch_reset(void)
{
	gVfo.rx_tone = TONE_Normalise(gVfo.rx_tone);
	s_look = 0;                          /* css_set below ends a look */
	s_seen = 0;
	css_set(gVfo.rx_tone);
	if (s_ts == RADIO_TSCAN_LISTEN)      /* and the tone scan's chip scan: it starts again on the signal */
		s_ts = RADIO_TSCAN_WAIT, s_ts_n = 0;
	s_tone_count = s_tone_miss = 0;
	s_tone_heard = gVfo.rx_tone == 0;
	s_open_count = s_close_count = 0;
	s_cut = false;
}

static BK4819_AF_t am_af(void);

/* The receive audio level, REG_48, as stock V0.05 sets it (SetAF, 0x01E40A9E): (g << 4 | 0xB00F) & 0xB3FF, g the
 * radio's calibrated AF gain, 0xF213 for a wide channel and 0xF214 for a narrow one (the copies at RAM 0x6B15/0x6B16;
 * the rows from 0xF210 land at 0x6B12, 0x01E490C4). The knob after the chip sets the loudness; there is no VOLUME
 * setting. Without a calibration, the old fixed level of the VFO's volume.
 * s_level (Island edition, 2026-12-23) is what a program on the remote's link takes off it ("!go v", app/live.h): 15
 * nothing, 0 silent, between them g in even parts, about 1 to 2 dB each (half a dB a step of g). Not kept: 15 again at
 * power-on. */
static uint8_t s_level = 15;

static void rx_level(bool narrow)
{
	if (CALIB_Present())
		BK4819_WriteRegister(BK4819_REG_48,
			(uint16_t)(((uint16_t)((CALIB_Byte(narrow ? 0x214 : 0x213) & 0x3Fu) * s_level / 15u) << 4 | 0xB00Fu) & 0xB3FFu));
	else if (s_level < 15)
		BK4819_SetVolume((uint8_t)(gVfo.volume * s_level / 15u));
	else
		BK4819_SetVolume(gVfo.volume);
}

static void audio(bool open)
{
	if (s_mute_ms || s_parked)
		open = false;
	BK4819_SetAF(open && !s_cut ?
		(s_overlay || gVfo.mod == MOD_USB ? BK4819_AF_BB2 : RADIO_IsAm() ? am_af() : BK4819_AF_FM) :
		BK4819_AF_MUTE);
	IO_Amp(AUDIO_RX, open);
	IO_LedRx(open);
}

/* ------------------------------------------------------------------------------------------- AM and USB
 * Receive only. Register facts as egzumer's UV-K5 firmware has them for the same chip (Apache-2.0);
 * the code is ours. Stock has AM without any of it, and no USB.
 *
 * USB: the IF at 0 (REG_3D), no AFC (REG_73 bit 4), the narrowest filter. There is no sideband filter: both sidebands are heard.
 * AM keeps the AFC on and takes the channel's filter (wide unless set narrow), as stock NRFB V0.05 keeps both on its
 * airband (it receives there with the FM demodulator; it never selects AM). */
uint8_t gRadioMicTrim = 15;
enum { D_FM, D_AM, D_USB };
static uint8_t s_demod;

/* AM as stock NRFB V0.05 receives its airband (108-136 MHz; the routine at 0x01E4D880, called from 0x01E50CD2): REG_31
 * bit 0 on, REG_42 0x6F5C, REG_2A 0x7434, REG_2B 0x0500 (the receive 300 Hz high-pass and de-emphasis off), with
 * REG_47 left at FM. Stock's values elsewhere are 0x6B5A, 0x7400 and 0; ours puts back what was there. REG_31 bit 0,
 * REG_42 and REG_2A are not in any BK4819 notes we have. */
static void air(bool on)
{
	static uint16_t was[3];
	static bool now;

	if (!gVariantRf.air_stock || on == now)
		return;
	if (on) {
		was[0] = BK4819_ReadRegister(0x42);
		was[1] = BK4819_ReadRegister(0x2A);
		was[2] = BK4819_ReadRegister(0x2B);
	}
	BK4819_WriteRegister(0x31, (uint16_t)((BK4819_ReadRegister(0x31) & ~1u) | (on ? 1u : 0)));
	BK4819_WriteRegister(0x42, on ? 0x6F5C : was[0]);
	BK4819_WriteRegister(0x2A, on ? 0x7434 : was[1]);
	BK4819_WriteRegister(0x2B, on ? 0x0500 : was[2]);
	now = on;
}

static BK4819_AF_t am_af(void)
{
	return gVariantRf.air_stock ? BK4819_AF_FM : BK4819_AF_AM;
}

static uint8_t demod_of(void)
{
	return s_overlay || gVfo.mod == MOD_USB ? D_USB : !RADIO_IsAm() ? D_FM : D_AM;
}

static void demod(uint8_t m)
{
	static uint16_t r3d;

	if (m == s_demod)
		return;
	if (m == D_USB)
		r3d = BK4819_ReadRegister(0x3D);
	if (m == D_USB || s_demod == D_USB)
		BK4819_WriteRegister(0x3D, m == D_USB ? 0 : r3d);
	BK4819_WriteRegister(0x73, (uint16_t)((BK4819_ReadRegister(0x73) & ~0x10u) | (m == D_USB ? 0x10u : 0)));   /* AFC off for USB only: stock NRFB keeps it on */
	air(m == D_AM);
	s_demod = m;
}

#define RADIO_OVERLAY_OFFSET 70u   /* 700 Hz in 10 Hz units: the beat the receive overlay tunes beside gVfo */

static uint32_t rx_freq(void)
{
	if (!s_overlay)
		return gVfo.freq;
	/* Zero IF hears either side of the dial. Stay inside the receive ranges. */
	uint32_t above = gVfo.freq + RADIO_OVERLAY_OFFSET;
	return FREQ_OK(above) ? above : gVfo.freq - RADIO_OVERLAY_OFFSET;
}

/* ---- the receiver's synthesizer lock (NRFB). The FD6818's VCO calibration does not always lock: on one NRFB it
 * locked 96 times in 120 at 144.048 MHz, and one way of pulsing it 0 in 40 at 145.650 MHz (docs/RE-NOTES.md, the CW
 * notes). Receive never looked, and a radio (2026-12-19) had a channel go deaf, the bar flat, through a power cycle,
 * until it was tuned away and back: a calibration that missed. So after each one, REG_0C bit 9 (CW_PLL_LOCK below)
 * is read every 10 ms; low two reads running, the calibration is done again, CAL alone pulsed (with the blocks on it
 * locked 100 in 100 for CW) and the whole of REG_30 in turn, RX_LOCK_TRIES times at most for each tuning. The bit
 * is only known from transmit, so a radio whose bit says nothing in receive must be left alone in the end
 * (s_lk_dead). One tuning does not decide that: the radio this was written for starts on the deaf channel, and the
 * first tuning running out of tries switched the watch off for good, saying nothing. Until the bit has once read
 * locked, RX_LOCK_BLIND tunings must run out of tries; the ones before the last say so like any other
 * (s_lk_failed). A radio whose bit is always low here pays three rounds of tries and two false notes after
 * power-on. A tuning is a frequency: a key beep's end and RADIO_Apply on the same frequency start the tries again
 * too, and counted as tunings they switched the watch off on the deaf start channel after two key presses. So a
 * round counts only when its frequency is not the one counted last (s_lk_at). */
#define RX_LOCK_BIT   (1u << 9)
#define RX_LOCK_WAIT  3u                 /* 10 ms steps after a calibration before the bit is believed */
#define RX_LOCK_LOW   2u                 /* reads low in a row: not locked */
#define RX_LOCK_TRIES 6u
#define RX_LOCK_BLIND 3u                 /* tunings out of tries, the bit never seen locked: it says nothing here */
#define RX_LOCK_SEEN  0xFFu
static uint8_t  s_lk_wait, s_lk_low, s_lk_tries;
static uint8_t  s_lk_blind;              /* such tunings so far; RX_LOCK_SEEN once the bit has read locked in receive */
static bool     s_lk_dead, s_lk_failed, s_lk_retried;
static uint16_t s_lk_fixed;              /* tunings a new calibration made hear */
static uint16_t s_lk_at;                 /* the frequency of the round s_lk_blind counted last, folded to 16 bits */

static void rx_lock_new(void)            /* just after BK4819_RxOn: a calibration */
{
	unread();
	s_lk_wait = RX_LOCK_WAIT;
	s_lk_low = s_lk_tries = 0;
	s_lk_failed = s_lk_retried = false;
}

static void rx_lock_tick(uint16_t r0c)    /* r0c: REG_0C as this step read it */
{
	if (gVariantKind != SYS_KIND_NRFB || s_lk_dead || s_lk_failed)
		return;
	if (s_lk_wait) {
		s_lk_wait--;
		return;
	}
	if (r0c & RX_LOCK_BIT) {
		s_lk_blind = RX_LOCK_SEEN;
		s_lk_low = 0;
		if (s_lk_retried) {
			s_lk_retried = false;
			s_lk_fixed++;
		}
		return;
	}
	if (++s_lk_low < RX_LOCK_LOW)
		return;
	s_lk_low = 0;
	if (s_lk_tries >= RX_LOCK_TRIES) {
		uint32_t f = rx_freq();
		uint16_t at = (uint16_t)(f ^ (f >> 16));

		/* two frequencies that fold alike count once: the watch stays on a round longer, no more */
		if (s_lk_blind != RX_LOCK_SEEN && (!s_lk_blind || at != s_lk_at)) {
			s_lk_at = at;
			s_lk_blind++;
		}
		if (s_lk_blind == RX_LOCK_BLIND)
			s_lk_dead = true;            /* the bit has never read locked in receive: it says nothing here */
		else
			s_lk_failed = true;          /* until the next tuning */
		s_lk_retried = false;
		return;
	}
	if (++s_lk_tries & 1u) {
		BK4819_WriteRegister(BK4819_REG_30, (uint16_t)(0xBFF1u & ~BK4819_REG30_VCO_CAL));
		SYSTEM_DelayUs(300);
		BK4819_WriteRegister(BK4819_REG_30, 0xBFF1u);
	} else
		BK4819_RxOn();
	s_lk_wait = RX_LOCK_WAIT;
	s_lk_retried = true;
	unread();                            /* calibrated again: what was read before it says nothing now */
}

uint16_t RADIO_RxRelocks(void) { return s_lk_fixed; }
bool RADIO_RxUnlocked(void) { return s_lk_failed; }

void RADIO_Apply(void)
{
	if (gVfo.freq < FREQ_MIN)
		gVfo.freq = FREQ_MIN;
	if (gVfo.freq > FREQ_MAX)
		gVfo.freq = FREQ_MAX;
	if (!FREQ_OK(gVfo.freq))
		gVfo.freq = gVfo.freq - FREQ_GAP_LO < FREQ_GAP_HI - gVfo.freq ? FREQ_GAP_LO : FREQ_GAP_HI;
	unread();
	if (s_cw_tx.active || s_state == RADIO_TX || s_parked)
		return;                    /* CW owns its own transitions; parked: gVfo is kept until RADIO_Park(false) */
	if (s_probe && s_probe_hold) {
		s_watch_f = 0;             /* RADIO_ProbeWatch tunes again, with what changed; the rest at RADIO_ProbeEnd */
		return;
	}
	if (s_rx_asleep) {
		/* The chip's supplies back on first and 1 ms for them, as stock's wake does (V0.05 0x01E40D2E writes REG_37
		 * alone and starts receive later): BK4819_RxOn below calibrates the VCO in the same burst of writes. */
		BK4819_WriteRegister(BK4819_REG_37, gVariant.reg37);
		SYSTEM_WaitUs(1000);
		s_settle = 4;
	}
	s_rx_asleep = false;
	s_cw_wait_ms = 100;
	s_cw_sig_ms = 0;
	if (s_beep_ms) {                   /* retuning puts receive back on, which would leave the beep half set up */
		s_beep_ms = 0;
		BK4819_BeepLevel(false);       /* out over 2 ms, as beep_end */
		BK4819_Beep(0);
		IO_Amp(AUDIO_BEEP, false);
	}
	BK4819_SetFrequency(rx_freq());
	BK4819_SetFilterBandwidth(s_overlay || gVfo.narrow);
	demod(demod_of());
	if (s_demod == D_USB)
		BK4819_WriteRegister(0x43, 0x3658);   /* 3 kHz, 6.25 kHz mode, audio to 2.5 kHz */
	rx_level(gVfo.narrow);
	front_end(band_of(gVfo.freq), false);
	BK4819_SetPa(0, 0);
	gVfo.tx_tone = TONE_Normalise(gVfo.tx_tone);
	rx_squelch_reset();
	BK4819_RxOn();
	rx_lock_new();
	BK4819_DtmfRxOn();
	still_tune();
	squelch_levels(false);
	s_state = RADIO_RX;
	audio(gVfo.squelch == 0 || s_monitor);
	if (gVfo.squelch == 0 || s_monitor)
		s_state = RADIO_RX_OPEN;
}

/* The level before the knob, 0 to 15. While sending, or parked, it waits for the next tuning */
void RADIO_SetLevel(uint8_t level)
{
	s_level = level > 15 ? 15 : level;
	if (s_state != RADIO_TX && !s_cw_tx.active && !s_parked && !s_rx_asleep && !s_probe)
		rx_level(gVfo.narrow);
}

uint8_t RADIO_Level(void) { return s_level; }

/* Monitor (K5 feature 1.13): the squelch held open, as squelch 0, until turned off; then the squelch decides again. */
void RADIO_Monitor(bool on)
{
	if (s_monitor == on)
		return;
	s_monitor = on;
	if (s_state == RADIO_TX || s_parked)
		return;
	s_cut = false;
	if (on) {
		s_state = RADIO_RX_OPEN;
		if (!s_beep_ms)
			audio(true);
	} else if (gVfo.squelch) {
		s_state = RADIO_RX;
		s_open_count = 0;
		if (!s_beep_ms)
			audio(false);
	}
}

bool RADIO_MonitorOn(void) { return s_monitor; }

/* APP_RF receive overlay: USB with a 700 Hz beat, squelch open, gVfo unchanged. The monitor and the tuned
 * frequency are restored on the way out; scan, dual watch, calls and beeps are suppressed by app.c while it is up. */
void RADIO_Overlay(bool on)
{
	if (on == s_overlay)
		return;
	if (on && (s_state == RADIO_TX || s_parked))
		return;                    /* the overlay is receive-only; off is always allowed, even while keyed */
	if (on) {
		s_overlay_monitor = s_monitor;
		s_overlay = true;
		s_monitor = true;
	} else {
		s_overlay = false;
		s_monitor = s_overlay_monitor;
	}
	RADIO_Apply();
}

bool RADIO_OverlayOn(void) { return s_overlay; }

/* Parked (broadcast FM in the VFO, app.c): the BK4819 asleep with its audio off, as RADIO_RxSleep, and kept so:
 * RADIO_Apply only clamps gVfo, the squelch and monitor don't open, no beeps, no transmit (RADIO_TxRefusal).
 * RADIO_Park(false) wakes it on gVfo again. */
void RADIO_Park(bool on)
{
	if (on == s_parked || (on && s_state == RADIO_TX))
		return;
	if (on) {
		RADIO_ProbeListen(0);            /* only acts while the spectrum is parked listening */
		RADIO_RxSleep();
		front_end(band_of(gVfo.freq), false);   /* as before: broadcast FM may come through it */
		s_parked = true;
	} else {
		s_parked = false;
		RADIO_Apply();
	}
}

bool RADIO_Parked(void) { return s_parked; }

/* The receiver asleep, for the radio's sleep mode: audio off, then the BK4819 off as stock's power saving and
 * F4HWN's sleep do (REG_30 = 0, REG_37 = 0x1D00: BK4819_Sleep). Nothing is heard until RADIO_Apply wakes it. */
void RADIO_RxSleep(void)
{
	if (s_state == RADIO_TX || s_rx_asleep)
		return;
	if (s_beep_ms)
		beep_end();
	audio(false);
	s_state = RADIO_RX;
	s_open_count = s_close_count = 0;
	unread();
	BK4819_Sleep();
	front_end_off();
	s_rx_asleep = true;
}

bool RADIO_RxAsleep(void) { return s_rx_asleep; }

/* Probe, for the spectrum app: the audio muted and the squelch left alone while the receiver is moved from
 * frequency to frequency and its RSSI read. As F4HWN's spectrum (its app/spectrum.c SetF and GetRssi): set the
 * frequency, REG_30 off and on again so the VCO re-calibrates, wait (its default 3.2 ms), wait while REG_63's low
 * byte (a glitch level) is 200 or more, then read REG_67 twice and keep the second (the AGC may still be moving).
 * On a radio (2026-11-24) our first version (1.5 ms, one read) read about 0 everywhere. RADIO_ProbeEnd tunes back
 * to gVfo. */
static Band_t   s_probe_band = (Band_t)0xFF;   /* the front end ProbeRssi last set */
static bool     s_hit_cand;                    /* RADIO_ProbeHit's last look was a hit that nothing has judged yet */

void RADIO_ProbeBegin(void)
{
	if (s_state == RADIO_TX)
		return;
	s_hit_cand = false;
	if (s_beep_ms)
		beep_end();
	s_monitor = false;
	audio(false);
	demod(D_FM);
	s_state = RADIO_RX;
	s_open_count = s_close_count = 0;
	s_probe = true;
	s_probe_hold = false;
	s_watch_f = 0;
	unread();
}

/* The system menu over an app that probes (FM RADIO, app.c APPS_MENU): while held, RADIO_Apply only clamps gVfo, as
 * parked, so a setting changed there does not put the BK4819's receive and audio on under the app. What changed
 * takes effect at RADIO_ProbeEnd, and RADIO_ProbeWatch tunes to it at once. */
void RADIO_ProbeHold(bool on)
{
	s_probe_hold = on && s_probe;
}

static bool     s_listen;                      /* RADIO_ProbeListen: parked with the audio on */

uint16_t RADIO_ProbeRssi(uint32_t f, uint16_t settle_us)
{
	Band_t b = band_of(f);

	if (!s_probe)
		return 0;
	if (s_listen)
		RADIO_ProbeListen(0);
	s_watch_f = 0;
	if (b != s_probe_band) {
		front_end(b, false);
		s_probe_band = b;
	}
	BK4819_SetFrequency(f);
	BK4819_RxOn();
	s_rx_asleep = false;
	SYSTEM_WaitUs(settle_us);            /* real time: the loop delay ran 4x short at 160 MHz (no signal, 2026-12) */
	for (unsigned guard = 50; guard && (BK4819_ReadRegister(0x63) & 0xFFu) >= 200u; guard--)
		SYSTEM_DelayUs(1);
	(void)BK4819_GetRSSI();
	return BK4819_GetRSSI();
}

/* Parked on f to hear it (Sean, 2026-11-24: a station tuned on the spectrum was never heard, as the sweep keeps the
 * audio off). Wide filter, sub-audio off, the audio path opened as RADIO_Monitor does; AM in the airband when the
 * VFO's modulation is AUTO. Broadcast FM (75 kHz deviation) is wider than the BK4819's widest filter, so it is heard
 * loud and distorted; the AC695N's own FM receiver (ROADMAP 3.9) is what plays it properly. */
void RADIO_ProbeListen(uint32_t f)
{
	bool am;

	if (!s_probe)
		return;
	if (f == 0) {
		if (s_listen) {
			s_listen = false;
			BK4819_SetAF(BK4819_AF_MUTE);
			IO_Amp(AUDIO_RX, false);
			IO_LedRx(false);
			demod(D_FM);                 /* the sweep reads its levels with the airband registers off */
		}
		return;
	}
	am = gVfo.mod == MOD_AM || (gVfo.mod == MOD_AUTO && band_of(f) == BAND_AIR);
	/* AM as the main receiver has it: on NRFB stock's airband set-up with REG_47 left at FM (air(), am_af()), not the
	 * UV-K5 AM type. */
	demod(am ? D_AM : D_FM);
	s_probe_band = band_of(f);
	front_end(s_probe_band, false);
	BK4819_SetFrequency(f);
	BK4819_SetFilterBandwidth(false);
	rx_level(false);
	BK4819_CssOff();
	BK4819_RxOn();
	s_rx_asleep = false;
	s_listen = true;
	BK4819_SetAF(am ? am_af() : BK4819_AF_FM);
	IO_Amp(AUDIO_RX, true);
	IO_LedRx(true);
}

uint16_t RADIO_ProbeLevel(void)
{
	return s_listen ? BK4819_GetRSSI() : 0;
}

bool RADIO_Probing(void) { return s_probe; }
bool RADIO_ProbeListening(void) { return s_listen; }

/* the squelch's open and close RSSI levels for gVfo (raw, as RADIO_Rssi); squelch 0 as 1 */
static void sq_levels(uint8_t *o, uint8_t *c)
{
	uint8_t sq = gVfo.squelch ? gVfo.squelch : 1u;
	if (CALIB_Present())
		CALIB_Squelch(gVfo.freq, sq, o, c);
	else {
		*o = (uint8_t)((-127 + 5 * sq + 160) * 2);
		*c = (uint8_t)(*o - 6u);
	}
}

/* CW as the receiver hears it (radio/morse.h), every tick: tone = the BK4819's audio level (REG_64) over level;
 * otherwise the carrier: the RSSI at the squelch's open level turns it on, under its close level off. False while
 * transmitting, probing, parked or asleep. *raw: the value compared (for the MORSE app's meter). */
static uint16_t s_floor;                 /* the level with no signal, 8ths of an RSSI unit; 0 = not known */

/* every 10 ms with the receiver on */
static void cw_level(bool open)
{
	if (s_cw_wait_ms) {
		s_cw_wait_ms = (uint16_t)(s_cw_wait_ms - 10u);
		return;
	}
	if (open)
		s_cw_sig_ms = 1500u;
	else if (s_cw_sig_ms)
		s_cw_sig_ms = (uint16_t)(s_cw_sig_ms - 10u);
	else                                 /* quiet a while: the noise */
		s_floor = s_floor ? (uint16_t)(s_floor - s_floor / 8u + s_rssi) : (uint16_t)(s_rssi * 8u);
}

bool RADIO_CwKey(bool tone, uint16_t level, uint16_t *raw)
{
	static bool on;
	uint8_t o, c;

	if (raw)
		*raw = 0;
	if (s_state == RADIO_TX || s_probe || s_parked || s_rx_asleep || s_beep_ms || s_cw_wait_ms)
		return on = false;
	if (tone) {
		uint16_t v = BK4819_GetVoiceLevel();
		if (raw)
			*raw = v;
		return on = v >= level && s_cw_sig_ms;
	}
	if (raw)
		*raw = s_rssi;
	sq_levels(&o, &c);
	if (c >= o)
		c = (uint8_t)(o - 4u);
	if (s_floor / 8u + 12u > o && s_floor / 8u + 12u < 250u) {   /* at least 6 dB over the noise */
		o = (uint8_t)(s_floor / 8u + 12u);
		c = (uint8_t)(o - 4u);
	}
	if (!s_cw_sig_ms)                    /* the chip's own squelch (RSSI, noise and glitches) hears no signal */
		return on = false;
	on = on ? s_rssi >= c : s_rssi >= o;
	return on;
}

/* A call on gVfo while an app has the receiver. The level 3 ms after tuning only says "maybe": with the FM radio's
 * clocks on, or a noisy place, the noise alone is over the squelch's RSSI level, and every such app was closed by a call
 * that was none (Sean's radio, 2026-11-28: the FM radio left as soon as it played, the waterfall began again every
 * third line). So it must also be 4 dB over what was there before, and the chip's own squelch (RSSI, noise and
 * glitches) must open within 60 ms. A level that does not pass is the new floor, so the long look is rare. */
static bool peek_open(void)
{
	uint16_t bw = BK4819_ReadRegister(0x43);
	unsigned run = 0;

	BK4819_SetFilterBandwidth(gVfo.narrow);
	squelch_levels(true);
	SYSTEM_DelayUs(15000);
	for (unsigned n = 0; n < 9u && run < 4u; n++) {
		SYSTEM_DelayUs(5000);
		run = BK4819_SquelchOpen() ? run + 1u : 0;
	}
	BK4819_WriteRegister(0x43, bw);
	return run >= 4u;
}

static bool peek_new(uint16_t r)         /* over the floor of this frequency? */
{
	static struct { uint32_t f; uint16_t floor; } s[2];
	static uint8_t at;
	unsigned i = s[0].f == gVfo.freq ? 0u : s[1].f == gVfo.freq ? 1u : 2u;
	uint8_t o, c;

	sq_levels(&o, &c);
	if (i == 2u) {
		i = at ^= 1u;
		s[i].f = gVfo.freq;
		s[i].floor = 0;
	}
	if (r >= o && r >= s[i].floor + 8u) {
		if (peek_open())
			return true;
		s[i].floor = r;
	} else
		s[i].floor = (uint16_t)((s[i].floor * 3u + r) / 4u);
	return false;
}

bool RADIO_ProbePeek(void)
{
	if (!s_probe || !gVfo.squelch || s_state == RADIO_TX)
		return false;                    /* squelch 0 (always open) would always take over */
	if (s_listen)
		return false;                    /* an app's station is playing (WEATHER, MARINE): each look was a gap in it (Sean, 2026-11-28) */
	return peek_new(RADIO_ProbeRssi(gVfo.freq, 3200));
}

/* FM RADIO (the MCU's own receiver plays): the BK4819 has nothing else to do, so it stays on gVfo with its audio off and is
 * looked at every 10 ms. As peek_new: over the squelch's level and 4 dB over what was there before, and the chip's
 * squelch open for 80 ms without a gap; with a receive tone, that heard too. What stays up for a second and never opens
 * the squelch is the new floor. */
#define WATCH_SETTLE 6u                  /* ticks after tuning */
#define WATCH_START  100u                /* and after ProbeBegin: the FM receiver starts */
#define WATCH_OPEN   8u
static uint8_t s_watch_wait, s_watch_open, s_watch_tone, s_watch_up;

bool RADIO_ProbeWatchBusy(void) { return s_watch_open != 0; }

bool RADIO_ProbeWatch(void)
{
	static struct { uint32_t f; uint16_t floor16; } s[2];   /* floor16: the level x 16 */
	static uint8_t at;
	unsigned i = s[0].f == gVfo.freq ? 0u : s[1].f == gVfo.freq ? 1u : 2u;
	uint16_t r, tone = TONE_Normalise(gVfo.rx_tone);
	uint8_t o, c;

	if (!s_probe || s_listen || !gVfo.squelch || s_state == RADIO_TX)
		return false;
	if (s_watch_f != gVfo.freq) {
		front_end(band_of(gVfo.freq), false);
		s_probe_band = band_of(gVfo.freq);
		BK4819_SetFrequency(gVfo.freq);
		BK4819_SetFilterBandwidth(gVfo.narrow);
		css_set(tone);
		if (s_watch_f && !s_rx_asleep)
			BK4819_RxRetune();           /* FM RADIO is on the speaker: no pop at each turn of dual watch */
		else
			BK4819_RxOn();
		s_rx_asleep = false;
		squelch_levels(true);
		s_watch_wait = s_watch_f ? WATCH_SETTLE : WATCH_START;
		s_watch_f = gVfo.freq;
		s_watch_open = s_watch_tone = s_watch_up = 0;
		return false;
	}
	if (s_watch_wait && --s_watch_wait)
		return false;
	if (i == 2u) {
		i = at ^= 1u;
		s[i].f = gVfo.freq;
		s[i].floor16 = 0;
	}
	r = BK4819_GetRSSI();
	sq_levels(&o, &c);
	if (r < o || r * 16u < s[i].floor16 + 8u * 16u) {
		s[i].floor16 = (uint16_t)(s[i].floor16 + ((int)(r * 16u) - (int)s[i].floor16) / 8);
		s_watch_open = s_watch_tone = s_watch_up = 0;
		return false;
	}
	if (!BK4819_SquelchOpen()) {
		s_watch_open = s_watch_tone = 0;
		if (++s_watch_up >= 100u) {
			s[i].floor16 = (uint16_t)(r * 16u);
			s_watch_up = 0;
		}
		return false;
	}
	s_watch_up = 0;
	if (s_watch_open < WATCH_OPEN)
		s_watch_open++;
	s_watch_tone = tone && !BK4819_CssHeard(css_kind(tone)) ? 0 : s_watch_tone < 3u ? (uint8_t)(s_watch_tone + 1u) : 3u;
	return s_watch_open >= WATCH_OPEN && s_watch_tone >= 3u;
}

/* Fast scan's look. The squelch's open level alone is not enough: where it is under the noise (VHF with stock's formula,
 * 1.0.22), every step was a hit and the scan waited on each (issue 23). So a hit must also stand out of the noise the
 * looks before it read, unless it is far over the open level anyway.
 *
 * The noise is an average of the looks that were not hits, one for each band (the bands' noise differs, and a channel
 * scan goes from one band to another and back), cleared when a scan starts (RADIO_ProbeFresh). A hit is kept out of
 * it: with every look counted, a few busy channels raised it until the signals after them, and in the end the busy
 * channels themselves, were passed (scan audit, 2026-12-21). A hit the squelch then never agreed with was noise
 * after all (RADIO_ProbeMiss): it counts, but as no more than a small step up, so a place where the noise stands
 * over the open level is still learned (issue 23) and one strong reading does not deafen the looks after it.
 *
 * Noise far over the open level on every frequency (a radio beside a computer read -83 dBm all over VHF, squelch 1,
 * 2026-12-22) took a step a look to learn, 300 ms each, and stayed a hit even then for being 12 dB over the open
 * level: 3 to 8 looks a second. So HIT_RUN hits in a row left as noise, all within HIT_SPREAD, are the band's noise at
 * once (the lowest of them), and with the noise at or over the open level, "far over the open level" says nothing. */
#define HIT_OVER_NOISE 8u                 /* 4 dB */
#define HIT_SURE       24u                /* 12 dB over the open level */
#define HIT_RUN        4u
#define HIT_SPREAD     24u                /* 12 dB */
#define HIT_AGAIN      2u                 /* where the noise stands over the open level: more readings before a hit counts */
#define HIT_AGAIN_US   2000u
static uint8_t s_run, s_run_band;         /* hits in a row left as noise, and their band */
static uint16_t s_run_lo, s_run_hi;
static uint16_t s_hit_noise[BAND_AIR + 1u];   /* by band: the average of the looks that were noise, 8ths; 0 = none yet */
static uint16_t s_hit_last;               /* the last look's raw RSSI (SCOPE VIEW's scan map) */

uint16_t RADIO_ProbeLast(void) { return s_hit_last; }

static void hit_noise_put(uint16_t r)
{
	uint16_t *n = &s_hit_noise[band_of(gVfo.freq)];

	*n = *n ? (uint16_t)(*n - *n / 8u + r) : (uint16_t)(r * 8u);
}

void RADIO_ProbeFresh(void)
{
	for (unsigned i = 0; i <= BAND_AIR; i++)
		s_hit_noise[i] = 0;
	s_hit_cand = false;
	s_run = 0;
}

bool RADIO_ProbeHit(void)
{
	uint8_t o, c;
	uint16_t r, noise = s_hit_noise[band_of(gVfo.freq)] / 8u;

	sq_levels(&o, &c);
	r = RADIO_ProbeRssi(gVfo.freq, 3200);
	s_hit_last = r;
	if (s_hit_cand)                      /* the last hit was not left as noise: a signal */
		s_run = 0;
	s_hit_cand = r + 4u >= o && (!noise || r >= noise + HIT_OVER_NOISE || (noise < o && r >= o + HIT_SURE));
	/* Loud noise jumps by more than 4 dB from one reading to the next, and each jump cost a full check (a radio beside
	 * a computer, 2026-12-22: about 300 ms on every third or fourth channel). A signal is still there 2 and 4 ms later. Only
	 * where the noise is over the open level: elsewhere a hit is one reading, as before. */
	if (s_hit_cand && noise >= o)
		for (unsigned i = 0; i < HIT_AGAIN && s_hit_cand; i++) {
			SYSTEM_WaitUs(HIT_AGAIN_US);
			if (BK4819_GetRSSI() < noise + HIT_OVER_NOISE) {
				s_hit_cand = false;
				r = (uint16_t)(noise + HIT_OVER_NOISE);   /* to the average as a step, not as the jump */
			}
		}
	if (!s_hit_cand) {
		hit_noise_put(r);
		s_run = 0;
	}
	return s_hit_cand;
}

/* The last hit is far over the open level, and as far over the band's noise where that is the higher: its check is worth
 * the whole time (app.c). Measured from the open level alone, every small bump of loud noise was "far over" it. */
bool RADIO_ProbeSure(void)
{
	uint8_t o, c;
	uint16_t noise = s_hit_noise[band_of(gVfo.freq)] / 8u;

	sq_levels(&o, &c);
	return s_hit_last >= (noise > o ? noise : o) + HIT_SURE && (!noise || s_hit_last >= noise + HIT_OVER_NOISE);
}

/* A sure hit, tuned in full since: the level is still there, over the open level and over the noise. One reading far
 * over them may have been a crack of static, gone by the next reading, and not worth the whole check. True when this
 * tick did not read the chip (nothing is known, so nothing is given up). */
bool RADIO_ProbeStill(void)
{
	uint8_t o, c;
	uint16_t noise = s_hit_noise[band_of(gVfo.freq)] / 8u;

	sq_levels(&o, &c);
	return !s_sq_seen || s_rssi >= (noise >= o ? noise + HIT_OVER_NOISE : o);
}

/* The last hit was left with the chip's squelch never open on it: noise. With gVfo still on it. */
void RADIO_ProbeMiss(void)
{
	uint8_t o, c;
	uint16_t noise = s_hit_noise[band_of(gVfo.freq)] / 8u, top;

	if (!s_hit_cand)
		return;
	s_hit_cand = false;
	sq_levels(&o, &c);
	top = noise ? (uint16_t)(noise + HIT_OVER_NOISE) : o;
	hit_noise_put(s_hit_last < top ? s_hit_last : top);
	if (!s_run || s_run_band != band_of(gVfo.freq)) {
		s_run = 0;
		s_run_band = (uint8_t)band_of(gVfo.freq);
		s_run_lo = s_run_hi = s_hit_last;
	}
	if (s_hit_last < s_run_lo)
		s_run_lo = s_hit_last;
	if (s_hit_last > s_run_hi)
		s_run_hi = s_hit_last;
	if (s_run_hi - s_run_lo > HIT_SPREAD) {      /* not one level: begin again with this one */
		s_run = 0;
		s_run_lo = s_run_hi = s_hit_last;
	}
	if (++s_run >= HIT_RUN) {
		if (s_run_lo * 8u > s_hit_noise[s_run_band])
			s_hit_noise[s_run_band] = (uint16_t)(s_run_lo * 8u);
		s_run = 0;
	}
}

void RADIO_ProbeEnd(void)
{
	if (!s_probe)
		return;
	RADIO_ProbeListen(0);
	s_probe = s_probe_hold = false;
	s_probe_band = (Band_t)0xFF;
	RADIO_Apply();
}

/* SCOPE VIEW's sweep back on gVfo after a burst (personal build, 2026-12-20). On a radio the sweep kept a modest
 * signal from ever opening the squelch: each return was a whole RADIO_Apply, ten times a second. Nothing but the
 * frequency was moved by RADIO_ProbeRssi, so only that is put back: the front end, the frequency and the one
 * calibration the VCO needs after being away. The sub-tone decoder, the filter, the levels and the squelch's
 * thresholds are not written again, and a lock watch that gave up on this frequency stays given up (the return is
 * not a new tuning; restarted each time it would say RX UNLOCKED again after every burst). Anything else in the way
 * (AM, USB, squelch 0, a listen, a beep, the tone scan or look) takes RADIO_ProbeEnd's whole set-up as before. */
void RADIO_ProbeBack(void)
{
	bool failed = s_lk_failed;

	if (!s_probe)
		return;
	if (s_listen || s_probe_hold || s_rx_asleep || s_parked || s_cw_tx.active || s_beep_ms || s_ts || s_look == 1
	    || s_overlay || !gVfo.squelch || demod_of() != D_FM || s_demod != D_FM) {
		RADIO_ProbeEnd();
		return;
	}
	s_probe = false;
	s_probe_band = (Band_t)0xFF;
	s_cw_wait_ms = 100;
	s_cw_sig_ms = 0;
	front_end(band_of(gVfo.freq), false);
	BK4819_SetFrequency(rx_freq());
	BK4819_RxOn();
	rx_lock_new();
	s_lk_failed = failed;
}

void RADIO_Init(void)
{
	s_overlay = s_overlay_monitor = false;
	s_cw_tx = (CwTx_t){0};          /* .ram2 is not cleared: a stale CW session would hold RADIO_Apply off */
	gVfo.freq = 14552000u;     /* 145.520 MHz */
	gVfo.step = 4;             /* 12.5 kHz */
	gVfo.squelch = 3;
	gVfo.volume = 10;
	s_level = 15;
	gVfo.narrow = false;
	gVfo.mod = MOD_AUTO;
	gVfo.rx_tone = 0;
	gVfo.tx_tone = 0;
	gVfo.power = POWER_LOW;
	gVfo.tx_freq = 0;
	gVfo.rx_only = false;
	IO_Init();
	GPIO_ConfigOutput(PIN_RX_FRONT, true);
	s_state = RADIO_RX;
	RADIO_Apply();
}

/* The squelch's levels 1 to 3 (2026-12-24). REG_78's RSSI thresholds do not tell them apart where an empty channel reads more than
 * they ask for: one NRFB radio has -103 to -88 dBm on 443 to 468 MHz with no station, and level 5 opens at -102. There the noise and
 * the glitches decide alone, and stock has one limit for those at every level, so 1 to 5 were one and the same, and the step from 0
 * to 1 a big one. Now 1 to 3 have limits of their own, over stock's by so much; 4 to 9 are stock's. That radio, 400 MHz and up,
 * opens under noise / glitch 40 / 16 and closes over 41 / 21; it reads 48 to 62 / 32 to 130 with no station in the middle, and a
 * weak station that is just readable 35 to 46 / 8 to 46.
 *   1  opens under 46 / 34, closes over 50 / 46      2  44 / 28, 48 / 40      3  42 / 22, 45 / 32
 * Never nearer to the noise with no station than 6 for the opening and 3 for the closing, by what this radio has read itself in
 * that band (idle_tick), and stock's until it has. Stock's too:
 *   on a frequency until the receiver has been there for half a second and has read its noise once, which it remembers of the
 *   last two. So a scan stops and dual watch or a call's look stays on what they did before, not on noise a little quieter
 *   than usual;
 *   with squelch 0, where the chip is only asked whether a signal is there; in AM and USB; and once only noise is left of a
 *   station (s_strict), so that the squelch closes after it as fast as ever.
 * How soon the chip opens under its limits is not known, so with these the noise is looked at here too before the squelch opens:
 * 60 ms of it, or 30 as ever for a station that stock's limit would open for (RADIO_Tick). Three readings at least, and the time
 * is time: until 1.10 it was six readings, 300 ms where the main loop takes 50 ms a pass (one radio, 2026-12-25), and the spectrum or
 * dual watch took the receiver away before that, again and again (RADIO_Opening). And one that the closing limit alone
 * holds, as noisy as an empty channel for 0.6 s in the mean, is let go of (gate_heard). */
#define GATE_LEVELS 3u
#define STILL 55u
static const struct { uint8_t noise_open, noise_close, glitch_open, glitch_close; } GATE[GATE_LEVELS] = {
	{ 6, 9, 18, 25 }, { 4, 7, 12, 19 }, { 2, 4, 6, 11 }
};

static unsigned still_at(void) { return s_still[0].f == gVfo.freq ? 0u : s_still[1].f == gVfo.freq ? 1u : 2u; }

static void still_tune(void)
{
	static uint8_t last;
	unsigned i = still_at();

	if (i > 1u) {
		i = last ^ 1u;
		s_still[i].f = gVfo.freq;
		s_still[i].noises = s_still[i].rssis = s_still[i].k = s_still[i].n = 0;
		s_still[i].read = false;
	}
	last = (uint8_t)i;
}

static const Empty_t *empty_here(void)
{
	unsigned i = still_at();

	return i < 2u && s_still[i].read ? &s_still[i].e : &s_band_empty[band_of(gVfo.freq)];
}

static unsigned empty_noise(void) { return (empty_here()->noise + 4u) / 8u; }

static void gate(bool look)
{
	unsigned i = still_at(), idle = empty_noise(), under = BK4819_NoiseOpen(), over = BK4819_NoiseClose();
	unsigned noise_open = 0, noise_close = 0, glitch_open = 0, glitch_close = 0;

	if (!look && !s_strict && gVfo.squelch && gVfo.squelch <= GATE_LEVELS && s_demod == D_FM && i < 2u && s_still[i].n >= STILL && s_still[i].read
	    && idle > under + 6u && idle > over + 3u) {
		unsigned l = gVfo.squelch - 1u, most = idle - 6u - under;

		noise_open = GATE[l].noise_open < most ? GATE[l].noise_open : most;
		noise_close = noise_open + GATE[l].noise_close - GATE[l].noise_open;
		if (noise_close > idle - 3u - over)
			noise_close = idle - 3u - over;
		glitch_open = GATE[l].glitch_open;
		glitch_close = GATE[l].glitch_close;
	}
	s_gate_open = BK4819_SquelchGate((uint8_t)noise_open, (uint8_t)noise_close, (uint8_t)glitch_open, (uint8_t)glitch_close) && noise_open
	              ? (uint8_t)(under + noise_open) : 0;
}

static void still_tick(void)
{
	unsigned i = still_at();

	if (i < 2u && s_still[i].n < STILL && ++s_still[i].n == STILL)
		gate(false);
}

/* The noise and the level with no station, while the squelch is shut: a reading every 40 ms, and the mean of 12 each half second. The
 * noise differs from frequency to frequency (48 to 59 on 444 to 468 MHz), so the first of a new one counts whole, as long as it
 * is noise: 4 over the limit the chip closes at. Less may be a station too weak to open the squelch, which must not soon pass
 * for nothing, and counts little. The level the same, but the other way round: down fast, up slowly. */
static void idle_tick(bool sq)
{
	static uint8_t turn;
	unsigned i = still_at();
	Empty_t *b = &s_band_empty[band_of(gVfo.freq)], *e;
	int n, l;

	if (sq || s_demod != D_FM || i > 1u || s_still[i].n < 5u || (++turn & 3u))   /* 50 ms for the receiver to settle */
		return;
	s_still[i].noises = (uint16_t)(s_still[i].noises + read_noise());
	s_still[i].rssis = (uint16_t)(s_still[i].rssis + s_rssi);
	if (++s_still[i].k < 12u)
		return;
	n = s_still[i].noises * 8 / 12;
	l = s_still[i].rssis * 8 / 12;
	s_still[i].noises = s_still[i].rssis = s_still[i].k = 0;
	e = &s_still[i].e;
	if (!s_still[i].read)
		*e = *b;
	if (!e->rssi) {
		e->noise = (uint16_t)n;
		e->rssi = (uint16_t)l;
	} else {
		bool is_noise = n >= (BK4819_NoiseClose() + 4) * 8;
		int part = !is_noise ? 16 : !s_still[i].read || n > e->noise + 4 * 8 ? 1 : 4;   /* far under what is read now: spoiled by a station */

		e->noise = (uint16_t)(e->noise + (n - e->noise) / part);
		e->rssi = (uint16_t)(e->rssi + (l - e->rssi) / (l < e->rssi ? 2 : 16));
	}
	s_still[i].read = true;
	*b = *e;
	gate(false);
}

/* Squelch the stock way: the thresholds go into the BK4819 (REG_78, open << 8 | close) and the chip's own squelch
 * result, REG_0C bit 1, opens and closes the audio (stock sub_01E4DE3C, read by the squelch-open routine
 * sub_01E4E408). Thresholds: the radio's own (store/calib.h), else level 1 opens at about -122 dBm, each level 5 dB
 * more, 3 dB hysteresis. An RSSI compare in software (the first receiver build) opened only for a blink on a radio
 * (2026-11-21), so the RSSI is now read only for the bar. */
static void squelch_levels(bool look)
{
	uint8_t o, c;

	/* Squelch 0 with level 1's thresholds: the audio is open whatever the chip says, but RADIO_Carrier still asks the
	 * chip whether a signal is there (a scan, dual watch, BUSY LOCK). Level 0's own thresholds are 0 or under the
	 * noise, and with them only the chip's noise gates stood between plain noise and "a signal" (scan review,
	 * 2026-12-21; not seen on a radio either way, docs/TESTING.md). */
	sq_levels(&o, &c);
	BK4819_WriteRegister(BK4819_REG_78, (uint16_t)(o << 8 | c));
	BK4819_RxBand(gVfo.freq);            /* REG_4F by band (stock V0.04 writes it with REG_78; NRF none) */
	s_strict = 0;
	gate(look);
}

/* The chip says open: with the more forgiving limits (gate()) only when the noise read here says so too, for 60 ms, or 30 if it is
 * under stock's limit */
static bool open_sure(void)
{
	return !s_gate_open || (s_open_count >= 3 && s_noise_avg / 8u <= (s_open_steps < 6 ? BK4819_NoiseOpen() : s_gate_open));
}

/* A signal is there, tone or not: the chip's own squelch result (REG_0C bit 1, no tone in it). Dual watch uses it
 * so a carrier keeps it on a side while the tone detector locks, which takes a couple of hundred ms (radio,
 * 2026-11-22: with dual watch on, the other side never received). Not the RSSI against the REG_78 threshold: our
 * software RSSI compare was already wrong on a radio (squelch_levels), so it may have held dual watch on the active
 * side for ever. With squelch 0 the audio is always open, so only the chip's squelch counts. */
bool RADIO_Beeping(void) { return s_beep_ms != 0; }

bool RADIO_Carrier(void)
{
	if (s_state == RADIO_TX || s_rx_asleep || s_probe || s_settle)
		return false;
	return ((s_sq_seen ? s_sq_seen == 2u : BK4819_SquelchOpen()) && (s_state == RADIO_RX_OPEN || open_sure())) || (gVfo.squelch && !s_monitor && s_state == RADIO_RX_OPEN);
}

bool RADIO_Opening(void)
{
	return s_state == RADIO_RX && !s_rx_asleep && !s_probe && !s_settle && s_open_count && (!s_gate_open || s_noise_avg / 8u <= s_gate_open);
}

/* The beep's tone off and receive back on (BK4819_Beep turns the chip's receive path off while it plays). */
static void beep_end(void)
{
	unread();
	s_beep_ms = 0;
	BK4819_BeepLevel(false);           /* out over 2 ms, then off with the amp */
	BK4819_Beep(0);
	IO_Amp(AUDIO_BEEP, false);
	if (s_state != RADIO_TX) {
		BK4819_RxOn();
		rx_lock_new();
		audio(s_state == RADIO_RX_OPEN);
	}
}

/* The squelch tail (Sean, 2026-12-02: a loud rush for half a second when the other station stops). The chip's squelch
 * closes late, and we wait 150 ms more before believing it, so the speaker played the noise all that time. Once the
 * chip's squelch has closed, the audio alone is muted 30 ms later (unless the RSSI says a signal is still there), while
 * the state stays open for the 150 ms so scan and dual watch see no difference. While the chip's squelch is open the
 * level has to stay 8 dB under what has been heard for 100 ms before the audio is muted: a dip of a few ticks is a
 * fading voice (2026-12-04: 30 ms of it chopped a signal that was still there, while the green LED said RX), a loss
 * that lasts is the station gone and the chip not caught up yet. A signal back above the level is heard again, and one
 * that stays far weaker (about 30 dB at once) with the squelch still open is taken as the new level after 600 ms (as in 1.0.21): without that,
 * the rest of its transmission stayed muted.
 *
 * The level is compared with what has been heard, never with REG_78's open level: on a radio (2026-12-05) the RSSI
 * read a step or more under that level with a strong signal, and a 100 ms compare against it muted the whole signal.
 * The average is held while the audio is cut, so a station that comes back is heard at once.
 *
 * Below both, 8 dB under what has been heard and under the level the squelch closes at, the station is gone, not fading
 * (2026-12-24): muted after 40 ms, and the average is held from the first such reading. Until then it followed the level
 * down within 80 ms, so a weak station's end, 13 dB over the noise, was never 8 dB under it for long enough, and the rush
 * lasted until the chip closed: 280 ms with the chip 250 ms late, where a strong station's was cut at 90 (tests/tail_emu.mjs).
 *
 * REG_78's levels say nothing where an empty channel reads more than they ask for (2026-12-24, one NRFB radio, its own readings by
 * RADIO_TailTrace): a station close by ended, the RSSI fell at once from -6 to -102 dBm, and squelch 3 opens at -112. So the
 * empty channel passed for a carrier, "lost" could not be, and the hiss lasted to the closing, 240 to 320 ms, up to 1.6. The level is
 * compared with what this radio reads with no station (idle_tick), and with REG_78's only until that is known. And the noise
 * decides too (noise_gone), as a weak station has the same RSSI as none: it is back to what it was with no station, for 40 ms, or
 * 30 with the chip closed. */
#define TAIL_LOSS_TICKS 10u
#define TAIL_LOST_TICKS 4u
#define TAIL_WEAKER_TICKS 60u
#define HISS_STEP 8u                     /* the most one reading counts, a clear jump */
#define HISS_SLOW 2u                     /* and the least */
#define HISS_CUT  (4u * HISS_STEP)       /* the chip still open */
#define HISS_SHUT (3u * HISS_STEP)       /* and closed */
#define HISS_FADE (8u * HISS_STEP)       /* a station that fades, for FADE_TICKS after each time its noise came and went */
#define FADE_TICKS 200u

/* The noise (REG_65) of this reading, n: has the station gone? Over stock's closing threshold, whatever the level's (gate()), and 6 over what the station
 * has had, it may have, and the reading counts 2; three quarters of the way from there to what the noise is with no station, if
 * that is known, it counts up to 8. So a clear jump takes 4 readings, and noise that is only over the threshold 16: a voice too
 * loud for the filter or a weak station is noisy too, but not for as long. A reading well under takes it all back, and the
 * audio is on again. With the chip open for 600 ms all the same, it is how that station sounds. *quiet: a station's reading. */
static bool noise_gone(bool sq, bool shut, uint8_t n, bool *quiet)   /* shut: the chip has closed, or would with stock's limits */
{
	unsigned avg = s_noise_avg / 8u, idle = empty_noise(), lim = BK4819_NoiseClose(), clear, cut;

	if (lim < avg + 6u)
		lim = avg + 6u;
	clear = (avg + 3u * idle) / 4u + 2u; /* 2 over that, as the mean of an empty channel is under half of its readings */
	if (idle <= avg || clear < lim)
		clear = lim;
	*quiet = n < lim;
	if (s_fading)
		s_fading--;
	if (n >= lim) {
		unsigned step = n < clear ? HISS_SLOW : HISS_SLOW + n - clear;

		s_hiss = (uint8_t)(s_hiss + (step > HISS_STEP ? HISS_STEP : step));
		if (s_hiss > HISS_FADE)
			s_hiss = HISS_FADE;
	} else {
		if (n + 6u < lim) {
			if (s_hiss >= 2u * HISS_STEP)
				s_fading = FADE_TICKS;
			s_hiss = 0;
		} else if (!s_cut)
			s_hiss = s_hiss > 4u ? (uint8_t)(s_hiss - 4u) : 0;
		s_noise_avg = (uint16_t)(s_noise_avg - s_noise_avg / 8u + n);
	}
	cut = s_fading ? HISS_FADE : shut ? HISS_SHUT : HISS_CUT;
	s_hiss_held = s_hiss >= cut && sq ? (uint8_t)(s_hiss_held + 1u) : 0;
	if (s_hiss_held >= TAIL_WEAKER_TICKS) {
		s_noise_avg = (uint16_t)(n * 8u);
		s_hiss = s_hiss_held = 0;
	}
	return s_hiss >= cut;
}

/* ---- what was read, for RADIO_TailWaits (radio.h) */
static void trace_say(TailWhat_t what)
{
	static const uint8_t SET[4] = { BK4819_REG_78, BK4819_REG_4F, BK4819_REG_4D, BK4819_REG_4E };

	for (unsigned i = 0; i < 4u; i++)
		s_trace.set[i] = BK4819_ReadRegister(SET[i]);
	s_trace.ms = SYSTEM_Ms();
	s_trace.freq = gVfo.freq;
	s_trace.squelch = gVfo.squelch;
	s_trace.idle = (uint8_t)empty_noise();
	s_trace.noise = (uint8_t)(s_noise_avg / 8u);
	s_trace.level = (uint8_t)(s_sig_avg / 16u);
	s_trace.waits = 50u;
	s_trace.what = (uint8_t)what;
}

/* a closed one keeps the readings until it is sent, or for half a second when nobody takes it */
static bool trace_kept(void)
{
	if (s_trace.what != TAIL_CLOSED)
		return false;
	if (s_trace.waits && --s_trace.waits)
		return true;
	RADIO_TailSent();
	return false;
}

static void trace_put(uint8_t a, uint8_t b, uint8_t c)
{
	uint8_t *r = s_trace.r[s_trace.at];

	r[0] = a;
	r[1] = b;
	r[2] = c;
	s_trace.at = (uint8_t)((s_trace.at + 1u) % TAIL_READINGS);
	if (s_trace.n < TAIL_READINGS)
		s_trace.n++;
}

/* a reading while a station is heard. One that did not read the chip is put too, so that a reading's place is its time */
static void trace_heard(uint8_t a, uint8_t b, uint8_t c)
{
	if (!s_trace_on || s_state != RADIO_RX_OPEN || !gVfo.squelch || s_monitor || s_demod != D_FM)
		return;
	if (trace_kept()) {
		s_trace.late = s_trace.late < 255u ? (uint8_t)(s_trace.late + 1u) : 255u;
		return;
	}
	trace_put(a, b, c);
	if (s_trace.n == TAIL_FIRST && !s_trace.what)
		trace_say(TAIL_OPENED);
	else if (s_trace.n > TAIL_READINGS - 4u && s_trace.what == TAIL_OPENED)
		s_trace.what = TAIL_NONE;        /* not taken, and its readings are about to be written over */
}

/* the squelch closed, or 0: one second of every five, on one frequency (dual watch and a scan look at others meanwhile) */
static void trace_quiet(bool sq)
{
	if (!s_trace_on || s_demod != D_FM || trace_kept())
		return;
	if (++s_quiet < 400u)
		return;
	if (s_quiet == 400u) {
		s_trace.what = TAIL_NONE;
		s_trace.n = s_trace.at = 0;
		s_trace.freq = gVfo.freq;
	}
	if (!(s_quiet & 1u) && gVfo.freq == s_trace.freq) {
		trace_put((uint8_t)(s_rssi / 2u > 255u ? 255u : s_rssi / 2u), (uint8_t)(read_noise() | (sq ? 0x80u : 0u)),
		          (uint8_t)(read_glitch() / 2u | (s_rssi & 1u) << 7));
		if (s_trace.n == TAIL_READINGS) {
			trace_say(TAIL_QUIET);
			s_quiet = 0;
		}
	}
	if (s_quiet >= 1000u)
		s_quiet = 0;
}

void RADIO_TailTrace(bool on)
{
	s_trace_on = on;
	RADIO_TailSent();
}

const TailTrace_t *RADIO_TailWaits(void) { return s_trace.what ? &s_trace : 0; }

void RADIO_TailSent(void)
{
	if (s_trace.what != TAIL_OPENED)     /* its readings go on: they may be a closing's */
		s_trace.n = 0;
	s_trace.what = TAIL_NONE;
}

/* the chip's limits while a station is heard: stock's as soon as only noise is left, and for one that only the closing limit holds */
static void gate_heard(bool hiss, uint8_t n)
{
	uint8_t strict = s_strict == 2u ? 2u : hiss;
	unsigned i = still_at(), none = empty_noise(), most = s_gate_open + 3u;

	s_noise_slow = (uint16_t)(s_noise_slow - s_noise_slow / 64u + n);
	if (none && most > none - 3u)        /* as noisy as an empty channel, or 3 over the opening limit */
		most = none - 3u;
	if (s_gate_open && !hiss && s_noise_slow / 64u >= most) {
		strict = 2;
		if (i < 2u && s_noise_slow / 8u < s_still[i].e.noise)   /* what an empty channel is here, then */
			s_still[i].e.noise = (uint16_t)(s_noise_slow / 8u);
	}
	if (strict != s_strict) {
		s_strict = strict;
		gate(false);
	}
}

static void tail_cut(bool sq)
{
	uint8_t o, c, n = 0;
	unsigned none = empty_here()->rssi / 8u, noise = empty_noise();
	bool faded, lost, there, cut, hiss = false, quiet = true;
	static uint8_t lost_n, over;
	uint8_t glitch = 0;

	sq_levels(&o, &c);
	if (none) {                          /* 6 dB over an empty channel is a carrier, under that it may be none */
		o = c = (uint8_t)(none + 12u > 255u ? 255u : none + 12u);
	}
	if (s_demod == D_FM) {
		n = read_noise();
		if (s_gate_open || s_strict || s_trace_on)
			glitch = read_glitch();
		/* with the more forgiving limits the chip still says open where stock's would have closed, after 8 readings in a row over
		 * one of them (the readings of one radio beside its squelch bit): the tail goes by that, or it were longer. Not with a
		 * carrier there by its level: that is a voice too loud for the filter */
		over = !(s_gate_open || s_strict) || s_rssi >= o || (n <= BK4819_NoiseClose() && glitch <= BK4819_GlitchClose()) ? 0
		       : over < 255u ? (uint8_t)(over + 1u) : over;
		hiss = noise_gone(sq, !sq || over >= 8u, n, &quiet);
		gate_heard(hiss, n);
	}
	faded = s_demod == D_FM && s_rssi + 16u <= s_sig_avg / 8u;   /* 8 dB under what has been heard */
	lost = faded && s_rssi < c;
	there = s_rssi >= o || (noise && quiet);                     /* a carrier by its level, or still the station by its noise */
	lost_n = !lost ? 0 : lost_n < 255u ? (uint8_t)(lost_n + 1u) : lost_n;
	if (sq && over < 8u) {               /* the chip says a signal is there: a dip is not the station gone */
		if (!s_cut && !lost && quiet)    /* held while cut: the level a station has to come back to */
			s_sig_avg = s_sig_avg ? (uint16_t)(s_sig_avg - s_sig_avg / 8u + s_rssi) : (uint16_t)(s_rssi * 8u);
		s_gone = faded ? (s_gone < 255u ? (uint8_t)(s_gone + 1u) : s_gone) : 0;
		if (s_gone >= TAIL_WEAKER_TICKS) {
			s_sig_avg = (uint16_t)(s_rssi * 8u);
			s_gone = lost_n = 0;
		}
		cut = s_gone >= TAIL_LOSS_TICKS || lost_n >= TAIL_LOST_TICKS || hiss;
	} else {
		if (there) {                     /* closed, but a station is still there (a fade, not a tail): then the noise decides */
			s_gone = 0;
			if (quiet)
				s_sig_avg = s_sig_avg ? (uint16_t)(s_sig_avg - s_sig_avg / 8u + s_rssi) : (uint16_t)(s_rssi * 8u);
		} else if (s_gone < 255u)
			s_gone++;
		cut = s_gone >= 3u || hiss;
	}
	if (s_trace_on)
		trace_heard((uint8_t)(s_rssi / 2u > 254u ? 254u : s_rssi / 2u), (uint8_t)(n | (sq ? 0x80u : 0u)),
		            (uint8_t)(glitch / 2u | (cut ? 0x80u : 0u)));
	if (cut != s_cut) {
		s_cut = cut;
		if (!s_beep_ms)
			audio(true);
	}
}

/* What a 10 ms step counts as time alone: the RPT TAIL mute, the beep's length, the wait after a wake. False: the chip
 * is not read this step. */
static bool tick_time(void)
{
	s_sq_seen = 0;                       /* known again only if this step reads the chip */
	if (s_mute_ms && (s_mute_ms = s_mute_ms > 10u ? (uint16_t)(s_mute_ms - 10u) : 0) == 0 && s_state == RADIO_RX_OPEN)
		audio(true);
	if (s_beep_ms) {
		if (s_beep_ms > 10u)
			s_beep_ms -= 10u;
		else
			beep_end();
	}
	if (s_cw_tx.active && (s_state == RADIO_TX || s_overlay))   /* an ordinary receive gap still runs squelch */
		return false;
	if (s_settle && --s_settle)
		return false;
	return !(s_state == RADIO_TX || s_beep_ms || s_rx_asleep || s_probe);   /* off while a beep plays, asleep, probing */
}

/* A step the caller is late with: the main loop was held up (a screen drawn after a key, a flash sector erased) and
 * owes several steps at once. The lengths keep real time, but the chip is not read: the squelch, tone and lock counts
 * below are counts of readings 10 ms apart, and the same instant read three times over is not 30 ms of anything. Read
 * back to back, one closed squelch bit on a voice peak muted a signal that was being heard (radio, 2026-12-20: "the
 * reception cuts out on each button press" in the menu, BEEP OFF), 15 of them closed the squelch, and two low lock
 * bits started a calibration. The caller ends the row with one RADIO_Tick, which reads. A screen drawn has read it on the way,
 * 10 ms apart (RADIO_Sample): such a step has its own reading. */
static void step(void);

void RADIO_TickLate(void)
{
	if (s_samples) {                     /* read in the draw: a step like any other */
		Sample_t s = s_sample[0];

		s_samples--;
		for (unsigned i = 0; i < s_samples; i++)
			s_sample[i] = s_sample[i + 1u];
		s_with = &s;
		step();
		s_with = 0;
		return;
	}
	(void)tick_time();
	if (s_open_count && s_open_steps < 200u)
		s_open_steps++;
	trace_heard(0xFFu, 0xFFu, 0xFFu);
}

void RADIO_Tick(void)
{
	s_samples = 0;                       /* more than the pass owes: the chip says it better now */
	step();
}

/* After every block the LCD's driver sends (app.c lcd_after): a reading when one is due. Only where RADIO_Tick would take it, in FM
 * and with the squelch deciding; the tone scan goes by the time since its own last step, so it is left to that. */
void RADIO_Sample(void)
{
	uint32_t now;
	Sample_t *s = &s_sample[s_samples];

	if (s_samples >= SAMPLES || (s_state != RADIO_RX && s_state != RADIO_RX_OPEN) || s_beep_ms || s_rx_asleep || s_probe
	    || s_parked || s_overlay || s_settle || s_cw_tx.active || s_ts || s_monitor || !gVfo.squelch || s_demod != D_FM)
		return;
	now = SYSTEM_Ms();
	if (s_stepped) {                     /* the pass has just read it: from here on */
		s_stepped = false;
		s_read_ms = now;
	}
	if (now - s_read_ms < 10u)
		return;
	s_read_ms = now;
	s->r0c = BK4819_ReadRegister(BK4819_REG_0C);
	s->rssi = BK4819_GetRSSI();
	s->noise = BK4819_GetNoise();
	s->glitch = BK4819_GetGlitch();
	s_samples++;
}

static void step(void)
{
	uint16_t r0c;
	bool sq;

	if (!tick_time()) {
		trace_heard(0xFFu, 0xFFu, 0xFFu);
		return;
	}
	/* REG_0C once for the step: the lock bit, the squelch bit and the sub-audio bits all come from this read */
	s_stepped = true;
	r0c = s_with ? s_with->r0c : BK4819_ReadRegister(BK4819_REG_0C);
	sq = (r0c & BK4819_REG0C_SQUELCH) != 0;
	s_sq_seen = sq ? 2u : 1u;
	rx_lock_tick(r0c);
	s_rssi = s_with ? s_with->rssi : BK4819_GetRSSI();
	demod(demod_of());
	cw_level(sq);
	if (gVfo.squelch == 0 || s_monitor) {
		if (s_look == 1)                 /* MONITOR pressed while looking: the sub-audio off again */
			tone_look_end();
		if (s_state != RADIO_RX_OPEN) {
			s_state = RADIO_RX_OPEN;
			s_cut = false;
			audio(true);
		}
		if (gVfo.squelch == 0)
			trace_quiet(sq);
		return;
	}
	/* Tone squelch: heard for 30 ms to open, missing for 200 ms to close (DCS and CTCSS decoders drop out briefly
	 * on a weak signal). */
	if (gVfo.rx_tone) {
		if (BK4819_CssIn(r0c, css_kind(gVfo.rx_tone))) {
			s_tone_miss = 0;
			if (s_tone_count < 3u && ++s_tone_count == 3u)
				s_tone_heard = true;
		} else {
			s_tone_count = 0;
			if (s_tone_miss < 20u && ++s_tone_miss == 20u)
				s_tone_heard = false;
		}
	}
	still_tick();
	tone_look();                         /* of the signal open before this tick's change; it starts a tick later */
	tscan_tick();
	if (s_state == RADIO_RX) {
		idle_tick(sq);
		trace_quiet(sq);
		if (sq && s_gate_open) {             /* the last few readings of the noise, the newest half of it */
			uint16_t n = (uint16_t)(read_noise() * 8u);
			s_noise_avg = s_open_count ? (uint16_t)((s_noise_avg + n) / 2u) : n;
		}
		s_open_count = sq ? s_open_count + (s_open_count < 200u) : 0;
		s_open_steps = !s_open_count ? 0u : s_open_count == 1u ? 1u : (uint8_t)(s_open_steps + (s_open_steps < 200u));
		if (s_open_count >= 3 && s_tone_heard && open_sure()) {
			s_state = RADIO_RX_OPEN;
			s_close_count = 0;
			s_cut = false;
			s_gone = 0;
			s_sig_avg = (uint16_t)(s_rssi * 8u);
			s_noise_avg = (uint16_t)(s_demod == D_FM ? read_noise() * 8u : 0u);
			s_noise_slow = (uint16_t)(s_noise_avg * 8u);
			s_hiss = s_hiss_held = s_fading = 0;
			s_trace.late = 0;
			s_quiet = 0;
			if (s_trace.what != TAIL_CLOSED) {
				s_trace.what = TAIL_NONE;
				s_trace.n = 0;
			}
			if (!s_beep_ms)
				audio(true);
		}
	} else {
		tail_cut(sq);
		s_close_count = !sq ? s_close_count + 1 : 0;
		if (s_close_count >= 15 || !s_tone_heard) {         /* 150 ms of quiet, or the tone gone */
			if (s_trace_on && s_demod == D_FM && s_trace.n && s_trace.what != TAIL_CLOSED) {
				s_trace.id++;
				trace_say(TAIL_CLOSED);
			}
			if (s_strict) {
				s_strict = 0;
				gate(false);
			}
			s_state = RADIO_RX;
			s_open_count = 0;
			s_cut = false;
			if (!s_beep_ms)
				audio(false);
		}
	}
}

RadioState_t RADIO_State(void) { return s_state; }

/* A DTMF character heard on receive, or 0 (only while the squelch is open, so noise can't make codes). */
char RADIO_DtmfPoll(void)
{
	static const char MAP[16] = { '0', '1', '2', '3', '4', '5', '6', '7', '8', '9', 'A', 'B', 'C', 'D', '*', '#' };
	int c;

	if (s_state != RADIO_RX_OPEN) {
		/* What the chip latched from noise is dropped while there is no carrier, so it does not come out when the squelch
		 * opens. With a carrier it is kept: a first digit heard while the squelch is still opening. */
		if (s_state == RADIO_RX && !RADIO_Carrier())
			(void)BK4819_DtmfTake();
		return 0;
	}
	c = BK4819_DtmfTake();
	return c < 0 ? 0 : MAP[c & 15];
}
uint16_t RADIO_Rssi(void) { return s_rssi; }

/* ------------------------------------------------------------------------------------------- transmit
 * Only where the TX lock allows (radio/txlock.h; the amateur bands by default, AGENTS.md rule 5), and only through
 * a transmit path the hardware has. */
static uint32_t tx_freq(void)
{
	return gVfo.tx_freq ? gVfo.tx_freq : gVfo.freq;
}

static const char *tx_refusal(uint32_t f, bool low, bool narrow, bool cw)
{
	Band_t b = band_of(f);
	const char *why;
	uint8_t bias;

	if (!RADIO_ENABLE_TX)
		return "TX OFF IN BUILD";
	if (s_parked)
		return "NO TX ON BROADCAST";
	if (gVfo.rx_only)
		return "RX ONLY CHANNEL";
	if (!cw && s_overlay)
		return "NO VOICE TX IN CW";      /* the overlay is a CW receiver: a voice carrier there would be alone */
	if (!cw && demod_of())              /* a CW carrier is not a voice path: the demodulation does not forbid it */
		return "NO TX IN AM/USB";
	if (f < FREQ_MIN || f > FREQ_GAP_LO)        /* whatever the TX lock says: UNLOCKED too */
		return "NO TX PATH HERE";
	if ((why = TXLOCK_Check(f, low, narrow)) != 0)
		return why;
	if (b == BAND_AIR || b == BAND_220)
		return "NO TX PATH HERE";
	if (!CALIB_Present())
		return "NO TX: NO CALIB";
	if ((bias = CALIB_PaBias(f, gVfo.power)) == 0)   /* no calibration for this frequency: no TX */
		return "NO TX: CALIB 0";
	/* An erased endpoint is not a measured CW power setting (the p3 build's check). Voice admits 0xFF as before: this is
	 * not a calibration-integrity check. */
	if (cw && bias == 0xFFu)
		return "NO CW: CALIB FF";
	return 0;
}

const char *RADIO_TxRefusal(void)
{
	return tx_refusal(tx_freq(), gVfo.power == POWER_LOW, gVfo.narrow, false);
}

const char *RADIO_TxRefusalAt(uint32_t freq)
{
	return tx_refusal(freq, gVfo.power == POWER_LOW, gVfo.narrow, false);
}

const char *RADIO_CwTxRefusalAt(uint32_t freq)
{
	return tx_refusal(freq, gVfo.power == POWER_LOW, gVfo.narrow, true);
}

bool RADIO_TxAllowed(void) { return RADIO_TxRefusal() == 0; }

bool RADIO_StartTx(void)
{
	if (s_state == RADIO_TX || s_cw_tx.active || !RADIO_TxAllowed())
		return false;
	if (s_beep_ms)
		beep_end();
	audio(false);
	demod(D_FM);
	BK4819_DtmfRxOff();
	if (s_rx_asleep) {                   /* the receive switches as they always were when transmitting */
		front_end(band_of(gVfo.freq), false);
		BK4819_WriteRegister(BK4819_REG_37, gVariant.reg37);   /* the supplies on and 1 ms before the calibration, as RADIO_Apply */
		SYSTEM_WaitUs(1000);
	}
	s_rx_asleep = false;
	s_probe = s_listen = false;    /* the TX set-up writes REG_37 again (BK4819_TxOn) */
	s_probe_band = (Band_t)0xFF;
	unread();
	s_state = RADIO_TX;
	BK4819_SetFrequency(tx_freq());
	BK4819_SetFilterBandwidth(gVfo.narrow);
	front_end(band_of(tx_freq()), true);
	css_set(gVfo.tx_tone);
	{
		/* the calibrated gain, moved by the MIC GAIN setting (one chip step a notch) and kept inside the chip's field */
		int g = (int)CALIB_MicGain() + (int)(gRadioMicTrim > 30u ? 15u : gRadioMicTrim) - 15;

		BK4819_SetMicGain((uint8_t)(g < 0 ? 0 : g > (int)gVariant.mic_mask ? (int)gVariant.mic_mask : g));
	}
	BK4819_TxMute(false);
	BK4819_TxOn();
	BK4819_SetPa(CALIB_PaBias(tx_freq(), gVfo.power), CALIB_PaGain(gVfo.power));
	IO_LedTx(true);
	return true;
}

/* ------------------------------------------------------------------------------------------- CW keying
 * Ported from the owner's 1.0.15-p3 CW paddle build (build 20ed434, source.patch): a 4 ms bias ramp, 1 ms dead time and
 * 5 ms receive settle. Use the normal TX synthesizer state while keying. The frequency and
 * power are the guarded RF request's (the channel's calibrated power, docs/APP-API-DECISIONS.md 10.10) rather than the
 * p3 screen's 144-146 MHz LOW; receive is RADIO_Overlay (USB, 700 Hz, squelch open) rather than a private CW flag; and
 * the checks p3 made in app.c (programming, update, cable bytes, key lock, battery) are APP_TxRefusal, which app/rf.c
 * asks before every request and key. Everything here runs on the main thread, never in an interrupt. */
#define CW_PA_OFF_REG30 ((uint16_t)(BK4819_REG30_TX_ON & ~BK4819_REG30_PA_GAIN))
#define CW_RAMP_STEPS 16u
#define CW_RAMP_MS    4u
#define CW_RAMP_LATE_STEPS 3u
#define CW_WAIT_FAILED UINT32_MAX
#define CW_VCO_POWER_MS 1u
#define CW_CAL_TRIES    5u
#define CW_FIFTH_LIMIT_MS 19u  /* reserve the rest of a 40 WPM gap for key-up and RX */
#define CW_CAL_MS       3u
#define CW_CONFIRM_MS   3u
#define CW_PLL_LOCK     (1u << 9)       /* FD6818 REG_0C */

#if INPUT_ENABLE
void APP_ContactPoll(void) __attribute__((weak));   /* app.c, with INPUT_ENABLE: the core's contacts in a bounded wait */
#endif

static uint32_t cw_ticks(uint32_t tps, uint32_t ms)
{
	return (tps / 1000u) * ms + (tps % 1000u) * ms / 1000u;
}

/* No variable-speed delay and no idle callback (the BK4819 bus must not be re-entered): the poll hook only reads
 * contacts. A late or stopped timer fails closed; the poll limit bounds a stopped clock even though that clock cannot
 * supply a wall-time deadline, and is reset whenever the raw timer moves. */
static uint32_t cw_wait(uint32_t start, uint32_t after, uint32_t late)
{
	uint32_t previous = start;
	unsigned stalled = 0;

	for (;;) {
		uint32_t now = SYSTEM_Raw(), elapsed = now - start;
#if INPUT_ENABLE
		if (APP_ContactPoll)
			APP_ContactPoll();
#endif
		if (now == previous) {
			if (++stalled >= 4096u)
				return CW_WAIT_FAILED;
		} else {
			previous = now;
			stalled = 0;
		}
		if (elapsed > after + late)
			return CW_WAIT_FAILED;
		if (elapsed >= after)
			return elapsed;
		SYSTEM_WatchdogClear();
	}
}

/* Gate first: SetPa(0) uses the normal off gain byte, which must not be changed under an enabled gate at the end of the
 * falling envelope. Shutdown never waits for a ramp. */
static void cw_force_off(void)
{
	BK4819_WriteRegister(BK4819_REG_30, CW_PA_OFF_REG30);
	BK4819_SetPa(0, 0);
	IO_LedTx(false);
	s_cw_tx.keyed = false;
}

static void cw_restore(void)
{
	BK4819_WriteRegister(BK4819_REG_40, s_cw_tx.r40);
	BK4819_WriteRegister(BK4819_REG_50, s_cw_tx.r50);
	BK4819_WriteRegister(BK4819_REG_58, s_cw_tx.r58);
}

bool RADIO_CwActive(void) { return s_cw_tx.active; }
bool RADIO_CwKeyed(void) { return s_cw_tx.keyed; }
bool RADIO_CwReady(void) { return s_cw_tx.active && s_state == RADIO_TX; }
bool RADIO_CwPllFault(void) { return s_cw_tx.pll_fault; }

bool RADIO_CwCheckPll(void)
{
	if (gVariantKind != SYS_KIND_NRFB || (BK4819_ReadRegister(BK4819_REG_0C) & CW_PLL_LOCK))
		return true;
	RADIO_EndTx();
	s_cw_tx.pll_fault = true;
	return false;
}

static bool cw_receive_gap(void)
{
	uint32_t tps = SYSTEM_TicksPerSec();

	/* cw_force_off has closed the gate and zeroed the bias after the fall. */
	unread();
	BK4819_WriteRegister(BK4819_REG_30, 0);
	front_end_off();
	if (cw_wait(SYSTEM_Raw(), cw_ticks(tps, 1u), cw_ticks(tps, 1u)) == CW_WAIT_FAILED)
		goto fail;
	BK4819_WriteRegister(BK4819_REG_40, s_cw_tx.r40);
	BK4819_WriteRegister(BK4819_REG_50, s_cw_tx.r50);
	BK4819_SetFrequency(rx_freq());
	BK4819_SetFilterBandwidth(s_overlay || gVfo.narrow);
	demod(demod_of());
	if (s_demod == D_USB)
		BK4819_WriteRegister(0x43, 0x3658);
	if (!s_overlay)
		rx_squelch_reset();
	BK4819_RxOn();
	if (!s_overlay)
		BK4819_DtmfRxOn();
	front_end(band_of(gVfo.freq), false);
	if (cw_wait(SYSTEM_Raw(), cw_ticks(tps, 5u), cw_ticks(tps, 1u)) == CW_WAIT_FAILED)
		goto fail;
	s_state = s_overlay || s_monitor || gVfo.squelch == 0 ? RADIO_RX_OPEN : RADIO_RX;
	audio(s_state == RADIO_RX_OPEN);
	return true;
fail:
	RADIO_EndTx();
	return false;
}

static bool cw_pa_off(void)
{
	return BK4819_ReadRegister(BK4819_REG_36) == 0x007Fu &&
	       !(BK4819_ReadRegister(BK4819_REG_30) & BK4819_REG30_PA_GAIN) &&
	       !(BK4819_ReadRegister(BK4819_REG_33) & (BK4819_GPIO_TX_VHF | BK4819_GPIO_TX_UHF));
}

/* One NRFB failed to lock at 145.650 MHz with the PLL isolated. Keep the muted TX blocks powered and
 * pulse only CAL. Make room for a fifth attempt by shortening intermediate misses only.
 * The caller restores receive on any failure. A lock lost during confirmation is never retried. */
static bool cw_nrfb_prepare(uint32_t tps, uint32_t begin)
{
	uint32_t late = cw_ticks(tps, 1u);
	uint32_t retry_low = (tps + 3999u) / 4000u;   /* at least 250 us */
	uint32_t limit = cw_ticks(tps, CW_FIFTH_LIMIT_MS);
	uint32_t latest = limit - retry_low - cw_ticks(tps, CW_CAL_MS) - cw_ticks(tps, CW_CONFIRM_MS);
	uint32_t start;

	if (!cw_pa_off())
		return false;
	BK4819_TxPrepare(true);
	if (cw_wait(SYSTEM_Raw(), cw_ticks(tps, CW_VCO_POWER_MS), late) == CW_WAIT_FAILED)
		return false;
	for (unsigned attempt = 1; attempt <= CW_CAL_TRIES; attempt++) {
		uint16_t status = 0, seen = 0;

		if (attempt > 1) {
			if (!cw_pa_off())
				return false;
			if (attempt == CW_CAL_TRIES && SYSTEM_Raw() - begin > latest)
				goto unlocked;
			BK4819_WriteRegister(BK4819_REG_30, BK4819_REG30_TX_PLL_ON);
			if (cw_wait(SYSTEM_Raw(), retry_low, late) == CW_WAIT_FAILED)
				return false;
		}
		BK4819_WriteRegister(BK4819_REG_30, CW_PA_OFF_REG30);
		start = SYSTEM_Raw();
		/* In 267 attempts on one NRFB, every lock at 3 ms was visible at 2 ms.
		 * Two lows can end a miss early. Only the 3 ms sample can start confirmation.
		 * Keep the full fourth attempt when the fifth no longer fits. */
		for (unsigned ms = 1; ms <= CW_CAL_MS; ms++) {
			if (cw_wait(start, cw_ticks(tps, ms), late) == CW_WAIT_FAILED)
				return false;
			status = BK4819_ReadRegister(BK4819_REG_0C);
			seen |= status;
			if (ms == 2 && !(seen & CW_PLL_LOCK) && attempt > 1 && attempt < CW_CAL_TRIES &&
			    (attempt < CW_CAL_TRIES - 1u || SYSTEM_Raw() - begin <= latest))
				break;
		}
		if (!(status & CW_PLL_LOCK))
			continue;

		start = SYSTEM_Raw();
		for (unsigned ms = 1; ms <= CW_CONFIRM_MS; ms++) {
			if (cw_wait(start, cw_ticks(tps, ms), late) == CW_WAIT_FAILED)
				return false;
			if (!(BK4819_ReadRegister(BK4819_REG_0C) & CW_PLL_LOCK))
				goto unlocked;
		}
		/* Include register and software time in the final check before routing TX. */
		return cw_pa_off() && (attempt != CW_CAL_TRIES || SYSTEM_Raw() - begin <= limit);
	}
unlocked:
	s_cw_tx.pll_fault = true;
	return false;
}

bool RADIO_CwPrepare(void)
{
	uint32_t tps = SYSTEM_TicksPerSec();
	bool pulses = gVariantKind == SYS_KIND_NRFB;
	uint32_t begin = pulses ? SYSTEM_Raw() : 0;

	s_cw_tx.pll_fault = false;
	unread();
	if (!s_cw_tx.active) {
		if (s_state == RADIO_TX || RADIO_CwTxRefusalAt(tx_freq()))
			return false;              /* the radio is keyed by something else, or the checks say no */
		if (s_beep_ms)
			beep_end();
		s_cw_tx.r40 = BK4819_ReadRegister(BK4819_REG_40);
		s_cw_tx.r50 = BK4819_ReadRegister(BK4819_REG_50);
		s_cw_tx.r58 = BK4819_ReadRegister(BK4819_REG_58);
		s_cw_tx.bias = CALIB_PaBias(tx_freq(), gVfo.power);
		s_cw_tx.gain = CALIB_PaGain(gVfo.power);
		s_cw_tx.active = true;
		s_rx_asleep = s_probe = s_listen = false;
		s_probe_band = (Band_t)0xFF;
		IO_LedTx(false);
	}
	if (s_cw_tx.keyed)
		return false;
	if (tps < 1000u || RADIO_CwTxRefusalAt(tx_freq())) {
		RADIO_EndTx();
		return false;
	}
	if (s_state == RADIO_TX)
		return RADIO_CwCheckPll();      /* prepared already, with the PA off */
	/* RX_OPEN is no longer true once preparation starts muting and changing the path. A failed wait must take
	 * RADIO_EndTx's complete receive branch. */
	s_state = RADIO_RX;
	audio(false);
	BK4819_WriteRegister(BK4819_REG_30, 0);
	BK4819_SetPa(0, 0);
	front_end_off();
	if (!pulses && cw_wait(SYSTEM_Raw(), cw_ticks(tps, 1u), cw_ticks(tps, 1u)) == CW_WAIT_FAILED)
		goto fail;
	demod(D_FM);
	BK4819_DtmfRxOff();
	BK4819_WriteRegister(BK4819_REG_70, 0);
	BK4819_CssOff();
	BK4819_WriteRegister(BK4819_REG_58, (uint16_t)(s_cw_tx.r58 & ~1u));
	BK4819_TxMute(true);
	BK4819_WriteRegister(BK4819_REG_40, (uint16_t)(s_cw_tx.r40 & ~BK4819_REG40_TX_DEVIATION));
	BK4819_SetFrequency(tx_freq());
	BK4819_SetFilterBandwidth(gVfo.narrow);
	if (pulses) {
		if (!cw_nrfb_prepare(tps, begin))
			goto fail;
	} else {
		BK4819_TxPrepare(false);
		if (cw_wait(SYSTEM_Raw(), cw_ticks(tps, 5u), cw_ticks(tps, 1u)) == CW_WAIT_FAILED)
			goto fail;
	}
	front_end(band_of(tx_freq()), true);
	s_state = RADIO_TX;
	return true;
fail:
	RADIO_EndTx();
	return false;
}

bool RADIO_CwKeyTx(bool on)
{
	/* A symmetric requested bias curve, not a calibrated RF-amplitude curve. Logical ON/OFF start the rise/fall: the
	 * gate window includes the 4 ms fall. The keyer must count the blocked time in its next elapsed interval, without
	 * shortening marks or adding gap time. */
	static const uint8_t rise[CW_RAMP_STEPS + 1u] = {
		0, 2, 10, 21, 37, 57, 79, 103, 128, 152, 176, 198, 218, 234, 245, 253, 255
	};
	uint32_t tps, start, span, late;

	s_cw_tx.pll_fault = false;
	if (!s_cw_tx.active || (on && !RADIO_CwReady()))
		return false;
	if (on == s_cw_tx.keyed)
		return true;
	if (!RADIO_CwCheckPll())
		return false;
	tps = SYSTEM_TicksPerSec();
	if (tps < 1000u) {
		RADIO_EndTx();
		return false;
	}
	span = cw_ticks(tps, CW_RAMP_MS);
	late = span * CW_RAMP_LATE_STEPS / CW_RAMP_STEPS + 1u;
	if (on) {
		/* Select the calibrated gain while bias and PACTL are zero, before opening the PA gate. */
		BK4819_WriteRegister(BK4819_REG_36, (uint16_t)(s_cw_tx.gain & ~0x80u));
		BK4819_WriteRegister(BK4819_REG_30, BK4819_REG30_TX_ON);
	}
	start = SYSTEM_Raw();
	for (unsigned i = 1; i <= CW_RAMP_STEPS;) {
		uint32_t at = (span * i + CW_RAMP_STEPS - 1u) / CW_RAMP_STEPS;
		uint32_t elapsed = cw_wait(start, at, late);
		if (elapsed == CW_WAIT_FAILED) {
			RADIO_EndTx();
			return false;
		}
		if (on && i == 1u && !RADIO_CwCheckPll())
			return false;
		/* Use the bias for the current ramp time when service falls briefly behind.
		 * Replaying expired steps would extend the envelope into the next keyer interval. */
		unsigned step = elapsed >= span ? CW_RAMP_STEPS : elapsed * CW_RAMP_STEPS / span;
		unsigned level = rise[on ? step : CW_RAMP_STEPS - step];
		uint8_t bias = (uint8_t)((s_cw_tx.bias * level + 127u) / 255u);
		/* Keep the selected gain at zero bias too; the ordinary 0x007F off value comes only after the PA gate has
		 * closed, so key-up never briefly raises the internal gain. */
		BK4819_WriteRegister(BK4819_REG_36, bias ? (uint16_t)(bias << 8 | s_cw_tx.gain)
		                                            : (uint16_t)(s_cw_tx.gain & ~0x80u));
		i = step + 1u;
	}
	if (on) {
		if (!RADIO_CwCheckPll())
			return false;
		s_cw_tx.keyed = true;
		IO_LedTx(true);
		return true;
	}
	cw_force_off();
	return cw_receive_gap();
}

static void pitch_off(void)
{
	if (!s_cw_tx.pitch)
		return;
	s_cw_tx.pitch = false;
	BK4819_TxTonesOff();
	BK4819_TxMonitor(false);
	rx_level(gVfo.narrow);
	IO_Amp(AUDIO_TONE, false);
}

void RADIO_EndTx(void)
{
	if (s_state != RADIO_TX && !s_cw_tx.active)
		return;
	if (s_cw_tx.active) {
		if (s_state == RADIO_TX)
			cw_force_off();
		else {
			BK4819_SetPa(0, 0);
			IO_LedTx(false);
		}
		cw_restore();                  /* RX_Apply rebuilds mode, tone and squelch, but not these */
		s_cw_tx.active = false;
	} else
	{
		pitch_off();
		RADIO_TxToneOff();
	}
	BK4819_SetPa(0, 0);
	BK4819_CssOff();
	front_end(band_of(gVfo.freq), false);
	IO_LedTx(false);
	s_state = RADIO_RX;
	RADIO_Apply();
}

/* ------------------------------------------------------------------------------------------- tones over the air */
/* DTMF pairs in the order of the stock table (0x01E66136): 0-9, A, B, C, D, *, #. */
static const uint16_t DTMF_HZ[16][2] = {
	{ 941, 1336 }, { 697, 1209 }, { 697, 1336 }, { 697, 1477 }, { 770, 1209 }, { 770, 1336 }, { 770, 1477 },
	{ 852, 1209 }, { 852, 1336 }, { 852, 1477 }, { 697, 1633 }, { 770, 1633 }, { 852, 1633 }, { 941, 1633 },
	{ 941, 1209 }, { 941, 1477 },
};
/* codes 17-20, stock bytes in 10 Hz at 0x01E654A2 */
static const uint16_t SINGLE_HZ[4] = { 1000, 1450, 1750, 2100 };
/* s_txmon: heard locally; s_txbk: through the BK4819's own monitor (no DAC, or APRS), else through the MCU's DAC */
static bool s_txtone, s_txmon, s_txdual, s_txbk;
static bool s_txquiet;                   /* faded out (BK4819_TxToneFade): a gap, or not yet in; the words kept */
static uint16_t s_tx70;                  /* REG_70 with the gains, from BK4819_TxTonesQuiet */
static uint8_t  s_roger;                 /* the roger's note now, from 1; 0 = none */
static uint32_t s_roger_due;             /* SYSTEM_Ms when that note has had its length */
static bool     s_roger_tail;            /* the squelch tail tone when it ends */

/* The local sound of a sent tone. Stock monitors it through the BK4819 (TX mode 4, AF out at a fixed low gain); on
 * these radios that gave a speaker pop and no tone (issue 96, NRFB V0.04 and V0.05), so it is played on the MCU's
 * DAC as the key beeps and the CW sidetone are. Without the DAC (FM radio playing, or a build without it) the BK4819
 * monitor as before. */
bool (*gRadioToneHook)(uint16_t hz1, uint16_t hz2, uint16_t ms);
#define TX_LOCAL_MS 60000u               /* long enough for any held key; ended by RADIO_TxToneOff */

static void tx_local(uint16_t hz1, uint16_t hz2)
{
	if (s_txbk)
		return;
	if (gRadioToneHook && gRadioToneHook(hz1, hz2, TX_LOCAL_MS))
		return;
	IO_Amp(AUDIO_TONE, true);
	BK4819_TxMonitor(true);
	s_txbk = true;
}

/* The tones in or out on the air over 3 ms (2026-12-22): a gap or a stop fades out with the words kept, and the next
 * tone fades in. Each edge blocks for its 3 ms; a pitch change with the tone in is a word change, no dip. */
static void tone_edge(bool up)
{
	if (s_txquiet == up) {
		s_txquiet = !up;
		BK4819_TxToneFade(s_tx70, up);
	}
}

/* The generator on with the mic out, a first pitch pair, heard locally or not (dac: may use the MCU's DAC). It starts
 * at gain 0, so the words and REG_30 go in over silence; the caller brings it in with tone_edge. */
static void tx_tone_begin(bool dual, uint16_t hz1, uint16_t hz2, uint16_t w1, uint16_t w2, bool monitor, bool dac)
{
	pitch_off();
	RADIO_TxToneOff();
	s_tx70 = BK4819_TxTonesQuiet(dual);
	s_txquiet = true;
	BK4819_TxTonePair(w1, w2);
	BK4819_TxToneMode(true);
	if (monitor) {
		if (!dac) {
			IO_Amp(AUDIO_TONE, true);
			BK4819_TxMonitor(true);
			s_txbk = true;
		} else
			tx_local(hz1, hz2);
	}
	s_txtone = true;
	s_txdual = dual;
	s_txmon = monitor;
}

static bool tx_tone(uint8_t code, bool monitor, bool dac)
{
	if (s_state != RADIO_TX || s_cw_tx.active || (code > 15 && (code < 17 || code > 20)))
		return false;
	if (code < 16) {
		uint16_t lo = DTMF_HZ[code][0], hi = DTMF_HZ[code][1];
		if (s_txtone && s_txdual && !s_roger && s_txmon == monitor) {   /* the next code of a sequence */
			BK4819_TxTonePair(BK4819_ToneWord(lo), BK4819_ToneWord(hi));
			if (monitor)
				tx_local(lo, hi);
			tone_edge(true);             /* after a gap */
			return true;
		}
		tx_tone_begin(true, lo, hi, BK4819_ToneWord(lo), BK4819_ToneWord(hi), monitor, dac);
	} else
		tx_tone_begin(false, SINGLE_HZ[code - 17], 0,
		              (uint16_t)((uint32_t)(SINGLE_HZ[code - 17] / 10u) * 1032444u / 10000u), 0,   /* stock sub_01E40B52 */
		              monitor, dac);
	tone_edge(true);
	return true;
}

bool RADIO_TxTone(uint8_t code, bool monitor) { return tx_tone(code, monitor, true); }

/* An AX.25 frame as Bell 202 AFSK (APRS), while transmitting: the one-tone generator in the stock DTMF-sidetone
 * mode (mic off, heard locally), its frequency word changed at each bit, 1200 Hz or 2200 Hz, 1200 bits a second
 * timed on Timer 2. The generator keeps its phase when the word changes (to be checked on a radio). Blocks for
 * the whole frame: about 1 s for a position report with 300 ms of flags first. */
bool RADIO_SendAfsk(const uint8_t *frame, unsigned len, unsigned pre_flags)
{
	Ax25Tx_t t;
	int lv;
	uint32_t t0, tps = SYSTEM_TicksPerSec(), k = 0;
	const uint16_t mark = BK4819_ToneWord(1200), space = BK4819_ToneWord(2200);

	if (!tx_tone(17, true, false))            /* heard through the BK4819: the DAC can't follow the bits */
		return false;
	AX25_TxStart(&t, frame, len, pre_flags, 3);
	t0 = SYSTEM_Raw();
	while ((lv = AX25_TxNext(&t)) >= 0) {
		BK4819_TxTonePair(lv ? mark : space, 0);
		k++;
		while (SYSTEM_Raw() - t0 < k * (tps / 8u) / 150u)      /* k / 1200 s, no 64-bit division */
			;
		if (!(k & 63u))
			SYSTEM_WatchdogClear();
	}
	RADIO_TxToneOff();
	return true;
}

/* Any two pitches on the channel, for apps: the two tone generators in the stock sidetone mode (microphone out, heard
 * locally). It stays until RADIO_EndTx. The key scan's RADIO_TxToneOff leaves it alone; a DTMF key takes the
 * generators over, and the next call takes them back. 0 Hz: that one silent. */
bool RADIO_TxPitch(uint16_t hz1, uint16_t hz2)
{
	if (s_state != RADIO_TX || s_cw_tx.active)
		return false;
	if (!s_cw_tx.pitch) {
		RADIO_TxToneOff();
		BK4819_TxTonesOn(true);
		IO_Amp(AUDIO_TONE, true);
		BK4819_TxMonitor(true);
		s_cw_tx.pitch = true;
	}
	BK4819_TxTonePair(hz1 ? BK4819_ToneWord(hz1) : 0, hz2 ? BK4819_ToneWord(hz2) : 0);
	return true;
}

/* A gap: faded out, the words kept (until 2026-12-22 the words went to 0 at full gain, which stopped the generator
 * wherever it was). */
void RADIO_TxToneSilence(void)
{
	if (!s_txtone)
		return;
	tone_edge(false);
	if (s_txmon && !s_txbk && gRadioToneHook)
		(void)gRadioToneHook(0, 0, TX_LOCAL_MS);   /* silence, the amp kept on: no pop between codes */
}

/* Faded out first, then the generators off in the stock order (words 0, REG_24, REG_70 = 0), then the mic back (mic)
 * or left out until RADIO_EndTx */
static void tx_tone_off(bool mic)
{
	s_roger = 0;
	if (!s_txtone)
		return;
	tone_edge(false);
	BK4819_TxTonesOff();
	if (s_txbk) {
		if (mic)
			BK4819_TxMonitor(false);
		else
			BK4819_SetAF(BK4819_AF_MUTE);   /* the monitor off as BK4819_TxMonitor(false), REG_30 left */
		rx_level(gVfo.narrow);
		IO_Amp(AUDIO_TONE, false);
	} else {
		if (s_txmon && gRadioToneHook)
			(void)gRadioToneHook(0, 0, 0);
		if (mic)
			BK4819_TxToneMode(false);     /* the mic back */
	}
	s_txtone = s_txmon = s_txbk = false;
}

void RADIO_TxToneOff(void) { tx_tone_off(true); }

bool RADIO_TxToneOn(void) { return s_txtone; }

/* Roger beep: stock's two pitches, 1000 Hz then 850 Hz, each RADIO_ROGER_NOTE_MS (stock: 40 ms, which was too short
 * to be heard on the air once the transmitter had settled). Played by RADIO_TonePoll, so only its 3 ms edges block. */
typedef struct { uint16_t hz, ms; } RogerNote_t;   /* hz 0: a gap, the generator faded out with its word kept */
static const RogerNote_t ROGER_STOCK[] = { { 1000, RADIO_ROGER_NOTE_MS }, { 850, RADIO_ROGER_NOTE_MS } };
static const RogerNote_t ROGER_CHIRP1[] = { { 1760, 30 }, { 0, 30 }, { 1760, 30 }, { 0, 30 }, { 1760, 30 } };
static const RogerNote_t ROGER_CHIRP2[] = { { 911, 40 }, { 1800, 40 }, { 911, 40 }, { 1800, 40 }, { 911, 40 } };
static const struct { const RogerNote_t *note; uint8_t n; } ROGERS[RADIO_ROGER_STYLES] = {
	{ ROGER_STOCK, 2 }, { ROGER_CHIRP1, 5 }, { ROGER_CHIRP2, 5 },
};
static uint8_t s_roger_style;

uint16_t RADIO_RogerMs(uint8_t style)
{
	uint16_t ms = 0;

	if (style >= RADIO_ROGER_STYLES)
		style = RADIO_ROGER_STOCK;
	for (unsigned i = 0; i < ROGERS[style].n; i++)
		ms = (uint16_t)(ms + ROGERS[style].note[i].ms);
	return ms;
}

/* Note i's deadline, read just before its edge. Its length runs from the middle of its edge to the middle of the
 * next, as a receiver hears it, and is never short. A fade's middle (its third step) comes 1 to 1.2 ms in; a new
 * pitch with the tone in, between two tones, is a word write, heard at once. Two fades, or two words, need nothing;
 * a fade then a word 2 ms more, a word then a fade 1 ms less. */
static uint32_t roger_due(uint8_t i)
{
	const RogerNote_t *n = ROGERS[s_roger_style].note;
	bool word_in = i && n[i].hz && n[i - 1].hz, word_out = i + 1u < ROGERS[s_roger_style].n && n[i].hz && n[i + 1].hz;

	return SYSTEM_Ms() + n[i].ms + (!word_in && word_out ? 2u : 0u) - (word_in && !word_out ? 1u : 0u);
}

bool RADIO_RogerAs(uint8_t style, bool tail_after)
{
	if (s_state != RADIO_TX || s_cw_tx.active)
		return false;
	if (style >= RADIO_ROGER_STYLES)
		style = RADIO_ROGER_STOCK;
	uint16_t hz = ROGERS[style].note[0].hz;
	tx_tone_begin(false, hz, 0, BK4819_ToneWord(hz), 0, true, true);
	s_roger_style = style;
	s_roger = 1;
	s_roger_tail = tail_after;
	s_roger_due = roger_due(0);
	tone_edge(true);
	return true;
}

bool RADIO_Roger(bool tail_after) { return RADIO_RogerAs(RADIO_ROGER_STOCK, tail_after); }

bool RADIO_RogerBusy(void) { return s_roger != 0; }

/* The roger on deadlines (2026-12-22): a note ends once the clock has passed its deadline (roger_due, from the start
 * of its edge or word), and a call moves one note at most. A late call lengthens a note; none is cut short or left out.
 * The clock counts whole ms, so a note ends a whole ms past its deadline: up to 2 ms long, never short. Until then
 * RADIO_Tick counted the notes in 10 ms steps, and after a slow pass app.c ran the owed steps back to back, which
 * shortened or skipped CHIRP 1's 30 ms notes on the air. */
void RADIO_TonePoll(void)
{
	if (!s_roger || (int32_t)(SYSTEM_Ms() - s_roger_due) <= 0)
		return;
	if (s_roger < ROGERS[s_roger_style].n) {
		uint8_t i = s_roger++;
		const RogerNote_t *n = &ROGERS[s_roger_style].note[i];
		if (!s_txbk && gRadioToneHook)
			(void)gRadioToneHook(n->hz, 0, TX_LOCAL_MS);
		if (n->hz)
			BK4819_TxTonePair(BK4819_ToneWord(n->hz), 0);
		s_roger_due = roger_due(i);
		tone_edge(n->hz != 0);           /* a gap fades out with its word kept, the next tone in; a pitch alone: none */
		return;
	}
	/* The roger ends a transmission (app.c tx_release): the mic stays out (REG_30 0xC3FA) through the tail until
	 * RADIO_EndTx, so no step of the mic's noise comes before the tail (2026-12-22). Its own change: to undo it, call
	 * RADIO_TxToneOff here again. */
	tx_tone_off(false);                  /* s_roger = 0 */
	if (s_roger_tail)
		RADIO_TxTail();
}

void RADIO_MuteRx(uint16_t ms)
{
	s_mute_ms = ms;
	if (ms)
		audio(false);
}

void RADIO_TxTail(void)
{
	ToneKind_t k = TONE_Kind(gVfo.tx_tone);

	if (s_state != RADIO_TX || s_cw_tx.active)
		return;
	BK4819_TailTone(k == TONE_DCS_N || k == TONE_DCS_I, CALIB_CtcssLevel());
}

/* A short local tone (key beep, errors), never sent over the air. */
bool (*gRadioBeepHook)(uint16_t hz, uint16_t ms);

void RADIO_BeepCancel(void)
{
#if APP_FM_ENABLE
	FMRX_BeepCancel();                 /* the MCU's DAC: the tone's own count and the amp */
#endif
	if (s_beep_ms)
		beep_end();                    /* the BK4819 path: tone off, receive and its audio back */
}

static void beep(uint16_t hz, uint16_t ms, bool chip)
{
	if (s_cw_tx.active && s_state == RADIO_TX) {
		/* The CW sidetone plays while the transmitter is prepared for a mark, and during the mark: the MCU's DAC
		 * only. The BK4819's tone generator runs on its transmit audio path, so without the hook there is no local
		 * sound and none is claimed (app/rf.c's sidetone). */
		if (gRadioBeepHook)
			(void)gRadioBeepHook(hz, ms);
		return;
	}
	/* not while transmitting; not while the spectrum probes either: each step turns the receive path on again,
	 * which with the beep's audio routing played receiver noise (radio, 2026-11-24: "white noise" on UP/DOWN) */
	if (s_state == RADIO_TX || s_overlay)
		return;
	if (gRadioBeepHook && gRadioBeepHook(hz, ms))
		return;                          /* the MCU's DAC played it (app.c): the BK4819 untouched */
	if (s_probe || s_parked || !chip)
		return;
	if (s_beep_ms)
		BK4819_BeepLevel(false);         /* a beep still playing goes out first */
	BK4819_Beep(hz);                     /* set up at gain 0: REG_30's step is not heard */
	IO_Amp(AUDIO_BEEP, true);
	BK4819_BeepLevel(true);              /* then the tone in over 2 ms */
	unread();
	s_beep_ms = ms;
}

void RADIO_Beep(uint16_t hz, uint16_t ms) { beep(hz, ms, true); }

bool (*gRadioBeepSeqHook)(const BeepNote_t *n, uint8_t count);

void RADIO_BeepSeq(const BeepNote_t *n, uint8_t count)
{
	if (!count || s_state == RADIO_TX || s_overlay)
		return;                          /* as beep() */
	if (gRadioBeepSeqHook && gRadioBeepSeqHook(n, count))
		return;
	beep(n->hz, n->ms, true);
}

void RADIO_BeepSeqStop(const BeepNote_t *n)
{
	if (gRadioBeepSeqHook)
		(void)gRadioBeepSeqHook(n, 0);
}

/* The key beep. The MCU's DAC mixes it over a station. The BK4819's own tone needs the chip's receive path off for
 * its length, and a calibration after it: not worth a hole in a station that is being heard, so it is left out then
 * (squelch 0 is noise, not a station). Warnings (RADIO_Beep) still play either way. */
void RADIO_KeyBeep(void) { beep(RADIO_KEY_BEEP_HZ, RADIO_KEY_BEEP_MS, s_state != RADIO_RX_OPEN || !gVfo.squelch); }
