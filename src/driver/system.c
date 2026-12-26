/* Open-UV5R-Mini: delays, the millisecond clock and the watchdog. */
#include <stdbool.h>
#include <stdint.h>
#include "bsp/ac695n.h"
#include "driver/system.h"
#ifndef CORE_BUILD                       /* the core (the update mode) has none of the resting */
#include "driver/irq.h"
#include "radio/rds.h"
#endif

/* Measured on a radio (tests/radio/blink.c, 2026-11-21): about 0.75 loop turns per microsecond after the
 * bootloader, so 1 keeps every delay a little long, never short. Only the microsecond waits use it now: the CPU
 * clock changes (the FM radio runs it at 160 MHz), so the loop runs faster than it was measured at. */
#define LOOPS_PER_US 1u

/* The millisecond clock: Timer 2 (JieLi's JL_TIMER2, 0x1E0600: CON, CNT, PRD) on the crystal clock: CON bit 0 =
 * count, bits 2-3 = 2 the "osc" clock (SDK handshake_timer.c: 24 MHz), bits 4-7 = 3 divide by 64 (SDK irflt.c
 * timer_div), bit 14 = clear pending. Neither the stock app nor our code used Timer 2. 16 bits at 375 kHz wrap every
 * 175 ms, read far more often than that.
 * History (Sean, 2026-11-27): the 10 ms tick as a CPU loop counted uptime about 2x fast; then this timer with the
 * rate seen on Timer 3 while the FM radio ran (2.69 MHz) counted about 9x fast, so outside the FM radio the clock
 * really is 24 MHz. While the FM radio runs, it sets the rate it measures against its own interrupt
 * (SYSTEM_SetTicksPerSec), whatever the FM start does to the clock. */
#define T2_CON REG32(0x001E0600u)
#define T2_CNT REG32(0x001E0604u)
#define T2_PRD REG32(0x001E0608u)
#define T2_TICKS_PER_SEC 375000u         /* 24 MHz / 64 */

static bool     s_timer;                 /* the timer counts: otherwise the loop delays keep the clock */
static uint16_t s_last;
static uint32_t s_frac, s_ms, s_raw, s_tps = T2_TICKS_PER_SEC;

void (*gSystemIdle)(void);

#ifndef CORE_BUILD
/* Rest (gSystemRest, gSystemNap): the same timer clock as Timer 2. Interrupt 7 is Timer 3's in JieLi's numbering (timers
 * 0-3 are 4-7; ours FM 43, audio 12 and SARADC 23 fit it). JieLi's own idle task stops the core the same way, with
 * Bluetooth and the DAC running. */
#define T3_CON REG32(0x001E0700u)
#define T3_CNT REG32(0x001E0704u)
#define T3_PRD REG32(0x001E0708u)
#define T_RUN  (1u << 0 | 2u << 2 | 3u << 4)
#define IRQ_TIMER3 7
#define REST_MAGIC 0x52455354u
#define REST_LEAST 40u                   /* counts, 0.1 ms: not worth stopping for less */
#ifdef __PI32V2__
#define CPU_IDLE() do { __asm__ volatile("idle"); __asm__ volatile("csync"); } while (0)
#elif !defined CPU_IDLE                  /* tests/rest_host.c has its own */
#define CPU_IDLE() ((void)0)
#endif
bool gSystemRest, gSystemNap;
static volatile uint32_t s_rest_mark __attribute__((section(".ram2.rest")));   /* REST_MAGIC while the CPU is stopped */
static bool s_rest_bad, s_rest_irq;

bool SYSTEM_RestBad(void) { return s_rest_bad; }
RDS_AT_DEFINE;                           /* 'Z': stopped here (radio/rds.h) */

static IRQ_HANDLER void timer3_irq(void)
{
	T3_CON |= 1u << 14;
}

/* Timer 2's counts until SYSTEM_Ms says `until` (s_frac goes up by 1000 a count and gives a millisecond for every s_tps) */
static uint32_t counts_to(uint32_t until)
{
	int32_t ms = (int32_t)(until - SYSTEM_Ms());

	if (ms <= 0)
		return 0;
	if (ms > 20)
		ms = 20;                         /* the watchdog is cleared before every stop */
	return ((uint32_t)ms * s_tps - s_frac + 999u) / 1000u;
}

static void rest(uint32_t until)
{
	bool was = IRQ_GlobalIsOn();
	uint32_t con = T3_CON, prd = T3_PRD, n;

	if (counts_to(until) < REST_LEAST || IRQ_IsMasked())   /* masked, Timer 3 could not wake it */
		return;
	if (!s_rest_irq && !was)             /* every interrupt off first: the bootloader's settings are unknown */
		IRQ_InitKeep();
	s_rest_irq = true;
	SYSTEM_WatchdogClear();
	T3_CON = 1u << 14;
	IRQ_Request(IRQ_TIMER3, 3, timer3_irq);
	/* Another interrupt wakes the CPU too: the rest of the time is asked for again. The timer goes round, so one that is
	 * up between here and `idle` costs that much once more and never the wake-up. */
	while ((n = counts_to(until)) >= REST_LEAST) {
		T3_CON = 1u << 14;
		T3_CNT = 0;
		T3_PRD = n > 0xFFFFu ? 0xFFFFu : n;
		T3_CON = T_RUN;
		s_rest_mark = REST_MAGIC;
		gRdsAt = 'Z';
		if (!was)
			IRQ_GlobalOn();
		CPU_IDLE();
		if (!was)
			IRQ_GlobalOff();
		s_rest_mark = 0;
		gRdsAt = 'O';
	}
	IRQ_Free(IRQ_TIMER3);
	T3_CON = 1u << 14;
	T3_PRD = prd;
	T3_CON = (con & ~(1u << 15)) | 1u << 14;
}
#endif

/* The watchdog runs after the bootloader: on a radio (2026-11-21) our app restarted at the same point every time
 * (heartbeat ~68) without clears. Clear it as the stock app does, p33_or(0x80, 0x40), through our own P33 access
 * (the stock routine at 0x02000156 is RAM code we don't have). */
void SYSTEM_WatchdogClear(void)
{
	P33_Or(0x80, 0x40);
}

void SYSTEM_TimeInit(void)
{
	uint16_t a;

#ifndef CORE_BUILD
	s_rest_bad = s_rest_mark == REST_MAGIC;
	s_rest_mark = 0;
#endif

	T2_CON = 1u << 14;
	T2_CNT = 0;
	T2_PRD = 0xFFFFu;
	T2_CON = 1u << 0 | 2u << 2 | 3u << 4;
	a = (uint16_t)T2_CNT;
	SYSTEM_DelayUs(2000);                /* hundreds of counts: a timer that doesn't move isn't used */
	s_last = (uint16_t)T2_CNT;
	s_timer = s_last != a;
	s_frac = 0;
}

uint32_t SYSTEM_Ms(void)
{
	if (s_timer) {
		uint16_t n = (uint16_t)T2_CNT, d = (uint16_t)(n - s_last);

		s_last = n;
		s_raw += d;
		s_frac += (uint32_t)d * 1000u;
		while (s_frac >= s_tps) {
			s_frac -= s_tps;
			s_ms++;
		}
	}
	return s_ms;
}

#ifndef CORE_BUILD
/* A wait in real time on Timer 2, whatever the CPU clock: SYSTEM_DelayUs's loop runs about 4x short at 160 MHz
 * (Bluetooth connected, FM RADIO), so the spectrum's 3.2 ms settle became under 1 ms and it read the noise everywhere.
 * Without the timer: the loop. */
void SYSTEM_WaitUs(uint32_t us)
{
	uint32_t need, got = 0;
	uint16_t at;

	if (!s_timer) {
		SYSTEM_DelayUs(us);
		return;
	}
	need = (us * (s_tps / 1000u) + 999u) / 1000u + 1u;   /* one more: the first count may be nearly done */
	at = (uint16_t)T2_CNT;
	while (got < need) {
		uint16_t n = (uint16_t)T2_CNT;
		got += (uint16_t)(n - at);
		at = n;
	}
}
#endif

uint32_t SYSTEM_Raw(void)
{
	SYSTEM_Ms();
	return s_raw;
}

uint32_t SYSTEM_TicksPerSec(void)
{
	return s_tps;
}

void SYSTEM_SetTicksPerSec(uint32_t tps)
{
	SYSTEM_Ms();
	s_tps = tps >= 1000u ? tps : T2_TICKS_PER_SEC;
	s_frac = 0;
}

void SYSTEM_DelayUs(uint32_t us)
{
	for (volatile uint32_t i = us * LOOPS_PER_US; i; i--)
		;
}

void SYSTEM_DelayMs(uint32_t ms)
{
	uint32_t t0 = SYSTEM_Ms();

	if (!s_timer) {
		while (ms--) {
			SYSTEM_WatchdogClear();
			SYSTEM_DelayUs(1000);
			s_ms++;
		}
		return;
	}
	while (SYSTEM_Ms() - t0 <= ms) {     /* never short: the first millisecond may be part gone */
		SYSTEM_WatchdogClear();
		SYSTEM_DelayUs(50);
	}
}

void SYSTEM_WaitUntil(uint32_t ms)
{
#ifndef CORE_BUILD
	if ((gSystemRest || gSystemNap) && s_timer && !s_rest_bad && !gSystemIdle)
		rest(ms);
#endif
	while ((int32_t)(SYSTEM_Ms() - ms) < 0) {
		SYSTEM_WatchdogClear();
		if (gSystemIdle)
			gSystemIdle();
		else
			SYSTEM_DelayUs(50);
	}
}
