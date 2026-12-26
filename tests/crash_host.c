/* The record of how the last run ended (src/driver/crash.c), on the PC: its RAM stays as it is over a "restart", as the radio's does over
 * the watchdog's. Built and run by tests/crash_host.py. */
#include <stdio.h>
#include <string.h>
#include "driver/crash.h"
#include "driver/irq.h"

void IRQ_SetVector(uint8_t n, void (*h)(void)) { (void)n; (void)h; }
void crash_again(void);                  /* the statics that a start clears (crash_host.py adds it to crash.c) */
static int bad;
static void ok(int c, const char *what) { bad += !c; printf("%s %s\n", c ? "ok  " : "FAIL", what); }

static const CrashLast_t *start(unsigned stack) { crash_again(); CRASH_StackLeft((uint16_t)stack); CRASH_Init(); return CRASH_Last(); }

int main(void)
{
	const CrashLast_t *c = start(1234);
	extern volatile uint8_t gRdsAt;

	ok(c->how == 0 && !CRASH_Text(), "power-on, nothing in the RAM: no crash");
	for (uint32_t t = 0; t < 30000; t += 20) {
		CRASH_Tick(t);
		for (int i = 0; i < 160; i++)
			CRASH_Beat(0x1E11111u, 24000u);
	}
	CRASH_Assert(0x1E22222u);
	gRdsAt = 'L';
	CRASH_Command("set put 45 0 and more than it keeps");
	CRASH_Command("live");
	CRASH_Command("state");
	CRASH_Where(2, 1);
	for (int i = 0; i < 24000 * 5; i++)
		CRASH_Beat(i < 24010 ? 0x1E33333u : 0x1E44444u, 24000u);
	c = start(4000);
	ok(c->how == 2 && c->at == 'L' && c->hang_pc == 0x1E44444u && c->up_ms == 29980 && c->stack == 4000, "a hang: the letter, where the timer found it, how long it had run, the stack");
	ok(c->asserts == 1 && c->assert_at == 0x1E22222u && !CRASH_Asserts(), "and the library's failed check; none in this run yet");
	ok(!strcmp(c->cmd, "set put 45 0 and mor") && !c->cmd_ms && c->view == 2 && c->screen == 1, "the last command that matters, the view and the screen");
	ok(!strcmp(CRASH_Text(), "RESTARTED at L"), CRASH_Text());
	CRASH_Tick(100);
	gRdsAt = 'V';
	CRASH_Note(1, 0x01E0ABCDu, 0x01E01234u);
	c = start(0);
	ok(c->how == 1 && c->vec == 1 && c->pc == 0x01E0ABCDu && c->rets == 0x01E01234u && c->at == 'V' && !c->hang_pc && c->stack == 0 && !c->asserts, "an exception: its number and address");
	ok(!strcmp(CRASH_Text(), "CRASH E1 01E0ABCD"), CRASH_Text());
	CRASH_Tick(100);
	CRASH_CleanOff();
	c = start(5000);
	ok(c->how == 0 && !CRASH_Text(), "switched off: no crash");
	puts(bad ? "FAILED" : "crash_host: all passed");
	return bad != 0;
}
