/* Open-UV5R-Mini: frequency copy, the radio part. Hold another radio close and key it: its frequency from the
 * BK4819's frequency counter, then its sub-audio tone, then listening there. It works as the stock Mini's SEARCH
 * (NRFB V0.05, the 100 ms copy states from 0x01E4FC62, read from its disassembly; the code is ours):
 *
 * - One band at a time, through that band's front end (VHF for VHF, UHF for UHF and 350; # steps them in the COPY
 *   screen, which starts on the VFO's band; stock starts on UHF).
 * - The counter (REG_32 = 0x4245 runs it, 0x4244 stops it; REG_0D bit 15 clear = a result, in 10 Hz
 *   (REG_0D & 0x7FF) << 16 | REG_0E) is read every 100 ms. Two results within 240 Hz, averaged, are a reading; it is
 *   folded down when it is a harmonic, per band as stock does it, and one out of the band starts over. No time limit.
 * - The reading is put back through the crystal trim (calibration 0xF216, which BK4819_SetFrequency applies to what is
 *   tuned, so the counter reads off by as much the other way), then to the nearer 2.5 or 6.25 kHz channel (stock: a
 *   250 Hz grid).
 * - Then the chip's tone scan there: a DCS code at once, a CTCSS tone read three times. Two seconds of signal with
 *   none: no tone (stock: 1.6 s).
 * - Then it listens there, the audio open while the signal is over about -100 dBm (stock: the same, with its tone).
 *
 * Before 2026-12-18 this was an app of UV-5R-Mini-Apps (fcopy/fcopy.c) and VHF and UHF were looked at by turns. */
#include "radio/fcopy.h"
#include "app/app.h"
#include "driver/bk4819.h"
#include "radio/radio.h"
#include "radio/tones.h"
#include "store/calib.h"

#define STEP_MS    100u                  /* stock's copy runs every 100 ms */
#define NEAR_10HZ  24u                   /* two counter results this close are one reading (stock) */
#define TONE_MS    2000u                 /* signal heard this long with no tone: none */
#define OPEN_RAW   120u                  /* -100 dBm: the audio opens (a radio up close is far over it) */
#define CLOSE_RAW  110u                  /* -105 dBm: it closes */

static struct {
	uint32_t f, rd[2];
	uint16_t tone, tone_last, ms, heard_ms, raw;
	uint8_t  st, band, n, same;
	bool     open;
} F;

static void counter(bool on) { BK4819_WriteRegister(0x32, on ? 0x4245u : 0x4244u); }

static void audio(bool on)
{
	if (on != F.open)
		RADIO_ProbeListen(on ? F.f : 0u);
	F.open = on;
}

static void seek(void)
{
	audio(false);
	F.st = FCOPY_SEEK;
	F.f = 0;
	F.tone = F.tone_last = 0;
	F.n = F.same = 0;
	F.heard_ms = F.raw = 0;
	(void)RADIO_ProbeRssi(F.band == FCOPY_VHF ? 14600000u : 44600000u, 0);   /* the band's front end */
	counter(false);
	counter(true);
}

/* a reading folded down as stock does (it can catch the second or third harmonic), 0: not one of this band's */
static uint32_t fold(uint32_t a)
{
	uint32_t f;

	switch (F.band) {
	case FCOPY_VHF:
		if (a < 10000000u || (a >= 20000000u && a < 25000000u))
			return 0;
		f = a < 20000000u ? a : a < 36000000u ? a / 2u : a / 3u;
		return f < 20000000u ? f : 0;
	case FCOPY_350:
		if (a < 30000000u)
			return 0;
		f = a < 70000000u ? a : a / 2u;
		return f < 40000000u ? f : 0;
	default:
		f = a < 52000000u ? a : a / 2u;
		return f > 40000000u ? f : 0;
	}
}

/* to the nearer channel of 2.5 or 6.25 kHz */
static uint32_t snap(uint32_t f)
{
	uint32_t a = (f + 125u) / 250u * 250u, b = (f + 312u) / 625u * 625u;
	uint32_t da = a > f ? a - f : f - a, db = b > f ? b - f : f - b;

	return db < da ? b : a;
}

static void found(uint32_t f)
{
	F.f = snap(f + f - CALIB_TrimFreq(f));   /* the trim the other way */
	(void)RADIO_ProbeRssi(F.f, 3200);    /* there, through its band's front end */
	BK4819_CssScanStart();
	F.st = FCOPY_TONE;
	F.heard_ms = 0;
	F.same = 0;
	F.tone_last = 0;
	RADIO_Beep(1000, 40);
}

static void look_freq(void)
{
	uint16_t hi = BK4819_ReadRegister(0x0D);
	uint32_t r, d, f;

	if (hi & 0x8000u)
		return;                          /* nothing yet */
	r = (uint32_t)(hi & 0x7FFu) << 16 | BK4819_ReadRegister(0x0E);
	if (!r)
		return;
	counter(false);
	F.rd[F.n++] = r;
	if (F.n < 2u) {
		counter(true);
		return;
	}
	F.n = 0;
	d = F.rd[0] > F.rd[1] ? F.rd[0] - F.rd[1] : F.rd[1] - F.rd[0];
	f = d > NEAR_10HZ ? 0 : fold((F.rd[0] + F.rd[1]) / 2u);
	if (f >= FREQ_MIN && f <= FREQ_GAP_LO)
		found(f);
	else
		counter(true);
}

static void tone_done(uint16_t t)
{
	F.tone = t;
	F.st = FCOPY_LISTEN;
	RADIO_Beep(t ? 1200 : 600, 60);
}

/* A DCS word that is no code (a CTCSS tone can look like one) doesn't hide the CTCSS result. */
static void look_tone(void)
{
	uint32_t v = 0;
	uint16_t t = 0, r;

	if (F.raw >= OPEN_RAW)
		F.heard_ms = (uint16_t)(F.heard_ms + STEP_MS);
	switch (BK4819_CssScanRead(&v)) {
	case BK4819_TONE_DCS_N:
		t = TONE_FromDcsWord(v);
		if (t) {
			tone_done(t);
			return;
		}
		r = BK4819_ReadRegister(0x68);
		if (!(r & 0x8000u))
			t = TONE_FromCtcss((r & 0x1FFFu) * 100000u / 206489u);
		break;
	case BK4819_TONE_CTCSS:
		t = TONE_FromCtcss(v);
		break;
	default:
		break;
	}
	if (t) {
		F.same = t == F.tone_last ? (uint8_t)(F.same + 1u) : 0;
		F.tone_last = t;
		if (F.same >= 2u) {
			tone_done(t);
			return;
		}
		BK4819_CssScanStart();           /* once more */
	}
	if (F.heard_ms >= TONE_MS)
		tone_done(0);
}

void FCOPY_Begin(uint8_t band)
{
	RADIO_ProbeBegin();                  /* the receiver is ours: audio off */
	F.open = false;
	F.ms = 0;
	F.band = band < FCOPY_BANDS ? band : FCOPY_UHF;
	seek();
}

void FCOPY_Again(void)
{
	if (F.st != FCOPY_OFF)
		seek();
}

void FCOPY_End(void)
{
	if (F.st == FCOPY_OFF)
		return;
	counter(false);
	audio(false);
	F.st = FCOPY_OFF;
	RADIO_ProbeEnd();                    /* the VFO back (RADIO_Apply) */
}

void FCOPY_Tick(uint16_t ms)
{
	if (F.st == FCOPY_OFF || (F.ms = (uint16_t)(F.ms + ms)) < STEP_MS)
		return;
	F.ms = 0;
	if (F.st != FCOPY_SEEK)
		F.raw = BK4819_GetRSSI();
	if (F.st == FCOPY_SEEK)
		look_freq();
	else if (F.st == FCOPY_TONE)
		look_tone();
	else if (!F.open && F.raw >= OPEN_RAW)
		audio(true);
	else if (F.open && F.raw < CLOSE_RAW)
		audio(false);
}

void FCOPY_ToneDone(void)
{
	if (F.st == FCOPY_TONE)
		tone_done(0);
}

void FCOPY_SetBand(uint8_t band)
{
	F.band = (uint8_t)(band % FCOPY_BANDS);
	FCOPY_Again();
}

FcopyState_t FCOPY_State(void) { return (FcopyState_t)F.st; }
uint8_t      FCOPY_Band(void) { return F.band; }
uint32_t     FCOPY_Freq(void) { return F.f; }
uint16_t     FCOPY_Tone(void) { return F.tone; }
uint16_t     FCOPY_Rssi(void) { return F.raw; }
bool         FCOPY_Heard(void) { return F.open; }

uint8_t FCOPY_BandOf(uint32_t f)
{
	return f < 30000000u ? FCOPY_VHF : f < 40000000u ? FCOPY_350 : FCOPY_UHF;
}

const char *FCOPY_BandName(uint8_t band)
{
	static const char *const N[FCOPY_BANDS] = { "UHF", "VHF", "350" };
	return N[band % FCOPY_BANDS];
}
