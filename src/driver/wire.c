/* Open-UV5R-Mini: the receive-audio wire on Timer 1's interrupt. See driver/wire.h. */
#include "driver/wire.h"
#include "bsp/ac695n.h"
#include "driver/crash.h"
#include "driver/gpio.h"
#include "driver/irq.h"
#include "driver/system.h"
#if APP_FM_ENABLE && !defined(WIRE_HOST_TEST)
#include "platform/jl_sdk/fmrx.h"
#else
#define FMGLUE_AdcOut(on) ((void)(on))
#endif

#ifdef WIRE_HOST_TEST
/* tests/analog_host.c: the timer and ADC registers are words in the test, not the chip's. Nothing else changes. */
static volatile uint32_t s_t1_con, s_t1_cnt, s_t1_prd, s_adc_con, s_adc_res;
#define T1_CON  s_t1_con
#define T1_CNT  s_t1_cnt
#define T1_PRD  s_t1_prd
#define ADC_CON s_adc_con
#define ADC_RES s_adc_res
static volatile uint32_t s_t2_cnt;
#define T2_CNT  s_t2_cnt
#else
#define T1_CON  REG32(0x001E0500u)       /* as Timer 2 and 3 (driver/system.c): bit 0 count, bits 2-3 = 2 the crystal, 4-7 divider, */
#define T1_CNT  REG32(0x001E0504u)       /* bit 14 clears the interrupt */
#define T1_PRD  REG32(0x001E0508u)
#define T2_CNT  REG32(0x001E0604u)       /* the millisecond clock's (driver/system.c): the crystal / 64, 16 bits, never stopped */
#define ADC_CON REG32(0x001E3100u)
#define ADC_RES REG32(0x001E3104u)
#endif
#define IRQ_TIMER1 5
#define PC6     IO_PORTC(6)
#define CH      11u                      /* PC6's SAR channel (JieLi's adc_api.h) */
#define CH_OUT  15u                      /* the inside sources' channel: here the DAC's right output (FMGLUE_AdcOut) */
#define WORD(ch) (0x004Au | (ch) << 8)   /* no start delay, divider 2: 4 us a conversion (tests/p25live_app.c) */
#define PRD     (24000000u / 4u / WIRE_RATE - 1u)   /* the timer counts PRD + 1 ticks a period: without the -1 the wire ran
                                                       0.4 % slow, and P25 over it lost a third of its voice (2026-12-11) */

static volatile WireTap_t s_tap;
void (*volatile gWireAfter)(void);
static volatile bool      s_paused;
static volatile uint32_t  s_count, s_filled;
static int16_t            s_blk[WIRE_BLOCK], s_last;
static uint8_t            s_n;
static uint32_t           s_paused_at;
static uint32_t           s_word = WORD(CH);
/* Samples the interrupt could not take because it came late: a period is 15.625 counts of Timer 2, 125 eighths. s_late is how far
 * behind the samples are, s_gap how many are missing before the next one */
static uint16_t           s_at;
static int32_t            s_late;
static uint32_t           s_gap;

static void put(int16_t v)
{
	WireTap_t t = s_tap;

	s_blk[s_n++] = v;
	s_last = v;
	s_count++;
	if (s_n == WIRE_BLOCK) {
		s_n = 0;
		if (t)
			t(s_blk, WIRE_BLOCK);
		if (gWireAfter)
			gWireAfter();
	}
}

static IRQ_HANDLER void t1_irq(void)
{
	T1_CON |= 1u << 14;
#if defined(__PI32V2__) && !defined(WIRE_HOST_TEST)
	{
		uint32_t pc;                     /* where the CPU was: kept once the main loop has not come round for 3 s (driver/crash.h) */

		__asm__ volatile("%0 = reti" : "=r"(pc));
		CRASH_Beat(pc, 3u * WIRE_RATE);
	}
#endif
	if (s_paused)
		return;
	uint16_t at = (uint16_t)T2_CNT;
	int32_t v = ((int)(ADC_RES & 0x3FFu) - 512) * 16, from = s_last, n = (int32_t)s_gap + 1;

	ADC_CON |= 0x40u;                    /* the next one, ready long before the next interrupt */
	for (int32_t i = 1; i < n; i++) {    /* those missed before this one, on a line from the last to it: the sound keeps its time */
		put((int16_t)(from + (v - from) * i / n));
		s_filled++;
	}
	put((int16_t)v);
	/* This sample was taken right after the interrupt before; how late this one is says how many are missing after it */
	s_late += (int32_t)(uint16_t)(at - s_at) * 8 - 125;
	s_at = at;
	if (s_late < -125)
		s_late = -125;
	s_gap = s_late >= 125 ? (uint32_t)s_late / 125u : 0u;
	s_late -= (int32_t)s_gap * 125;
	if (s_gap > WIRE_RATE / 100u)
		s_gap = 0;                       /* over 10 ms: not a late interrupt */
}

static void adc_on(void)
{
#ifdef WIRE_HOST_TEST
	ADC_CON = s_word;
	ADC_CON |= 0x10u;
	ADC_CON |= 0x40u;
#else
	if (s_word != WORD(CH)) {            /* the DAC's output: PC6 is left alone */
		FMGLUE_AdcOut(true);
		ADC_CON = s_word;
		ADC_CON |= 0x10u;
		ADC_CON |= 0x40u;
		return;
	}
	GPIO_Port_t *q = GPIO_PIN_TO_PORT(PC6);
	uint32_t m = GPIO_PIN_TO_BIT(PC6);

	q->DIR |= m;                         /* an input, no pulls, not digital: the wire is never driven */
	q->PU &= ~m;
	q->PD &= ~m;
	q->DIE &= ~m;
	ADC_CON = s_word;
	ADC_CON |= 0x10u;
	ADC_CON |= 0x40u;
#endif
}

/* prio: 7 is not held by the Bluetooth library's critical parts (IRQ_Mask) */
static bool start(WireTap_t tap, uint32_t ch, uint8_t prio)
{
	if (s_tap || !tap)
		return false;
	s_word = WORD(ch);
	s_n = 0;
	s_count = s_filled = 0;
	s_last = 0;
	s_paused = false;
	adc_on();
	if (!IRQ_GlobalIsOn())
		IRQ_InitKeep();                  /* every interrupt off first, as driver/system.c's rest does */
	s_tap = tap;
	T1_CON = 1u << 14;
	T1_CNT = 0;
	T1_PRD = PRD;
	T1_CON = 1u << 0 | 2u << 2 | 1u << 4;    /* count, the crystal, divide by 4 */
	s_at = (uint16_t)T2_CNT;
	s_late = 0;
	s_gap = 0;
	IRQ_Request(IRQ_TIMER1, prio, t1_irq);
	IRQ_GlobalOn();
	return true;
}

bool WIRE_Start(WireTap_t tap) { return start(tap, CH, 3); }   /* an app's tap and the DAC's feed (gWireAfter) may be in the libraries */
bool WIRE_StartOut(WireTap_t tap) { return start(tap, CH_OUT, 7); }   /* app/audiolink.c's: it touches nothing of theirs */

static uint8_t s_masks;
unsigned WIRE_Masks(void) { return s_masks; }

#ifndef WIRE_HOST_TEST
#define T3_CON  REG32(0x001E0700u)
#define T3_CNT  REG32(0x001E0704u)
#define T3_PRD  REG32(0x001E0708u)
#define IRQ_TIMER3 7
static volatile uint32_t s_hits, s_inside;

static IRQ_HANDLER void t1_try(void)
{
	T1_CON |= 1u << 14;
	s_hits++;
}

static IRQ_HANDLER void t3_try(void)     /* priority 2, and long: does Timer 1 come in the middle of it? */
{
	T3_CON = 1u << 14;                   /* once */
	uint32_t was = s_hits;
	SYSTEM_WaitUs(150);
	s_inside = s_hits - was;
}

static uint32_t hits(uint8_t prio)       /* Timer 1 every 20 us for 200 us */
{
	uint32_t was = s_hits;
	IRQ_Request(IRQ_TIMER1, prio, t1_try);
	SYSTEM_WaitUs(200);
	return s_hits - was;
}

unsigned WIRE_MaskTest(void)
{
	static bool done;
	bool on = IRQ_GlobalIsOn();
	uint32_t low, high, plain;

	if (done || s_tap)
		return s_masks;
	done = true;
	T1_CON = 1u << 14;
	T1_CNT = 0;
	T1_PRD = 119u;
	T1_CON = 1u << 0 | 2u << 2 | 1u << 4;
	IRQ_GlobalOn();
	plain = hits(2);
	IRQ_Mask(true);
	SYSTEM_WaitUs(20);
	low = hits(2);
	high = hits(7);
	IRQ_Mask(false);
	T3_CON = 1u << 14;
	T3_CNT = 0;
	T3_PRD = 10u;
	T3_CON = 1u << 0 | 2u << 2 | 3u << 4;
	IRQ_Request(IRQ_TIMER3, 2, t3_try);
	SYSTEM_WaitUs(400);
	IRQ_Free(IRQ_TIMER3);
	T3_CON = 1u << 14;
	IRQ_Free(IRQ_TIMER1);
	T1_CON = 1u << 14;
	if (!on)
		IRQ_GlobalOff();
	s_masks = (uint8_t)((plain > 4u && !low && high > 4u ? 1u : 0u) | (s_inside > 2u ? 2u : 0u));
	return s_masks;
}
#endif

void WIRE_Stop(void)
{
	if (!s_tap)
		return;
	IRQ_Free(IRQ_TIMER1);
	T1_CON = 1u << 14;
	if (s_word != WORD(CH))
		FMGLUE_AdcOut(false);
	s_tap = 0;                           /* the global enable stays on: every other source is off, or someone else's */
}

bool WIRE_On(void) { return s_tap != 0; }
uint32_t WIRE_Count(void) { return s_count; }
uint32_t WIRE_Filled(void) { return s_filled; }

bool WIRE_Pause(void)
{
	if (!s_tap || s_paused)
		return false;
	s_paused = true;
	s_paused_at = SYSTEM_Raw();
	return true;
}

void WIRE_Resume(bool was)
{
	uint32_t n;

	if (!was)
		return;
	n = (uint32_t)(((uint64_t)(SYSTEM_Raw() - s_paused_at) * WIRE_RATE) / SYSTEM_TicksPerSec());
	ADC_CON = s_word;                    /* the channel back, the first result after a switch thrown away */
	ADC_CON |= 0x10u;
	ADC_CON |= 0x40u;
	for (uint32_t g = 0; !(ADC_CON & 0x80u) && g < 10000u; g++)
		;
	(void)ADC_RES;
	ADC_CON |= 0x40u;
	{
		uint32_t irq = IRQ_Save();
		for (uint32_t i = 0; i < n && i < WIRE_RATE / 10u; i++) {   /* the missed ones: the last value, so the timing stays */
			put(s_last);
			s_filled++;
		}
		s_at = (uint16_t)T2_CNT;
		s_late = 0;
		s_gap = 0;
		s_paused = false;
		IRQ_Restore(irq);
	}
}
