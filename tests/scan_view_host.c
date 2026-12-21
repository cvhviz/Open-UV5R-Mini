#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "ui/screen_main.h"
#include "radio/radio.h"
#include "radio/scan.h"
#include "radio/scanskip.h"
#include "store/channels.h"
static uint8_t s_scan_map[CHANNEL_COUNT / 8u + 1u], s_scan_zone[CHANNEL_COUNT / 8u + 1u];
static ScanSkip_t s_skip;
static UiMain_t s_view;
Vfo_t gVfo;
static bool s_scan_fallback, s_mr = true, s_redraw;
static int s_ch;
static unsigned s_active, zone, flash_reads, tunes, beeps, notes;
static const char NOTE_UNSKIP[] = "ALL SKIPPED: UNDONE";
#define COLOR_INFO 0
static void note(const char *text, uint16_t color) { assert(text == NOTE_UNSKIP); (void)color; notes++; }
static uint32_t now;
static RadioState_t state = RADIO_RX;
static bool filled[CHANNEL_COUNT], added[CHANNEL_COUNT], member[CHANNEL_COUNT];
const uint16_t RADIO_Steps[] = {1250};
bool RADIO_Air833(const Vfo_t *v) { (void)v; return false; }   /* scan_next: 8.33 kHz airband steps, not used here */
uint32_t RADIO_NextFreq(uint32_t f, int dir) { return dir > 0 ? f + RADIO_Steps[0] : f - RADIO_Steps[0]; }
static unsigned zone_of(unsigned side) { (void)side; return zone; }
bool CHANNEL_Load(uint16_t n, Channel_t *ch) { flash_reads++; ch->scan = added[n]; return filled[n]; }
static bool ZONES_Has(unsigned z, unsigned n) { assert(z == 0); flash_reads++; return member[n]; }
static bool channel_set(int n) { tunes++; s_ch = n; return filled[n]; }
void RADIO_Beep(uint16_t f, uint16_t ms) { (void)f; (void)ms; beeps++; }
static bool skipped(uint32_t f) { (void)f; return false; }
static bool scan_range(uint32_t *lo, uint32_t *hi) { (void)lo; (void)hi; return false; }   /* no limits: the whole range */
static void vfo_retune(uint32_t f) { gVfo.freq = f; }
uint32_t SYSTEM_Ms(void) { return now; }
RadioState_t RADIO_State(void) { return state; }
#include "app_scan_view.inc"

/* Independent direct-record reference to the pre-cache scan selection rules. A zone's channels without SCAN ADD
 * are scanned only when the zone has no SCAN ADD channel at all, skipped for now or not (scan audit, 2026-12-21). */
static int reference(int start, int dir) {
    bool all = false;
    int n = start;
    if (zone) {
        all = true;
        for (unsigned i = 0; i < CHANNEL_COUNT; i++) if (filled[i] && added[i] && member[i]) all = false;
    }
    for (unsigned i = 0; i < CHANNEL_COUNT; i++) {
        n = (n + CHANNEL_COUNT + dir) % CHANNEL_COUNT;
        if (filled[n] && (added[n] || all) && (!zone || member[n])
            && !(s_skip.map[n >> 3] & (1u << (n & 7)))) return n;
    }
    return -1;
}
static void progress(void) {}   /* personal build: no scan counter (the channel number shows where the scan is) */
int main(void) {
    /* Sparse/all lists, holes, boundary slots, zone exclusion, either direction and skips. */
    for (unsigned dense = 0; dense < 2; dense++) for (zone = 0; zone < 2; zone++) {
        SCANSKIP_Clear(&s_skip, 0);
        for (unsigned n = 0; n < CHANNEL_COUNT; n++) {
            filled[n] = dense || !(n % 7); added[n] = dense || !(n % 3);
            member[n] = dense || !(n % 2);
            if (n % 5 == 0) assert(SCANSKIP_Channel(&s_skip, n, 0, 0));
        }
        filled[998] = added[998] = member[998] = true;
        scan_map(); unsigned reads = flash_reads;
        for (int dir = -1; dir <= 1; dir += 2) {
            SCAN_Start(dir, SCAN_RESUME_CARRIER, 10); s_ch = dir < 0 ? 0 : -1;
            for (unsigned hop = 0; hop < 2 * CHANNEL_COUNT; hop++) {
                int want = reference(s_ch, dir); assert(want >= 0);
                assert(scan_next() && s_ch == want); progress();
            }
        }
        assert(flash_reads == reads); /* hot selection/progress never consult zone/record flash */
    }
    /* A zone with no SCAN ADD channel at all falls back to all of its channels, and a skip there is kept. */
    memset(filled, 0, sizeof filled); memset(added, 0, sizeof added); memset(member, 0, sizeof member);
    zone = 1; filled[2] = filled[210] = filled[998] = true;
    member[2] = member[210] = member[998] = true;
    SCANSKIP_Clear(&s_skip, 0); scan_map(); s_ch = 0; SCAN_Start(1, SCAN_RESUME_CARRIER, 10);
    assert(scan_next() && s_ch == 2 && s_scan_fallback); progress();
    assert(SCANSKIP_Channel(&s_skip, 210, 5, 0));
    assert(scan_next() && s_ch == 998 && s_scan_fallback && scan_next() && s_ch == 2); progress();
    /* With SCAN ADD channels, the others are not scanned when those are skipped for now (they were); timer expiry
     * brings a skipped one back without rebuilding. */
    added[210] = added[998] = true;
    SCANSKIP_Clear(&s_skip, 0); scan_map(); s_ch = 0;
    assert(scan_next() && s_ch == 210 && !s_scan_fallback); progress();
    assert(SCANSKIP_Channel(&s_skip, 210, 5, 0));
    assert(scan_next() && s_ch == 998 && !s_scan_fallback && scan_next() && s_ch == 998); progress();
    SCANSKIP_Tick(&s_skip, 301000);
    assert(scan_next() && s_ch == 210 && !s_scan_fallback); progress();
    /* The only SCAN ADD channels all skipped: the skips are dropped with a note and the scan goes on with them, not
     * with the zone's other channels and not to an end (it beeped and stopped, and key 1 was a digit by then). */
    assert(SCANSKIP_Channel(&s_skip, 210, 0, 301000) && SCANSKIP_Channel(&s_skip, 998, 0, 301000));
    assert(scan_next() && s_ch == 998 && !s_scan_fallback && SCAN_Active() && beeps == 0 && notes == 1);
    assert(!map_any(s_skip.map));
    for (unsigned n = 0; n < CHANNEL_COUNT; n++) assert(SCANSKIP_Channel(&s_skip, n, 0, 301000));
    assert(scan_next() && s_ch == 210 && SCAN_Active() && beeps == 0 && notes == 2); progress();
    /* An empty list stops, with no note about skips. */
    memset(filled, 0, sizeof filled); scan_map(); assert(!scan_next() && !SCAN_Active() && beeps == 1 && notes == 2);
    /* 999/999 and singleton, then VFO with no invented channel total. */
    zone = 0; memset(filled, 1, sizeof filled); memset(added, 1, sizeof added); scan_map();
    s_mr = false; gVfo.freq = FREQ_MAX; SCAN_Start(1, SCAN_RESUME_CARRIER, 10);
    assert(scan_next() && gVfo.freq == FREQ_MIN);
    /* Wall-clock throttling independent of probe/candidate state, immediate RX/hold/TX/stop/redraw/resume. */
    memset(&s_view, 0, sizeof s_view); now = 65500; assert(main_draw_due()); s_view.scan = true;
    now += 99; assert(!main_draw_due()); now++; assert(main_draw_due());
    now++; state = RADIO_RX_OPEN; assert(main_draw_due()); state = RADIO_RX;
    SCAN_Tick(true); assert(SCAN_Holding() && main_draw_due());
    s_view.scan_hold = true; SCAN_Skip(); assert(main_draw_due()); s_view.scan_hold = false;
    now++; assert(!main_draw_due()); state = RADIO_TX; assert(main_draw_due()); state = RADIO_RX;
    SCAN_Stop(); assert(main_draw_due()); SCAN_Start(-1, SCAN_RESUME_CARRIER, 10);
    s_view.scan = false; assert(main_draw_due()); s_view.scan = true;
    s_redraw = true; assert(main_draw_due()); s_redraw = false; now += 100; assert(main_draw_due());
    puts("scan view: list/reference parity, zone fallback, skip expiry, 999 slots, VFO, no extra hot-path flash, cadence and immediate RX passed");
}
