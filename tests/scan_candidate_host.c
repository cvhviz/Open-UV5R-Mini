/* Production app scheduler + scan.c. Inputs are receiver events, not simulated RF performance. */
#include <assert.h>
#include <stdio.h>
#include "radio/radio.h"
#include "radio/scan.h"
#include "radio/scanskip.h"
#include "store/settings.h"

static unsigned tick_ms = 10u;           /* the length of an app tick: they vary on a radio */
#define APP_TICK_MS tick_ms
#define SWEEP_N 4
#define UI_SCOPE_N 4u
Vfo_t gVfo;
StockSettings_t gStock;
static bool s_sweep, carrier, overlay, broadcast, probe_hit, probe_sure, probe_still, have_next, probing, s_mr;
static uint16_t s_scan_wait;
static uint8_t s_scan_sq0;
static unsigned stills;
static unsigned hops, probes, applies, carrier_reads, begins, misses, fresh;
static RadioState_t state;
static ScanSkip_t s_skip;
static uint8_t s_smap[UI_SCOPE_N], s_smap_col, s_smap_lo, s_entry_len;

bool RADIO_Carrier(void) { carrier_reads++; return carrier; }
bool RADIO_OverlayOn(void) { return overlay; }
RadioState_t RADIO_State(void) { return state; }
bool RADIO_IsAm(void) { return gVfo.mod == MOD_AM || (gVfo.mod == MOD_AUTO && gVfo.freq == 12500000u); }
/* as radio.c: it refuses while transmitting, and a transmission takes the receiver from a sweep */
void RADIO_ProbeBegin(void) { if (state != RADIO_TX) { probing = true; begins++; } }
bool RADIO_Probing(void) { return probing; }
bool RADIO_ProbeHit(void) { assert(probing && state != RADIO_TX); probes++; return probe_hit; }
bool RADIO_ProbeSure(void) { return probe_sure; }
bool RADIO_ProbeStill(void) { stills++; return probe_still; }
void RADIO_ProbeMiss(void) { misses++; }
void RADIO_ProbeFresh(void) { fresh++; }
void RADIO_Apply(void) { applies++; }
uint32_t SYSTEM_Ms(void) { return 0; }
void SCANSKIP_Tick(ScanSkip_t *s, uint32_t now) { (void)s; (void)now; }
static void scan_map(void) {}
static bool bc_mode(const Vfo_t *v) { (void)v; return broadcast; }
static void sweep_end(void) { s_sweep = probing = false; }
/* personal build: the scan map and dual watch's look at B during a scan (not part of what is tested here) */
static bool s_dw_runs;
static bool DW_Due(void) { return false; }
uint16_t RADIO_ProbeLast(void) { return 0; }
static void smap_put(uint16_t raw) { (void)raw; }
static bool scan_next(void)
{
	if (!have_next) { SCAN_Stop(); return false; }
	hops++;
	return true;
}
#include "app_scan.inc"

static void start(unsigned mod, bool tone, ScanResume_t mode)
{
	gVfo = (Vfo_t){ .freq = 14652000u, .mod = mod, .squelch = 3, .rx_tone = tone ? 1 : 0 };
	s_sweep = carrier = overlay = broadcast = probe_sure = probing = false;
	probe_hit = have_next = probe_still = true;
	state = RADIO_RX;
	tick_ms = 10u;
	hops = probes = applies = carrier_reads = s_scan_wait = begins = misses = stills = 0;
	SCAN_Start(1, mode, APP_TICK_MS);
}

static void wait_until_hop(unsigned ms)
{
	unsigned before = hops;
	for (unsigned t = 10; t < ms; t += 10) {
		scan_tick();
		assert(hops == before);
	}
	scan_tick();
	assert(hops == before + 1);
}

int main(void)
{
	/* Normal dwell stays 60 ms. Squelch 0 takes the fast look like any other squelch (it was tuned in full at
	 * each hop); a build without the fast sweep tunes in full as before. */
	start(MOD_FM, false, SCAN_RESUME_CARRIER);
	gVfo.squelch = 0;
	probe_hit = false;
	scan_hop();
#if FAST_SCAN
	assert(applies == 0 && probes == SWEEP_N && s_sweep);
	SCAN_Stop(); sweep_end();
#else
	assert(applies == 1 && probes == 0);
	wait_until_hop(60);
#endif
	/* Squelch 0 (scan audit L5, FREQ-6): the receiver is always open there, and the scan must not take that for
	 * a signal. It stayed for good on the channel it was started on (CARRIER) and ended at once (SEARCH). */
	for (unsigned mode = SCAN_RESUME_CARRIER; mode <= SCAN_RESUME_SEARCH; mode++) {
		start(MOD_FM, false, (ScanResume_t)mode);
		gVfo.squelch = 0; state = RADIO_RX_OPEN; probe_hit = false;
		for (unsigned i = 0; i < 7; i++) scan_tick();
		assert(SCAN_Active() && !SCAN_Holding() && hops >= 1);
		/* a carrier (the chip's own squelch) is what stops it there */
		probe_hit = true;
		for (unsigned i = 0; i < 8 && !SCAN_Checking(); i++) scan_tick();
		/* one reading of the chip's squelch bit, or two, is not a signal yet: three in a row, as at any squelch */
		carrier = true; scan_tick(); scan_tick();
		carrier = false; scan_tick();
		carrier = true; scan_tick(); scan_tick();
		assert(SCAN_Active() && !SCAN_Holding());
		scan_tick();
		assert(mode == SCAN_RESUME_SEARCH ? !SCAN_Active() : SCAN_Holding());
		if (mode == SCAN_RESUME_CARRIER) {           /* and 2 s without it lets the scan go on */
			unsigned h = hops;
			carrier = false;
			for (unsigned i = 0; i < 150; i++) scan_tick();
			carrier = true; scan_tick(); carrier = false;   /* while stopped one reading is enough to stay */
			for (unsigned i = 0; i < 100; i++) scan_tick();
			assert(SCAN_Holding() && hops == h);
			wait_until_hop(2000 - 1000);
		}
	}
	/* Not while transmitting (scan audit INT-1): no start, no hop, no look; a sweep the transmitter took the
	 * receiver from begins again. RADIO_ProbeHit above asserts that no look is taken without the receiver. */
	gStock.raw[SET_SCAN_MODE] = SCAN_RESUME_CARRIER;
	start(MOD_FM, false, SCAN_RESUME_CARRIER); SCAN_Stop();
	state = RADIO_TX; scan_start(+1);
	assert(!SCAN_Active());
	state = RADIO_RX; scan_start(+1);
	assert(SCAN_Active() && fresh == 1 && hops == 0);   /* and a new scan forgets the last one's noise */
	state = RADIO_TX; probe_hit = false;
	scan_hop();
	for (unsigned i = 0; i < 20; i++) scan_tick();
	assert(hops == 0 && probes == 0 && applies == 0 && !s_sweep);
	state = RADIO_RX;
	for (unsigned i = 0; i < 7; i++) scan_tick();
	assert(hops > 0);
#if FAST_SCAN
	assert(probes == hops && s_sweep && begins == 1);
	state = RADIO_TX; probing = false;               /* RADIO_StartTx in the middle of a sweep */
	scan_tick();
	state = RADIO_RX; scan_tick();
	assert(s_sweep && probing && begins == 2);
#endif
	/* SEARCH started again on a signal that stays (FREQ-2): it hops once first. The other modes do not. */
	for (unsigned mode = SCAN_RESUME_TIME; mode <= SCAN_RESUME_SEARCH; mode++) {
		start(MOD_FM, false, SCAN_RESUME_CARRIER); SCAN_Stop(); sweep_end();
		gStock.raw[SET_SCAN_MODE] = (uint8_t)mode;
		state = RADIO_RX_OPEN; carrier = true; probe_hit = false;
		scan_start(+1);
		assert(SCAN_Active() && (hops > 0) == (mode == SCAN_RESUME_SEARCH));
	}
	start(MOD_FM, false, SCAN_RESUME_CARRIER); SCAN_Stop(); sweep_end();
	gStock.raw[SET_SCAN_MODE] = SCAN_RESUME_SEARCH;      /* nothing heard: no hop of its own at the start */
	scan_start(+1);
	assert(SCAN_Active() && hops == 0);
#if FAST_SCAN
	/* A tone setting by itself must not make a noise-only check longer. */
	for (unsigned tone = 0; tone < 2; tone++) {
		start(MOD_FM, tone, SCAN_RESUME_CARRIER);
		scan_hop();
		wait_until_hop(120);
		assert(s_scan_wait == 0);
	}
	start(MOD_AUTO, false, SCAN_RESUME_CARRIER);
	scan_hop();
	wait_until_hop(120);
	/* AM, automatic airband, USB and broadcast FM retain their former window. */
	for (unsigned mode = 0; mode < 4; mode++) {
		start(mode == 0 ? MOD_AM : mode == 1 ? MOD_USB : mode == 2 ? MOD_AUTO : MOD_FM,
		      false, SCAN_RESUME_CARRIER);
		if (mode == 2) gVfo.freq = 12500000u;
		broadcast = mode == 3;
		scan_hop();
		wait_until_hop(300);
	}
	/* A hit far over the open level is not noise: the whole 300 ms although no carrier shows (L3, FREQ-1, M1). */
	start(MOD_FM, false, SCAN_RESUME_CARRIER);
	probe_sure = true;
	scan_hop();
	wait_until_hop(300);
	assert(stills == 1 && misses == 1);              /* its level was looked at again, once, and was still there */
	/* One whose level is gone when an ordinary hit would be left was a crack of static: 120 ms, and noise. */
	start(MOD_FM, false, SCAN_RESUME_CARRIER);
	probe_sure = true; probe_still = false;
	scan_hop();
	probe_sure = false;                              /* the candidate after it is an ordinary one */
	wait_until_hop(120);
	assert(stills == 1 && misses == 1);
	wait_until_hop(120);
	assert(stills == 1 && misses == 2);
	/* With a carrier seen before that the level is not asked for: the whole check. */
	start(MOD_FM, false, SCAN_RESUME_CARRIER);
	probe_sure = true; probe_still = false;
	scan_hop();
	for (unsigned i = 0; i < 5; i++) scan_tick();
	carrier = true; scan_tick(); carrier = false;
	wait_until_hop(300 - 60);
	assert(stills == 0);
	/* AM, USB and broadcast keep their 300 ms whatever the level does. */
	start(MOD_AM, false, SCAN_RESUME_CARRIER);
	probe_sure = true; probe_still = false;
	scan_hop();
	wait_until_hop(300);
	assert(stills == 0);
	/* A hit left with no carrier ever seen was noise, and the level look is told. So is one the chip's squelch bit
	 * showed on for a tick without the receiver opening (no tone set): three readings were taken. */
	start(MOD_FM, false, SCAN_RESUME_CARRIER);
	scan_hop();
	wait_until_hop(120);
	assert(misses == 1);
	for (unsigned i = 0; i < 3; i++) scan_tick();
	carrier = true; scan_tick(); carrier = false;
	wait_until_hop(300 - 40);
	assert(misses == 2 && hops == 3);
	/* Not a carrier on a tone channel: that is a signal shut out by its tone, and no noise (M2). */
	start(MOD_FM, true, SCAN_RESUME_CARRIER);
	scan_hop(); carrier = true;
	wait_until_hop(700);
	assert(misses == 0);
	start(MOD_FM, true, SCAN_RESUME_CARRIER);        /* a tone channel with no carrier at all is noise as ever */
	scan_hop();
	wait_until_hop(120);
	assert(misses == 1);
	/* A receiver that opened is never noise. */
	start(MOD_FM, false, SCAN_RESUME_CARRIER);
	scan_hop(); carrier = true;
	scan_tick(); scan_tick(); state = RADIO_RX_OPEN; scan_tick();
	assert(SCAN_Holding());
	state = RADIO_RX; carrier = false;
	wait_until_hop(2000);
	assert(misses == 0);
	/* Slow ticks (L4): the receiver opens on three squelch readings in a row and a tick takes one reading. Two
	 * ticks of 150 ms used up the 300 ms with two readings and the scan left a steady signal. */
	start(MOD_FM, false, SCAN_RESUME_CARRIER);
	scan_hop();
	tick_ms = 150u; carrier = true;
	scan_tick(); scan_tick();
	assert(hops == 1 && !SCAN_Holding());            /* 300 ms gone, two readings: it waits for the third */
	state = RADIO_RX_OPEN; scan_tick();              /* which opens the receiver */
	assert(hops == 1 && SCAN_Holding());
	start(MOD_FM, false, SCAN_RESUME_CARRIER);       /* and with no opening on the third it goes on */
	scan_hop();
	tick_ms = 150u; carrier = true;
	scan_tick(); scan_tick(); carrier = false;
	assert(hops == 1);
	scan_tick();
	assert(hops == 2 && misses == 1);                /* three readings and no opening: noise */
	/* A carrier on the last short-window tick keeps 300 ms even if it immediately fades. */
	start(MOD_FM, false, SCAN_RESUME_CARRIER);
	scan_hop();
	for (unsigned i = 0; i < 11; i++) scan_tick();
	carrier = true; scan_tick();
	carrier = false;
	assert(hops == 1);
	wait_until_hop(180);
	/* A sustained carrier with no matching tone still gets the entire 400 + 300 ms budget. */
	start(MOD_FM, true, SCAN_RESUME_CARRIER);
	scan_hop(); carrier = true;
	wait_until_hop(700);
	/* Late audio / tone acquisition must win over the timer. */
	for (unsigned tone = 0; tone < 2; tone++) {
		start(MOD_FM, tone, SCAN_RESUME_CARRIER);
		scan_hop(); carrier = true;
		for (unsigned i = 0; i < (tone ? 69u : 29u); i++) scan_tick();
		assert(hops == 1 && !SCAN_Holding());
		state = RADIO_RX_OPEN; scan_tick();
		assert(SCAN_Holding() && hops == 1);
		for (unsigned i = 0; i < 600; i++) scan_tick();
		assert(SCAN_Holding() && hops == 1);
		state = RADIO_RX; carrier = false;
		wait_until_hop(2000);
		assert(!SCAN_Holding());
	}
	/* TIME and SEARCH resume semantics survive the new candidate path. */
	start(MOD_FM, false, SCAN_RESUME_TIME); scan_hop();
	state = RADIO_RX_OPEN; carrier = true; scan_tick();
	wait_until_hop(5000);
	start(MOD_FM, false, SCAN_RESUME_SEARCH); scan_hop();
	state = RADIO_RX_OPEN; carrier = true; scan_tick();
	assert(!SCAN_Active() && hops == 1);
	/* No receiver polling added to quiet probe batches, overlays or stopped scans. */
	start(MOD_FM, false, SCAN_RESUME_CARRIER); probe_hit = false; scan_hop();
	assert(s_sweep && probes == SWEEP_N);
	scan_tick(); assert(probes == 2 * SWEEP_N && carrier_reads == 0);
	overlay = true; scan_tick(); assert(probes == 2 * SWEEP_N && carrier_reads == 0);
	overlay = false; SCAN_Stop(); scan_tick(); assert(carrier_reads == 0);
	/* Skip/restart cannot carry a prior candidate's longer dwell into the next one. */
	start(MOD_FM, false, SCAN_RESUME_CARRIER); scan_hop();
	carrier = true; scan_tick(); carrier = false;
	SCAN_Skip(); wait_until_hop(60); wait_until_hop(120);
	SCAN_Stop(); SCAN_Start(-1, SCAN_RESUME_CARRIER, APP_TICK_MS);
	assert(SCAN_Dir() == -1); wait_until_hop(60); wait_until_hop(120);
	/* Empty/exhausted scan lists remain stopped. */
	have_next = false; scan_hop(); assert(!SCAN_Active() && !s_sweep);
#else
	start(MOD_FM, true, SCAN_RESUME_CARRIER); scan_hop();
	wait_until_hop(60);
	assert(applies == 2 && probes == 0);
#endif
	(void)s_smap_col; (void)s_smap_lo; (void)s_entry_len; (void)s_skip; (void)s_scan_sq0; (void)stills; (void)probe_still;
	printf("scan candidates (FAST_SCAN=%d): timing, mode guards, tone waits, resume, sweep, squelch 0, transmit and slow-tick checks passed\n", FAST_SCAN);
	return 0;
}
