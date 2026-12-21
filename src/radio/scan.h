/* Open-UV5R-Mini: scanning, with the stock app's three resume modes (stock setting byte 0x0A).
 *
 *   TIME     stop on a signal, move on after 5 s even if it is still there
 *   CARRIER  stop on a signal, move on 2 s after it goes
 *   SEARCH   stop on the first signal and end the scan
 *
 * The VFO scans the stock scan range (setting bytes 0x2C-0x2F, whole MHz) in the VFO's step; channel mode scans the
 * channels with the scan flag. This file holds only the timing; app/app.c does the hops. The dwell per hop is our
 * own choice (the receiver needs a moment for the RSSI to settle), not taken from the stock app.
 */
#ifndef APP_SCAN_H
#define APP_SCAN_H

#include <stdbool.h>
#include <stdint.h>

typedef enum { SCAN_RESUME_TIME = 0, SCAN_RESUME_CARRIER = 1, SCAN_RESUME_SEARCH = 2 } ScanResume_t;
typedef enum { SCAN_IDLE = 0, SCAN_NONE, SCAN_HOP } ScanAction_t;

#define SCAN_DWELL_MS     60u
#define SCAN_PROBE_MS     120u   /* FM level hit, not a strong one that stays, with no hardware squelch opening yet; RF validation pending */
#define SCAN_CHECK_MS     300u   /* on a level hit: the chip's squelch and our debounce need more than a dwell to open */
#define SCAN_TIME_HOLD_MS 5000u
#define SCAN_CARRIER_MS   2000u

void         SCAN_Start(int dir, ScanResume_t mode, uint16_t tick_ms);
void         SCAN_SetTick(uint16_t tick_ms);   /* the time since the last SCAN_Tick, when ticks vary */
void         SCAN_Stop(void);
bool         SCAN_Active(void);
bool         SCAN_Holding(void);          /* stopped on a signal */
bool         SCAN_Checking(void);         /* moving, but a level hit is being checked before the next hop */
int          SCAN_Dir(void);
void SCAN_SetDir(int dir);     /* the way it goes, without a new start: a stop on a signal stays until SCAN_Skip */
void         SCAN_Skip(void);             /* not holding any more: the caller hops */
void         SCAN_Found(bool fm);         /* FM starts at SCAN_PROBE_MS; other modes SCAN_CHECK_MS */
/* A strong FM hit: SCAN_CHECK_MS, the squelch's verdict may come late. But one strong reading may have been static,
 * so at the time an ordinary hit would be left, with no carrier seen, SCAN_SureDue is true once (after SCAN_SetTick,
 * before SCAN_Tick): the caller looks at the level again and, if it is gone, SCAN_Unsure leaves the candidate at
 * SCAN_PROBE_MS as any other. It was 300 ms for every crack of static (scan review, 2026-12-21). */
void         SCAN_FoundSure(void);
bool         SCAN_SureDue(void);
void         SCAN_Unsure(void);
/* Each tick the chip's squelch is read open, before SCAN_Tick. Any opening keeps the full check, even if it fades,
 * and from the first one the scan does not hop until three readings (three ticks) have been taken. */
void         SCAN_Carrier(void);
bool         SCAN_CarrierSeen(void);      /* since the last hop or SCAN_Found */
/* Every tick, with the squelch state after the last hop: SCAN_HOP = move to the next frequency or channel now;
 * SCAN_IDLE = not scanning (also right after a SEARCH stop). */
ScanAction_t SCAN_Tick(bool open);

#endif
