/* Open-UV5R-Mini: dual watch timing. See radio/dualwatch.h. */
#include "radio/dualwatch.h"

static bool s_peek, s_held, s_after;       /* s_after: the active side had a signal or transmitted */
static uint32_t s_ms, s_wait, s_hang = DW_HANG_MS;   /* how long to stay: on the active side, on the other */
static uint16_t s_active_ms = DW_ACTIVE_MS, s_hang_ms = DW_HANG_MS;

void DW_SetActiveMs(uint16_t ms) { s_active_ms = ms; }
void DW_SetHangMs(uint16_t ms) { s_hang_ms = ms; }
void DW_Defer(uint16_t tick_ms) { if (!s_peek && s_ms < 60000u) s_ms += tick_ms; }
bool DW_Due(void) { return !s_peek && s_ms + DW_DUE_SLACK >= (s_after ? s_wait : s_active_ms); }

/* the pause after a signal outlives it: a key or a menu doesn't end it early */
void DW_Reset(void) { s_peek = s_held = false; s_ms = 0; }
void DW_Pause(void) { s_after = true; s_ms = 0; s_wait = DW_AFTER_TX_MS; }
void DW_HoldOther(void) { s_peek = s_held = true; s_after = false; s_ms = 0; s_hang = DW_AFTER_TX_MS; }
bool DW_Waiting(void) { return s_after; }
bool DW_Peeking(void) { return s_peek; }
bool DW_Held(void) { return s_peek && s_held; }

DwAction_t DW_Tick(bool enabled, bool busy, bool open, uint16_t tick_ms)
{
	if (!enabled || busy) {
		bool was = s_peek;
		DW_Reset();
		return was ? DW_END : DW_NONE;
	}
	s_ms += tick_ms;
	if (!s_peek) {
		if (open) {
			s_after = true;
			s_ms = 0;
			s_wait = DW_AFTER_MS;
		} else if (s_ms >= (s_after ? s_wait : s_active_ms)) {
			s_after = false;
			s_peek = true;
			s_held = false;
			s_ms = 0;
			s_hang = s_hang_ms;
			return DW_BEGIN;
		}
		return DW_NONE;
	}
	if (open && !s_held && s_ms < DW_SETTLE_MS)
		open = false;                    /* just retuned: the RSSI and squelch still show the old side */
	if (open) {
		bool first = !s_held;
		s_held = true;
		s_ms = 0;
		s_hang = s_hang_ms;
		return first ? DW_HELD : DW_NONE;
	}
	if (s_ms >= (s_held ? s_hang : DW_PEEK_MS)) {
		DW_Reset();
		return DW_END;
	}
	return DW_NONE;
}
