/* AUDIO LINK's filter from the wire's 24 kHz to 6 and to 8, on the PC (tests/audiofilter_host.py): tones go into the tap as the
 * interrupt gives them, 32 samples at a time, and the lines come out. For each: "t RATE HZ", then its lines. */
#include <math.h>
#include <stdio.h>
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#ifndef APP_FM_ENABLE
#define APP_FM_ENABLE 0
#endif
#include "app/audiolink.h"
#include "driver/adc.h"
#include "driver/wire.h"
#include "radio/radio.h"

static WireTap_t s_tap;
bool WIRE_Start(WireTap_t f) { s_tap = f; return true; }
void WIRE_Stop(void) { s_tap = 0; }
bool WIRE_StartOut(WireTap_t f) { return WIRE_Start(f); }
uint16_t ADC_Read(uint8_t ch, uint8_t n) { (void)ch; (void)n; return APP_FM_ENABLE ? 967 : 470; }   /* a radio with the wire, or without */
bool WIRE_On(void) { return s_tap != 0; }
bool RADIO_ProbeListening(void) { return false; }
RadioState_t RADIO_State(void) { return RADIO_RX_OPEN; }
void RADIO_TailTrace(bool on) { (void)on; }

#if APP_FM_ENABLE                        /* a radio that has broadcast FM too: which of the two is heard (AUDIO_Tick) */
#include "platform/jl_sdk/fmrx.h"
static WireTap_t s_station;
static bool s_playing, s_let_go;
bool FMRX_OutFree(bool on) { s_let_go = on && !s_playing; return s_let_go; }
bool FMRX_IsOpen(void) { return true; }
bool FMRX_Playing(void) { return s_playing; }
void FMRX_Listen(void (*f)(const int16_t *, uint32_t)) { s_station = f; }

static void state(const char *what) { printf("w %s wire %d station %d let go %d\n", what, s_tap != 0, s_station != 0, s_let_go); }

static void station(bool fast)
{
	char line[AUDIO_LINE + 1];
	int16_t x[WIRE_BLOCK];

	AUDIO_StartAt(fast);
	AUDIO_Tick(true);
	state("channel");
	s_playing = true;
	AUDIO_Tick(true);
	state("station");
	printf("t %d 1000\n", fast ? 8000 : 6000);
	for (unsigned b = 0, t = 0; b < 750u; b++) {
		for (unsigned i = 0; i < WIRE_BLOCK; i++, t++)
			x[i] = (int16_t)lround(5000 * sin(2 * M_PI * 1000 * t / 24000.0));
		s_station(x, WIRE_BLOCK);
		while (AUDIO_Line(line))
			puts(line);
	}
	AUDIO_Tick(false);                   /* an app that is not the system's */
	state("app");
	AUDIO_Tick(true);
	AUDIO_Release();                     /* the receiver is started or an app opens */
	state("release");
	AUDIO_Tick(true);
	s_playing = false;
	AUDIO_Tick(true);
	state("channel");
	AUDIO_Stop();
	state("off");
}
#endif

static void tone(bool fast, double hz, double counts)
{
	char line[AUDIO_LINE + 1];
	int16_t x[WIRE_BLOCK];

	AUDIO_StartAt(fast);
	AUDIO_Tick(true);
	printf("t %d %.0f\n", fast ? 8000 : 6000, hz);
	for (unsigned b = 0, t = 0; b < 750u; b++) {   /* 1 s */
		for (unsigned i = 0; i < WIRE_BLOCK; i++, t++)
			x[i] = (int16_t)(((int)lround(470 - 512 + counts * sin(2 * M_PI * hz * t / 24000.0))) * 16);
		s_tap(x, WIRE_BLOCK);
		while (AUDIO_Line(line))
			puts(line);
	}
	AUDIO_Stop();
}

int main(void)
{
	static const int HZ[] = { 300, 600, 1000, 1500, 2000, 2400, 2800, 3000, 3400, 3500, 4000, 4500, 5000, 6500, 7000, 8300 };

#if APP_FM_ENABLE
	station(false);
	station(true);
	return 0;
#endif
	for (int fast = 0; fast < 2; fast++)
		for (unsigned i = 0; i < sizeof HZ / sizeof *HZ; i++)
			tone(fast != 0, HZ[i], 150);
	tone(true, 1000, 500);               /* as far as the converter goes: nothing runs over */
	/* on at one rate, and asked for at the other; an app's own start leaves it as it is */
	AUDIO_StartAt(true);
	AUDIO_Start();
	printf("s %d", AUDIO_Fast());
	AUDIO_StartAt(false);
	printf(" %d", AUDIO_Fast());
	AUDIO_Stop();
	AUDIO_Start();
	printf(" %d %d\n", AUDIO_On(), AUDIO_Fast());
	return 0;
}
