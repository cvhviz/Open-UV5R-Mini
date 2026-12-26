/* PC test of the real src/driver/wire.c pause/fill path (tests/analog_host.py builds and runs it).
 *
 * The path ADC_Sum uses (WIRE_Pause/WIRE_Resume) puts the samples it missed into the ring as the last value, so the
 * block timing stays; WIRE_Count grows by the filled ones and WIRE_Filled says how many of those there were. This test
 * runs those production functions and the production interrupt with the chip's registers replaced by words
 * (WIRE_HOST_TEST), so a regression in that accounting is visible in make check; the ADC's own polled conversion is a
 * separate hardware path and is not linked here.
 */
#include <stdio.h>
#include <math.h>
#include <stdint.h>
#include "driver/wire.h"

static uint32_t raw_now;
static volatile uint32_t taps, tap_n;
static int16_t seen[4096];
static uint32_t seen_n;

static void tap(const int16_t *x, uint32_t n)
{
	taps++;
	tap_n = n;
	for (uint32_t i = 0; i < n && seen_n < sizeof seen / sizeof seen[0]; i++)
		seen[seen_n++] = x[i];
}

/* the 600 Hz tone at the place each sample should have */
static uint32_t tone_n, tone_bad;
static void tone_tap(const int16_t *x, uint32_t n)
{
	for (uint32_t i = 0; i < n; i++, tone_n++) {
		double want = 300.0 * 16 * sin(2 * 3.14159265358979 * 600.0 * (double)tone_n / 24000.0);
		if (fabs(x[i] - want) > 300.0 * 16 / 4)                /* one place to the side is 0.16 */
			tone_bad++;
	}
}

/* the chip's pieces the wire driver uses, in the host build */
uint32_t SYSTEM_Raw(void) { return raw_now; }
uint32_t SYSTEM_TicksPerSec(void) { return 1000u; }
bool IRQ_GlobalIsOn(void) { return true; }
void IRQ_InitKeep(void) {}
void IRQ_GlobalOn(void) {}
void IRQ_Request(uint8_t n, uint8_t priority, void (*h)(void)) { (void)n; (void)priority; (void)h; }
void IRQ_Free(uint8_t n) { (void)n; }

#include "../src/driver/wire.c"

static int fails;
static void ok(bool cond, const char *what)
{
	printf("%s %s\n", cond ? "ok  " : "FAIL", what);
	if (!cond)
		fails++;
}

static void sample(uint16_t adc)
{
	ADC_RES = adc;
	t1_irq();
}

int main(void)
{
	ok(WIRE_Start(tap), "WIRE_Start takes the wire");
	ok(!WIRE_Start(tap), "a second WIRE_Start is refused");
	raw_now = 0;

	/* two samples, then ADC_Sum's pause: 10 ms at 1 kHz raw is 240 missed samples */
	sample(512 + 1);
	sample(512 + 2);
	ok(WIRE_Count() == 2 && WIRE_Filled() == 0, "two real samples counted, none filled");
	ok(WIRE_Pause(), "WIRE_Pause pauses a running wire");
	ok(!WIRE_Pause(), "a second WIRE_Pause changes nothing");
	raw_now = 10;
	WIRE_Resume(true);
	ok(WIRE_Count() == 242, "10 ms of pause adds exactly 240 samples");
	ok(WIRE_Filled() == 240, "all 240 missed samples are filled");
	ok(taps == 7 && tap_n == WIRE_BLOCK, "the filled samples reach the tap in whole blocks");
	ok(seen_n == 224 && seen[0] == 16 && seen[1] == 32, "the two real samples reach the tap in its blocks");
	{
		bool all_last = true;

		for (uint32_t i = 2; i < seen_n; i++)
			all_last = all_last && seen[i] == 32;
		ok(all_last, "every filled sample that reached the tap is the last real one");
	}

	/* resume(false) is not a pause, and a resume after the pause does not fill twice */
	WIRE_Resume(false);
	ok(WIRE_Count() == 242 && WIRE_Filled() == 240, "WIRE_Resume(false) changes nothing");

	/* one sample after resume is real again */
	sample(512 + 3);
	ok(WIRE_Count() == 243 && WIRE_Filled() == 240, "the first sample after resume is a real one");

	/* a long pause is capped at WIRE_RATE / 10, so a late resume cannot flood the ring */
	ok(WIRE_Pause(), "pause again");
	raw_now = 1000;
	WIRE_Resume(true);
	ok(WIRE_Filled() == 240 + WIRE_RATE / 10u, "a long pause fills at most 100 ms");

	/* a whole block of fills: 32 ms at 1 kHz raw is 768 samples, exactly 24 blocks, all of them the last value */
	WIRE_Stop();
	seen_n = 0;
	raw_now = 0;
	ok(WIRE_Start(tap), "the wire starts again for the whole-block case");
	WIRE_Pause();
	raw_now = 32;
	WIRE_Resume(true);
	{
		bool all_zero = seen_n == 768;

		for (uint32_t i = 0; i < seen_n; i++)
			all_zero = all_zero && seen[i] == 0;
		ok(all_zero, "a complete block of 768 filled samples is all the last value");
	}

	/* a pause with no wire, and a stop, change nothing */
	WIRE_Stop();
	ok(!WIRE_On(), "WIRE_Stop stops the wire");
	ok(!WIRE_Pause(), "WIRE_Pause with no wire is refused");
	WIRE_Stop();

	ok(WIRE_Start(tap), "the wire can start again after a stop");
	WIRE_Stop();
	ok(!WIRE_On(), "and stops again");

	/* the interrupt held for 1 ms of each 15, as Bluetooth did (a recording of 2026-12-24: 7 % of the samples never taken): the
	 * sound keeps its time, and a tone its shape but for the straight pieces. And with no holds nothing is ever filled in */
	for (int held = 0; held < 2; held++) {
		double conv = 0, worst = 0;
		uint32_t n0;

		s_t2_cnt = 60000;                                 /* it wraps on the way */
		tone_n = 0;
		tone_bad = 0;
		ok(WIRE_StartOut(tone_tap), "Listen's sampling starts");
		n0 = WIRE_Count();
		for (uint32_t k = 1; k <= 48000; k++) {           /* 2 s of periods */
			double t = k / 24000.0, at = t;               /* when the interrupt comes: a held one at the end of the hold */
			double in = t - (double)(uint32_t)(t / 0.015) * 0.015;

			if (held && in < 0.001 && t > 0.015) {
				if ((uint32_t)((t + 1 / 24000.0) / 0.015) * 0.015 > t || in + 1 / 24000.0 < 0.001)
					continue;                             /* one pending, however many periods went by */
				at = t - in + 0.001;
			}
			s_t2_cnt = (uint16_t)(60000u + (uint32_t)(at * 375000.0));
			ADC_RES = (uint32_t)(512.5 + 300.0 * sin(2 * 3.14159265358979 * 600.0 * conv));
			t1_irq();
			conv = at;                                    /* the next conversion starts now */
		}
		(void)worst;
		printf("     %s: %u samples for 48000 periods, %u filled in, %u of %u off the tone by more than a quarter\n",
		       held ? "1 ms held of each 15" : "nothing held", WIRE_Count() - n0, WIRE_Filled(), tone_bad, tone_n);
		ok(WIRE_Count() - n0 > 47960u && WIRE_Count() - n0 <= 48040u, "  as many samples as there was time");
		ok(held ? WIRE_Filled() > 2500u && WIRE_Filled() < 3400u : WIRE_Filled() == 0u, held ? "  the missed ones filled in" : "  and none filled in");
		ok(tone_bad * 100u < tone_n * (held ? 8u : 1u), "  the tone in its place");
		WIRE_Stop();
	}

	printf(fails ? "FAIL: %d\n" : "all ok\n", fails);
	return fails != 0;
}
