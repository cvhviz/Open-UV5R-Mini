/* The wait that stops the CPU (src/driver/system.c rest), against two timers and an `idle` of this file's own: Timer 3 has to
 * end it on time, whatever else wakes the CPU meanwhile and whatever the clock's rate is.
 *   python tests/rest_host.py */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint64_t now;                     /* counts of the timers' clock */
static uint32_t t2_from, t3_prd, t3_con;
static uint64_t t3_from, t3_last;
static unsigned idles, slept, wdt, irq_every, reads;
static bool     global_on, was_global, masked, t3_wanted, kept, stuck;
static uint32_t dead;                    /* counts in a row with the CPU stopped: the watchdog's */

#define CPU_IDLE() cpu_idle()
static void cpu_idle(void);

#include "rest_test.c"                   /* system.c, its registers through get() and set() (rest_host.py) */

static void step(uint32_t n) { now += n; }

static uint32_t get(uint32_t a)
{
	reads++;
	if (reads % 3u == 0)
		step(1);                         /* the program itself takes time */
	switch (a) {
	case 0x1E0604: return (uint16_t)(now - t2_from);
	case 0x1E0700: return t3_con;
	case 0x1E0708: return t3_prd;
	default:       return 0;
	}
}

static void set(uint32_t a, uint32_t v)
{
	if (a == 0x1E0604)
		t2_from = (uint32_t)now;
	else if (a == 0x1E0700) {
		t3_con = v & ~(1u << 14);
		if (v & 1u)
			t3_from = now;
	} else if (a == 0x1E0708)
		t3_prd = v;
}

/* stopped until Timer 3's next round, or an interrupt of somebody else's */
static void cpu_idle(void)
{
	uint64_t t3 = ~0ull, other = irq_every ? (now / irq_every + 1u) * irq_every : ~0ull, to;

	idles++;
	if (!global_on || masked || !t3_wanted)
		stuck = true;
	if ((t3_con & 1u) && t3_prd)
		t3 = t3_from + ((now - t3_from) / t3_prd + 1u) * t3_prd;
	to = t3 < other ? t3 : other;
	if (to == ~0ull) {
		stuck = true;
		return;
	}
	slept += (unsigned)(to - now);
	dead = (uint32_t)(to - now) > dead ? (uint32_t)(to - now) : dead;
	now = to;
}

void P33_Or(uint32_t r, uint32_t v) { (void)r; (void)v; wdt++; }
bool IRQ_GlobalIsOn(void) { return global_on; }
void IRQ_GlobalOn(void) { global_on = true; }
void IRQ_GlobalOff(void) { global_on = false; }
bool IRQ_IsMasked(void) { return masked; }
void IRQ_InitKeep(void) { kept = true; }
void IRQ_Request(uint8_t n, uint8_t p, void (*h)(void)) { (void)p; (void)h; t3_wanted = n == 7; }
void IRQ_Free(uint8_t n) { if (n == 7) t3_wanted = false; }

static int bad;
static void check(bool ok, const char *what) { bad += !ok; printf("%s %s\n", ok ? "ok  " : "FAIL", what); }

int main(void)
{
	static const uint32_t RATE[] = { 375000, 2500000 }, PACE[] = { 2, 10, 20 };
	char b[120];

	now = 12345;
	SYSTEM_TimeInit();
	check(s_timer, "Timer 2 keeps the clock");
	for (unsigned r = 0; r < 2; r++)
		for (unsigned p = 0; p < 3; p++)
			for (unsigned o = 0; o < 3; o++) {
				uint32_t rate = RATE[r], late = 0, early = 0, t;
				uint64_t from;

				SYSTEM_SetTicksPerSec(rate);
				irq_every = o == 0 ? 0 : o == 1 ? rate / 24000u : rate / 400u;   /* nobody else; the wire's 24 kHz; now and then */
				gSystemNap = true;
				gSystemRest = p == 2;
				global_on = was_global = o != 0;
				idles = slept = 0;
				dead = 0;
				stuck = false;
				from = now;
				t = SYSTEM_Ms();
				for (unsigned n = 0; n < 500; n++) {
					uint32_t is;
					step(rate / 5000u);      /* 0.2 ms of work */
					SYSTEM_WaitUntil(t += PACE[p]);
					is = SYSTEM_Ms();
					late = is - t > late ? is - t : late;
					early += (int32_t)(is - t) < 0;
				}
				snprintf(b, sizeof b, "%7u a second, every %2u ms, %s: on time (late %u ms), stopped %u %%, %u stops", rate, PACE[p],
				         o == 0 ? "alone" : o == 1 ? "with 24 kHz of others" : "with others", late, (unsigned)(100ull * slept / (now - from)), idles);
				check(!early && late <= 1 && !stuck && slept > (now - from) / 2u, b);
				check(global_on == was_global && !t3_wanted && !s_rest_mark, "     the interrupts as they were, Timer 3 given back, no mark left");
				check(dead <= rate / 50u + 2u, "     never longer than 20 ms, the watchdog cleared before it");
			}
	SYSTEM_SetTicksPerSec(0);
	irq_every = 0;
	idles = 0;
	masked = true;
	SYSTEM_WaitUntil(SYSTEM_Ms() + 10);
	check(!idles, "priorities held off: not stopped, Timer 3 could not wake it");
	masked = false;
	gSystemNap = gSystemRest = false;
	SYSTEM_WaitUntil(SYSTEM_Ms() + 10);
	check(!idles, "not asked for: not stopped");
	gSystemNap = true;
	SYSTEM_WaitUntil(SYSTEM_Ms() + 10);
	check(idles == 1 && !SYSTEM_RestBad(), "asked for: stopped once");
	s_rest_mark = REST_MAGIC;            /* it restarted in there */
	SYSTEM_TimeInit();
	idles = 0;
	SYSTEM_WaitUntil(SYSTEM_Ms() + 10);
	check(!idles && SYSTEM_RestBad(), "after a restart while stopped it is not used again");
	check(kept, "the first time, with interrupts off, the table is cleared and the exceptions' handlers stay");
	printf(bad ? "%d FAILED\n" : "rest_host: all passed\n", bad);
	return bad != 0;
}
