/* Open-UV5R-Mini: scanning timing. See radio/scan.h. */
#include "radio/scan.h"

static bool s_on, s_hold;
static int s_dir;
static ScanResume_t s_mode;
static uint16_t s_tick, s_dwell;
static uint32_t s_ms, s_quiet_ms;
/* On a candidate: 0 = no carrier seen yet, else which squelch reading this tick's is, counted from the one that
 * first saw the carrier (up to SCAN_READS). The receiver opens on three readings in a row and a tick takes one
 * however long it was, so the time alone is no promise that three were taken. */
#define SCAN_READS 3u
static uint8_t s_reads;
static bool s_sure;                      /* the candidate is a strong hit whose level has not been looked at again yet */

void SCAN_Start(int dir, ScanResume_t mode, uint16_t tick_ms)
{
	s_on = true;
	s_hold = false;
	s_dir = dir < 0 ? -1 : 1;
	s_mode = mode <= SCAN_RESUME_SEARCH ? mode : SCAN_RESUME_CARRIER;
	s_tick = tick_ms ? tick_ms : 10u;
	s_ms = s_quiet_ms = 0;
	s_dwell = SCAN_DWELL_MS;
	s_reads = 0;
	s_sure = false;
}

void SCAN_SetDir(int dir) { s_dir = dir < 0 ? -1 : 1; }
void SCAN_SetTick(uint16_t tick_ms) { s_tick = tick_ms ? tick_ms : 1u; }
void SCAN_Stop(void) { s_on = s_hold = false; }
bool SCAN_Active(void) { return s_on; }
bool SCAN_Holding(void) { return s_on && s_hold; }
bool SCAN_Checking(void) { return s_on && !s_hold && s_dwell > SCAN_DWELL_MS; }
int  SCAN_Dir(void) { return s_dir; }
void SCAN_Skip(void) { s_hold = false; s_ms = 0; s_dwell = SCAN_DWELL_MS; s_reads = 0; s_sure = false; }
void SCAN_Found(bool fm) { s_ms = 0; s_dwell = fm ? SCAN_PROBE_MS : SCAN_CHECK_MS; s_reads = 0; s_sure = false; }
void SCAN_FoundSure(void) { SCAN_Found(false); s_sure = true; }
bool SCAN_SureDue(void)
{
	if (!s_on || s_hold || !s_sure)
		return false;
	if (s_reads) {                       /* a carrier showed: the whole check, nothing to ask */
		s_sure = false;
		return false;
	}
	if (s_ms + s_tick < SCAN_PROBE_MS)
		return false;
	s_sure = false;
	return true;
}
void SCAN_Unsure(void)
{
	if (s_dwell == SCAN_CHECK_MS && !s_reads)
		s_dwell = SCAN_PROBE_MS;
}
void SCAN_Carrier(void)
{
	/* The dwell also remembers a carrier; no per-channel cache. Do not restart the timer. */
	if (s_dwell == SCAN_PROBE_MS)
		s_dwell = SCAN_CHECK_MS;
	if (!s_reads)
		s_reads = 1;
}
bool SCAN_CarrierSeen(void) { return s_reads != 0; }

ScanAction_t SCAN_Tick(bool open)
{
	if (!s_on)
		return SCAN_IDLE;
	s_ms += s_tick;
	if (!s_hold) {
		if (open) {
			if (s_mode == SCAN_RESUME_SEARCH) {
				s_on = false;
				return SCAN_IDLE;
			}
			s_hold = true;
			s_reads = 0;
			s_ms = s_quiet_ms = 0;
			return SCAN_NONE;
		}
		/* the time is up, and a carrier that was seen has had its three readings (slow ticks: scan audit L4) */
		if (s_ms >= s_dwell && (!s_reads || s_reads >= SCAN_READS)) {
			s_ms = 0;
			s_dwell = SCAN_DWELL_MS;
			s_reads = 0;
			return SCAN_HOP;
		}
		if (s_reads && s_reads < SCAN_READS)
			s_reads++;
		return SCAN_NONE;
	}
	/* holding on a signal */
	s_quiet_ms = open ? 0 : s_quiet_ms + s_tick;
	if ((s_mode == SCAN_RESUME_TIME && s_ms >= SCAN_TIME_HOLD_MS)
	    || (s_mode == SCAN_RESUME_CARRIER && s_quiet_ms >= SCAN_CARRIER_MS)
	    || (s_mode == SCAN_RESUME_TIME && s_quiet_ms >= SCAN_CARRIER_MS)) {
		s_hold = false;
		s_ms = 0;
		s_dwell = SCAN_DWELL_MS;
		s_reads = 0;
		return SCAN_HOP;
	}
	return SCAN_NONE;
}
