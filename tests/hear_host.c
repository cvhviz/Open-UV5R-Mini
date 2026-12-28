/* HEAR (SYS_FEATURE_HEAR, Bandit 1.25) on the PC: src/app/audiolink.c built with the DAC code (APP_FM_ENABLE=1) against a
 * model of the wire (driver/wire.c) and of the DAC's output (FMRX_OutFree, fmrx.c). tests/hear_host.py builds and runs it.
 *
 * What it asserts:
 *  - start is refused with no app's code running, a second time, while the converter is somebody else's, and while the DAC
 *    cannot let go of its output (the FM radio's); nothing is left running after a refusal;
 *  - a radio with the wire hears from it (WIRE_Start, PC6); one without from the DAC's right output (WIRE_StartOut), which is
 *    let go of while it hears, taken back by a beep and let go of again at the next tick;
 *  - the tap gets the samples, and count says how many;
 *  - Listen (AUDIO LINK) yields: its wire goes at start, it does not take the converter or drive the output while the app
 *    hears, and it has both back at the tick after stop; meanwhile it takes the app's own sound while the squelch is open;
 *  - stop, source and count are the app's that started it: another app's code gets 0 and cannot stop it;
 *  - HEAR_Reset of another app leaves it, of its own app ends it, and the output is the DAC's again;
 *  - the wire stopped under it (an app's own WIRE_Stop) ends it at the next tick. */
#include <stdio.h>
#include "app/audiolink.h"
#include "driver/adc.h"
#include "driver/wire.h"
#include "platform/jl_sdk/fmrx.h"
#include "radio/radio.h"

static int fails;
static void ok(int c, const char *what)
{
	printf("%s %s\n", c ? "ok  " : "FAIL", what);
	fails += !c;
}

/* the wire: one tap, on PC6 (channel 11) or the DAC's output (15) */
static WireTap_t s_wtap;
static int s_wch, s_starts;
static uint16_t s_pc6 = 967;             /* no wire: the pin drifts up (audiolink.c has_wire) */
bool WIRE_Start(WireTap_t f) { if (s_wtap || !f) return false; s_wtap = f; s_wch = 11; s_starts++; return true; }
bool WIRE_StartOut(WireTap_t f) { if (s_wtap || !f) return false; s_wtap = f; s_wch = 15; s_starts++; return true; }
void WIRE_Stop(void) { s_wtap = 0; s_wch = 0; }
bool WIRE_On(void) { return s_wtap != 0; }
uint16_t ADC_Read(uint8_t ch, uint8_t n) { (void)n; return ch == 11 ? s_pc6 : 0; }

/* the DAC: its output driven (by the DAC) or let go of; a beep drives it while it plays; the FM radio keeps it */
static bool s_driven = true, s_beep, s_fm_has_dac;
static int s_frees_false;
bool FMRX_OutFree(bool on)
{
	if (on && s_fm_has_dac)
		on = false;
	if (!on)
		s_frees_false++;
	s_driven = !on || s_beep;
	return on;
}
bool FMRX_IsOpen(void) { return true; }
bool FMRX_Playing(void) { return false; }
void FMRX_Listen(void (*f)(const int16_t *x, uint32_t n)) { (void)f; }

static RadioState_t s_state = RADIO_RX_OPEN;
RadioState_t RADIO_State(void) { return s_state; }
bool RADIO_ProbeListening(void) { return false; }
void RADIO_TailTrace(bool on) { (void)on; }

static uint32_t s_got;
static int16_t s_first;
static void app_tap(const int16_t *x, uint32_t n) { if (!s_got) s_first = x[0]; s_got += n; }

static void block(void)                  /* the interrupt's next 32 */
{
	int16_t b[WIRE_BLOCK];
	for (unsigned i = 0; i < WIRE_BLOCK; i++)
		b[i] = (int16_t)(100 + i);
	if (s_wtap)
		s_wtap(b, WIRE_BLOCK);
}

int main(void)
{
	static int app_a, app_b;             /* two apps, by their AppDef's address as app.c has it */

	/* no app's code runs */
	ok(HEAR_Start(app_tap) == 0 && !WIRE_On() && !HEAR_On(), "no app's code running: refused");

	/* Listen on, on a radio without the wire: it reads the DAC's output, let go of */
	AUDIO_Start();
	ok(AUDIO_FromOut(), "Listen without the wire reads the DAC's output");
	AUDIO_Tick(true);
	ok(WIRE_On() && s_wch == 15 && !s_driven, "Listen has the converter on the output, and the output let go of");

	/* an app hears: Listen yields */
	HEAR_Running(&app_a);
	ok(HEAR_Start(0) == 0, "no tap: refused");
	ok(HEAR_Start(app_tap) == HEAR_OUT, "no wire: it hears from the DAC's output");
	ok(WIRE_On() && s_wch == 15 && !s_driven && HEAR_On(), "the converter on channel 15, the output let go of");
	ok(HEAR_Source() == HEAR_OUT, "source: the output");
	ok(HEAR_Start(app_tap) == 0, "a second start: refused");
	block();
	block();
	ok(s_got == 64 && s_first == 100 && HEAR_Count() == 64, "the tap gets the samples; count says 64");
	{
		int frees = s_frees_false;
		for (int i = 0; i < 5; i++)
			AUDIO_Tick(true);
		ok(s_frees_false == frees && !s_driven && s_wch == 15, "Listen's ticks leave the converter and the output to the app");
	}
	{
		/* the app's sound goes to the PC too while the squelch is open, and stops with it (Bandit 1.25) */
		unsigned before = AUDIO_Waits(), got = s_got;
		for (int i = 0; i < 200; i++)
			block();
		ok(AUDIO_Waits() > before && s_got > got, "squelch open: the app's sound goes to Listen too, and the app still gets it");
		s_state = RADIO_RX;
		AUDIO_Tick(true);
		before = AUDIO_Waits();
		for (int i = 0; i < 200; i++)
			block();
		ok(AUDIO_Waits() == before, "squelch closed: Listen takes none of it");
		s_state = RADIO_RX_OPEN;
		AUDIO_Tick(true);
	}
	s_beep = true;
	FMRX_OutFree(true);                  /* a key beep: fmrx.c drives the output while it plays */
	ok(s_driven, "a beep drives the output");
	s_beep = false;
	AUDIO_Tick(true);
	ok(!s_driven, "the tick after the beep lets go of it again");
	{
		int frees = s_frees_false;
		AUDIO_Stop();                    /* the page stops Listen ("!audio 0") */
		ok(s_frees_false == frees && !s_driven && WIRE_On(), "Listen stopped meanwhile: the app's output and converter stay");
		AUDIO_Start();
		ok(AUDIO_FromOut(), "and started again it still knows the radio has no wire");
	}

	/* another app's code: it can neither stop it nor read it */
	HEAR_Running(&app_b);
	ok(HEAR_Source() == 0 && HEAR_Count() == 0, "another app: source and count 0");
	HEAR_Stop();
	ok(HEAR_On() && WIRE_On(), "another app's stop: nothing");
	ok(HEAR_Start(app_tap) == 0, "another app's start: refused, it is taken");
	HEAR_Reset(&app_b);
	ok(HEAR_On() && WIRE_On(), "HEAR_Reset of another app: it goes on");
	HEAR_Running(0);
	HEAR_Stop();
	ok(HEAR_On(), "no app's code: stop does nothing");

	/* its own app goes */
	HEAR_Reset(&app_a);
	ok(!HEAR_On() && !WIRE_On() && s_driven, "HEAR_Reset of its app: the converter stopped, the output the DAC's");
	AUDIO_Tick(true);
	ok(WIRE_On() && s_wch == 15 && !s_driven, "Listen has the output back at the next tick");

	/* stop by the app itself */
	HEAR_Running(&app_a);
	ok(HEAR_Start(app_tap) == HEAR_OUT && s_wch == 15, "started again");
	HEAR_Stop();
	ok(!HEAR_On() && !WIRE_On() && s_driven && HEAR_Source() == 0, "its stop: converter and output back");
	AUDIO_Stop();
	ok(!WIRE_On(), "Listen off");

	/* the FM radio has the DAC: the output cannot be let go of */
	s_fm_has_dac = true;
	ok(HEAR_Start(app_tap) == 0 && !WIRE_On() && !HEAR_On(), "the DAC is the FM radio's: refused, nothing left running");
	s_fm_has_dac = false;

	/* the converter is somebody else's */
	WIRE_Start(app_tap);
	ok(HEAR_Start(app_tap) == 0 && !HEAR_On(), "an app's own WIRE_Start: refused");
	WIRE_Stop();

	/* a radio with the wire */
	s_pc6 = 470;
	ok(HEAR_Start(app_tap) == HEAR_WIRE && s_wch == 11 && s_driven, "with the wire: from PC6, the output left to the DAC");
	ok(HEAR_Source() == HEAR_WIRE, "source: the wire");
	WIRE_Stop();                         /* the app's own WIRE_Stop, under it */
	AUDIO_Tick(true);
	ok(!HEAR_On(), "the wire stopped under it: it ends at the next tick");
	HEAR_Running(&app_a);
	ok(HEAR_Start(app_tap) == HEAR_WIRE, "and can start again");
	HEAR_Reset(&app_a);
	ok(!WIRE_On(), "ended");

	printf(fails ? "FAIL: %d\n" : "all ok\n", fails);
	return fails ? 1 : 0;
}
