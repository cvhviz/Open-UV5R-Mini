/* Open-UV5R-Mini: crash record, exception handlers and the safe start (driver/crash.h). */
#include "driver/crash.h"
#include "driver/irq.h"

#define CRASH_MAGIC 0x43524132u      /* "CRA2": the record as it is since 1.9 */

typedef struct {
	uint32_t magic, check;           /* check = ~magic: anything else is RAM after a power cut */
	uint32_t running;                /* 1 from start-up until a deliberate power-off */
	uint32_t early;                  /* restarts in a row that came before CRASH_STABLE_MS */
	uint32_t vec;                    /* the exception: vector + 1, 0 = none (a watchdog restart) */
	uint32_t pc, rets;
	uint32_t up_ms;                  /* how long the run went, roughly (to CRASH_STABLE_MS) */
	uint32_t last_ms;                /* and all of it */
	uint32_t hang_pc, beats;         /* CRASH_Beat */
	uint32_t asserts, assert_at;     /* CRASH_Assert */
	uint32_t cmd_ms;
	uint8_t  view, screen;
	char     cmd[22];                /* CRASH_Command: 21 letters and a 0 */
} CrashRec_t;

static volatile CrashRec_t R __attribute__((section(".ram2.crash")));
/* Where the main loop is (radio/rds.h): a letter app.c sets as it goes. The definitions in app.c and radio/rds.c are
 * weak; this one is in the same RAM as the record, not cleared at start, so after a watchdog restart it still says
 * where the last run hung. Read only when the record is good (a power cut clears both). */
volatile uint8_t gRdsAt __attribute__((section(".ram2.crash")));
static bool s_restarted, s_safe, s_stable;
static uint32_t s_vec, s_pc;
static uint8_t s_at;
static CrashLast_t s_last;
static uint16_t s_stack;

#ifdef __PI32V2__
/* An exception: note it, then wait without clearing the watchdog, which restarts the radio. */
#define EXC_HANDLER(n)                                                                  \
	static IRQ_HANDLER void exc##n(void)                                                \
	{                                                                                   \
		uint32_t pc, rs;                                                                \
		__asm__ volatile("%0 = reti" : "=r"(pc));                                       \
		__asm__ volatile("%0 = rets" : "=r"(rs));                                       \
		R.vec = (n) + 1u;                                                               \
		R.pc = pc;                                                                      \
		R.rets = rs;                                                                    \
		for (;;)                                                                        \
			;                                                                           \
	}
EXC_HANDLER(0)
EXC_HANDLER(1)
EXC_HANDLER(2)
#endif

void CRASH_Init(void)
{
	bool ok = R.magic == CRASH_MAGIC && R.check == ~CRASH_MAGIC;

	if (ok && R.running) {           /* the last run did not end at the power switch */
		s_restarted = true;
		s_vec = R.vec;
		s_pc = R.pc;
		s_at = gRdsAt;
		s_last.how = R.vec ? 1u : 2u;
		s_last.vec = (uint8_t)(R.vec ? R.vec - 1u : 0u);
		s_last.at = s_at >= 'A' && s_at <= 'Z' ? s_at : '?';
		s_last.pc = R.pc;
		s_last.rets = R.rets;
		s_last.hang_pc = R.hang_pc;
		s_last.up_ms = R.last_ms;
		s_last.stack = s_stack;
		s_last.asserts = (uint16_t)(R.asserts > 0xFFFFu ? 0xFFFFu : R.asserts);
		s_last.assert_at = R.assert_at;
		s_last.view = R.view;
		s_last.screen = R.screen;
		s_last.cmd_ms = R.last_ms - R.cmd_ms;
		for (unsigned i = 0; i < sizeof s_last.cmd - 1u && R.cmd[i]; i++)
			s_last.cmd[i] = R.cmd[i];
		R.early = R.up_ms < CRASH_STABLE_MS ? R.early + 1u : 0u;
	} else
		R.early = 0;
	s_safe = R.early >= CRASH_SAFE_AFTER;
	R.magic = CRASH_MAGIC;
	R.check = ~CRASH_MAGIC;
	R.vec = R.pc = R.rets = 0;
	R.up_ms = R.last_ms = 0;
	R.hang_pc = R.beats = 0;
	R.asserts = R.assert_at = 0;
	R.view = R.screen = 0;
	R.cmd[0] = 0;
	R.cmd_ms = 0;
	R.running = 1;
	gRdsAt = 'I';                    /* start-up, until the main loop's first pass */
#ifdef __PI32V2__
	IRQ_SetVector(0, exc0);
	IRQ_SetVector(1, exc1);
	IRQ_SetVector(2, exc2);
#endif
}

void CRASH_Tick(uint32_t uptime_ms)
{
	R.last_ms = uptime_ms;
	R.beats = 0;
	R.hang_pc = 0;
	if (s_stable)
		return;
	R.up_ms = uptime_ms;
	if (uptime_ms >= CRASH_STABLE_MS) {
		s_stable = true;
		R.early = 0;                     /* a good start: the count begins again */
	}
}

void CRASH_CleanOff(void)
{
	R.running = 0;
	R.early = 0;
}

void CRASH_Note(uint32_t vec, uint32_t pc, uint32_t rets)
{
	R.vec = vec + 1u;
	R.pc = pc;
	R.rets = rets;
}

const CrashLast_t *CRASH_Last(void) { return &s_last; }
uint32_t CRASH_Asserts(void) { return R.asserts; }
void CRASH_Where(uint8_t view, uint8_t screen)
{
	R.view = view;
	R.screen = screen;
}

static bool begins(const char *s, const char *word)
{
	while (*word)
		if (*s++ != *word++)
			return false;
	return !*s || *s == ' ';
}

void CRASH_Command(const char *line)
{
	unsigned i = 0;

	if (begins(line, "ping") || begins(line, "live") || begins(line, "state"))
		return;
	for (; line[i] && i < sizeof R.cmd - 1u; i++)
		R.cmd[i] = line[i];
	R.cmd[i] = 0;
	R.cmd_ms = R.last_ms;
}

void CRASH_StackLeft(uint16_t left) { s_stack = left; }

void CRASH_Assert(uint32_t at)
{
	R.asserts++;
	R.assert_at = at;
}

void CRASH_Beat(uint32_t pc, uint32_t limit)
{
	if (++R.beats > limit)
		R.hang_pc = pc;
}

bool CRASH_Restarted(void) { return s_restarted; }
bool CRASH_Safe(void) { return s_safe; }

const char *CRASH_Text(void)
{
	static char t[22];
	char *p = t;
	const char *q;

	if (!s_restarted)
		return 0;
	q = s_vec ? "CRASH E" : "RESTARTED";   /* no exception noted: a hang (watchdog); the FM receiver's handler notes its
	                                        * own too (CRASH_Note) */
	while (*q)
		*p++ = *q++;
	if (s_vec) {
		*p++ = (char)('0' + (s_vec - 1u) % 10u);
		*p++ = ' ';
		for (int i = 7; i >= 0; i--)
			*p++ = "0123456789ABCDEF"[s_pc >> (4 * i) & 0xFu];
	} else if (s_at >= 'A' && s_at <= 'Z') {
		for (q = " at "; *q; q++)
			*p++ = *q;
		*p++ = (char)s_at;
	}
	*p = 0;
	return t;
}
