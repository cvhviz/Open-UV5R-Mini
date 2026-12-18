/* FREQ COPY's radio part (src/radio/fcopy.c) with a made-up BK4819: one front end at a time, two counter results that
 * agree, harmonics folded down, the crystal trim taken off, the tone or none, the audio following the signal.
 *   gcc -std=c11 -Wall -Wextra -Isrc -o build/fcopy_radio_host tests/fcopy_radio_host.c src/radio/fcopy.c src/radio/tones.c
 *   build/fcopy_radio_host */
#include <stdio.h>
#include "driver/bk4819.h"
#include "radio/fcopy.h"
#include "radio/radio.h"
#include "radio/tones.h"

uint16_t gAppTickMs = 10;
static uint32_t on_air, wobble = 12, reads, trim_ppm10;
static bool radio_uhf;                   /* the band the other radio sends on (the counter may read a harmonic) */
static bool uhf_front, counting, probing;
static uint16_t tone_raw, rssi = 60;
static uint32_t now_ms, css_at, listen_f;
static int bad;

void BK4819_WriteRegister(uint8_t r, uint16_t v) { if (r == 0x32) counting = v == 0x4245u; }
uint16_t BK4819_ReadRegister(uint8_t r)
{
	bool hears = on_air && counting && uhf_front == radio_uhf;
	uint32_t v = on_air + (reads & 1u ? wobble : 0);

	if (r == 0x0D) {
		reads++;
		return hears ? (uint16_t)(v >> 16) : 0x8000u;
	}
	if (r == 0x0E)
		return (uint16_t)(on_air + (reads & 1u ? wobble : 0));
	if (r == 0x68)
		return (uint16_t)(tone_raw * 206489u / 100000u);
	return 0;
}
uint32_t CALIB_TrimFreq(uint32_t f) { return f + (uint32_t)((uint64_t)f * trim_ppm10 / 10000000u); }
uint16_t BK4819_GetRSSI(void) { return rssi; }
uint16_t RADIO_ProbeRssi(uint32_t f, uint16_t us) { (void)us; uhf_front = f >= 30000000u; return 0; }
void RADIO_ProbeBegin(void) { probing = true; }
void RADIO_ProbeEnd(void) { probing = false; }
void RADIO_ProbeListen(uint32_t f) { listen_f = f; }
void RADIO_Beep(uint16_t hz, uint16_t ms) { (void)hz; (void)ms; }
void BK4819_CssScanStart(void) { css_at = now_ms; }
BK4819_Tone_t BK4819_CssScanRead(uint32_t *v)
{
	if (now_ms - css_at < 500u || rssi < 120u)
		return BK4819_TONE_OFF;
	*v = tone_raw;
	return tone_raw ? BK4819_TONE_CTCSS : BK4819_TONE_OFF;
}

static void run(unsigned ms) { for (unsigned t = 0; t < ms; t += 10u) now_ms += 10u, FCOPY_Tick(10); }
static void ck(const char *what, bool ok) { printf("%-60s %s\n", what, ok ? "ok" : "FAIL"); bad += !ok; }

int main(void)
{
	FCOPY_Begin(FCOPY_BandOf(44600000u));
	ck("UHF first for a UHF VFO: the UHF front end, the receiver taken", uhf_front && probing && FCOPY_Band() == FCOPY_UHF);
	on_air = 14652013u;
	tone_raw = 1000;
	rssi = 200;
	run(3000);
	ck("a VHF radio is not heard on UHF", FCOPY_State() == FCOPY_SEEK && !FCOPY_Freq());
	FCOPY_SetBand((uint8_t)(FCOPY_Band() + 1u));
	run(3000);
	ck("VHF: 146.52000, 100.0 Hz, listening with the audio on", FCOPY_Band() == FCOPY_VHF && FCOPY_Freq() == 14652000u
	   && FCOPY_Tone() == TONE_FromCtcss(1000u) && FCOPY_State() == FCOPY_LISTEN && listen_f == 14652000u && FCOPY_Heard());
	rssi = 60;
	run(300);
	ck("the signal gone: the audio closed", listen_f == 0 && !FCOPY_Heard());

	wobble = 41;
	FCOPY_Again();
	rssi = 200;
	run(3000);
	ck("results 410 Hz apart: nothing found", FCOPY_State() == FCOPY_SEEK);
	wobble = 12;

	on_air = 29304026u;                  /* the second harmonic of 146.52 */
	FCOPY_Again();
	run(3000);
	ck("293.04 on VHF: folded to 146.52000", FCOPY_Freq() == 14652000u);
	on_air = 43956039u;                  /* the third */
	FCOPY_Again();
	run(3000);
	ck("439.56 on VHF: folded to 146.52000", FCOPY_Freq() == 14652000u);

	FCOPY_SetBand(FCOPY_UHF);
	radio_uhf = true;
	trim_ppm10 = 40;                     /* the radio tunes 4 ppm high: the counter reads 4 ppm high */
	on_air = 46256435u;
	tone_raw = 0;
	run(5000);
	ck("462.56250 with the trim taken off (46256500 without)", FCOPY_Freq() == 46256250u);
	ck("no tone after 2 s of signal: listening, none", FCOPY_State() == FCOPY_LISTEN && !FCOPY_Tone());
	trim_ppm10 = 0;

	FCOPY_SetBand(FCOPY_350);
	on_air = 35012500u;
	run(3000);
	ck("350 band: 350.12500 through the UHF front end", uhf_front && FCOPY_Freq() == 35012500u);

	FCOPY_End();
	ck("the receiver given back", !probing && FCOPY_State() == FCOPY_OFF && !counting);
	printf(bad ? "FAIL\n" : "fcopy_radio_host: all passed\n");
	return bad != 0;
}
