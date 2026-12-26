/* Open-UV5R-Mini: the bare-metal BLE backend (bt_le.c, ENABLE_BT_LE). Apps use bt/bt.h; app.c calls BTLE_Tick. */
#ifndef PLATFORM_JL_SDK_BT_LE_H
#define PLATFORM_JL_SDK_BT_LE_H

#include <stdbool.h>
#include <stdint.h>

/* every main-loop tick: runs the controller (its messages, threads and timers) while Bluetooth is on */
void     BTLE_Tick(void);
bool     BTLE_IsOn(void);
uint32_t BTLE_Reports(void);
/* BT_Send for a programming session: it waits up to 2 s for room, where BT_Send gives up after 0.5 s in a main-loop pass */
int      BTLE_SendAll(const uint8_t *data, uint16_t len);

/* for the cable monitor and BT INFO: how far the start got and what came back */
typedef struct {
	uint8_t  step;                       /* 0 off, 1-6 start steps (6 = running), 20 stopping */
	uint8_t  last_event, last_sub;       /* the last HCI event code and LE subevent */
	uint32_t starts, events, msgs, msgs_other;
	uint32_t conns, acl_in, acl_out, acl_dropped;   /* the serial link */
	uint32_t log_n;                      /* events logged so far; the last 8 are in log[log_n % 8] */
	uint8_t  log[8][12];                 /* each: size, then the event's first 11 bytes (code, length, ...). Not the
	                                      * advertising reports or credits, which come all the time */
} BtLeStats_t;
extern BtLeStats_t gBtLe;

/* received packets of an encrypted link: right at once; with an earlier counter (came twice, thrown away); with a later one
 * (some before it never came); with none near; and the reason of the last disconnect */
typedef struct { uint32_t ok, twice, lost, bad, last_slip_ok; uint8_t reason, slip; } BtMic_t;
extern BtMic_t gBtMic;

#endif
