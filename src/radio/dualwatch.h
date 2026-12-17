/* Open-UV5R-Mini: dual watch timing (stock setting 0x04). app/app.c does the tuning; this decides when.
 *
 * Active side without a signal for 300 ms: listen on the other side for 200 ms. The first 40 ms after the retune are
 * ignored (the RSSI and the chip's squelch still show the old side). A signal there holds the radio on that side
 * until it has been gone for 2 s; a signal on
 * the active side keeps it there for 2 s more, a transmission for 0.5 s (Sean: 2 s for both 2026-11-28, too long after
 * transmitting 2026-11-29). "Signal" is a carrier
 * (RADIO_Carrier), not the full squelch: the tone detector needs a couple of hundred ms to lock, and swapping sides
 * restarts it (radio, 2026-11-22: with the full squelch and a 100 ms peek, tones never opened and the other side never
 * received). The timing is our own choice; the stock app's is not traced yet.
 */
#ifndef APP_DUALWATCH_H
#define APP_DUALWATCH_H

#include <stdbool.h>
#include <stdint.h>

#define DW_ACTIVE_MS 300u
#define DW_PEEK_MS   200u
#define DW_SETTLE_MS 40u
#define DW_HANG_MS   2000u
#define DW_AFTER_MS  2000u
#define DW_AFTER_TX_MS 500u
#define DW_DUE_SLACK 20u                 /* DW_Due: a tick or two early, as the next DW_Tick adds its own */
#define DW_SCAN_HANG_MS 500u             /* while the active side scans: back to it soon after the other side's signal ends */
#define DW_SCAN_ACTIVE_MS 1000u          /* while the active side scans: one look a second, so the scan keeps its pace */

typedef enum { DW_NONE = 0, DW_BEGIN, DW_END, DW_HELD } DwAction_t;

void       DW_Reset(void);                 /* back on the active side (after dual watch was ended) */
void       DW_SetActiveMs(uint16_t ms);    /* the time on the active side between looks (DW_ACTIVE_MS) */
void       DW_SetHangMs(uint16_t ms);      /* how long the other side is kept after its signal ends (DW_HANG_MS) */
void       DW_Defer(uint16_t tick_ms);     /* on the active side, not looking yet: the time counts, no look starts */
bool       DW_Due(void);                   /* on the active side and a look is due: the next DW_Tick begins one */
bool       DW_Peeking(void);
bool       DW_Held(void);                  /* peeking and the other side has a signal */
void       DW_Pause(void);                 /* transmitting on the active side: stay DW_AFTER_TX_MS once it ends */
void       DW_HoldOther(void);             /* transmitted on the other side, tuned to it by the caller: listen there DW_AFTER_TX_MS */
bool       DW_Waiting(void);               /* paused on the active side after a signal or a transmission */
/* Every tick. busy: something needs the active side (PTT, scan, entry, menu). open: a carrier now. */
DwAction_t DW_Tick(bool enabled, bool busy, bool open, uint16_t tick_ms);

#endif
