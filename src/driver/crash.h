/* Open-UV5R-Mini: what happens when the firmware crashes (release 1.0.0).
 *
 * The bootloader leaves the watchdog running and the main loop clears it every tick (driver/system.h), so a hang
 * ends in a watchdog restart. This adds:
 *   - handlers for the core's exceptions (vectors 0-2) from power-on: they note the vector and address, then stop
 *     clearing the watchdog, so the radio restarts cleanly (before, the vectors were set only when the FM radio
 *     opened; the FM receiver still puts its own in while it runs, which do the same);
 *   - a record in RAM that start-up does not clear (.ram2): "running" is set at start and cleared at a deliberate
 *     power-off, so finding it set at start means the last run ended in a restart, not the power switch;
 *   - a safe start: after CRASH_SAFE_AFTER restarts in a row that each came within CRASH_STABLE_MS of power-on,
 *     the things that start by themselves (broadcast FM in the VFO, the power-on picture, the beeps' DAC) are left
 *     off for that run, so a crash at start-up can't become a restart loop.
 * The update mode (PTT-A + = at power-on) is checked before any of this, so it stays reachable either way.
 * A power-off that cuts the supply clears the RAM (a magic word and its complement guard the record). */
#ifndef DRIVER_CRASH_H
#define DRIVER_CRASH_H

#include <stdbool.h>
#include <stdint.h>

/* What is known of the run before this one, for a look from outside (app/live.h ~LTR, "!crash") */
typedef struct {
	uint8_t  how;                        /* 0 it ended at the power switch, or the supply was cut; 1 an exception; 2 a hang */
	uint8_t  vec;                        /* the exception */
	uint8_t  at;                         /* gRdsAt: where the main loop was */
	uint32_t pc, rets;                   /* the exception's address, and the return address then */
	uint32_t hang_pc;                    /* a hang with the sound to the PC on: where its timer found the CPU (CRASH_Beat) */
	uint32_t up_ms;                      /* how long the run had gone */
	uint16_t stack;                      /* the least of the main stack that was left; 0: all of it was used, or more */
	uint16_t asserts;                    /* failed checks in JieLi's libraries, and where the last one was */
	uint32_t assert_at;
	uint8_t  view, screen;               /* VIEW and the screen it was on (CRASH_Where) */
	char     cmd[21];                    /* the last command from the cable or Bluetooth, and how long before the end it came */
	uint32_t cmd_ms;
} CrashLast_t;
const CrashLast_t *CRASH_Last(void);
void CRASH_Where(uint8_t view, uint8_t screen);   /* every tick */
void CRASH_Command(const char *line);    /* as it begins (app/monitor.c); ping, live and state, which come all the time, are not kept */
void CRASH_StackLeft(uint16_t left);     /* at power-on, before the stack is painted again (app/tasksys.c) */
uint32_t CRASH_Asserts(void);            /* in this run */
void CRASH_Assert(uint32_t at);          /* a failed check in a library (platform/jl_sdk/fm_glue.c) */
/* From an interrupt that comes WIRE_RATE times a second (driver/wire.c), of the highest priority: pc, where it came. Once the main
 * loop has not come round for limit of them, that is kept: a hang's address, also in an interrupt of a lower priority */
void CRASH_Beat(uint32_t pc, uint32_t limit);

#define CRASH_STABLE_MS  20000u      /* running this long counts as a good start */
#define CRASH_SAFE_AFTER 2u          /* restarts in a row before that: the next start is a safe one */

void CRASH_Init(void);               /* at start-up, after the update-mode check */
void CRASH_Tick(uint32_t uptime_ms); /* every tick */
void CRASH_CleanOff(void);           /* before a deliberate power-off or restart */
/* an exception taken by another handler (the FM receiver's, platform/jl_sdk/fmrx.c, which replaces ours once the beeps'
 * DAC opens at power-on): noted as ours does, so the next start shows "CRASH En PC" and not only "RESTARTED" */
void CRASH_Note(uint32_t vec, uint32_t pc, uint32_t rets);
bool CRASH_Restarted(void);          /* the last run ended in a restart (exception or watchdog) */
bool CRASH_Safe(void);               /* this is a safe start */
/* "CRASH E1 01E0ABCD" (an exception: its vector and address) or "RESTARTED at P" (no exception: a hang, the watchdog;
 * P is where the main loop was, radio/rds.h gRdsAt, I before the first pass); 0 when the last run ended normally */
const char *CRASH_Text(void);

#endif
