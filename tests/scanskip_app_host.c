#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "radio/scanskip.h"
#include "radio/scan.h"
#include "radio/radio.h"
#include "store/settings.h"
#include "app/keys.h"
#include "ui/theme.h"
#define APP_TICK_MS 10u
#define EQ_DOUBLE_MS 300u
#define EQ_HOLD_MS 500u
#define KA_APP_MAX 127u
#define MODE_REC 0u
#define SCREEN_MAIN 0
#define M_POWER 0
#define M_DW 1

Vfo_t gVfo;
StockSettings_t gStock;
static ScanSkip_t s_skip;
static uint16_t s_vfo_mode[2], s_mode[2];
static uint8_t s_zone[2], s_skip_time, s_active, s_entry_len;
static bool s_one, s_mr, gAppsFlashOk = true, s_wait_release;
static int s_ch, s_screen;
#define M_MEM 2
static char s_ch_name[17], message[32];
static KEY_Code_t s_key_held = KEY_INVALID;
static int16_t s_prio = -1;             /* PRIORITY, REPLY SIDE, END BEEP: kept in MODE_REC with the keys */
static uint8_t s_reply, s_end_beep, s_eb_sound;
uint8_t gRadioToneLook;                 /* TONE SEEN (radio.c) */
static uint32_t now;
static RadioState_t state = RADIO_RX;
static unsigned writes, hops;
static uint8_t record[32];
/* personal build: SCOPE SHOWS (WAVE or BARS), kept in the same record */
static uint8_t s_scope_kind;
enum { SCOPE_WAVE, SCOPE_BARS };
#define SCOPE_REC_BARS 3u
enum { APP_CALLS_ALL, APP_CALLS_NOT_FM, APP_CALLS_OFF };   /* CALL BREAK-IN (personal build) */
static uint8_t s_app_calls;
static uint8_t s_rx_dark;               /* RX LIGHT (personal build) */
static void copy_start(bool full) { (void)full; }   /* BUTTON MAP's FREQ COPY (personal build) */
#define MOD_HEARD 2                      /* BUTTON MAP's defaults (personal build) */
static uint8_t s_zones;
typedef struct { unsigned dummy; } AppDef_t;
static const AppDef_t *MODULES_Find(unsigned id) { (void)id; return 0; }
static bool MODULES_RfAllowed(const AppDef_t *app) { (void)app; return false; }
static void LAUNCH_Shortcut(uint8_t id, uint8_t shortcut) { (void)id; (void)shortcut; }
static void app_open(const AppDef_t *app) { (void)app; }
static unsigned key6(uint8_t a) { return a + 1u <= 63u ? a + 1u : 0u; }
static void key_codes(uint8_t *codes) { memcpy(codes, record + 6, 7); }
static void keys_load(const uint8_t *codes);
static void EXTFLASH_Read(uint32_t addr, void *out, unsigned len) {
    assert(addr + len <= sizeof record); memcpy(out, record + addr, len);
}
int STORE_Put(uint32_t addr, const uint8_t in[CHANNEL_SIZE]) {
    assert(addr == MODE_REC); memcpy(record, in, 32); writes++; return 0;
}
uint32_t SYSTEM_Ms(void) { return now; }
RadioState_t RADIO_State(void) { return state; }
static bool monitor_on;
static unsigned monitors, applies, keeps, sweep_ends, tunes;
static int hop_does;                    /* what the hop does: 1 = it ends the scan, 2 = it drops the skips (nothing was left) */
static bool tuned_scanning;             /* an app's tune call reached the receiver with the scan still on */
static uint8_t s_scan_map[CHANNEL_COUNT / 8u + 1u];
static bool s_xf_ok = true;
void RADIO_Monitor(bool on) { monitors++; monitor_on = on; }
bool RADIO_MonitorOn(void) { return monitor_on; }
void RADIO_Apply(void) { applies++; tuned_scanning |= SCAN_Active(); }
void RADIO_Beep(uint16_t hz, uint16_t ms) { (void)hz; (void)ms; }
void RADIO_KeyBeep(void) { }
static void key_beep(void) { RADIO_KeyBeep(); }
static void note(const char *s, uint16_t color);
static void skip_clear(void);
static void scan_start(int dir) { SCAN_Start(dir, SCAN_RESUME_CARRIER, APP_TICK_MS); }
static void scan_hop(void)
{
    hops++;
    if (hop_does == 1) SCAN_Stop();
    if (hop_does == 2) { skip_clear(); note("ALL SKIPPED: UNDONE", 0); }
}
static void sweep_end(void) { sweep_ends++; }
static void key_main(KEY_Code_t k) { (void)k; }
static void lamp_step(void) { }
static void menu_change(int menu, int dir) { (void)menu; (void)dir; s_mr = !s_mr; tuned_scanning |= SCAN_Active(); }
static void channel_keep(void) { keeps++; }
static void channel_show(int n) { s_ch = n; tunes++; tuned_scanning |= SCAN_Active(); }
static int ch_next(int n, int dir) { return n + dir; }
static void freq_step(int dir) { gVfo.freq += (uint32_t)(dir * 1250); tunes++; tuned_scanning |= SCAN_Active(); }
static void vfo_retune(uint32_t f) { gVfo.freq = f; tunes++; tuned_scanning |= SCAN_Active(); }
int CHANNEL_Next(int n, int dir) { return n + dir; }
static void light_wake(void) { }
static void changed(void) { }
static void save_soon(void) { }
static void note(const char *s, uint16_t color) { (void)color; snprintf(message, sizeof message, "%s", s); }
#include "app_scanskip.inc"

static bool has(unsigned ch) { return !!(s_skip.map[ch >> 3] & (1u << (ch & 7))); }
static void hold_on(unsigned ch) {
    s_mr = true; s_ch = (int)ch;
    SCAN_Start(1, SCAN_RESUME_CARRIER, APP_TICK_MS);
    SCAN_Tick(true);
    assert(SCAN_Holding());
}
static void keys(KEY_Code_t k, unsigned ms, bool ptt) {
    s_key_held = k;
    for (unsigned i = 0; i < ms; i += APP_TICK_MS) { now += APP_TICK_MS; eq_tick(ptt); }
}
int main(void) {
    /* Unset and invalid old records default to session. */
    memset(record, 0xff, sizeof record);
    s_skip_time = 3; mode_load(); assert(s_skip_time == 0);
    memset(record, 0, sizeof record);
    s_skip_time = 3; mode_load(); assert(s_skip_time == 0);
    s_zone[0] = 3; s_zone[1] = 7; s_one = true;
    s_key_act[K_EQ] = KA_TEMP_SKIP; s_key_act[K_EQ2] = KA_TEMP_SKIP;
    for (unsigned i = 0; i < 4; i++) {
        s_skip_time = (uint8_t)i; mode_save();
        unsigned count = writes; mode_save(); assert(writes == count);
        s_skip_time = 255; s_key_act[K_EQ] = s_key_act[K_EQ2] = KA_NONE;
        mode_load();
        assert(s_skip_time == i && s_one && s_zone[0] == 3 && s_zone[1] == 7);
        assert(s_key_act[K_EQ] == KA_TEMP_SKIP && s_key_act[K_EQ2] == KA_TEMP_SKIP);
    }
    record[27] = 4; mode_load(); assert(s_skip_time == 0);
    record[27] = 1; record[28] = '?'; mode_load(); assert(s_skip_time == 0);
    unsigned saved = writes;
    skip_clear(); s_skip_time = 1;
    s_key_act[K_EQ] = KA_TEMP_SKIP; s_key_act[K_EQ2] = KA_NONE;
    hold_on(1); keys(KEY_EQUALS, 70, false); keys(KEY_INVALID, 50, false);
    assert(has(1) && hops == 1 && SCAN_Active() && !SCAN_Holding());
    assert(!strcmp(message, "SKIPPED (1 UNDOES)"));
    /* The note names key 1, so it is shown only while key 1 does that: not when the hop ended the scan, and not when
     * the hop dropped every skip because nothing else was left (that has its own note). Scan audit W1, W2. */
    message[0] = 0; hop_does = 1;
    hold_on(20); temp_skip();
    assert(has(20) && !SCAN_Active() && strcmp(message, "SKIPPED (1 UNDOES)"));
    hop_does = 2;
    hold_on(21); temp_skip();
    assert(!has(21) && !has(20) && !has(1) && SCAN_Active() && !strcmp(message, "ALL SKIPPED: UNDONE"));
    hop_does = 0; hops = 1;
    hold_on(1); temp_skip(); hops = 1;
    assert(has(1));
    /* Double-click only: first click does not skip, second skips exactly once. */
    s_key_act[K_EQ] = KA_NONE; s_key_act[K_EQ2] = KA_TEMP_SKIP;
    hold_on(2); keys(KEY_EQUALS, 70, false); keys(KEY_INVALID, 100, false);
    assert(!has(2));
    keys(KEY_EQUALS, 70, false); keys(KEY_INVALID, 400, false);
    assert(has(2) && hops == 2);
    /* A single click with a double action configured waits for the window. */
    s_key_act[K_EQ] = KA_TEMP_SKIP;
    hold_on(3); keys(KEY_EQUALS, 70, false); keys(KEY_INVALID, 100, false);
    assert(!has(3)); keys(KEY_INVALID, 250, false); assert(has(3) && hops == 3);
    /* Existing guards: locked, transmitting, PTT, menu and typing do not skip. */
    for (unsigned guard = 0; guard < 5; guard++) {
        hold_on(4);
        gStock.raw[SET_KEY_LOCK] = guard == 0;
        state = guard == 1 ? RADIO_TX : RADIO_RX;
        s_screen = guard == 3 ? 1 : SCREEN_MAIN; s_entry_len = guard == 4;
        keys(KEY_EQUALS, 70, guard == 2); keys(KEY_INVALID, 400, guard == 2);
        assert(!has(4));
        gStock.raw[SET_KEY_LOCK] = 0; state = RADIO_RX; s_screen = SCREEN_MAIN; s_entry_len = 0;
    }
    SCAN_Stop(); temp_skip(); assert(!strcmp(message, "SCAN NOT HOLDING"));
    scan_start(1); temp_skip(); assert(hops == 3); /* sweeping is not a held signal */
    SCANSKIP_Tick(&s_skip, now + 902000); assert(!has(1) && !has(2) && !has(3));
    assert(writes == saved); /* adding, expiring and clearing skips do not write flash */
    skip_clear();
    for (unsigned i = 0; i < SKIP_F; i++) assert(SCANSKIP_Channel(&s_skip, i, 5, now));
    hold_on(99); temp_skip(); assert(!has(99) && !strcmp(message, "SKIP LIST FULL"));
    assert(SCAN_Holding() && hops == 3);
    skip_clear(); assert(!has(0));
    /* Mapped buttons under a scan (scan audit W6, C1, INT-4). = and the lamp key do not pass key_main, so SQUELCH + / -,
     * REVERSE and CH TO VFO end the scan and do nothing more, as a keypad key does; with no scan they act. */
    static const uint8_t ACT[] = { KA_SQL_UP, KA_SQL_DOWN, KA_REVERSE, KA_TOVFO };
    for (unsigned i = 0; i < 4; i++)
        for (unsigned held = 0; held < 2; held++)
            for (unsigned by = 0; by < 2; by++) {
                gVfo = (Vfo_t){ .freq = 14500000u, .tx_freq = 14560000u, .squelch = 3 };
                s_mr = true; s_ch = 5; keeps = applies = 0; message[0] = 0;
                s_key_act[K_EQ] = s_key_act[K_LAMP] = ACT[i]; s_key_act[K_EQ2] = KA_NONE;
                SCAN_Start(1, SCAN_RESUME_CARRIER, APP_TICK_MS);
                if (held) SCAN_Tick(true);
                if (by) key_do(K_LAMP); else { keys(KEY_EQUALS, 70, false); keys(KEY_INVALID, 50, false); }
                assert(!SCAN_Active() && !strcmp(message, "SCAN STOPPED"));
                assert(gVfo.squelch == 3 && gVfo.freq == 14500000u && s_mr && s_ch == 5 && !keeps && !applies);
                if (by) key_do(K_LAMP); else { keys(KEY_EQUALS, 70, false); keys(KEY_INVALID, 50, false); }
                assert(i == 0 ? gVfo.squelch == 4 && keeps == 1 : i == 1 ? gVfo.squelch == 2 && keeps == 1
                       : i == 2 ? gVfo.freq == 14560000u : !s_mr && s_ch == -1);
            }
    /* MONITOR is not opened on a scan that is moving (it then stopped on the next level hit and stayed); on a stop
     * it is, and with no scan. Both the press and = HOLD. */
    s_mr = false; monitor_on = false; monitors = 0;
    s_key_act[K_LAMP] = s_key_act[K_EQHOLD] = KA_MONITOR; s_key_act[K_EQ] = KA_NONE;
    SCAN_Start(1, SCAN_RESUME_CARRIER, APP_TICK_MS);
    key_do(K_LAMP); assert(!monitor_on && !monitors && SCAN_Active());
    keys(KEY_EQUALS, 700, false); assert(!monitor_on && !monitors && SCAN_Active());
    keys(KEY_INVALID, 50, false); assert(!monitor_on);
    SCAN_Tick(true); assert(SCAN_Holding());
    key_do(K_LAMP); assert(monitor_on); key_do(K_LAMP); assert(!monitor_on);
    keys(KEY_EQUALS, 700, false); assert(monitor_on);
    keys(KEY_INVALID, 50, false); assert(!monitor_on);
    SCAN_Stop();
    key_do(K_LAMP); assert(monitor_on); key_do(K_LAMP); assert(!monitor_on);
    /* An app's tune calls end a running scan before they tune (scan audit C2). */
    for (unsigned call = 0; call < 5; call++) {
        s_mr = call < 3; s_ch = 5; gVfo.freq = 14500000u; tunes = sweep_ends = 0; tuned_scanning = false;
        SCAN_Start(1, SCAN_RESUME_CARRIER, APP_TICK_MS);
        if (call == 0 || call == 3) APP_Step(+1);
        else if (call == 1) assert(APP_TuneChannel(7));
        else assert(APP_TuneFreq(14600000u));
        assert(!SCAN_Active() && sweep_ends == 1 && tunes && !tuned_scanning);
        assert(call == 0 ? s_ch == 6 : call == 1 ? s_ch == 7 : call == 3 ? gVfo.freq == 14501250u : !s_mr && gVfo.freq == 14600000u);
    }
    SCAN_Start(1, SCAN_RESUME_CARRIER, APP_TICK_MS);     /* a call that is refused leaves the scan alone */
    assert(!APP_TuneFreq(1u) && !APP_TuneChannel(-1) && SCAN_Active());
    SCAN_Stop();
    puts("scanskip app: duration persistence, old records, no redundant writes, single/double clicks, guards, full list, "
         "note truth, mapped buttons and app tune calls under a scan passed");
}
