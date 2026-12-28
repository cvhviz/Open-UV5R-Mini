/* Open-UV5R-Mini: the radio application: main screen, frequency entry, menu, PTT.
 *
 * Laid out the way the UV-K5 open firmware splits a radio (a radio core in radio/radio.c, screens drawn from state,
 * keys turned into actions), written fresh for this radio. Not tried on a radio yet. The cable update mode is kept:
 * PTT-A + '=' at power-on, as stock (update/update_radio.c).
 */
#include <stdbool.h>
#include <stdint.h>
#include "app/app.h"
#include "app/bcast.h"
#include "driver/crash.h"
#include "app/battery.h"
#include "app/flat.h"
#include "app/apps.h"
#include "app/appdata.h"
#include "app/input.h"
#include "app/io.h"
#include "app/light.h"
#include "app/rf.h"
#include "app/serial.h"
#include "app/serialguard.h"
#include "app/apptx.h"
#include "app/scratch.h"
#include "app/tot.h"
#include "store/calib.h"
#include "store/channels.h"
#include "store/zones.h"
#include "app/keys.h"
#include "app/launch.h"
#include "app/menu.h"
#include "app/memory.h"
#include "app/zone.h"
#if KEYTEST_ENABLE
#include "app/keytest.h"
#endif
#include "app/live.h"
#include "app/mictrace.h"
#include "app/monitor.h"
#include "app/audiolink.h"
#include "app/remset.h"
/* The APRS app's settings on the Remote page: in the system, shown when the app is installed (it is in the apps repo since
 * 1.0.18; Sean, 2026-12-03: "we absolutely need app settings in the remote") */
#define APRS_SETTINGS 1
#if MON_ENABLE && APRS_SETTINGS
#include "radio/aprsconf.h"
#endif
#include "driver/uart.h"
#include "app/program.h"
#include "app/version.h"
#include "radio/radio.h"
#include "radio/rds.h"
#include "radio/dualwatch.h"
#include "radio/dtmfseq.h"
#include "radio/morse.h"
#include "radio/scan.h"
#include "radio/scanskip.h"
#include "radio/vox.h"
#include "store/settings.h"
#include "radio/tones.h"
#include "radio/fcopy.h"
#include "ui/screen_copy.h"
#include "radio/txlock.h"
#include "update/update.h"
#include "app/updater.h"
#include "app/taskman.h"
#include "module/loader.h"
#include "module/shelf.h"
#include "board.h"
#include "bt/bt.h"
#if BT_LE_ENABLE
#include "platform/jl_sdk/bt_le.h"
#endif
#include "driver/adc.h"
#include "driver/bk4819.h"
#include "driver/extflash.h"
#include "store/name.h"
#include "ui/userfont.h"
#include "ui/keyline.h"
#include "driver/gpio.h"
#include "driver/io.h"
#include "driver/irq.h"
#include "driver/keyboard.h"
#include "driver/st7735s.h"
#include "driver/backlight.h"
#include "driver/system.h"
#include "driver/wire.h"
#include "driver/uart.h"
#include "ui/helper.h"
#include "ui/textentry.h"
#include "ui/screen_main.h"
#include "ui/screen_help.h"
#include "ui/screen_menu.h"
#include "ui/island.h"
#include "ui/island_gfx.h"
#include "ui/level.h"
#include "ui/theme.h"
#include "ui/status.h"
#if APP_FM_ENABLE
#include "platform/jl_sdk/fmrx.h"
#endif
#if APP_FMTX_ENABLE
#include "platform/jl_sdk/fmtx.h"
#define POWER_SWITCH_OFF() (FMTX_IsOpen() ? FMTX_PowerSense() : GPIO_CheckBit(PIN_POWER_SENSE))
#else
#define POWER_SWITCH_OFF() GPIO_CheckBit(PIN_POWER_SENSE)
#endif
#if APP_FM_ENABLE
#endif


typedef enum { SCREEN_MAIN, SCREEN_MENU, SCREEN_ABOUT, SCREEN_APP, SCREEN_HELP, SCREEN_TSCAN } Screen_t;

static Screen_t s_screen;
/* The system menu is shown over the open app (an app's key returned APPS_MENU: FM RADIO's MENU, the station playing
 * on). s_app stays the open app, which gets no keys and no ticks, so it draws nothing; s_screen is the menu's, or its
 * ABOUT page, or the help page over either. Leaving the menu (EXIT on its first page, its time-out) shows the app
 * again, drawn whole. Anything that needs the receiver or the run slot (another app, a scan, FREQ COPY, PTT) ends the
 * app first, as leaving it does; a call takes the menu away and is shown over the app. */
static bool     s_over;
static bool     s_redraw = true;         /* whole screen */

/* Something shown changed. The main screen draws only what differs from what it shows (UI_MainDraw), so it needs no
 * full redraw, which used to wipe the whole screen for a lamp icon or for each dual-watch hop (Sean, 2026-11-27). The
 * menu compares too, but over fewer things (UI_MenuDrawSys), so it is asked here to draw the whole screen. */
static void changed(void)
{
	if (s_screen != SCREEN_MAIN)
		s_redraw = true;
}
#define LAMP_STROBE_MS 500u          /* strobe half-period: a guess, the stock rate is not read yet */
static uint8_t  s_lamp_mode;             /* 0 off, 1 on, 2 strobe (stock flashlight key) */
static uint16_t s_lamp_ms;
/* The function key (#, as the UV-K5's F; Sean, 2026-11-27): a tap switches F on and off, shown at the left of every
 * top bar. On the main screen F then a key does what holding that key does, and F goes off; in an app F then UP / DOWN
 * stand for # and * (the apps' second pair). F is for one key, then off, on every screen (Sean, 2026-11-27). */
static bool     s_fkey;
static bool     s_flock;                 /* # held on the main screen: F stays on for every key, until # or EXIT (2026-12-23) */
static char     s_entry[8];              /* digits typed, MHz then the decimals (up to 5: 10 Hz, "462.5625") */
static uint32_t s_entry_t;               /* gAppsUptimeMs of the last digit: 3 decimals or more finish after a pause */
static uint8_t  s_entry_len;
static uint8_t  s_entry_dot;             /* * typed: how many of them are the MHz; 0: three */
static uint8_t  s_menu_sel, s_menu_edit;
uint16_t gAppTickMs = 10;               /* app/app.h APP_TICK_MS */

#if SETTINGS_ENABLE_SAVE
/* A channel changed by a knob or a key that is still being turned (2026-12-25): written once, KEEP_MS after the last step. Each write
 * erases and writes 4 KB, 128 channels, and the main loop waits for it: from squelch 1 to 9 on the computer it was eight of them in a
 * row. Who reads that channel here has it as changed; writing it, a computer's session, an app and the power switch have it written
 * first. */
#define KEEP_MS 1000u
static Channel_t s_keep;
static int16_t   s_keep_n = -1;
static uint16_t  s_keep_ms;

static void keep_write(void)
{
	int16_t n = s_keep_n;

	s_keep_n = -1;
	if (n >= 0)
		(void)CHANNEL_Save((uint16_t)n, &s_keep);
}

static void keep_tick(bool busy)
{
	if (s_keep_n < 0)
		return;
	s_keep_ms = s_keep_ms > APP_TICK_MS ? (uint16_t)(s_keep_ms - APP_TICK_MS) : 0;
	if (!s_keep_ms && !busy)
		keep_write();
}

static bool keep_load(uint16_t n, Channel_t *c) { if (s_keep_n == (int)n) { *c = s_keep; return true; } return CHANNEL_Load(n, c); }
static int  keep_save(uint16_t n, const Channel_t *c) { if (s_keep_n == (int)n) keep_write(); return CHANNEL_Save(n, c); }
static int  keep_delete(uint16_t n) { if (s_keep_n == (int)n) s_keep_n = -1; return CHANNEL_Delete(n); }
#define CHANNEL_Load   keep_load
#define CHANNEL_Save   keep_save
#define CHANNEL_Delete keep_delete
#endif
static uint16_t s_off_ticks, s_batt_ticks;   /* in ms */
static uint32_t s_light_ms, s_tx_ms;     /* backlight on for, transmitting for */
static uint32_t s_idle_ms;                /* main screen with no key, for auto lock */
static uint32_t s_menu_ms;                /* menu with no key, for the menu time-out */
static bool     s_light_on = true;
static bool     s_mr;                    /* channel mode */
static int      s_ch = -1;               /* channel slot shown, 0-based */
static char     s_ch_name[13];
static bool     s_xf_ok;                 /* external flash answered */
static bool     s_ptt_down;
static bool     s_ptt_armed;             /* both PTTs released since power-on before either works */
#if INPUT_ENABLE
static uint32_t s_ptt_filtered;         /* voice debounce state, also used to keep handoffs muted during CW waits */
#endif
static KEY_Code_t s_key_held;           /* the key down now (key_event; defined there) */
static bool s_app_scan;
static int8_t  s_go_sec = -1;           /* the menu section an app asked to be taken to, and the row in it */
static uint8_t s_go_row;
static uint8_t  s_awake_led;            /* AWAKE LED: 1 blinks the green LED for 50 ms every 5 s while awake (asleep it is the red one, always); saved in bit 6 of EXT_SLEEP */
static bool     s_awake_blink;          /* the blink is lit now: the tick that finds the radio busy puts it out */
static uint8_t  s_mic_on = 1;            /* MIC METER: 1 shows the bar and reads the chip for it, 0 neither; saved in bit 7 of EXT_SLEEP (inverted) */
static uint8_t  s_mic;                   /* the microphone level while transmitting after the gain, in quarter segments (0..48), falling slowly */
static uint32_t s_trx_ms;                /* how long the radio has been transmitting, or receiving with squelch open */
static uint8_t  s_tot_left_s;            /* seconds before the TX time-out ends this transmission, in the last 10 */
static uint8_t  s_swap_ptt;              /* SWAP PTT: the two PTTs the other way round than s_ptt_v10 has them; saved in bit 5 of EXT_FM_VOL */
static bool     s_ptt_v10;               /* hardware V1.0 by the factory's record: its two PTT buttons are on each other's pins */
static uint8_t  s_no_setting;            /* a row of SET_ITEMS whose setting is gone: always its first choice, and in no menu */
static uint8_t  s_lock_ptt;              /* the key lock also locks PTT (MENU -> LOCK PTT) */
#define PTT_LOCKED (s_lock_ptt && gStock.raw[SET_KEY_LOCK] && !s_ptt_down)
static bool     s_boot_eq;               /* switched on with = held */
static bool     s_duty_on;               /* the receiver's duty cycle is running (battery save or sleep) */
static uint8_t  s_batt_show;             /* 0 icon, 1 percent, 2 volts; saved in gStock.ext[EXT_BATT] */
static const char *s_note;              /* a message on the bottom line for a few seconds (saving, loading) */
static uint16_t s_note_color;
static uint32_t s_note_ms;

static void note(const char *text, uint16_t color)
{
	s_note = text;
	s_note_color = color;
	s_note_ms = 4000u;
}

/* apps.h: what a mode heard, on the main screen's bottom line for 8 s (as other radios show an APRS station or a talkgroup) */
void APP_ModeSay(const char *text, uint16_t color)
{
	static char t[22];
	unsigned i = 0;

	while (text && text[i] && i < sizeof t - 1u) {
		t[i] = text[i] >= 'a' && text[i] <= 'z' ? (char)(text[i] - 32) : text[i];
		i++;
	}
	t[i] = 0;
	note(t, color);
	s_note_ms = 8000u;
}
static uint16_t s_tail_ms;     /* transmit still on after PTT was let go */
static bool     s_eot;         /* the down code is being sent after PTT was let go */
/* s_vox: 1 while the transmission is one VOX started, 2 while VOX waits for quiet before it may start again (APP_Tick;
 * PTT takes a VOX transmission over) */
static uint8_t s_vox;

/* PTT-ID: the up (bit 0) or down (bit 1) code if the channel (in VFO mode setting 0x0B) and the ANI block both ask
 * for it (stock 0x01E507B0 / 0x01E508C2: channel byte 13 bit, then the ANI byte 6 bit). Stock does something else when the channel asks and
 * the ANI byte doesn't (a group call path, not followed here). */
/* Which codes a transmission on this side sends: bit 0 the up code, bit 1 the down code. Stock (sub_01E3F9D0) takes a
 * channel's own PTT-ID in channel mode and the menu's only in VFO mode, so the menu setting did nothing on a channel
 * whose PTT-ID was left OFF (every channel of a CPS-written list). Here the menu's applies everywhere, and a channel
 * can add to it. A code needs the ANI block's bit too, and the code itself. */
static uint8_t ptt_id_bits(const Vfo_t *vf, bool mr)
{
	uint8_t mode = (uint8_t)(((mr ? vf->ptt_id : 0u) | gStock.raw[SET_PTT_ID]) & gStock.ani[6] & 3u);

	if (gStock.up_code[0] > 15u)
		mode &= (uint8_t)~1u;
	if (gStock.down_code[0] > 15u)
		mode &= (uint8_t)~2u;
	return mode;
}

static bool ptt_id_start(uint8_t bit)
{
	const uint8_t *codes = bit == 1 ? gStock.up_code : gStock.down_code;

	if (!(ptt_id_bits(&gVfo, s_mr) & bit))
		return false;
	return DTMFSEQ_Start(codes, bit == 1 ? DTMFSEQ_WaitMs(gStock.raw[0x0C]) : 0, DTMFSEQ_TimeMs(gStock.ani[7]),
	                     DTMFSEQ_TimeMs(gStock.ani[8]));
}

/* transmit end, the stock order: roger, tail tone, then a moment more (sub_01E4DCC2: 400 ms; RADIO_TX_TAIL_MS). The roger
 * plays on radio.c's RADIO_TonePoll and starts the tail tone itself when it ends; that moment is counted from there (APP_Tick holds
 * s_tail_ms while RADIO_RogerBusy). */
static void tx_release(void)
{
	/* ROGER: 0 off, 1 stock's, 2 and 3 the chirps (personal build: 2 and 3 are ours, stock has on and off only) */
	uint8_t style = (uint8_t)(gStock.raw[SET_ROGER] - 1u);
	bool roger = gStock.raw[SET_ROGER] && RADIO_RogerAs(style, gStock.raw[SET_STE] != 0);

	if (!roger && gStock.raw[SET_STE])
		RADIO_TxTail();
	s_tail_ms = RADIO_TX_TAIL_MS(gStock.raw[SET_STE]);
}

static void ptt_id_tick(void)
{
	int c = DTMFSEQ_Tick(APP_TICK_MS);

	if (c >= 0)
		RADIO_TxTone((uint8_t)c, (gStock.raw[SET_DTMF_MON] & 2u) != 0);
	else if (c == DTMFSEQ_GAP)
		RADIO_TxToneSilence();
	else if (c == DTMFSEQ_DONE) {
		RADIO_TxToneOff();
		if (s_eot) {
			s_eot = false;
			tx_release();
		}
	}
}

/* The two sides, A and B, as stock has them. gVfo, s_mr, s_ch and s_ch_name are the active side's working copy;
 * s_side[] holds both and is brought up to date before the other side is tuned. */
typedef struct {
	Vfo_t vfo;
	bool  mr;
	int   ch;
	char  name[13];
} Side_t;
static Side_t   s_side[2];
static uint8_t  s_active;                /* 0 = A, 1 = B */

/* Zones (store/zones.h): how many the table has, and each side's, 0 = all channels. UP, DOWN and the channel scan stay
 * in the side's zone; a channel entered by number need not be in it. Kept in bytes 14-16 of MODE_REC. */
static uint8_t  s_zones, s_zone[2];
static uint32_t s_zone_skip;             /* the zones marked "Skip in scan" in the table, a bit each */
static uint32_t s_skip_zones;            /* and those skipped for now (key 0 held on a stop): goes with s_skip */
static uint8_t  s_zpick __attribute__((section(".ram2.zpick")));   /* CH ZONES: the zone being chosen (.bss is full) */

static unsigned zone_of(unsigned side) { return s_zone[side] <= s_zones ? s_zone[side] : 0u; }

/* The zone's name for a side's header (side_view), which is made on every tick: read from the external flash when
 * the side's zone changes, after the table was written here, and once a second (a table written some other way), as
 * the SKIP tag's channel is. It was 16 polled SPI bytes for each side on every tick. zone[]: 1 + the zone, 0 = none. */
static struct {
	uint16_t at;
	uint8_t  zone[2];
	char     name[2][ZONES_NAME_LEN + 1u];
} s_zname;

static const char *zone_name(unsigned side)
{
	unsigned z = zone_of(side);

	if ((uint16_t)((uint16_t)gAppsUptimeMs - s_zname.at) >= 1000u) {
		s_zname.at = (uint16_t)gAppsUptimeMs;
		s_zname.zone[0] = s_zname.zone[1] = 0;
	}
	if (s_zname.zone[side] != z) {
		ZONES_Name(z - 1u, s_zname.name[side]);
		s_zname.zone[side] = (uint8_t)z;
	}
	return s_zname.name[side];
}

static void zones_reload(void)          /* after the table was written here (APP_ZoneWrite, the CHANNEL menu's ZONES) */
{
	s_zname.zone[0] = s_zname.zone[1] = 0;
	s_zones = s_xf_ok ? (uint8_t)ZONES_Check() : 0u;
	s_zone_skip = ZONES_Skips(s_zones);
	s_skip_zones = 0;                    /* by number: the zones may have moved */
	for (unsigned s = 0; s < 2u; s++)
		if (s_zone[s] > s_zones)
			s_zone[s] = 0;
}

static int ch_next(int n, int dir)       /* CHANNEL_Next, within the active side's zone */
{
	unsigned z = zone_of(s_active);
	int m = z ? ZONES_Next(z - 1u, n, dir) : -1;

	return m >= 0 ? m : CHANNEL_Next(n, dir);   /* a zone with no channel left: all of them */
}

/* Modes of apps (MOD_F_MODE, apps.h gAppMode): each side's, by the app's id and which of its modes (an app may offer up
 * to four, map.h ModHead_t modes): id | index << 8, 0: the chip's own, gVfo.mod. Kept in a record of the external flash
 * (channels.h STORE_LO + 8 * 32: 'M', A's id, B's id, the sum, A's index, B's index). The side's VFO is FM meanwhile.
 * Bytes 6-12 of it: BUTTON MAP's seven keys as a whole byte each (the action + 1, 0 = the default), and 'K' at 13 once they
 * are there (1.0.18): the settings' own bytes have 6 bits for each, which ended app ids at 39. */
#define MODE_REC (STORE_LO + 8u * 32u)
/* 'L', LAMP HOLD of BUTTON MAP: the action + 1, the app's shortcut, ~their sum; 'V', VIEW, ~VIEW; 'B', V/M HOLD has its default of
 * 2026-12-24 (vm_moves) */
#define OWN_REC (STORE_LO + 11u * 32u)
static uint8_t  s_skip_time;             /* 0 session, 1/2/3 = 5/10/15 minutes; MODE_REC 27-28 */
/* PRIORITY CH, REPLY SIDE, END BEEP (2026-12-16; MENU -> SCAN), kept with TONE SEEN (radio.h) in MODE_REC 29-31 */
static int16_t  s_prio = -1;             /* PRIORITY CH: the channel (0-based) listened to now and then; -1 OFF */
static uint8_t  s_reply;                 /* REPLY SIDE: 0 OFF, 1 5S, 2 10S, 3 UNTIL KEY */
static uint8_t  s_end_beep;              /* END BEEP: OFF, BEEP, TWO-TONE or CHIRP here when a signal heard ends */
static uint8_t  s_eb_sound;              /* END BEEP's sound (0-2) as kept in MODE_REC byte 25, also while it is OFF */
/* VIEW: what the main screen shows. SCOPE VIEW and SINGLE VFO have the active side large and the other one in the footer,
 * SPLIT VIEW both sides. DUAL WATCH (the stock setting) is a switch of its own since 2026-12-23 and works in all three;
 * until then WATCH MODE was one row for both, and it was on in the view with both sides only. Kept in OWN_REC; a radio
 * that has none yet gets the view WATCH MODE had (view_start). MODE_REC 25 bit 0 still says SINGLE VFO, for older systems. */
enum { VIEW_SCOPE, VIEW_SINGLE, VIEW_SPLIT, VIEW_COUNT };
static uint8_t  s_view_now = VIEW_SPLIT;
static bool     s_view_kept;             /* OWN_REC had it */
/* SCOPE VIEW (2026-12-17, in place of SINGLE WATCH): the active side as on SINGLE VFO, and under its tags a
 * panel (ui/screen_main.h): the band around the frequency (the spectrum) while nothing is heard, and while a signal is
 * heard or sent and SCOPE_WAVE_MS after, what SCOPE SHOWS picks: 0 WAVE, the voice's level going by; 1 BARS, the same
 * as bars jumping in place. Kept in MODE_REC 25 bits 1-2 as 0 (WAVE) or 3 (BARS), the values of the list it had
 * before: WAVE, SPECTRUM, AUTO, BARS (the user, 2026-12-17: AUTO always, the setting only for what it switches to). */
static uint8_t  s_scope_kind;
enum { SCOPE_WAVE, SCOPE_BARS };
#define SCOPE_REC_BARS 3u                /* BARS as MODE_REC keeps it */
/* CALL BREAK-IN (personal build, 2026-12-19; named APP CALLS with ALL, NOT FM, OFF until 2026-12-20, which read as
 * if it were about FM channels): whether a call on a channel takes the receiver from an open app (receive priority,
 * incoming()): in every app, in all but the FM RADIO app, or never. Nothing on the main screen reads it. MODE_REC
 * byte 25 bits 3-4; 0 in older records. */
enum { APP_CALLS_ALL, APP_CALLS_NOT_FM, APP_CALLS_OFF };
static uint8_t  s_app_calls;
/* LIGHT ON RX (personal build, 2026-12-20; RX LIGHT with ON and STAY DARK until 1.11, which its own user did not find): ON, a
 * reception lights the screen and keys and wakes a sleeping radio, as the factory firmware; OFF: a screen that is dark when the
 * reception starts (the backlight timed out, or the radio sleeps) stays dark, with the sound and the green LED as always, until a
 * key or PTT (rx_light, sleep_tick). A lit screen stays lit through a reception either way. MODE_REC byte 25 bit 7, set for OFF. */
static uint8_t  s_rx_lit = 1;            /* LIGHT ON RX: 0 leaves a dark screen dark */
static bool     s_warn_lit;              /* the sleep warning's blinking began with the backlight on (sleep_tick) */
static bool     s_warn_pulse;            /* and its backlight pulse is on now */
static uint8_t  s_wave[UI_SCOPE_N];      /* the wave's columns, oldest first (UI_WAVE_MAX high) */
static uint8_t  s_bars[UI_SCOPE_N];      /* BARS: the level as bars jumping in place */
static uint8_t  s_bars16[UI_SCOPE_N];    /* the same in 16ths of a pixel, so they fall smoothly */
static uint32_t s_wave_rng = 1u;
static uint16_t s_spec[UI_SCOPE_N];      /* raw RSSI, 0 = not measured (outside the receive ranges) */
static uint32_t s_spec_f, s_spec_step;
static uint8_t  s_spec_pk[UI_SCOPE_N];   /* the peak hold, 16ths of a pixel */
static uint8_t  s_spec_h[UI_SCOPE_N];    /* the spectrum's columns, as drawn (UI_SPEC_MAX high) */
#define SPEC_PK_FALL       3u            /* the peak hold's fall: 16ths of a pixel each SPEC_FALL_MS */
#define SPEC_SPAN_RAW     80u            /* the spectrum's height at most: 40 dB (raw RSSI is in 0.5 dB) */
#define SPEC_SPAN_MIN     24u            /* and at least 12 dB, with nothing over the noise */
static uint8_t s_smap[UI_SCOPE_N];
static uint8_t s_smap_col = UI_SCOPE_N;  /* where the scan is (UI_SCOPE_N: not yet) */
static uint8_t s_smap_end;               /* the last column of where it is (a channel can have several) */
static uint8_t s_smap_lo;                /* the map's floor (dB), moved only past SMAP_FLOOR_HYST */
#define SMAP_FLOOR_HYST    3u            /* the map's floor moves only when the noise moves this far (dB) */
#define SPEC_FLOOR_HYST    4u            /* the spectrum's floor: 2 dB (the quietest column moved it each sweep) */
#define SPEC_NOISE_RAW     2u            /* the noise up to 1 dB over the typical stays on the floor row */

/* n_of_4 quarters of the way up the non-zero columns of w (16-bit) or b (bytes), 0 with none: a floor that one quiet
 * or loud column does not move */
static uint16_t scope_rank(const uint16_t *w, const uint8_t *b, unsigned n_of_4)
{
	uint16_t v[UI_SCOPE_N];
	unsigned k = 0;

	for (unsigned i = 0; i < UI_SCOPE_N; i++) {
		uint16_t x = w ? w[i] : b[i];
		if (x) {
			unsigned j = k++;
			for (; j && v[j - 1u] > x; j--)
				v[j] = v[j - 1u];
			v[j] = x;
		}
	}
	return k ? v[(k - 1u) * n_of_4 / 4u] : 0u;
}

/* move a floor to where the noise is, only when it is more than hyst away (so it does not bob a pixel) */
static uint16_t floor_follow(uint16_t cur, uint16_t now, uint16_t hyst)
{
	return !cur || now >= cur + hyst || now + hyst <= cur ? now : cur;
}
static uint8_t  s_spec_mark = UI_SCOPE_N;
static uint16_t s_wave_left;             /* how long the wave (or BARS) is still shown after a signal */
/* SCOPE VIEW shows the spectrum now: battery save waits (its sleeping receiver would stop the sweep, 2026-12-17).
 * Not with the backlight off: no sweep then, and battery save as on the other views (2026-12-18). In every view, and in the dark,
 * while a program on the PC shows it ("!scope", app/live.h) */
static bool scope_spec_on(void)
{
	return (s_view_now == VIEW_SCOPE || MON_ScopeOn()) && !s_wave_left && (s_light_on || MON_ScopeOn());
}
static uint16_t s_mode[2];               /* each side's mode now: the VFO's, or its channel's */
static uint16_t s_vfo_mode[2];           /* each side's VFO mode, kept in MODE_REC */
static uint16_t s_dw_said;               /* the mode "DW PAUSED" was said for */
static uint16_t s_mode_run;              /* the mode running now (0: none) */
static uint32_t s_mode_freq, s_mode_try; /* the frequency it runs on; when the last start was tried */
static bool     s_bg_mode;               /* the background app is a mode: its RAM stays in place (no bg_swap) */
/* An app left to stay on its side (apps.h APP_Stay): it runs as the side's mode while the side has none of its own.
 * Not kept; ended when the side's frequency changes or another app opens. */
static uint8_t  s_stay[2];               /* the app's id; 0: none */
static uint32_t s_stay_freq[2];          /* the side's frequency when it was left */
static const char *s_mode_why;           /* why the side's mode doesn't run, said last on the main screen (0: it runs) */

/* a mode app's modes: how many (1 to 4), each name copied to names[i] (13 bytes each) if names */
static int mode_names(const ModRow_t *r, char (*names)[13])
{
	char b[20];
	int n = 0;

	MODULES_ModeNames(r->id, b);
	for (const char *q = b; *q && n < 4; n++) {
		int i = 0;
		for (; *q; q++)
			if (names && i < 12)
				names[n][i++] = *q;
		if (names)
			names[n][i] = 0;
		q++;
	}
	if (!n && names) {                   /* none given: one, by the app's name */
		int i = 0;
		for (; r->name[i] && i < 12; i++)
			names[0][i] = r->name[i];
		names[0][i] = 0;
	}
	return n ? n : 1;
}

/* the k-th mode of all (id | index << 8), its name in name if name; 0 after the last */
static uint16_t mode_at(int k, char name[13])
{
	ModRow_t r;
	char nm[4][13];

	for (int i = 0; MODULES_Row(i, &r); i++)
		if (r.flags & MOD_F_MODE) {
			int n = mode_names(&r, nm);
			if (k < n) {
				if (name)
					for (int j = 0; j < 13; j++)
						name[j] = nm[k][j];
				return (uint16_t)(r.id | k << 8);
			}
			k -= n;
		}
	return 0;
}

static int mode_count(void)
{
	int n = 0;

	while (mode_at(n, 0))
		n++;
	return n;
}

static int mode_index(uint16_t m)        /* its place in the list; -1: not in this radio (now) */
{
	uint16_t x;

	for (int k = 0; m && (x = mode_at(k, 0)) != 0; k++)
		if (x == m)
			return k;
	return -1;
}

static const char *mode_name(uint16_t m) /* 0: none; the name stays until the next call */
{
	static char name[13];
	int k = mode_index(m);

	return k >= 0 && mode_at(k, name) ? name : 0;
}

/* The side's mode: its own (MODULATION), else an app that stays there (id | 0 << 8) */
static uint16_t side_mode(int n) { return s_mode[n] ? s_mode[n] : s_stay[n]; }

/* The name of a mode: MODULATION's, or the app's that stays; 0: none. It stays until the next call. */
static const char *any_mode_name(uint16_t m)
{
	static char name[13];
	const char *own = mode_name(m);
	ModRow_t r;

	if (own || !m || (m >> 8) || (m != s_stay[0] && m != s_stay[1]))
		return own;
	for (int i = 0; MODULES_Row(i, &r); i++)
		if (r.id == (uint8_t)m) {
			int k = 0;
			for (; r.name[k] && k < 12; k++)
				name[k] = r.name[k];
			name[k] = 0;
			return name;
		}
	return 0;
}

static void key_codes(uint8_t c[]);
static void keys_load(const uint8_t c[]);

static void mode_load(void)
{
	uint8_t r[4];

	EXTFLASH_Read(MODE_REC, r, sizeof r);
	uint8_t x[2];

	EXTFLASH_Read(MODE_REC + 4u, x, sizeof x);                      /* which of the app's modes; 0 before 1.0.16 */
	if (r[0] == 'M' && (uint8_t)(r[0] + r[1] + r[2]) == r[3]) {
		s_mode[0] = s_vfo_mode[0] = (uint16_t)(r[1] | (r[1] && x[0] < 4u ? x[0] : 0u) << 8);
		s_mode[1] = s_vfo_mode[1] = (uint16_t)(r[2] | (r[2] && x[1] < 4u ? x[1] : 0u) << 8);
	}
	{
		uint8_t c[7];
		key_codes(c);
		keys_load(c);
	}
	{
		uint8_t v[2];
		EXTFLASH_Read(MODE_REC + 25u, v, sizeof v);
		s_view_now = v[1] == 'V' && (v[0] & 1u) ? VIEW_SINGLE : VIEW_SCOPE;   /* keys_load and view_start have the last word */
		s_scope_kind = v[1] == 'V' && (v[0] >> 1 & 3u) == SCOPE_REC_BARS ? SCOPE_BARS : SCOPE_WAVE;
		s_app_calls = v[1] == 'V' && (v[0] >> 3 & 3u) <= APP_CALLS_OFF ? (uint8_t)(v[0] >> 3 & 3u) : APP_CALLS_ALL;
		s_eb_sound = v[1] == 'V' && (v[0] >> 5 & 3u) <= 2u ? (uint8_t)(v[0] >> 5 & 3u) : 0u;   /* END BEEP's sound */
		s_rx_lit = !(v[1] == 'V' && (v[0] & 0x80u));   /* LIGHT ON RX */
		EXTFLASH_Read(MODE_REC + 27u, v, sizeof v);
		s_skip_time = v[1] == 'T' && v[0] <= 3u ? v[0] : 0u;
	}
	{                                    /* 29-30 PRIORITY CH, 31: 0xA0 | REPLY SIDE | END BEEP << 2 | TONE SEEN off << 3 */
		uint8_t f[3];
		EXTFLASH_Read(MODE_REC + 29u, f, sizeof f);
		if ((f[2] & 0xF0u) == 0xA0u) {   /* older systems left 0 there, an erased record FF: the defaults */
			uint16_t p = (uint16_t)(f[0] | f[1] << 8);
			s_prio = p < CHANNEL_COUNT ? (int16_t)p : -1;
			s_reply = f[2] & 3u;
			s_end_beep = (f[2] >> 2 & 1u) ? (uint8_t)(1u + s_eb_sound) : 0u;   /* on: the sound kept in byte 25 */
			gRadioToneLook = (uint8_t)!(f[2] >> 3 & 1u);
		}
	}
	{
		uint8_t z[3];
		EXTFLASH_Read(MODE_REC + 14u, z, sizeof z);
		if (z[2] == 'Z') {
			s_zone[0] = z[0];
			s_zone[1] = z[1];
		}
	}
}

/* While the priority channel is tuned, the active side's own VFO and name are in s_side[] (side_save), as for dual
 * watch's look; gVfo and s_ch_name are the priority channel's. */
static bool     s_prio_on, s_prio_held;  /* tuned to the priority channel for a look; and it opened */
static bool     s_peek;                  /* dual watch: tuned to the other side for a moment */
static bool     s_peek_held;             /* ... and it opened */
/* SCOPE VIEW with DUAL WATCH: the spectrum's burst in this turn on the active side: not yet, now, had (dw_tick, spec_tick) */
enum { SPEC_TURN_HAD, SPEC_TURN_OWED, SPEC_TURN_NOW };
static uint8_t  s_spec_turn;
static bool     s_dw_runs;               /* dual watch is on and really watching both sides now */
static Vfo_t    s_vfo_keep[2];           /* each side's VFO while it shows channels: VFO/MR back puts it back (Sean) */
static bool     s_vfo_kept[2];
static int16_t  s_ch_last[2] = { -1, -1 };   /* the channel each side was on before VFO mode (1.0.20: always 1) */
static void side_save(void);

static char *put_num(char *p, unsigned n)          /* decimal, no padding; returns the end */
{
	char t[6];
	int i = 0;

	do
		t[i++] = (char)('0' + n % 10u);
	while ((n /= 10u) && i < 6);
	while (i)
		*p++ = t[--i];
	return p;
}
static bool     s_tscan;                 /* tone scan running (its own screen, SCREEN_TSCAN) */
static uint16_t s_tscan_rx0, s_tscan_tx0;   /* the tones before it: back on EXIT */
static uint8_t  s_tscan_from;            /* the screen it was started from (EXIT goes back there) */
static uint16_t s_tscan_shown;
/* the COPY screen (FREQ COPY and TONE SCAN, SCREEN_TSCAN): FREQ COPY's frequency too (radio/fcopy.c); its redraw
 * time and moving parts; FREQ COPY's save: 1 picking, 2 asking, where (-1 the VFO), what is typed, its name */
static bool     s_copy_full, s_cp_saved, s_cp_ok, s_cp_used;
static uint8_t  s_cp_ms, s_cp_anim, s_cp_ed, s_cp_digits;
static uint8_t  s_cp_sweep, s_cp_sweep_ms;   /* SEEKING's bar: a segment each CP_SWEEP_MS (Knight Rider), 2026-12-18 */
#define CP_SWEEP_MS 20u
static int16_t  s_cp_ch;
static uint16_t s_cp_typed;
static char     s_cp_name[11];
static char     s_dtmf[17];              /* DTMF heard on receive */
static uint8_t  s_dtmf_len;
static uint32_t s_dtmf_ms;
static uint16_t s_call_app;              /* ms left of an app a DTMF code opened, until a key or a message */
static void     call_app(const char *d);
static void     sleep_wake(void);
static void     light_wake(void);
static void     app_close(AppsResult_t r);
static const AppDef_t *s_news;           /* who has a message not seen yet: the top bar's envelope */
static void     copy_mode(bool full);
static void     tscan_stop_as(bool keep);
static void     copy_start(bool full);
static void side_switch(void);
static void sides_exchange(void);
static void dw_end(void);

static char *fmt_step(char *b, uint16_t s)        /* 10 Hz units -> "12.5K", "6.25K", "100K" */
{
	char *p = b, t[6];
	uint32_t whole = s / 100u, frac = s % 100u;
	int n = 0;

	do
		t[n++] = (char)('0' + whole % 10);
	while ((whole /= 10) && n < 5);
	while (n)
		*p++ = t[--n];
	if (frac) {
		*p++ = '.';
		*p++ = (char)('0' + frac / 10);
		if (frac % 10)
			*p++ = (char)('0' + frac % 10);
	}
	*p++ = 'K';
	*p = 0;
	return b;
}

/* The signal at the right of the bottom line, after what is there ("RX 0:42", "MONITOR"), in the color of its
 * strength as the bars (ui/level.h), with "dBm" where it fits: "RX 0:42  S9+20 -64dBm".
 * Apart and in its own color, so the time and the level are not read as one (2026-12-15). */
/* t..e (with room for 3 more) at the right end of the bottom line, two spaces after what is there; "dBm" after it
 * when unit and it fits. Left out when it does not fit, unless the line is empty and always. split: in color2. */
static void bottom_right(UiMain_t *v, char *t, char *e, bool unit, bool always, bool split, uint16_t color2)
{
	unsigned len = 0, w = (unsigned)(e - t), at;
	char *p;

	while (v->bottom[len])
		len++;
	if (unit && len + 2u + w + 3u <= 21u) {
		*e++ = 'd'; *e++ = 'B'; *e++ = 'm';
		w += 3u;
	}
	*e = 0;
	if (len + 2u + w > 21u && !(always && !len))
		return;
	at = 21u - w;
	p = v->bottom + len;
	while ((unsigned)(p - v->bottom) < at)
		*p++ = ' ';
	for (e = t; *e; )
		*p++ = *e++;
	*p = 0;
	if (split) {
		v->bottom_split = (uint8_t)at;
		v->bottom_color2 = color2;
	}
}

static void bottom_signal(UiMain_t *v, int dbm)
{
	char t[16];

	bottom_right(v, t, UI_FormatSignal(t, dbm), true, false, true,
	             LEVEL_Color(dbm, COLOR_TX, COLOR_WARN, COLOR_RX));
}

/* DTMF heard: shown on the bottom line for the stock hang time (setting 0x39: min(n, 7) + 3 s), up to 16 characters
 * as the stock buffer. Only from the third digit with less than DTMF_GAP_MS between them: one or two digits alone are
 * mostly voice or noise the decoder took for a tone pair (seen on a radio, 2026-12-15); a PTT-ID or a code is longer
 * and fast. */
#define DTMF_MIN     3u
#define DTMF_GAP_MS  2000u
static bool dtmf_shown(void) { return s_dtmf_len >= DTMF_MIN; }

static void dtmf_tick(void)
{
	char c = RADIO_DtmfPoll();
	uint8_t hang = gStock.raw[0x39] > 7 ? 7 : gStock.raw[0x39];

	if (c) {
		if (s_dtmf_len >= 16)
			s_dtmf_len = 0;
		s_dtmf[s_dtmf_len++] = c;
		s_dtmf[s_dtmf_len] = 0;
		s_dtmf_ms = 0;
		if (s_dtmf_len >= 5)
			call_app(s_dtmf + s_dtmf_len - 5);
	} else if (s_dtmf_len && (s_dtmf_ms += APP_TICK_MS) >= (dtmf_shown() ? (hang + 3u) * 1000u : DTMF_GAP_MS)) {
		s_dtmf_len = 0;                  /* the hang time is over, or a stray digit or two: forgotten */
		s_dtmf[0] = 0;
	}
}

/* Morse heard on receive (ENABLE_CW_DECODE): read live on the main screen and shown on the bottom line as DTMF is,
 * "CW " and the last 16 characters, for the same hang time. The key is the carrier, or the audio level when the
 * MORSE app is set to TONE (radio/morse.h). A run shows from its third character, so a kerchunk ("E", "T") or
 * noise doesn't; a voice call's carrier is held too long to be Morse. Its state is in .ram2 (.bss is full). */
#ifndef CW_DECODE
#define CW_DECODE 1
#endif
#if CW_DECODE
static struct {
	MorseDec_t d;
	char       text[17];                 /* shown */
	char       pend[8];                  /* a new run, until it has 3 characters */
	uint8_t    len, np, nletters, shorts;
	bool       real;                     /* a letter of three or more elements was in it */
	uint32_t   ms;                       /* since the last character */
	uint16_t   magic;                    /* .ram2 is not cleared at start-up */
} s_cw __attribute__((section(".ram2.cwdec")));

static void cw_put(char c)
{
	if (s_cw.len >= 16u) {               /* full: the line moves left */
		for (uint8_t i = 0; i < 15u; i++)
			s_cw.text[i] = s_cw.text[i + 1];
		s_cw.len = 15;
	}
	s_cw.text[s_cw.len++] = c;
	s_cw.text[s_cw.len] = 0;
}

static void cw_tick(void)
{
	uint8_t hang = gStock.raw[0x39] > 7 ? 7 : gStock.raw[0x39];
	char c = 0;

	if (s_cw.magic != 0x4357u) {
		MORSE_DecReset(&s_cw.d);
		s_cw.shorts = 0;
		s_cw.real = false;
		s_cw.len = s_cw.np = s_cw.nletters = 0;
		s_cw.text[0] = 0;
		s_cw.ms = 0;
		s_cw.magic = 0x4357u;
	}
	if (s_screen == SCREEN_MAIN && RADIO_State() != RADIO_TX)
		/* not what dual watch hears on the other side */
		c = MORSE_DecTick(&s_cw.d, !s_peek && RADIO_CwKey(gMorseSource == MORSE_SRC_TONE, gMorseToneLevel, 0),
		                  APP_TICK_MS);
	else
		MORSE_DecReset(&s_cw.d);
	if (c) {
		/* Noise and fading come out as E, T and I (one or two elements; Sean, 2026-11-28: "cw keeps saying
		 * eeeeee"): a run shows once it has a longer letter, and ends after six short ones in a row. */
		bool real = c != ' ' && c != '*' && MORSE_Len(MORSE_Code(c)) >= 3u;

		s_cw.ms = 0;
		if (real)
			s_cw.shorts = 0;
		else if (c != ' ' && ++s_cw.shorts >= 6u) {
			s_cw.len = s_cw.np = s_cw.nletters = s_cw.shorts = 0;
			s_cw.real = false;
			s_cw.text[0] = 0;
			c = ' ';
		}
		s_cw.real = s_cw.real || real;
		if (s_cw.len)
			cw_put(c);
		else if (c != ' ' || s_cw.np) {
			if (s_cw.np >= sizeof s_cw.pend) {   /* full: the oldest goes */
				for (uint8_t i = 0; i + 1u < sizeof s_cw.pend; i++)
					s_cw.pend[i] = s_cw.pend[i + 1u];
				s_cw.np--;
			}
			s_cw.pend[s_cw.np++] = c;
			if (c != ' ' && s_cw.nletters < 3u)
				s_cw.nletters++;
			if (s_cw.nletters >= 3u && s_cw.real) {
				for (uint8_t i = 0; i < s_cw.np; i++)
					if (s_cw.pend[i] != ' ' || s_cw.len)
						cw_put(s_cw.pend[i]);
				s_cw.np = s_cw.nletters = 0;
			}
		}
	} else if ((s_cw.len || s_cw.np) && (s_cw.ms += APP_TICK_MS) >= (hang + 3u) * 1000u) {
		s_cw.len = s_cw.np = s_cw.nletters = s_cw.shorts = 0;
		s_cw.real = false;
		s_cw.text[0] = 0;
	}
}
static bool cw_shown(void) { return s_cw.len != 0; }
#else
static void cw_tick(void) {}
static bool cw_shown(void) { return false; }
#endif

/* ------------------------------------------------------------------------------------------- main screen
 * Both sides at once (src/ui/screen_main.h): this fills the screen's snapshot from the radio state, and the screen
 * draws what changed. */
static UiMain_t s_view;
static int16_t  s_fm_raw;                /* broadcast FM: the FM receiver's level as last read (main_view) */
static int8_t   s_meter_kept = -1;       /* the active side's meter while dual watch looks at the other side */

/* RSSI to 0..7 bars: about -125 dBm and up, 9 dB a bar. Only while there is a signal (the chip's squelch result,
 * RADIO_Carrier): on a radio (2026-11-24) the noise floor alone lit 2-3 bars, which read as a signal. With MONITOR on,
 * always: it is held to hear what is under the squelch, so the meter shows that too (2026-12-15). */
/* A level shown as a number (main_view): averaged over LEVEL_AVG_MS, then held until the average has moved a whole
 * dB from it, so a steady signal reads steady. With +-3 dB of jitter around a steady level (simulated, 10 ms loop):
 * 2 changes in 20 s, against 88 with a quarter-second average alone; a 20 dB rise is within 1 dB of the end after
 * about 2 s, most of it sooner. In 1/1024 dB, rounded to the nearest, so it settles on the level at any loop time.
 * q = 0: start again from the next reading. */
#define LEVEL_AVG_MS  600
typedef struct { int32_t q; int16_t shown; } Level_t;

static int16_t level_shown(Level_t *l, int dbm)
{
	int32_t d;

	if (!l->q) {
		l->q = dbm * 1024;
		return l->shown = (int16_t)dbm;
	}
	int32_t n = (dbm * 1024 - l->q) * (int32_t)APP_TICK_MS, w = (int32_t)APP_TICK_MS + LEVEL_AVG_MS;
	l->q += (n + (n < 0 ? -w / 2 : w / 2)) / w;
	d = l->q - l->shown * 1024;
	if (d >= 1024 || d <= -1024)
		l->shown = (int16_t)((l->q + (l->q < 0 ? -512 : 512)) / 1024);
	return l->shown;
}


static bool meter_live(void)
{
	return RADIO_Carrier() || (RADIO_MonitorOn() && RADIO_State() == RADIO_RX_OPEN);
}

static int8_t meter_bars(void)
{
	int dbm = (int)RADIO_Rssi() / 2 - 160, n = (dbm + 125) / 9;

	if (!meter_live())
		return 0;
	return (int8_t)(n < 0 ? 0 : n > UI_METER_BARS ? UI_METER_BARS : n);
}

static void copy_text(char *d, const char *s, unsigned n)
{
	unsigned i = 0;

	for (; i + 1 < n && s[i]; i++)
		d[i] = s[i];
	d[i] = 0;
}

/* Broadcast FM in the VFO (release 1.0.0, ROADMAP 3.13): the WFM bandwidth on a frequency the MCU's FM receiver
 * covers (64-108 MHz) plays there through the MCU's FM receiver instead of the BK4819 (bc_tick). */
static bool bc_mode(const Vfo_t *v)
{
	return APP_FM_ENABLE && v->wfm && v->freq >= BCAST_MIN && v->freq <= BCAST_MAX;
}

static uint32_t since_heard(uint32_t freq, int ch);

/* "42S" under a minute, then "5M", from 100 minutes "2H"; "" = not heard since power-on */
static void since_text(UiSide_t *u, uint32_t freq, int ch)
{
	uint32_t end = since_heard(freq, ch), s = (gAppsUptimeMs - end) / 1000u;
	char *p = u->since;

	u->since_new = end && s < 60u;
	if (end && s < 360000u) {
		p = put_num(p, (unsigned)(s < 60u ? s : s < 6000u ? s / 60u : s / 3600u));
		*p++ = s < 60u ? 'S' : s < 6000u ? 'M' : 'H';
	}
	*p = 0;
}

/* a VFO's frequency as text: an 8.33 kHz airband channel by its name ("118.010"); b holds 12 */
static char *vfo_freq_text(char *b, const Vfo_t *vf)
{
	if (!RADIO_Air833(vf))
		return UI_FormatFreq(b, vf->freq);
	UI_FormatFreq(b, RADIO_Air833Name(vf->freq));
	b[7] = 0;
	return b;
}

static void side_view(UiSide_t *u, uint8_t n, const Vfo_t *vf, bool mr, int ch, const char *name)
{
	char b[8], t[8];
	ToneKind_t rk = TONE_Kind(vf->rx_tone), tk = TONE_Kind(vf->tx_tone);
	uint8_t dm = gStock.raw[n ? SET_DISP_B : SET_DISP_A];   /* stock display mode: 0 name, 1 frequency, 2 number */

	u->air833 = RADIO_Air833(vf);        /* 8.33 kHz airband: the channel's name, "118.010" */
	u->freq = u->air833 ? RADIO_Air833Name(vf->freq) : vf->freq;
	u->label[0] = u->big[0] = u->sub[0] = u->heard[0] = 0;
	u->num = mr && ch >= 0 ? (uint16_t)(ch + 1) : 0u;
	if (mr && ch >= 0) {
		char *p = u->label;
		const char *d = UI_FormatDec(b, (uint32_t)ch + 1, 3);
		*p++ = 'C'; *p++ = 'H'; *p++ = '-';
		while (*d)
			*p++ = *d++;
		*p++ = ' ';
		copy_text(p, name, (unsigned)(sizeof u->label - (unsigned)(p - u->label)));
		copy_text(u->sub, name, sizeof u->sub);   /* both sides' header: the number has its own tag */
		if (dm == 2)
			copy_text(u->big, u->label, 7);
		else if (dm == 0 && name[0]) {
			/* the name is the big text, so the small line gives the number and frequency: "005 145.520" (MHz,
			 * trailing zeros dropped down to 3 decimals; 12 characters at most) */
			uint32_t f = u->freq, frac = f % 100000u;
			char *q = u->label;
			const char *d2 = UI_FormatDec(b, (uint32_t)ch + 1, 3);
			int dec = 5;
			while (*d2)
				*q++ = *d2++;
			*q++ = ' ';
			for (const char *m = put_num(t, (unsigned)(f / 100000u)), *s = t; s < m; s++)
				*q++ = *s;
			*q++ = '.';
			while (dec > 3 && frac % 10u == 0) {
				frac /= 10u;
				dec--;
			}
			for (int i = dec - 1; i >= 0; i--) {
				uint32_t p10 = 1;
				for (int j = 0; j < i; j++)
					p10 *= 10u;
				if (q < u->label + sizeof u->label - 1)
					*q++ = (char)('0' + frac / p10 % 10u);
			}
			*q = 0;
			copy_text(u->sub, u->label + 4, sizeof u->sub);   /* the frequency, after "005 " */
			copy_text(u->big, name, sizeof u->big);
		}
		if (zone_of(n)) {                /* in a zone: the number and the zone's name, "005 REPEATER" */
			const char *z = zone_name(n);
			const char *d3 = UI_FormatDec(b, (uint32_t)ch + 1, 3);
			char *q = u->label;
			while (*d3)
				*q++ = *d3++;
			*q++ = ' ';
			copy_text(q, z, (unsigned)(sizeof u->label - (unsigned)(q - u->label)));
			copy_text(u->sub, z, sizeof u->sub);
		}
	}
	u->am = vf->mod == MOD_USB ? 2 : vf->mod == MOD_AM || (vf->mod == MOD_AUTO && vf->freq >= 10800000u && vf->freq < 13600000u);
	/* N only where the filter is narrow: the channel's own setting, or USB (REG_43 0x3658). AM takes the channel's
	 * filter, wide unless set narrow, so its tag says the same as BANDWIDTH (before: N on every AM side) */
	u->narrow = vf->narrow || u->am == 2;
	u->wfm = bc_mode(vf);
	{
		const char *m = any_mode_name(side_mode(n));
		copy_text(u->mode, m && !u->wfm ? m : "", sizeof u->mode);
	}
	if (u->wfm && !(mr && ch >= 0)) {    /* the station's RDS name, once heard, where "VFO" would be */
		copy_text(u->label, n == s_active && BCAST_Name() ? BCAST_Name() : "BROADCAST", sizeof u->label);
		copy_text(u->sub, u->label, sizeof u->sub);
		u->num = UI_NUM_NONE;
	}
	u->high_power = vf->power == POWER_HIGH;
	u->rx_only = vf->rx_only;
	u->squelch = vf->squelch;
	u->shift = (int8_t)(!vf->tx_freq || vf->tx_freq == vf->freq ? 0 : vf->tx_freq > vf->freq ? 1 : -1);
	u->tone_kind = UI_TONE_NONE;
	u->tone[0] = 0;
	if (rk != TONE_NONE || tk != TONE_NONE) {
		ToneKind_t k = rk != TONE_NONE ? rk : tk;
		u->tone_kind = k == TONE_CTCSS ? UI_TONE_CTCSS : UI_TONE_DCS;
		if (rk != TONE_NONE && tk != TONE_NONE && vf->rx_tone != vf->tx_tone) {
			char *p = u->tone;
			const char *q = TONE_Format(t, vf->rx_tone);
			while (*q)
				*p++ = *q++;
			*p++ = '/';
			copy_text(p, TONE_Format(t, vf->tx_tone), (unsigned)(sizeof u->tone - (unsigned)(p - u->tone)));
		} else
			copy_text(u->tone, TONE_Format(t, rk != TONE_NONE ? vf->rx_tone : vf->tx_tone), sizeof u->tone);
	}
	u->state = UI_STATE_IDLE;
	u->meter = -1;
	since_text(u, vf->freq, mr ? ch : -1);
	/* the one-side view: the channel number by the badge (the frequency has its own row there), both frequencies,
	 * both tones and the step */
	copy_text(u->head, u->sub, sizeof u->head);   /* after the number tag, as on two sides */
	if (mr && ch >= 0 && dm == 0 && name[0] && !zone_of(n))
		u->head[0] = 0;                  /* the name is large and the frequency has its own row */
	u->tx_freq = vf->tx_freq ? vf->tx_freq : vf->freq;
	if (u->air833)
		u->tx_freq = RADIO_Air833Name(u->tx_freq);
	u->rx_tone[0] = u->tx_tone[0] = 0;
	if (rk != TONE_NONE)
		TONE_Format(u->rx_tone, vf->rx_tone);
	if (tk != TONE_NONE)
		TONE_Format(u->tx_tone, vf->tx_tone);
	u->step = u->air833 ? 833u : (uint16_t)(RADIO_StepAt(vf->step) / (vf->mod == MOD_USB ? 25u : 1u));   /* as RADIO_Step tunes */
	u->dbm = u->dbm_now = u->noise = 0;
	u->fm_level = 0;
	u->pk = 0;
	u->fm_on = false;
	u->scan_skip = u->ptt_id = false;
}

/* ---- TIMER going on in the background (Sean, 2026-11-29): the app hands over every change (apps.h), and this shows the
 * time in the battery's place on every screen (3 s battery, 5 s timer), beeps at the countdown's end and starts it
 * again. Nothing while the app is not in the radio. */
#define TIMER_ENDED_MS 10000u            /* "0:00" in red this long after the end */
static AppTimer_t s_timer[2];            /* stopwatch, countdown */
static uint16_t   s_timer_end_ms, s_timer_beep_ms;
static uint8_t    s_timer_beeps;

void APP_TimerSet(uint8_t which, const AppTimer_t *v)
{
	if (which > 1u)
		return;
	s_timer[which] = *v;
	if (which)
		s_timer_end_ms = s_timer_beeps = 0;
}

/* The other way: TIMER's RAM is cleared when its app is loaded, so an app opened again takes the clocks back from here. */
bool APP_TimerGet(uint8_t which, AppTimer_t *v)
{
	if (which > 1u || !v)
		return false;
	*v = s_timer[which];
	return true;
}

static uint32_t timer_passed(const AppTimer_t *w) { return w->sum + (w->on ? gAppsUptimeMs - w->from : 0u); }

/* true: the countdown has just ended */
static bool timer_tick(void)
{
	AppTimer_t *c = &s_timer[1];
	bool ended = false;
	uint32_t p = timer_passed(c);

	if (s_timer_end_ms)
		s_timer_end_ms = s_timer_end_ms > APP_TICK_MS ? (uint16_t)(s_timer_end_ms - APP_TICK_MS) : 0;
	if (c->on && c->total && p >= c->total) {
		if (c->again) {
			c->sum = 0;
			c->from = gAppsUptimeMs - p % c->total;
		} else {
			c->sum = c->total;
			c->on = 0;
			s_timer_end_ms = TIMER_ENDED_MS;
		}
		s_timer_beeps = 4;
		s_timer_beep_ms = 0;
		ended = true;
	}
	if (s_timer_beeps && RADIO_State() != RADIO_TX) {
		if (!s_timer_beep_ms) {
			s_timer_beeps--;
			s_timer_beep_ms = 300;
			RADIO_Beep(1200, 150);
		}
		s_timer_beep_ms = s_timer_beep_ms > APP_TICK_MS ? (uint16_t)(s_timer_beep_ms - APP_TICK_MS) : 0;
	}
	return ended;
}

/* the running one's time as the battery's text ("M:SS", "MM:SS", "1H40" from 100 minutes), the countdown first */
static void timer_text(UiStatus_t *v)
{
	const AppTimer_t *w = s_timer[1].on ? &s_timer[1] : &s_timer[0];
	char *p = v->battery_text;
	uint32_t s = timer_passed(w);

	v->timer = 0;
	if (!MODULES_Find(MOD_TIMER))
		return;
	if (s_timer_end_ms) {
		v->timer = COLOR_TX;
		s = 0;
	} else if (w->on && gAppsUptimeMs % 8000u >= 3000u) {
		v->timer = w == &s_timer[1] ? COLOR_WARN : COLOR_INFO;
		if (w == &s_timer[1])            /* what is left, rounded up as the app has it */
			s = s >= w->total ? 0 : w->total - s + 999u;
		s /= 1000u;
	} else
		return;
	if (s >= 6000u) {
		uint32_t m = s / 60u;
		p = put_num(p, (unsigned)(m / 60u % 100u));
		*p++ = 'H';
		*p++ = (char)('0' + m % 60u / 10u);
		*p++ = (char)('0' + m % 60u % 10u);
	} else {
		p = put_num(p, (unsigned)(s / 60u));
		*p++ = ':';
		*p++ = (char)('0' + s % 60u / 10u);
		*p++ = (char)('0' + s % 60u % 10u);
	}
	*p = 0;
}

/* gUiStatus (ui/status.h): F and the battery, for every screen's top bar (the call is call_tick's) */
static void status_fill(void)
{
	UiStatus_t *v = &gUiStatus;
	int lvl = BATTERY_Level();

	v->fkey = s_fkey ? UI_F_KEY : UI_F_NONE;
	v->locked = gStock.raw[SET_KEY_LOCK] != 0;
#if BT_LE_ENABLE
	if (!s_fkey && BTLE_IsOn())
		v->fkey = BT_IsConnected() || gBtRaw.links ? UI_F_BT : UI_F_BT_WAITS;
#endif
	if (!s_fkey && s_news && (v->fkey == UI_F_NONE || (gAppsUptimeMs & 1024u)))   /* both: in turn */
		v->fkey = UI_F_NEWS;
	/* a bar for each quarter of the percentage begun, so it agrees with the learned full voltage (app/battery.h) */
	v->battery = (int8_t)(lvl == 0xFF || !BATTERY_Raw() ? -1 : (BATTERY_Percent() + 24) / 25);
	if (BATTERY_Charging() && v->battery >= 0)
		v->battery |= UI_CHARGING;
	v->battery_low = BATTERY_Low() && !BATTERY_Charging();
	v->battery_hide = v->battery_low && s_batt_ticks % 1000u < 500u;
	v->battery_text[0] = 0;
	if (s_batt_show && BATTERY_Raw()) {            /* "84%" or "4.1V" (K5 feature 4.8) */
		char *p = v->battery_text;
		if (s_batt_show == 1) {
			p = put_num(p, BATTERY_Percent());
			*p++ = '%';
		} else {
			uint16_t mv = (uint16_t)(BATTERY_Millivolts() + 50u);
			*p++ = (char)('0' + mv / 1000u % 10u);
			*p++ = '.';
			*p++ = (char)('0' + mv / 100u % 10u);
			*p++ = 'V';
		}
		*p = 0;
	}
	timer_text(v);
}

static void scan_map(void);
static bool skip_has(unsigned ch);
static uint8_t zone_left(unsigned ch);

static int16_t s_noise_kept;             /* the active side's noise floor as last shown, over dual watch's looks */

/* what SCOPE VIEW's panel shows now; in another view what it would show, for the PC ("!scope", app/live.h) */
static void scope_now(LiveScope_t *p)
{
	bool bars = s_scope_kind == SCOPE_BARS;
	bool wave = s_wave_left != 0;    /* heard or sent: WAVE or BARS; else the spectrum */
	/* scanning: the scan map, but the wave of a station it stopped on */
	bool map = SCAN_Active() && !(wave && RADIO_State() != RADIO_RX);
	p->scope = map ? UI_SCOPE_MAP : wave ? UI_SCOPE_WAVE : UI_SCOPE_SPEC;
	p->pk_freq = 0;
	p->pk_dbm = 0;
	if (!wave && !map && s_spec_mark < UI_SCOPE_N && s_spec[s_spec_mark]) {
		uint32_t f = s_spec_f + (uint32_t)((int32_t)s_spec_mark - (int32_t)(UI_SCOPE_N / 2u)) * s_spec_step;
		p->pk_freq = RADIO_Air833(&gVfo) ? RADIO_Air833Name(f) : f;
		p->pk_dbm = (int16_t)((int)s_spec[s_spec_mark] / 2 - 160);
	}
	for (unsigned i = 0; i < UI_SCOPE_N; i++) {
		p->col[i] = !wave ? s_spec_h[i] : bars ? s_bars[i] : s_wave[i];
		p->pk[i] = wave || map ? 0u : (uint8_t)(s_spec_pk[i] / 16u);
	}
	p->col_mark = wave ? UI_SCOPE_N : s_spec_mark;
	p->col_tx = RADIO_State() == RADIO_TX;
	if (map) {
		unsigned lo = s_smap_lo;
		/* turned so that where the scan is stays at the right edge, what it read before trailing off to the
		 * left (the middle and the left edge: 2026-12-17, the right half was empty for a whole first pass).
		 * Scanning down, what it read before is above it: the map the other way round (2026-12-18: it showed the
		 * last looks at the far left and moved the wrong way) */
		bool down = SCAN_Dir() < 0;
		unsigned at = s_smap_col >= UI_SCOPE_N ? UI_SCOPE_N - 1u : down ? s_smap_col : s_smap_end;
		for (unsigned i = 0; i < UI_SCOPE_N; i++) {
			uint8_t lv = s_smap[(down ? at + UI_SCOPE_N - 1u - i : at + 1u + i) % UI_SCOPE_N];
			int h = lv ? ((int)lv - (int)lo) * UI_SPEC_MAX * 2 / 60 : 0;   /* 30 dB high, the floor row up to 2.7 dB */
			p->col[i] = h < 0 ? 0u : h > UI_SPEC_MAX ? UI_SPEC_MAX : (uint8_t)h;
		}
		p->col_mark = s_smap_col < UI_SCOPE_N ? UI_SCOPE_N - 1u : UI_SCOPE_N;
	}
}

static void main_view(UiMain_t *v)
{
	uint8_t other = (uint8_t)(s_active ^ 1u), tuned = (uint8_t)(s_active ^ (s_peek ? 1u : 0u));
	const Side_t *o = &s_side[other];
	RadioState_t st = RADIO_State();
	char b[12];

	/* while dual watch looks at the other side, gVfo is that side's; the active side is in s_side[] */
	if (s_prio_held)                     /* the priority channel heard: shown on the active side while it lasts */
		side_view(&v->side[s_active], s_active, &gVfo, true, s_prio, s_ch_name);
	else
		side_view(&v->side[s_active], s_active, s_peek || s_prio_on ? &s_side[s_active].vfo : &gVfo, s_mr,
		          s_ch, s_prio_on ? s_side[s_active].name : s_ch_name);
	side_view(&v->side[other], other, &o->vfo, o->mr, o->ch, o->name);
	copy_text(v->chan[s_active], s_prio_held ? s_ch_name : !s_mr || s_ch < 0 ? "" : s_prio_on ? s_side[s_active].name : s_ch_name, sizeof v->chan[0]);
	copy_text(v->chan[other], o->mr && o->ch >= 0 ? o->name : "", sizeof v->chan[0]);
	v->active = s_active;
	if ((!s_peek || s_peek_held) && (!s_prio_on || s_prio_held)) {   /* a look that heard nothing is not shown */
		UiSide_t *u = &v->side[tuned];
		u->state = st == RADIO_TX ? UI_STATE_TX : st == RADIO_RX_OPEN ? UI_STATE_RX : UI_STATE_IDLE;
		if (RADIO_ToneSeen())            /* no receive tone set: the one heard on the signal */
			TONE_Format(u->heard, RADIO_ToneSeen());
		u->meter = st == RADIO_TX ? UI_METER_BARS : meter_bars();
		/* sending: the microphone's level in the signal bar (MIC METER) */
		u->mic = st == RADIO_TX && s_mic_on ? (uint8_t)(1u + (s_mic > UI_MIC_FULL ? UI_MIC_FULL : s_mic)) : 0u;
		/* the level as read for the bars, and steadied for the numbers (level_shown), so the value on the bottom
		 * line and in the header does not jump while the bars follow at once (2026-12-15); from the first reading
		 * on, again when the signal ends or the side changes */
		static Level_t sig;
		static uint8_t sig_side;
		static int16_t bar16;            /* personal build: the bar's level, dBm x 16: up at once, down smoothly */
		static uint8_t pk, pk_hold, pk_ms;   /* and its peak hold, 0..100 of the bar (as FM RADIO's, the SDR app's meter) */
		if (st != RADIO_TX && meter_live()) {
			int dbm = (int)RADIO_Rssi() / 2 - 160;
			dbm = dbm < -159 ? -159 : dbm > -1 ? -1 : dbm;
			if (sig_side != tuned)
				sig.q = 0, bar16 = 0, pk = 0;
			bar16 = !bar16 || dbm * 16 >= bar16 ? (int16_t)(dbm * 16)
			                                    : (int16_t)(bar16 - (bar16 - dbm * 16) / 32 - 1);   /* a quarter in 100 ms */
			u->dbm_now = (int16_t)((bar16 - 8) / 16);
			sig_side = (uint8_t)tuned;
			u->dbm = level_shown(&sig, dbm);
		} else
			sig.q = 0, bar16 = 0;
		if (BCAST_On()) {                /* broadcast FM playing: its own level */
			u->state = UI_STATE_RX;
			/* the FM receiver's level, read twice a second (the FM app reads it once a second). On a radio
			 * (2026-12-15) it is negative, dBm-like: strong stations -40 and -30. The bars span -100 to -20, 80 dB
			 * as the BK4819's; a positive reading keeps the old 0-60 scale */
			/* personal build: 10 times a second, up at once and down a quarter of the way (as FM RADIO's bar) */
			static uint16_t fm_ms = 100u;
			static uint8_t fm_lv;
			if ((fm_ms = (uint16_t)(fm_ms + APP_TICK_MS)) >= 100u) {
				fm_ms = 0;
				s_fm_raw = (int16_t)BCAST_Level();
				int l = s_fm_raw > 0 ? s_fm_raw : (s_fm_raw + 100) * 60 / 80;
				l = l < 0 ? 0 : l > 60 ? 60 : l;
				fm_lv = l >= fm_lv ? (uint8_t)l : (uint8_t)(fm_lv - (fm_lv - l + 3) / 4);
			}
			int lv = fm_lv;
			u->fm_level = (uint8_t)lv;
			u->meter = (int8_t)(lv * UI_METER_BARS / 60);
			u->fm_on = true;
		}
		{                                /* the peak hold: up at once, a second still, then down 2 every 100 ms */
			int pct = st == RADIO_TX ? 0 : u->dbm_now ? (u->dbm_now + 130) * 100 / 80 : u->fm_level * 100 / 60;
			pct = pct < 0 ? 0 : pct > 100 ? 100 : pct;
			if (!pct)
				pk = 0;
			else if (pct >= pk)
				pk = (uint8_t)pct, pk_hold = 10u;
			else if ((pk_ms = (uint8_t)(pk_ms + APP_TICK_MS)) >= 100u) {
				pk_ms = 0;
				if (pk_hold)
					pk_hold--;
				else
					pk = pk > pct + 2 ? (uint8_t)(pk - 2u) : (uint8_t)pct;
			}
			u->pk = pk;
		}
		if (!s_peek)
			s_meter_kept = u->meter;
		/* the noise floor while nothing is heard (the number on the one-side view's bottom line; the bar there is
		 * empty then, personal build 2026-12-20), steadied as the signal is */
		static Level_t noise;
		if (st == RADIO_RX && !u->wfm && RADIO_Rssi() && !s_peek) {
			int n = (int)RADIO_Rssi() / 2 - 160;
			u->noise = level_shown(&noise, n < -159 ? -159 : n > -1 ? -1 : n);
		} else if (st != RADIO_RX)
			noise.q = 0;
		if (!s_peek)
			s_noise_kept = u->noise;
	} else {
		v->side[s_active].meter = s_meter_kept;   /* a 200 ms look at the other side: keep the meter still */
		v->side[s_active].noise = s_noise_kept;   /* and the noise floor (the one-side views show it) */
	}
	/* the SKIP and ID tags of both sides. A channel's scan flag is in the external flash: read again only when the
	 * side's channel changes or a second has passed (SCAN ADD, a CPS write) */
	for (unsigned i = 0; i < 2u; i++) {
		static int16_t  skip_ch[2] = { -1, -1 };
		static bool     skip[2];
		static uint8_t  zskip[2];            /* on all channels: its zones are, all of them: 1 marked, 2 for now */
		static uint32_t skip_at[2];
		UiSide_t *u = &v->side[i];
		const Side_t *sd = &s_side[i];
		bool live = i == s_active && !s_peek;   /* the active side's live settings are in gVfo, s_mr, s_ch */
		bool held = live && s_prio_held;   /* the priority channel shown there */
		bool mr = held || (live ? s_mr : sd->mr);
		int ch = held ? s_prio : live ? s_ch : sd->ch;
		Channel_t c;
		if (mr && ch >= 0) {
			if (skip_ch[i] != ch || gAppsUptimeMs - skip_at[i] >= 1000u) {
				skip[i] = CHANNEL_Load((uint16_t)ch, &c) && !c.scan;
				zskip[i] = zone_of(i) ? 0u : zone_left((unsigned)ch);
				skip_ch[i] = (int16_t)ch;
				skip_at[i] = gAppsUptimeMs;
			}
			/* 2: in the scan list but skipped for now (key 0 on a stop, SKIP TIME): the tag in another color */
			u->scan_skip = skip[i] || zskip[i] == 1u ? 1u : skip_has((unsigned)ch) || zskip[i] ? 2u : 0u;
		}
		u->ptt_id = !u->rx_only && !u->wfm
		            && ptt_id_bits(live ? (s_prio_on && !s_prio_held ? &s_side[s_active].vfo : &gVfo) : &sd->vfo, mr) != 0;
	}

	v->entry[0] = 0;
	if (s_entry_len) {
		unsigned i = 0;
		if (s_mr) {
			v->entry[i++] = 'C'; v->entry[i++] = 'H'; v->entry[i++] = ' ';
			for (int k = 0; k < 3; k++)
				v->entry[i++] = k < s_entry_len ? s_entry[k] : '-';
		} else
			for (int k = 0, m = s_entry_dot ? s_entry_dot : 3, e = s_entry_len > m + 3 ? s_entry_len : m + 3; k < e; k++) {
				if (k == m)
					v->entry[i++] = '.';
				v->entry[i++] = k < s_entry_len ? s_entry[k] : '-';
			}
		while (i < 9)
			v->entry[i++] = ' ';
		v->entry[i] = 0;
	}

	v->dual_watch = s_dw_runs;           /* gone while it is paused (Sean, 2026-11-28) */
	copy_text(v->name, gRadioName, sizeof v->name);   /* in the top bar */
	v->single = s_view_now != VIEW_SPLIT;   /* SINGLE VFO and SCOPE VIEW */
	v->simple = s_view_now == VIEW_SINGLE;   /* personal build: with the name and frequency larger (ui/screen_main.h) */
	{
		LiveScope_t p = { .scope = UI_SCOPE_NONE };

		if (s_view_now == VIEW_SCOPE)
			scope_now(&p);
		v->scope = p.scope;
		if (p.scope != UI_SCOPE_NONE) {
			for (unsigned i = 0; i < UI_SCOPE_N; i++) {
				v->col[i] = p.col[i];
				v->pk[i] = p.pk[i];
			}
			v->col_mark = p.col_mark;
			v->col_tx = p.col_tx;
			v->pk_freq = p.pk_freq;
			v->pk_dbm = p.pk_dbm;
		}
	}
	v->scan = SCAN_Active() || SCAN_Holding();
	v->scan_hold = SCAN_Holding();
	v->ms = gAppsUptimeMs;
	v->still = (SCAN_Active() && !SCAN_Holding()) || !s_light_on;   /* a scan's time is not spent on drawing */
	v->lamp = s_lamp_mode != 0;
	v->strobe = s_lamp_mode == 2;
	v->warning = !CALIB_Present();
	v->locked = gStock.raw[SET_KEY_LOCK] != 0;
	v->fkey = gUiStatus.fkey;            /* status_fill */
	v->battery = gUiStatus.battery;
	v->battery_low = gUiStatus.battery_low;
	v->battery_hide = gUiStatus.battery_hide;
	v->timer = gUiStatus.timer;
	copy_text(v->battery_text, gUiStatus.battery_text, sizeof v->battery_text);

	/* bottom line, most important first */
	v->bottom_color = COLOR_SOFT;
	v->bottom_split = 0;
	v->bottom_side = 0;
	v->bottom_num = UI_NUM_NONE;
	if (TOT_BottomLine(v->bottom, sizeof v->bottom, &v->bottom_color)) {
	} else if (s_note_ms && s_note) {
		copy_text(v->bottom, s_note, sizeof v->bottom);
		v->bottom_color = s_note_color;
	} else if (RADIO_State() == RADIO_TX && RADIO_TxToneOn() && s_key_held == KEY_EQUALS) {
		copy_text(v->bottom, "1750 HZ", sizeof v->bottom);
		v->bottom_color = COLOR_WARN;
	} else if (RADIO_MonitorOn() && RADIO_State() != RADIO_TX) {
		/* with the level under the squelch at the right: "MONITOR  S2 -121DBM" (the bar has no number) */
		copy_text(v->bottom, "MONITOR", sizeof v->bottom);
		v->bottom_color = COLOR_RX;
		if (v->side[tuned].dbm)
			bottom_signal(v, v->side[tuned].dbm);
	} else if (gVfo.rx_tone && !s_tscan && RADIO_State() != RADIO_TX && RADIO_Carrier()
	           && !(RADIO_ToneHeard() && RADIO_State() == RADIO_RX_OPEN && v->side[tuned].dbm)) {
		/* a signal on a channel with a receive tone: say whether its tone matches (open) or not (stays muted). Open
		 * with a reading: the time and the signal below instead, the sound says the tone matched (2026-12-15) */
		bool ok = RADIO_ToneHeard();
		copy_text(v->bottom, ok ? "TONE OK" : "NO TONE MATCH", sizeof v->bottom);
		v->bottom_color = ok ? COLOR_ACCENT : COLOR_WARN;
	} else if (RADIO_State() == RADIO_TX && s_tot_left_s) {
		char *p = v->bottom;
		const char *q = "TX ENDS IN ";
		while (*q)
			*p++ = *q++;
		p = put_num(p, s_tot_left_s);
		*p++ = 'S';
		*p = 0;
		v->bottom_color = COLOR_TX;
	} else if ((RADIO_State() == RADIO_TX || RADIO_State() == RADIO_RX_OPEN) && !cw_shown()
	           && (s_trx_ms >= 1000u || (RADIO_State() == RADIO_RX_OPEN && v->side[tuned].dbm))) {
		/* how long this transmission or reception has gone on: "TX 0:42". Receiving: the time and the signal, from
		 * the start; the side on two ("A 0:42 S9+10 -79"), "RX" on one ("RX 0:42 S9+10 -79"). The bars have no
		 * number (2026-12-15: the one-side bar is the whole row now) */
		uint32_t t = s_trx_ms / 1000u;
		bool sig = RADIO_State() == RADIO_RX_OPEN && v->side[tuned].dbm;
		char *p = v->bottom;
		if (sig && s_prio_held && !v->single)   /* the priority channel: P */
			*p++ = 'P';
		else if (sig && s_prio_held) {
			*p++ = 'P'; *p++ = 'R'; *p++ = 'I';
		} else if (sig && (!v->single || s_peek_held)) {   /* one side shown: the other one heard, by dual watch */
			*p++ = ' ';                  /* the side's badge goes over it */
			v->bottom_side = (uint8_t)(1u + tuned);
		} else {
			*p++ = RADIO_State() == RADIO_TX ? 'T' : 'R';
			*p++ = 'X';
		}
		*p++ = ' ';
		p = put_num(p, (unsigned)(t / 60u));
		*p++ = ':';
		*p++ = (char)('0' + t % 60u / 10u);
		*p++ = (char)('0' + t % 10u);
		*p = 0;
		v->bottom_color = RADIO_State() == RADIO_TX ? COLOR_TX : COLOR_RX;
		if (sig && !dtmf_shown())
			bottom_signal(v, v->side[tuned].dbm);
		if (dtmf_shown() && RADIO_State() == RADIO_RX_OPEN) {   /* sending: the microphone meter is there */
			/* DTMF heard at the right, in yellow, so that the time stays: "RX 0:42   DTMF 123*#"; the newest digits
			 * when they don't all fit, "DTMF " only when there is room */
			unsigned room = 21u - (unsigned)(p - v->bottom) - 1u, n = s_dtmf_len, at;
			const char *d = s_dtmf;
			if (n > room) {
				d += n - room;
				n = room;
			}
			at = 21u - n - (n + 5u <= room ? 5u : 0u);
			while ((unsigned)(p - v->bottom) < at)
				*p++ = ' ';
			v->bottom_split = (uint8_t)at;
			if (n + 5u <= room) {
				*p++ = 'D'; *p++ = 'T'; *p++ = 'M'; *p++ = 'F'; *p++ = ' ';
			}
			while (n--)
				*p++ = *d++;
			*p = 0;
			v->bottom_color2 = COLOR_WARN;
		}
	} else if (dtmf_shown()) {
		char *p = v->bottom;
		*p++ = 'D'; *p++ = 'T'; *p++ = 'M'; *p++ = 'F'; *p++ = ' ';
		copy_text(p, s_dtmf, 17);
		v->bottom_color = COLOR_WARN;
#if CW_DECODE
	} else if (s_cw.len) {
		char *p = v->bottom;
		*p++ = 'C'; *p++ = 'W'; *p++ = ' ';
		copy_text(p, s_cw.text, 17);
		v->bottom_color = COLOR_ACCENT;
#endif
	} else if (gStock.raw[0x3A] == 1u) {
		/* VOX keys the radio on any sound (a key beep, a breath): always in sight while on (Sean, 2026-11-27) */
		copy_text(v->bottom, "VOX ON", sizeof v->bottom);
		v->bottom_color = COLOR_WARN;
	} else if (v->single) {
		/* one side shown: the other one in gray, so A/B is not a jump in the dark: its badge and number tag, as its
		 * panel has them, then the channel's name or the frequency ("(B) [012] RPT 70CM", "(B) [VFO] 446.00625";
		 * before 2026-12-18 "B CH-012 RPT 70CM") */
		char *p = v->bottom;
		for (unsigned i = 0; i < 6u; i++)
			*p++ = ' ';
		v->bottom_side = (uint8_t)(1u + (other ? 1u : 0u));
		v->bottom_num = o->mr && o->ch >= 0 ? (uint16_t)(o->ch + 1) : 0u;
		copy_text(p, o->mr && o->ch >= 0 && o->name[0] ? o->name : vfo_freq_text(b, &o->vfo),
		          (unsigned)(sizeof v->bottom - (unsigned)(p - v->bottom)));
		v->bottom_color = COLOR_SOFT;
		/* and the noise floor of the side shown at the right, where it fits ("(B) PMR3 -121DBM"): the bar
		 * above is empty while nothing is received */
		int nf = v->side[v->active].noise;
		if (nf) {
			char t[12], *q = t;
			if (nf < 0)
				*q++ = '-';
			bottom_right(v, t, put_num(q, (unsigned)(nf < 0 ? -nf : nf)), true, false, false, 0);
		}
	} else
		v->bottom[0] = 0;               /* only DTMF and notifications here (Sean, 2026-11-24): no hints */

	/* broadcast FM playing: the FM receiver's level at the right, as it gives it ("FM -40"; main_view) */
	if (v->side[tuned].fm_on && !v->bottom_split) {
		int fm_raw = s_fm_raw;
		char t[13], *q = t;
		*q++ = 'F'; *q++ = 'M'; *q++ = ' ';
		if (fm_raw < 0)
			*q++ = '-';
		bottom_right(v, t, put_num(q, (unsigned)(fm_raw < 0 ? -fm_raw : fm_raw)), false, true, true, COLOR_INFO);
	}

}

/* Sweep and silent candidate checks share one wall-clock cadence. RX, hold, TX, scan start/stop
 * and full redraws bypass it. Reuse the old two-byte draw timer; wrap is unsigned. */
static bool main_draw_due(void)
{
	static uint16_t drawn_at;
	uint16_t now = (uint16_t)SYSTEM_Ms();
	bool scanning = SCAN_Active() && !SCAN_Holding() && RADIO_State() != RADIO_RX_OPEN && RADIO_State() != RADIO_TX;
	bool was = s_view.scan && !s_view.scan_hold && s_view.side[s_view.active].state == UI_STATE_IDLE;
	/* Nothing it answers to has changed: 25 a second are enough, for a meter, a clock or a level. To find out that nothing is to
	 * be drawn costs as much as all the rest of a quiet pass, which came again at once: the CPU never stopped on a lit screen
	 * (audit, 2026-12-25). A name that scrolls has its own steps of 40 ms and is not held back. */
	static RadioState_t state;
	static bool open;
	bool same = state == RADIO_State() && open == RADIO_MonitorOn() && s_key_held == KEY_INVALID && !s_entry_len;

	state = RADIO_State();
	open = RADIO_MonitorOn();
	if (scanning && was && !s_redraw && (uint16_t)(now - drawn_at) < 100u)
		return false;
	if (same && !s_redraw && !ISL_Rolling() && (uint16_t)(now - drawn_at) < 40u)
		return false;
	drawn_at = now;
	return true;
}

static void draw_main(void)
{
	main_view(&s_view);
	if (gUiStyle == UI_STYLE_ISLAND)
		ISL_MainDraw(&s_view, s_redraw);
	else
		UI_MainDraw(&s_view, s_redraw);
}

/* ------------------------------------------------------------------------------------------- menu */
enum { M_AB, M_DW, M_MEM, M_SCAN, M_SCANMODE, M_SQL, M_VOL, M_STEP, M_BW, M_MOD, M_RXTONE, M_TXTONE, M_SHIFT,
       M_OFFSET, M_POWER, M_TSCAN, M_TSCANSAVE, M_CHSAVE, M_CHDEL, M_SCANADD, M_CHNAME, M_FREQ, M_GONE /* was HOME APP, not in this build: its id stays taken, so the ones after it keep theirs */, M_SCANLO, M_NAME, M_ZONE, M_SCANHI, M_SET0 };
static const char *const MENU_NAMES[M_SET0] = {
	"A/B", "VIEW", "MEMORY", "SCAN", "SCAN MODE", "SQUELCH", "VOLUME", "STEP", "BANDWIDTH", "MODULATION",
	"RX TONE", "TX TONE", "SHIFT", "OFFSET", "TX POWER", "TONE SCAN", "TONE SAVE", "SAVE CH", "DEL CH", "SCAN ADD",
	"CH NAME", "FREQUENCY", "", "SCAN FROM", "RADIO NAME", "BANK", "SCAN TO",
};

/* Settings with a menu row each, kept in one byte: a list of names, or a number shown as add + mul x value with a unit
 * (stock's bytes: values as CHIRP's UV-5R Mini driver has them, settings_obj in chirp/drivers/baofeng_uv17Pro.py).
 * A new one needs a row here (at the end), its M_ name, its place in a section below, and for a byte of our own a
 * place in gStock.ext (save_now, start_from_stock). The menu and the web page's Tools tab (app/remset.h) then have it. */
enum { SET_CHOICES, SET_KEYS, SET_NUMBER, SET_NUMBER_OFF, SET_SIGNED /* the value less .add, shown with its sign */ };
typedef struct {
	const char *name;
	uint8_t    *var;
	union {
		const char *const *list; /* SET_CHOICES or SET_KEYS */
		const char        *unit; /* SET_NUMBER or SET_NUMBER_OFF */
	};
	uint16_t mul, add;
	uint8_t  count, style;
} SetItem_t;
static void mode_save(void);
static const char *const L_ONOFF[] = { "OFF", "ON" };
static const char *const L_END_BEEP[] = { "OFF", "BEEP", "TWO-TONE", "CHIRP" };   /* personal build */
static const char *const L_ROGER[] = { "OFF", "STOCK", "CHIRP 1", "CHIRP 2" };
/* VIEW. With DUAL WATCH on the one-side views have the other side in the footer, green with its level while it is heard */
static const char *const L_VIEW[VIEW_COUNT] = { "SCOPE VIEW", "SINGLE VFO", "SPLIT VIEW" };   /* personal build: SCOPE VIEW first (2026-12-19) */
/* CALL BREAK-IN (s_app_calls). At most 10 letters each, the most the value under the list shows large; NOT FM RADIO
 * (12) would be the only choice of any setting in small letters */
static const char *const L_APP_CALLS[] = { "ALL APPS", "NOT FM APP", "NEVER" };
static const char *const L_SCOPE[] = { "WAVE", "BARS" };   /* SCOPE SHOWS (s_scope_kind): what a signal shows */
static const char *const L_SKIP_TIME[] = { "SESSION", "5 MIN", "10 MIN", "15 MIN" };
static const char *const L_REPLY[] = { "OFF", "5S", "10S", "UNTIL KEY" };   /* REPLY SIDE (s_reply) */
/* stock's 0-4, then ours: 30 s to 5 min. CHIRP lists only stock's and shows a longer one as Always On (it writes the
 * byte back only when it is changed there) */
static const char *const L_BACKLIGHT[] = { "ALWAYS", "5S", "10S", "15S", "20S", "30S", "1M", "2M", "5M" };
static const uint16_t BACKLIGHT_S[] = { 0, 5, 10, 15, 20, 30, 60, 120, 300 };   /* seconds, as L_BACKLIGHT */
static const char *const L_BRIGHT[] = { "100%", "50%", "25%", "10%" };
static const char *const L_PTTID[] = { "OFF", "BOT", "EOT", "BOTH" };
static const char *const L_DISP[] = { "NAME", "FREQ", "NUMBER" };
static const char *const L_SIDETONE[] = { "OFF", "KEYS", "ID", "BOTH" };
static const char *const L_MENU_EXIT[] = { "5S", "10S", "15S", "20S", "25S", "30S", "35S", "40S", "45S", "50S",
                                           "60S" };
/* What a key of BUTTON MAP does (K5 features 1.13 monitor, 4.18 assignable keys): one of these, or KA_APP0 + an app's id.
 * Saved in 6 bits as the number + 1 (EXT_EQ), so new ones go in at the end, below KA_APP0, and app ids end at 39. The gaps
 * are SPECTRUM, SIG METER, FREQ COPY and WEATHER from before any app could be picked (start_from_stock). KA_FCOPY is
 * the built-in FREQ COPY (2026-12-18: 14 stays the app's, as old settings have it). MONITOR on a key
 * that is held: open while it is; else on until pressed again. While transmitting, = held always sends 1750 Hz. */
enum { KA_NONE, KA_MONITOR, KA_SCAN, KA_AB, KA_VM, KA_BW, KA_POWER, KA_LAMP, KA_DW, KA_LOCK, KA_SQL_UP = 12, KA_SQL_DOWN,
       KA_REVERSE = 15, KA_TOVFO, KA_TEMP_SKIP = 18, KA_FCOPY,
       KA_ZONE_GONE /* ZONE + (personal build, 2026-12-18): the ZONES+ app does it; a key saved with it is NONE */,
       KA_DUAL /* DUAL WATCH on and off; KA_DW is VIEW */,
       KA_TSCAN /* TONE SCAN, as the menu's link (Bandit 1.24, as Sean's 534eac1) */,
       KA_APP0 = 23, KA_MAX = 63 };
static const char *const L_KEYACT[] = { "NONE", "MONITOR", "SCAN", "A/B", "VFO/MR", "W/N", "POWER",
                                        "LAMP", "VIEW", "KEY LOCK",
                                        "SQUELCH +", "SQUELCH -", "REVERSE", "CH TO VFO", "TEMP SKIP", "FREQ COPY",
                                        "DUAL WATCH", "TONE SCAN" };
static const uint8_t KA_IDS[] = { KA_NONE, KA_MONITOR, KA_SCAN, KA_AB, KA_VM, KA_BW, KA_POWER, KA_LAMP, KA_DW, KA_LOCK,
                                  KA_SQL_UP, KA_SQL_DOWN, KA_REVERSE, KA_TOVFO, KA_TEMP_SKIP, KA_FCOPY, KA_DUAL, KA_TSCAN };   /* as L_KEYACT */
#define KA_N ((int)sizeof KA_IDS)
enum { K_EQ, K_EQ2, K_EQHOLD, K_LAMP, K_AB, K_VM, K_MENU, K_LAMPHOLD, K_COUNT };
#define K_REC K_LAMPHOLD                 /* the first seven are in the settings and MODE_REC; LAMP HOLD has OWN_REC */
/* a radio whose keys were never saved (personal build, 2026-12-18; before: = HOLD MONITOR and LAMP only). Since
 * 2026-12-23 = is FREQ COPY and = twice SCAN (the other way round before). V/M HOLD is BANKS since 2026-12-24 (CH TO VFO
 * for a day, which F then V/M does; NONE before): vm_moves. */
#define VM_HOLD (KA_APP0 + MOD_ZONES)
static uint8_t s_key_act[K_COUNT] = { [K_EQ] = KA_FCOPY, [K_EQ2] = KA_SCAN, [K_EQHOLD] = KA_MONITOR, [K_LAMP] = KA_LAMP,
                                      [K_AB] = KA_DW, [K_VM] = VM_HOLD, [K_MENU] = KA_APP0 + MOD_HEARD, [K_LAMPHOLD] = KA_LAMP };
static uint8_t s_key_sub[K_COUNT];       /* a key set to an app: 0 opens it, 1-4 its shortcut (APP_SHORTCUTS) */
static KEY_Code_t s_mon_held = KEY_INVALID;   /* the key MONITOR is open for while held (not =) */
static const char *const L_BATT[] = { "ICON", "PERCENT", "VOLTS" };
static const char *const L_TEXT[] = { "SMOOTH", "SHARP" };   /* TEXT (gTextSharp, ui/island.h) */
/* Sleep, after F4HWN's (SetOff; Sean, 2026-11-24): after this long with no key, signal or transmit (sleep_tick). */
static const char *const L_SLEEP[] = { "OFF", "1 MIN", "5 MIN", "10 MIN", "15 MIN", "30 MIN", "1 HOUR",
                                       "2 HOURS" };
static const uint16_t SLEEP_S[] = { 0, 60, 300, 600, 900, 1800, 3600, 7200 };
#define SLEEP_N       8
#define SLEEP_DEFAULT 6                  /* 1 hour */
/* Battery save (stock's Save Mode, setting 0x01, which CHIRP's UV-5R Mini driver shows as Off/On; the ratios as
 * the UV-K5's BatSav): after 10 s idle on the main screen the receiver listens 100 ms, then is off for n x 100 ms.
 * The ratio is our own byte; the stock byte is kept as on/off. */
static const char *const L_BSAVE[] = { "OFF", "1:1", "1:2", "1:4", "1:8" };
static const uint8_t BSAVE_OFF[] = { 0, 1, 2, 4, 8 };    /* off time in 100 ms */
#define BSAVE_N 5
static uint8_t s_bsave = 3;              /* 1:4; from the stock byte when ours is not set */
static bool    s_sleep_now;              /* SLEEP NOW chosen: sleep once the keys are let go */
static uint8_t s_sleep_set = SLEEP_DEFAULT;
static uint8_t s_chg_sleep = 1;          /* CHG SLEEP: off, no sleep by itself while it is charged */

static uint8_t s_bt_on;                  /* the remote control's link, for paired phones, from power-on (bg_tick) */
#define RAW(o) &gStock.raw[o]
#define CHOICES(label, value, n, names) \
	{ .name = label, .var = value, .list = names, .count = n, .style = SET_CHOICES }
#define BUTTON(label, key) \
	{ .name = label, .var = &s_key_act[key], .list = L_KEYACT, .count = KA_MAX, .style = SET_KEYS }
#define NUMBER(label, value, n, factor, base, suffix, format) \
	{ .name = label, .var = value, .unit = suffix, .mul = factor, .add = base, .count = n, .style = format }
static const SetItem_t SET_ITEMS[] = {
	CHOICES("BACKLIGHT",  RAW(SET_BACKLIGHT), 9, L_BACKLIGHT),
	CHOICES("BEEP",       RAW(SET_BEEP),      2, L_ONOFF),
	NUMBER("TX TIMEOUT",  RAW(SET_TOT),     13,  15,   0, "S",  SET_NUMBER_OFF),
	CHOICES("BUSY LOCK",  RAW(SET_BCL),       2, L_ONOFF),
	CHOICES("ROGER",      RAW(SET_ROGER),     4, L_ROGER),
	CHOICES("TAIL ELIM",  RAW(SET_STE),       2, L_ONOFF),
	NUMBER("RPT TAIL",    RAW(SET_RPT_CLEAR), 11, 100, 0, "MS", SET_NUMBER),
	CHOICES("PTT ID",     RAW(SET_PTT_ID),    4, L_PTTID),
	CHOICES("SIDETONE",   RAW(SET_DTMF_MON),  4, L_SIDETONE),
	CHOICES("VOX",        RAW(0x3A),          2, L_ONOFF),
	NUMBER("VOX LEVEL",   RAW(0x02),          9,   1,   1, "",    SET_NUMBER),
	NUMBER("VOX DELAY",   RAW(0x20),         16, 100, 500, "MS",  SET_NUMBER),
	NUMBER("DTMF HOLD",   RAW(0x39),          8,   1,   3, "S",   SET_NUMBER),
	CHOICES("AUTO LOCK",  RAW(SET_AUTO_LOCK), 2, L_ONOFF),
	CHOICES("MENU EXIT",  RAW(0x21),          11, L_MENU_EXIT),
	CHOICES("SHOW A",  RAW(SET_DISP_A),    3, L_DISP),             /* a channel's name, frequency, number */
	CHOICES("SHOW B",  RAW(SET_DISP_B),    3, L_DISP),
	CHOICES("BATTERY",    &s_batt_show,       3, L_BATT),
	CHOICES("SLEEP",      &s_sleep_set,       SLEEP_N, L_SLEEP),
	CHOICES("BAT SAVE",   &s_bsave,     BSAVE_N, L_BSAVE),
	BUTTON("= PRESS", K_EQ),
	BUTTON("= DOUBLE", K_EQ2),
	BUTTON("= HOLD", K_EQHOLD),
	CHOICES("LOCK PTT",   &s_lock_ptt,        2, L_ONOFF),
	BUTTON("LAMP PRESS", K_LAMP),
	BUTTON("A/B HOLD", K_AB),
	BUTTON("V/M HOLD", K_VM),
	BUTTON("MENU HOLD", K_MENU),
	CHOICES("",           &s_no_setting,      1, L_ONOFF),           /* row 28: AM FIX until 1.13. The rows after it keep their numbers */
	CHOICES("BLUETOOTH",  &s_bt_on,           2, L_ONOFF),           /* row 29 */
	CHOICES("CHG SLEEP",  &s_chg_sleep,       2, L_ONOFF),           /* row 30 */
	NUMBER("MIC GAIN",    &gRadioMicTrim,    31,   1,  15, "",   SET_SIGNED),   /* row 31: what is sent: -15..+15 chip steps (0.5 dB each) off the calibrated gain */
	CHOICES("MIC METER",  &s_mic_on,          2, L_ONOFF),           /* row 32: the microphone's level in the signal bar while transmitting */
	CHOICES("AWAKE LED",  &s_awake_led,       2, L_ONOFF),           /* row 33: the green LED blinks every 5 s while the radio is awake */
	CHOICES("SKIP TIME",  &s_skip_time,       4, L_SKIP_TIME),       /* row 34: applies to newly skipped entries */
	CHOICES("REPLY SIDE", &s_reply,           4, L_REPLY),           /* row 35: PTT-A sends where the last signal was heard */
	CHOICES("END BEEP",   &s_end_beep,        4, L_END_BEEP),           /* row 36: a beep here when a signal heard ends */
	CHOICES("TONE SEEN",  &gRadioToneLook,    2, L_ONOFF),           /* row 37: the CTCSS/DCS heard, with no receive tone set */
	CHOICES("BRIGHTNESS", &gBacklightLevel,   BACKLIGHT_LEVELS, L_BRIGHT),  /* row 38 */
	CHOICES("SCOPE SHOWS", &s_scope_kind,     2, L_SCOPE),           /* row 39: SCOPE VIEW's panel (DISPLAY & SOUND) */
	CHOICES("CALL BREAK-IN", &s_app_calls,    3, L_APP_CALLS),       /* row 40: a call pauses an open app: all, not FM RADIO, none (RADIO) */
	CHOICES("LIGHT ON RX", &s_rx_lit,         2, L_ONOFF),           /* row 41: a reception lights a dark screen, or leaves it dark (DISPLAY/SOUND) */
	BUTTON("LAMP HOLD", K_LAMPHOLD),                                 /* row 42 */
	CHOICES("DUAL WATCH", RAW(SET_DUAL_WATCH), 2, L_ONOFF),          /* row 43: both sides listened to, in any VIEW (RADIO) */
	CHOICES("SWAP PTT",   &s_swap_ptt,        2, L_ONOFF),           /* row 44: for a radio whose hardware the record does not name (SYSTEM) */
	CHOICES("TEXT",       &gTextSharp,        2, L_TEXT),            /* row 45: the letters' edges (DISPLAY/SOUND) */
};
#undef NUMBER
#undef BUTTON
#undef CHOICES
#undef RAW
#define SET_COUNT  ((int)(sizeof SET_ITEMS / sizeof SET_ITEMS[0]))
#define M_SETEND   (M_SET0 + SET_COUNT)  /* first item after the setting bytes */
#define M_BATT     (M_SET0 + 17)
#define M_SLEEP    (M_SET0 + 18)
#define M_BSAVE    (M_SET0 + 19)
#define M_EQ_PRESS (M_SET0 + 20)
#define M_EQ_DBL   (M_SET0 + 21)
#define M_EQ_HOLD  (M_SET0 + 22)
#define M_LOCKPTT  (M_SET0 + 23)
/* Items are numbered by position (draw_menu), so one left out of the build leaves no gap in the numbers. */
#define M_SLEEPNOW M_SETEND             /* sleep at once */
#if KEYTEST_ENABLE
#define M_KEYTEST  (M_SLEEPNOW + 1)
#define M_TASKS    (M_KEYTEST + 1)
#else
#define M_TASKS    (M_SLEEPNOW + 1)     /* no KEY TEST in this build (features.mk ENABLE_KEYTEST) */
#endif
#define M_BTNMAP   (M_TASKS + 1)         /* the BUTTON MAP page */
#define M_ABOUT    (M_BTNMAP + 1)
#define M_PRIO     (M_ABOUT + 1)         /* PRIORITY CH: OFF or a channel (s_prio) */
#define M_CHZONES  (M_PRIO + 1)          /* CH ZONES: the zones the channel is in; MENU puts it in one or takes it out */
#define M_FCOPY    (M_CHZONES + 1)       /* FREQ COPY (personal build): its old id is SCAN FROM again on main */
#define M_NORMAL   (M_FCOPY + 1)         /* the normal menu: items 1..M_NORMAL */
/* Hidden items, after the normal ones: shown only when the radio was switched on with = held (the update mode's key
 * without PTT-A), which opens the menu at the first of them. They go again when the menu is left. */
#define M_REGION   M_NORMAL
#define M_TXLOCK   (M_NORMAL + 1)
#define M_PCINST   (M_NORMAL + 2)        /* PC INSTALL (app/updater.h): set by the radio's own keys only */
#define M_BATRST   (M_NORMAL + 3)        /* BATT RESET: forget the learned full voltage (a new battery) */
#define M_COUNT    (M_NORMAL + 4)

static bool s_menu_hidden;               /* the hidden items are in the list */

/* Sections (Sean, 2026-11-24): the first page lists them, with ABOUT at the bottom; items are numbered on from one
 * section to the next, so a number typed on any page goes straight to its item. CHANNEL holds what a channel keeps
 * (SAVE CH writes it), and squelch. The hidden items (REGION, TX LOCK, PC INSTALL) are the last of SYSTEM. */
#define SI(n) (M_SET0 + (n))             /* SET_ITEMS row n */
#define BT_ROW (MON_ENABLE && BT_LE_ENABLE)  /* BLUETOOTH ON/OFF, before the Bluetooth apps */
/* The sections (personal build, 2026-12-18): what a channel keeps, then the radio's own state, scanning, transmit, the
 * apps, the screen and sounds, power, and the rest. In each one the items a person changes most come first.
 * CHANNEL: receive, then transmit, then the memory. */
static const uint8_t SEC_CH[] = { M_FREQ, M_CHNAME, M_MOD, M_BW, M_STEP, M_SQL, M_RXTONE,
                                  M_TXTONE, M_SHIFT, M_OFFSET, M_POWER,
                                  M_SCANADD, M_CHZONES, M_CHSAVE, M_CHDEL };
/* RADIO: the two sides, what is watched, and where a reply goes */
static const uint8_t SEC_RADIO[] = { M_AB, M_MEM, M_DW, SI(43), M_ZONE, M_PRIO, SI(35), SI(37), SI(40) };
static const uint8_t SEC_SCAN[] = { M_SCAN, M_SCANMODE, M_SCANLO, M_SCANHI, SI(34), M_FCOPY, M_TSCANSAVE };
/* TRANSMIT: the limits, the microphone, VOX, what is sent at the start and end, the repeater's tail */
static const uint8_t SEC_TX[] = { SI(2), SI(3), SI(31), SI(32), SI(9), SI(10), SI(11), SI(4), SI(7), SI(8), SI(12),
                                  SI(5), SI(6) };
/* DISPLAY/SOUND: the screen's settings, the LED, then the beeps */
static const uint8_t SEC_DISP[] = { SI(0), SI(38), SI(41), SI(45), SI(15), SI(16), M_BATT, SI(39), SI(33), SI(1), SI(36) };
static const uint8_t SEC_POWER[] = { M_BSAVE, M_SLEEP, SI(30), M_SLEEPNOW };
static const uint8_t SEC_SYS[] = { M_NAME, SI(13), M_LOCKPTT, SI(14), M_BTNMAP,
#if KEYTEST_ENABLE
                                   M_KEYTEST,
#endif
                                   SI(44), M_REGION, M_TXLOCK, M_PCINST, M_BATRST };
#define HIDDEN_N 4                       /* the hidden items at the end of SEC_SYS */
static const uint8_t SEC_KEYS[] = { M_EQ_PRESS, M_EQ_DBL, M_EQ_HOLD, SI(24), SI(42), SI(25), SI(26), SI(27) };

/* APPS and BLUETOOTH: one row per app found in flash (module/loader.h); menu ids M_APP0 + n, the radio apps first,
 * then the Bluetooth ones, which have their own top-level section (Sean, 2026-11-27) */
#define M_APP0     M_COUNT

static const AppDef_t *menu_app(int id)          /* the app of a menu id, or 0 */
{
	int n = id - M_APP0, r = MODULES_Count(false);

	return n < 0 ? 0 : n < r ? MODULES_At(false, n) : MODULES_At(true, n - r);
}
typedef struct {
	const char    *name;
	const uint8_t *items;                /* the menu ids, or 0: the apps */
	uint8_t        n;
	uint8_t        bt;                   /* the apps under BLUETOOTH */
} Section_t;
/* what a section holds, under the first page's rows */
enum { SEC_CHANNEL, SEC_RADIO_PG, SEC_SCAN_PG, SEC_TX_PG, SEC_APPS, SEC_BT, SEC_DISP_PG, SEC_POWER_PG, SEC_SYSTEM, SEC_MAP };
static const Section_t SECTIONS[] = {
	[SEC_CHANNEL]  = { "CHANNEL",  SEC_CH,    sizeof SEC_CH, 0 },
	[SEC_RADIO_PG] = { "RADIO",    SEC_RADIO, sizeof SEC_RADIO, 0 },
	[SEC_SCAN_PG]  = { "SCAN",     SEC_SCAN,  sizeof SEC_SCAN, 0 },
	[SEC_TX_PG]    = { "TRANSMIT", SEC_TX,    sizeof SEC_TX, 0 },
	[SEC_APPS]     = { "APPS",      0, 0, 0 },
	[SEC_BT]       = { "BLUETOOTH", 0, 0, 1 },
	[SEC_DISP_PG]  = { "DISPLAY/SOUND", SEC_DISP, sizeof SEC_DISP, 0 },
	[SEC_POWER_PG] = { "POWER",    SEC_POWER, sizeof SEC_POWER, 0 },
	[SEC_SYSTEM]   = { "SYSTEM",   SEC_SYS,   sizeof SEC_SYS, 0 },      /* the hidden items are at its end */
	[SEC_MAP]      = { "BUTTON MAP", SEC_KEYS, sizeof SEC_KEYS, 0 },   /* a page of SYSTEM's, not on the first one */
};
static const char *const SEC_ABOUT[] = {   /* what each one holds: the first page's value */
	[SEC_CHANNEL]  = "FREQ, TONES, POWER",
	[SEC_RADIO_PG] = "A/B, VIEW, BANKS",
	[SEC_SCAN_PG]  = "SCAN, RANGE, COPY",
	[SEC_TX_PG]    = "TIMEOUT, MIC, VOX",
	[SEC_APPS]     = "APPS, VERSIONS",
	[SEC_BT]       = "WIRELESS LINK",
	[SEC_DISP_PG]  = "SCREEN, LED, BEEPS",
	[SEC_POWER_PG] = "BATTERY, SLEEP",
	[SEC_SYSTEM]   = "NAME, LOCKS, KEYS",
};
#define SEC_COUNT ((int)(sizeof SECTIONS / sizeof SECTIONS[0]))
#define SEC_TOP    SEC_MAP               /* how many are on the first page, before ABOUT */
static int8_t  s_menu_sec = -1;          /* the section open; -1 = the first page */
static bool    s_grid;                   /* ISLAND: its list is shown, before the first page (s_menu_sec is -1) */
static bool    s_grid_from;              /* the section open was in that list: EXIT goes back to it */
static uint8_t s_grid_sel;               /* the chosen row */
static uint8_t s_menu_page_sel;          /* the first page's selected row (SEC_TOP = ABOUT) */
static bool    s_menu_del;               /* an app is about to be deleted: MENU does it (EXIT held on it) */
static const char *s_menu_say;           /* what came of it, until the next key */
static bool    s_menu_rst;               /* BATT RESET asks: MENU does it */
static uint8_t s_menu_num, s_menu_num_len;   /* an item number being typed */

/* ISLAND's UTILITIES (SEC_APPS): the apps in the order of UTIL, without HEARD, which is in the menu itself */
static int  util_app(int r);
static bool util_heard(void) { return gUiStyle == UI_STYLE_ISLAND && MODULES_Find(MOD_HEARD) != 0; }

/* row r of section sec: its menu id */
static uint8_t sec_item(int sec, int r)
{
	const Section_t *t = &SECTIONS[sec];
	if (t->bt && BT_ROW && r-- == 0)
		return SI(29);
	if (sec == SEC_APPS && gUiStyle == UI_STYLE_ISLAND)
		return (uint8_t)(M_APP0 + util_app(r));
	return t->items ? t->items[r] : (uint8_t)(M_APP0 + (t->bt ? MODULES_Count(false) : 0) + r);
}

static int sec_len(int sec)
{
	if (!SECTIONS[sec].items)
		return MODULES_Count(SECTIONS[sec].bt) + (SECTIONS[sec].bt ? BT_ROW : 0) - (sec == SEC_APPS && util_heard());
	return SECTIONS[sec].n - (sec == SEC_SYSTEM && !s_menu_hidden ? HIDDEN_N : 0);
}

static int sec_first_num(int sec)
{
	int n = 1;
	for (int i = 0; i < sec; i++)
		n += sec_len(i);
	return n;
}

static int menu_total(void)
{
	return sec_first_num(SEC_COUNT) - 1;
}

static int sec_row(int sec, int id)              /* the row of item id in sec, or 0 */
{
	for (int r = 0; r < (SECTIONS[sec].items ? SECTIONS[sec].n : sec_len(sec)); r++)
		if (sec_item(sec, r) == id)
			return r;
	return 0;
}


/* an app that can be deleted is selected */
static bool menu_on_app(void)
{
	ModRow_t r;

	return s_menu_sec >= 0 && s_menu_sel >= M_APP0 && menu_app(s_menu_sel) && MODULES_RowOf(menu_app(s_menu_sel), &r);
}

static const char *menu_name(int i)
{
	if (i < M_SET0)
		return MENU_NAMES[i];
	if (i < M_SETEND)
		return SET_ITEMS[i - M_SET0].name;
	if (i >= M_APP0)
		return menu_app(i) ? menu_app(i)->name : "";
	switch (i) {
#if KEYTEST_ENABLE
	case M_KEYTEST: return "KEY TEST";
#endif
	case M_SLEEPNOW: return "SLEEP NOW";
	case M_ABOUT:   return "ABOUT";
	case M_BTNMAP:  return "BUTTON MAP";
	case M_REGION:  return "REGION";
	case M_TXLOCK:  return "TX LOCK";
	case M_PCINST:  return "PC INSTALL";
	case M_BATRST:  return "BATT RESET";
	case M_PRIO:    return "PRIORITY";
	case M_CHZONES: return "CH BANKS";
	case M_FCOPY:   return "FREQ COPY";
	default:        return "";
	}
}

/* BUTTON MAP's choices: KA_IDS, then the apps in the radio as the menu lists them (those with numbers it has room for) */
#define KA_APP_MAX 127u                 /* 39 until 1.0.18 (6 bits); the whole byte is in MODE_REC now */

static void mode_save(void)
{
#if SETTINGS_ENABLE_SAVE
	uint8_t a = (uint8_t)s_vfo_mode[0], b = (uint8_t)s_vfo_mode[1];
	uint8_t r[CHANNEL_SIZE] = { 'M', a, b, (uint8_t)('M' + a + b), (uint8_t)(s_vfo_mode[0] >> 8), (uint8_t)(s_vfo_mode[1] >> 8) }, was[32];
	bool same = true;

	for (unsigned i = 0; i < K_REC; i++)
		r[6u + i] = (uint8_t)(s_key_act[i] + 1u);
	r[6u + K_REC] = 'K';
	r[14] = s_zone[0];
	r[15] = s_zone[1];
	r[16] = 'Z';
	for (unsigned i = 0; i < K_REC; i++)
		r[17u + i] = s_key_sub[i];       /* which of the app's shortcuts */
	r[17u + K_REC] = 'S';
	r[25] = (uint8_t)((s_view_now == VIEW_SINGLE) | (s_scope_kind == SCOPE_BARS ? SCOPE_REC_BARS : 0u) << 1 | s_app_calls << 3
	                  | (s_end_beep ? s_end_beep - 1u : s_eb_sound) << 5   /* bits 5-6: END BEEP's sound */
	                  | (s_rx_lit ? 0u : 0x80u));                          /* bit 7: LIGHT ON RX off */
	r[26] = 'V';
	r[27] = s_skip_time;
	r[28] = 'T';
	r[29] = (uint8_t)s_prio;             /* -1 OFF: FFFF */
	r[30] = (uint8_t)((uint16_t)s_prio >> 8);
	r[31] = (uint8_t)(0xA0u | s_reply | (s_end_beep != 0) << 2 | !gRadioToneLook << 3);
	EXTFLASH_Read(MODE_REC, was, sizeof was);
	for (unsigned i = 0; i < sizeof was; i++)
		same = same && was[i] == r[i];
	if (gAppsFlashOk && !same)
		(void)STORE_Put(MODE_REC, r);
	{
		uint8_t h[CHANNEL_SIZE] = { 'L', (uint8_t)(s_key_act[K_LAMPHOLD] + 1u), s_key_sub[K_LAMPHOLD], 0,
		                            'V', s_view_now, (uint8_t)~s_view_now, 'b', gTextSharp, 'X' };

		h[3] = (uint8_t)~(h[1] + h[2]);
		EXTFLASH_Read(OWN_REC, was, sizeof was);
		same = true;
		for (unsigned i = 0; i < sizeof was; i++)
			same = same && was[i] == h[i];
		if (gAppsFlashOk && !same && !STORE_Put(OWN_REC, h))
			s_view_kept = true;
	}
#endif
}

/* a key's action in the settings' 6 bits: + 1, or 0 (the default) when it doesn't fit; the whole byte is in MODE_REC */
static unsigned key6(uint8_t a) { return a + 1u <= 63u ? a + 1u : 0u; }

/* BUTTON MAP's keys from the record, over the 6 bits of the settings (an app over id 39). c: the 6-bit codes the settings
 * have; a key whose code isn't what the record would have written was changed since by an older system: that one wins. */
static void keys_load(const uint8_t c[])
{
	uint8_t k[K_REC + 1u];

	if (!gAppsFlashOk)
		return;
	EXTFLASH_Read(OWN_REC + 7u, k, 3);
	gTextSharp = k[0] == 'b' && k[2] == 'X' && k[1] == 1u;   /* 'B' (1.19 to 1.22, 0 SHARP) or none: SMOOTH */
	EXTFLASH_Read(OWN_REC, k, 7);
	s_view_kept = k[4] == 'V' && k[5] < VIEW_COUNT && k[6] == (uint8_t)~k[5];
	if (s_view_kept)
		s_view_now = k[5];
	if (k[0] == 'L' && k[1] && k[1] - 1u <= KA_APP0 + KA_APP_MAX && k[2] <= 4u && k[3] == (uint8_t)~(k[1] + k[2])) {
		s_key_act[K_LAMPHOLD] = (uint8_t)(k[1] - 1u);
		s_key_sub[K_LAMPHOLD] = k[2];
	}
	EXTFLASH_Read(MODE_REC + 6u, k, sizeof k);
	if (k[K_REC] != 'K')
		return;
	for (unsigned i = 0; i < K_REC; i++)
		if (k[i] && k[i] != 0xFFu && k[i] - 1u <= KA_APP0 + KA_APP_MAX && key6((uint8_t)(k[i] - 1u)) == c[i])
			s_key_act[i] = (uint8_t)(k[i] - 1u);
	{
		uint8_t sub[K_REC + 1u];

		EXTFLASH_Read(MODE_REC + 17u, sub, sizeof sub);
		if (sub[K_REC] == 'S')
			for (unsigned i = 0; i < K_REC; i++)
				if (sub[i] <= 4u && k[i] && s_key_act[i] == (uint8_t)(k[i] - 1u))
					s_key_sub[i] = sub[i];
	}
}
/* V/M HOLD on a radio that was saved with the default before: every save writes all the keys, so it stands there though nobody chose
 * it. Once: the save after it leaves a mark, and CH TO VFO chosen from then on stays. A record that has BANKS already while the
 * settings still say CH TO VFO is a save cut short between the two. */
static void vm_moves(void)
{
	uint8_t mark, kept;

	if (s_key_act[K_VM] != KA_TOVFO || !gAppsFlashOk)
		return;
	EXTFLASH_Read(OWN_REC + 7u, &mark, 1);
	EXTFLASH_Read(MODE_REC + 6u + K_VM, &kept, 1);
	if (mark != 'B' || kept == VM_HOLD + 1u) {
		s_key_act[K_VM] = VM_HOLD;
		s_key_sub[K_VM] = 0;
	}
}

/* The apps' part of the choices: each app, then its shortcuts. Walks to position want (-1: none), or to the choice
 * (action, sub) when action is not 0. Returns the position found, or -1 - how many there are. */
static int ka_walk(int want, uint8_t action, uint8_t sub, uint8_t *act_out, uint8_t *sub_out, char *label)
{
	const AppDef_t *a;
	int at = 0;

	for (int i = 0; (a = menu_app(M_APP0 + i)) != 0; i++) {
		char names[20];
		uint8_t id = MODULES_Id(a);
		unsigned count;

		if (id > KA_APP_MAX)
			continue;
		count = MODULES_Shortcuts(id, names);
		for (unsigned k = 0, p = 0; k <= count; k++, at++) {
			if (at == want || (action && action == KA_APP0 + id && sub == k)) {
				if (act_out)
					*act_out = (uint8_t)(KA_APP0 + id);
				if (sub_out)
					*sub_out = (uint8_t)k;
				if (label) {                     /* "APP", or "APP NAME" */
					unsigned n = 0;

					for (; a->name[n] && n < 12u; n++)
						label[n] = a->name[n];
					if (k) {
						label[n++] = ' ';
						for (unsigned q = p; q < sizeof names && names[q] && n < 25u; q++)
							label[n++] = names[q];
					}
					label[n] = 0;
				}
				return at;
			}
			if (k)                               /* past the name just passed */
				while (p < sizeof names - 1u && names[p++])
					;
		}
	}
	return -1 - at;
}

static int ka_apps(void) { return -1 - ka_walk(-1, 0, 0, 0, 0, 0); }

static int set_count(const SetItem_t *it)
{
	return it->style == SET_KEYS ? KA_N + ka_apps() : it->count;
}


static const char *set_label(const SetItem_t *it, uint8_t v, char *b)
{
	char *p;

	if (it->style == SET_KEYS && v >= KA_N) {
		static char label[26];

		return ka_walk(v - KA_N, 0, 0, 0, 0, label) >= 0 ? label : "";
	}
	if (it->style == SET_CHOICES || it->style == SET_KEYS)
		return it->list[v];
	if (it->style == SET_NUMBER_OFF && !v)
		return "OFF";
	if (it->style == SET_SIGNED) {
		int n = (int)v - (int)it->add;

		p = b;
		if (n)
			*p++ = n < 0 ? '-' : '+';
		p = put_num(p, (unsigned)(n < 0 ? -n : n));
		*p = 0;                          /* put_num does not end the text */
		return b;
	}
	p = put_num(b, (unsigned)(it->add + it->mul * v));
	copy_text(p, it->unit, 4);
	return b;
}

static int set_index(const SetItem_t *it)        /* -1: an app that is not in the radio (now) */
{
	if (it->style == SET_KEYS) {
		uint8_t sub = s_key_sub[it->var - s_key_act];
		int i = KA_N;

		while (--i >= 0 && KA_IDS[i] != *it->var)
			;
		if (i >= 0 || *it->var < KA_APP0)
			return i;
		i = ka_walk(-1, *it->var, sub, 0, 0, 0);
		if (i < 0 && sub)                    /* the app is there, that shortcut of it no more */
			i = ka_walk(-1, *it->var, 0, 0, 0, 0);
		return i < 0 ? -1 : KA_N + i;
	}
	return *it->var < it->count ? *it->var : 0;
}

static void set_to(const SetItem_t *it, int i)
{
	if (it->style == SET_KEYS) {
		uint8_t act = KA_NONE, sub = 0;

		if (i < KA_N)
			act = KA_IDS[i];
		else
			(void)ka_walk(i - KA_N, 0, 0, &act, &sub, 0);
		*it->var = act;
		s_key_sub[it->var - s_key_act] = sub;
		return;
	}
	*it->var = (uint8_t)i;
}

static const char *set_value(const SetItem_t *it, char *b)
{
	int i = set_index(it);
	return i < 0 ? "NO SUCH APP" : set_label(it, (uint8_t)i, b);
}

static void bt_switch(void);

static void set_changed(const SetItem_t *it)
{
	if (it->var == &gStock.raw[0x3A])
		VOX_Reset();
	if (it->var == &s_bt_on)
		bt_switch();
	if (it->var == &gTextSharp)
		s_redraw = true;                 /* every letter on the screen */
	if (it->style == SET_KEYS)
		RADIO_Monitor(false);            /* a monitor left on by the old action ends */
}

/* Repeater shift: the TX frequency follows the RX one at a fixed offset. s_offset keeps the offset while the shift
 * is off, so turning it back on finds it again. */
static uint32_t s_offset;                /* 10 Hz */
static int      s_ch_pick = -1;          /* SAVE CH: the slot being chosen, 0-based */
static bool     s_ch_typed;              /* a digit was typed in SAVE CH or OFFSET since the row was opened */

static int vfo_shift(void)
{
	if (gVfo.rx_only || !gVfo.tx_freq || gVfo.tx_freq == gVfo.freq)
		return 0;
	return gVfo.tx_freq > gVfo.freq ? 1 : -1;
}

static uint32_t vfo_offset(void)
{
	int sh = vfo_shift();
	return sh > 0 ? gVfo.tx_freq - gVfo.freq : sh < 0 ? gVfo.freq - gVfo.tx_freq : s_offset;
}

static void shift_set(int dir)
{
	if (!s_offset)
		s_offset = gVfo.freq < 30000000u ? 60000u : 500000u;    /* 600 kHz on 2 m, 5 MHz on 70 cm */
	gVfo.rx_only = false;
	if (dir > 0)
		gVfo.tx_freq = gVfo.freq + s_offset;
	else if (dir < 0 && gVfo.freq > s_offset)
		gVfo.tx_freq = gVfo.freq - s_offset;
	else
		gVfo.tx_freq = 0;
}

/* a new RX frequency keeps the shift */
static void vfo_retune(uint32_t f)
{
	int sh = vfo_shift();

	s_offset = vfo_offset();
	gVfo.freq = f;
	if (sh)
		shift_set(sh);
}

/* CH NAME editing: the name padded to 12, the cursor, and the characters UP/DOWN step through */
static char    s_name_buf[13];
static int8_t  s_name_cur;
static TextEntry_t s_name_te;            /* the channel name being typed (ui/textentry.h) */
/* FREQUENCY typed in the menu: kHz digits so far */
static uint32_t s_freq_khz;
static uint8_t  s_freq_n;

static bool scan_range(uint32_t *lo, uint32_t *hi);
static void scan_range_set(bool low, uint32_t mhz);


static const char *const L_MOD[] = { "AUTO", "FM", "AM", "USB" };
static const char *const L_TSAVE[] = { "RX+TX", "RX", "TX" };
static const char *const L_SCANMODE[] = { "TIME", "CARRIER", "SEARCH" };
static const char *const L_AB[] = { "A", "B" };
static const char *const L_MEM[] = { "VFO", "CHANNELS" };
static const char *const L_BW[] = { "WIDE", "NARROW", "WFM" };   /* WFM: shown in the broadcast band only (bw_count); "BROADCAST" until the personal build of 2026-12-19 */
static const char *const L_SHIFT[] = { "OFF", "+", "-" };
/* OFF: no transmitting on this channel or VFO (Sean: a per-channel TX inhibit); kept as stock's receive-only channel, TX
 * frequency FF FF FF FF, which CHIRP shows as duplex "off". The same as SHIFT's RX ONLY. */
static const char *const L_POWER[] = { "HIGH", "LOW", "OFF" };
static int power_index(void) { return gVfo.rx_only ? 2 : gVfo.power == POWER_LOW; }
static uint8_t tsave_index(void) { return gStock.raw[0x2B] <= 2 ? gStock.raw[0x2B] : 0; }
static uint8_t scanmode_index(void) { return gStock.raw[SET_SCAN_MODE] <= 2 ? gStock.raw[SET_SCAN_MODE] : 1; }
static uint8_t bw_index(void) { return bc_mode(&gVfo) ? 2 : gVfo.narrow ? 1 : 0; }
/* WIDE, NARROW, and BROADCAST where the FM receiver reaches (64-108 MHz) */
static uint8_t bw_count(void) { return APP_FM_ENABLE && gVfo.freq >= BCAST_MIN && gVfo.freq <= BCAST_MAX ? 3 : 2; }

static bool naming(void) { return s_menu_edit && (s_menu_sel == M_CHNAME || s_menu_sel == M_NAME); }

static const char *menu_value(int i, char *b)
{
	if (i >= M_SET0 && i < M_SETEND)
		return set_value(&SET_ITEMS[i - M_SET0], b);
	if (i >= M_APP0)
		return menu_app(i) ? "OPEN" : "";
	switch (i) {
	case M_AB:      return L_AB[s_active ? 1 : 0];
	case M_DW:      return L_VIEW[s_view_now];
	case M_MEM:     return L_MEM[s_mr ? 1 : 0];
	case M_SCAN:    return "START";
	case M_SCANLO: case M_SCANHI: {
		uint32_t lo, hi;
		if (!scan_range(&lo, &hi))
			return "ALL";
		copy_text(put_num(b, (unsigned)((i == M_SCANLO ? lo : hi) / 100000u)), " MHZ", 5);
		return b;
	}
	case M_TSCAN: case M_FCOPY: return "START";
	case M_TSCANSAVE: return L_TSAVE[tsave_index()];
	case M_SCANMODE: return L_SCANMODE[scanmode_index()];
	case M_SQL:     return UI_FormatDec(b, gVfo.squelch, 1);
	case M_VOL:     return UI_FormatDec(b, gVfo.volume, 2);
	case M_STEP:    return fmt_step(b, RADIO_Step());
	case M_BW:      return L_BW[bw_index()];
	case M_MOD:     return mode_name(s_mode[s_active]) ? mode_name(s_mode[s_active]) : L_MOD[gVfo.mod];
	case M_RXTONE:  return TONE_Format(b, gVfo.rx_tone);
	case M_TXTONE:  return TONE_Format(b, gVfo.tx_tone);
	case M_SHIFT:   return gVfo.rx_only ? "RX ONLY" : vfo_shift() > 0 ? "+" : vfo_shift() < 0 ? "-" : "OFF";
	case M_OFFSET: {                     /* MHz.kHz */
		uint32_t o = vfo_offset();
		char *p = put_num(b, (unsigned)(o / 100000u));
		o = (o / 100u) % 1000u;
		*p++ = '.';
		*p++ = (char)('0' + o / 100u);
		*p++ = (char)('0' + o / 10u % 10u);
		*p++ = (char)('0' + o % 10u);
		*p = 0;
		return b;
	}
	case M_POWER:   return L_POWER[power_index()];
#if SETTINGS_ENABLE_SAVE
	case M_CHSAVE: {
		Channel_t c;
		int n = s_menu_edit ? s_ch_pick : (s_mr ? s_ch : -1);
		char *p;
		if (n < 0)
			return s_xf_ok ? "PICK" : "NO FLASH";
		p = put_num(b, (unsigned)n + 1u);
		if (s_menu_edit)
			copy_text(p, CHANNEL_Load((uint16_t)n, &c) ? " USED" : " NEW", 6);
		else
			*p = 0;
		return b;
	}
	case M_CHDEL: {
		char *p;
		if (!s_mr || s_ch < 0)
			return "-";
		p = put_num(b, (unsigned)s_ch + 1u);
		if (s_menu_edit)
			copy_text(p, " SURE?", 7);
		else
			*p = 0;
		return b;
	}
	case M_SCANADD: {
		Channel_t c;
		if (!s_mr || s_ch < 0 || !CHANNEL_Load((uint16_t)s_ch, &c))
			return "-";
		return c.scan ? "ON" : "OFF";
	}
#else
	case M_CHSAVE: case M_CHDEL: case M_SCANADD: return "NO SAVE";
#endif
	case M_SLEEPNOW: case M_BTNMAP: return "PRESS MENU";
	case M_CHZONES: {                    /* "IN 2 OF 5"; while choosing, the zone and whether the channel is in it */
		unsigned in = 0;
		if (!s_zones)
			return "NO BANKS";
		if (!s_mr || s_ch < 0)
			return "VFO: None";
		if (s_menu_edit) {
			char *q;
			ZONES_Name(s_zpick < s_zones ? s_zpick : 0u, b);
			for (q = b; *q; q++)
				;
			copy_text(q, ZONES_Has(s_zpick, (unsigned)s_ch) ? " IN" : " OUT", 5);
			return b;
		}
		for (unsigned z = 0; z < s_zones; z++)
			in += ZONES_Has(z, (unsigned)s_ch);
		if (!in)
			return "IN NONE";
		{
			char *q;
			copy_text(b, "IN ", 4);
			q = put_num(b + 3, in);
			copy_text(q, " OF ", 5);
			*put_num(q + 4, s_zones) = 0;
		}
		return b;
	}
	case M_NAME:
		return s_menu_edit ? s_name_buf : gRadioName;
	case M_PRIO: {                       /* "OFF", or the channel's number and name: "005 TOWER" */
		Channel_t c;
		char t[8], *q = b;
		const char *d;
		if (s_prio < 0)
			return "OFF";
		d = UI_FormatDec(t, (uint32_t)s_prio + 1u, 3);
		while (*d)
			*q++ = *d++;
		*q = 0;
		if (CHANNEL_Load((uint16_t)s_prio, &c) && c.name[0]) {
			*q++ = ' ';
			copy_text(q, c.name, 9);
		}
		return b;
	}
	case M_ZONE:
		if (!s_zones)
			return "NO BANKS";
		if (!s_mr)
			return "VFO: None";
		if (!zone_of(s_active))
			return "ALL";
		ZONES_Name(zone_of(s_active) - 1u, b);
		return b;
	case M_CHNAME:
		if (s_menu_edit)
			return s_name_buf;
		if (!s_mr || s_ch < 0)
			return "VFO: None";
		return s_ch_name[0] ? s_ch_name : "NO NAME";
	case M_FREQ:
		if (s_menu_edit && s_freq_n) {       /* "145.5__" while typing */
			uint32_t v = s_freq_khz;
			for (int k = 0; k < 7; k++)
				b[k] = k == 3 ? '.' : '_';
			b[7] = 0;
			for (int k = s_freq_n - 1; k >= 0; k--) {   /* the digits typed, from the last one back */
				b[k < 3 ? k : k + 1] = (char)('0' + v % 10u);
				v /= 10u;
			}
			return b;
		}
		return UI_FormatFreq(b, gVfo.freq);
	case M_ABOUT:   return VERSION_Show();
	case M_REGION:  return TXLOCK_RegionName(TXLOCK_Region());
	case M_TXLOCK:  return TXLOCK_ModeName(TXLOCK_Mode(), TXLOCK_Region());
	case M_PCINST:  return gUpdAuto >= 2u ? "APPS+SYS" : gUpdAuto ? "APPS" : "ASK";
	case M_BATRST: {                     /* the voltage that reads 100 % now: "FULL 8.2V" */
		uint8_t t = (uint8_t)((uint32_t)BATTERY_Full() * 435u / 1000u);

		copy_text(b, "FULL 0.0V", 10);
		b[5] = (char)('0' + t / 10u);
		b[7] = (char)('0' + t % 10u);
		return b;
	}
	default:        return "";
	}
}

static void channel_show(int n);

#if SETTINGS_ENABLE_SAVE
/* the working VFO as a channel record (the name kept when the slot had one) */
static int channel_write(int n)
{
	Channel_t c, old;
	bool had = CHANNEL_Load((uint16_t)n, &old);

	if (gVfo.freq > FREQ_SAVED_MAX || (!gVfo.rx_only && gVfo.tx_freq > FREQ_SAVED_MAX))
		return -1;
	for (int i = 0; i < 13; i++)
		c.name[i] = had ? old.name[i] : 0;
	c.rx = gVfo.freq;
	c.tx = gVfo.rx_only ? 0 : gVfo.tx_freq ? gVfo.tx_freq : gVfo.freq;
	c.rx_tone = gVfo.rx_tone;
	c.tx_tone = gVfo.tx_tone;
	c.low_power = gVfo.power == POWER_LOW;
	c.narrow = gVfo.narrow;
	c.scan = had ? old.scan : true;
	c.ptt_id = gVfo.ptt_id;
	c.has_ext = true;                    /* the channel's own modulation, mode, step and squelch */
	c.mode = (uint8_t)s_mode[s_active];
	c.mode_idx = (uint8_t)(s_mode[s_active] >> 8);
	c.mod = (uint8_t)gVfo.mod;
	c.step = gVfo.step;
	c.squelch = gVfo.squelch;
	c.no_wfm = !gVfo.wfm && c.rx >= BCAST_AUTO_MIN && c.rx <= BCAST_MAX;
	return CHANNEL_Save((uint16_t)n, &c);
}

/* In channel mode, squelch, step and modulation changed: into the channel shown, right away, so they are that channel's and
 * not the side's (a channel saved before 1.0.14, or by CHIRP, gets them the first time). Sean, 2026-12-03: "squelch is
 * following the vfo and not the channel". */
static void channel_keep_as(bool power, bool width)
{
#if SETTINGS_ENABLE_SAVE
	Channel_t c;

	if (!s_mr || s_ch < 0)
		return;
	if (s_keep_n != s_ch)
		keep_write();                    /* another one still waits */
	if (!CHANNEL_Load((uint16_t)s_ch, &c))
		return;
	if (power) {                         /* POWER: HIGH, LOW or OFF (receive only: tx 0; back on, it transmits on rx) */
		c.low_power = gVfo.power == POWER_LOW;
		if (gVfo.rx_only)
			c.tx = 0;
		else if (!c.tx)
			c.tx = gVfo.tx_freq ? gVfo.tx_freq : gVfo.freq;
	}
	if (width) {                         /* W, N or WFM (personal build, 2026-12-18): the channel's own */
		c.narrow = gVfo.narrow;
		c.no_wfm = !gVfo.wfm && c.rx >= BCAST_AUTO_MIN && c.rx <= BCAST_MAX;
	}
	c.has_ext = true;
	c.mode = (uint8_t)s_mode[s_active];
	c.mode_idx = (uint8_t)(s_mode[s_active] >> 8);
	c.mod = (uint8_t)gVfo.mod;
	c.step = gVfo.step;
	c.squelch = gVfo.squelch;
	s_keep = c;
	s_keep_n = s_ch;
	s_keep_ms = KEEP_MS;
	if (power || width)
		keep_write();
#else
	(void)power;
	(void)width;
#endif
}

static void channel_keep(void) { channel_keep_as(false, false); }

/* a name typed: the channel's or the radio's. 0: kept */
static const char *put_name(int id, const char *v)
{
	Channel_t c;
	int n = 0;

	for (; v[n]; n++)
		if (n >= 12 || v[n] < 32 || v[n] > 126)
			return "12 letters at most";
	while (n && v[n - 1] == ' ')
		n--;
	if (id == M_NAME)
		return NAME_Set(v) ? "the flash did not take it" : 0;
	if (!CHANNEL_Load((uint16_t)s_ch, &c))
		return "no channel there";
	for (int j = 0; j < 13; j++)
		s_ch_name[j] = c.name[j] = j < n ? v[j] : 0;
	return CHANNEL_Save((uint16_t)s_ch, &c) ? "the flash did not take it" : 0;
}

static int first_free_channel(void)
{
	Channel_t c;
	for (int n = 0; n < (int)CHANNEL_COUNT; n++)
		if (!CHANNEL_Load((uint16_t)n, &c))
			return n;
	return 0;
}
#endif

/* MENU, SCAN, ZONE after it has chosen z (0 is all channels): the selected side, and its channel when that
 * channel is not in the zone. */
static void zone_apply(unsigned z)
{
	s_zone[s_active] = (uint8_t)z;
	if (z && !ZONES_Has(z - 1u, (unsigned)s_ch))
		channel_show(ZONES_Next(z - 1u, s_ch, +1));
	if (s_mr && SCAN_Active()) scan_map();
}

/* One step of a menu row. Only a row the receiver is set up with ends in RADIO_Apply, which starts the receiver
 * again and so cuts a station being heard (VIEW did, at each one; the tuning step, the transmit tone, shift,
 * offset and power, the scan settings, HOME and PRIORITY CH too). The rest return. */
static void menu_change(int i, int dir)
{
	if (i >= M_SET0 && i < M_SETEND) {
		const SetItem_t *it = &SET_ITEMS[i - M_SET0];
		int n = set_count(it), at = set_index(it);
		set_to(it, ((at < 0 ? 0 : at) + n + (dir ? dir : 1)) % n);
		set_changed(it);
		return;
	}
	switch (i) {
	case M_CHZONES:                      /* while choosing: the next zone */
		if (s_zones)
			s_zpick = (uint8_t)((s_zpick + s_zones + (dir < 0 ? -1 : 1)) % s_zones);
		return;
	case M_PRIO: {                       /* the next filled channel, then OFF */
		int n;
		if (!s_xf_ok) {
			RADIO_Beep(400, 120);
			return;
		}
		n = dir < 0 ? (s_prio < 0 ? CHANNEL_Next(0, -1) : s_prio == CHANNEL_Next(-1, +1) ? -1 : CHANNEL_Next(s_prio, -1))
		    : (s_prio < 0 ? CHANNEL_Next(-1, +1) : CHANNEL_Next(s_prio, +1) <= s_prio ? -1 : CHANNEL_Next(s_prio, +1));
		dw_end();                        /* a look at the old one ends */
		s_prio = (int16_t)n;
		return;
	}
	case M_ZONE: {                       /* the next zone that has a channel, and all of them */
		unsigned z = zone_of(s_active);
		if (!s_zones || !s_mr) {
			RADIO_Beep(400, 120);
			return;
		}
		do
			z = (z + s_zones + 1u + (dir < 0 ? -1 : 1)) % (s_zones + 1u);
		while (z && ZONES_Next(z - 1u, -1, +1) < 0);
		zone_apply(z);                   /* tunes if the channel changes */
		return;
	}
	case M_NAME: case M_CHNAME:          /* the last character, through what a name may have (ui/textentry.c) */
		TEXT_Key(&s_name_te, dir > 0 ? KEY_UP : KEY_DOWN, SYSTEM_Ms());
		s_name_cur = (int8_t)(s_name_te.len < 12 ? s_name_te.len : 11);
		return;
	case M_FREQ: {                       /* one step, on the step grid */
		uint32_t f = RADIO_NextFreq(gVfo.freq, dir);
		s_freq_n = 0;
		if (f >= FREQ_MIN && f <= FREQ_MAX)
			vfo_retune(f);
		break;
	}
	case M_REGION:                       /* fixed by the build: no change */
		if (TXLOCK_RegionFixed())
			RADIO_Beep(400, 120);
		else
			TXLOCK_Set(TXLOCK_Mode(), (Region_t)((TXLOCK_Region() + REGION_COUNT + dir) % REGION_COUNT));
		return;
	case M_TXLOCK: {                     /* the next mode this build and region have */
		int m = TXLOCK_Mode();
		do
			m = (m + TXL_COUNT + (dir ? dir : 1)) % TXL_COUNT;
		while (!TXLOCK_Available((TxLock_t)m, TXLOCK_Region()));
		TXLOCK_Set((TxLock_t)m, TXLOCK_Region());
		return;
	}
	case M_PCINST:
		if (KEYBOARD_Poll() == KEY_INVALID)      /* a key pressed over the link does not count */
			RADIO_Beep(400, 120);
		else
			gUpdAuto = (uint8_t)((gUpdAuto + (dir < 0 ? 2u : 1u)) % 3u);
		return;
	case M_MEM: {
		if (!s_mr) {
			s_vfo_keep[s_active] = gVfo;
			s_vfo_kept[s_active] = true;
		} else
			s_ch_last[s_active] = (int16_t)s_ch;
		s_mr = s_xf_ok && !s_mr;
		if (s_mr) {
			int c = s_ch >= 0 ? s_ch : s_ch_last[s_active];
			channel_show(CHANNEL_Next(c < 0 ? -1 : c - 1, +1));
		}
		else if (s_vfo_kept[s_active]) {     /* where the VFO was, not the channel's frequency */
			uint8_t volume = gVfo.volume;
			gVfo = s_vfo_keep[s_active];
			gVfo.volume = volume;
			s_mode[s_active] = s_vfo_mode[s_active];
			s_ch = -1;
			s_ch_name[0] = 0;
		} else {
			gVfo.tx_freq = 0;
			gVfo.rx_only = false;
		}
		break;
	}
	case M_AB:
		/* one side shown: A is always the side shown; A/B brings the other side's channel onto it (sides_exchange).
		 * B shown (a radio saved that way, or a PTT-B transmission): A again, which holds the other channel */
		if (s_view_now != VIEW_SPLIT && s_active == 0u)   /* SINGLE VFO and SCOPE VIEW */
			sides_exchange();
		else
			side_switch();
		return;
	case M_DW: {
		s_view_now = (uint8_t)((s_view_now + VIEW_COUNT + (unsigned)(dir ? dir : 1)) % VIEW_COUNT);
		if (s_view_now != VIEW_SPLIT && s_active)   /* one side shown: it becomes A, as PTT-A sends on it */
			sides_exchange();
		mode_save();
		s_redraw = true;
		return;                              /* the receiver stays as it is: a station is heard through it */
	}
	case M_TSCANSAVE:
		gStock.raw[0x2B] = (uint8_t)((tsave_index() + 3 + dir) % 3);
		return;
	case M_SCANLO: case M_SCANHI: {      /* 1 MHz a step; past either end of the receiver: the whole range */
		uint32_t lo, hi;
		bool on = scan_range(&lo, &hi);
		uint32_t mhz = (i == M_SCANLO ? (on ? lo : FREQ_MIN) : (on ? hi : FREQ_GAP_LO)) / 100000u;
		scan_range_set(i == M_SCANLO, mhz + (uint32_t)dir);
		return;
	}
	case M_SCANMODE:
		gStock.raw[SET_SCAN_MODE] = (uint8_t)((scanmode_index() + 3 + dir) % 3);
		return;
	case M_SQL:   gVfo.squelch = (uint8_t)((gVfo.squelch + 10 + dir) % 10); channel_keep(); break;
	case M_VOL:   gVfo.volume = (uint8_t)((gVfo.volume + 16 + dir) % 16); break;
	case M_STEP:  gVfo.step = (uint8_t)((gVfo.step + RADIO_StepCount + dir) % RADIO_StepCount); channel_keep(); return;
	case M_BW: {
		int n = bw_count();
		int i = bw_index();
		i = (i + n + dir) % n;
		gVfo.wfm = i == 2;
		if (i < 2)
			gVfo.narrow = i == 1;
		channel_keep_as(false, true);    /* on a channel: its own from now on */
		break;
	}
	case M_MOD: {                        /* AUTO, FM, AM, USB, then the modes of apps */
		int n = 4 + mode_count(), k = mode_index(s_mode[s_active]);
		uint16_t m;
		k = ((k >= 0 ? 4 + k : (int)gVfo.mod) + n + dir) % n;
		if (k < 4) {
			gVfo.mod = (Modulation_t)k;
			s_mode[s_active] = 0;
		} else if ((m = mode_at(k - 4, 0)) != 0) {
			gVfo.mod = MOD_FM;
			s_mode[s_active] = m;
		}
		if (!s_mr) {
			s_vfo_mode[s_active] = s_mode[s_active];
			mode_save();
		} else
			channel_keep();
		break;
	}
	case M_RXTONE: gVfo.rx_tone = TONE_Step(gVfo.rx_tone, dir); break;
	case M_TXTONE: gVfo.tx_tone = TONE_Step(gVfo.tx_tone, dir); return;
	case M_SHIFT: {                      /* OFF, +, - */
		int sh = vfo_shift();
		int next = dir > 0 ? (sh == 0 ? 1 : sh == 1 ? -1 : 0) : (sh == 0 ? -1 : sh == -1 ? 1 : 0);
		s_offset = vfo_offset();
		gVfo.rx_only = false;
		if (next)
			shift_set(next);
		else
			gVfo.tx_freq = 0;
		return;
	}
	case M_OFFSET: {                     /* 100 kHz a step */
		int sh = vfo_shift();
		s_offset = vfo_offset();
		if (dir > 0 && s_offset < 10000000u - 10000u)
			s_offset += 10000u;
		else if (dir < 0)
			s_offset = s_offset > 10000u ? s_offset - 10000u : 0;
		if (sh)
			shift_set(sh);
		return;
	}
	case M_POWER:
		if (!dir)                        /* the POWER key: HIGH / LOW only */
			gVfo.power = gVfo.power == POWER_LOW ? POWER_HIGH : POWER_LOW;
		else {
			int k = (power_index() + (dir < 0 ? 2 : 1)) % 3;
			gVfo.rx_only = k == 2;
			if (k < 2)
				gVfo.power = k ? POWER_LOW : POWER_HIGH;
		}
		channel_keep_as(true, false);    /* the channel's own (Sean, 2026-12-03: OFF was gone after leaving it) */
		return;
#if SETTINGS_ENABLE_SAVE
	case M_CHSAVE:
		if (s_ch_pick < 0)
			s_ch_pick = 0;
		s_ch_pick = (s_ch_pick + (int)CHANNEL_COUNT + dir) % (int)CHANNEL_COUNT;
		return;
#endif
	default: break;
	}
	RADIO_Apply();
}

#define ROW_TEXT 14                      /* the text at the right of a menu row, with its end */

/* A setting's value at the right of its row (2026-12-18), as it is when not being changed: the value under the rule
 * has the one being changed. Nothing for an item that is an action, and a frequency without its last zeros. */
static const char *row_value(int id, char *b)
{
	uint8_t edit = s_menu_edit;
	const char *v;
	char *e;

	switch (id) {
	case M_SCAN: case M_TSCAN: case M_FCOPY: case M_CHSAVE: case M_CHDEL: case M_SLEEPNOW: case M_BTNMAP:
	case M_TASKS: case M_ABOUT:
#if KEYTEST_ENABLE
	case M_KEYTEST:
#endif
		return 0;
	default: break;
	}
	if (id == M_FREQ && !(edit && s_menu_sel == M_FREQ)) {   /* " 14.25000" as "14.250" */
		v = UI_FormatFreq(b, gVfo.freq);
		while (*v == ' ')
			v++;
		for (e = (char *)v; *e; e++)
			;
		while (e[-1] == '0' && e[-4] != '.')   /* three decimals at least */
			*--e = 0;
		return v;
	}
	if (id == s_menu_sel && edit)
		return 0;                        /* being changed: under the rule only */
	if (id == M_DW) {
		static const char *const SHORT[VIEW_COUNT] = { "SCOPE", "SINGLE", "SPLIT" };
		return SHORT[s_view_now];
	}
	s_menu_edit = 0;                     /* its value as it is, not one being chosen */
	v = menu_value(id, b);
	s_menu_edit = edit;
	/* A text that is not in this row's own buffer goes into it. Some are in one place for every row: an app's name
	 * and shortcut in BUTTON MAP (set_label), a mode's name (mode_name). The rows are drawn after all of them are
	 * filled, so every key with an app on it showed the app of the row filled last, and which one that was changed
	 * as the selection moved (2026-12-21). One too long for the buffer is left out, as before: that many letters
	 * fit beside no name, and a part of one could be read as the whole (ui/screen_menu.c). */
	if ((uintptr_t)v - (uintptr_t)b >= ROW_TEXT) {
		unsigned n = 0;

		while (n < ROW_TEXT && v[n])
			n++;
		if (n == ROW_TEXT)
			return 0;
		copy_text(b, v, ROW_TEXT);
		v = b;
	}
	return *v ? v : 0;
}

/* ---- the ISLAND style's menu (ui/island.h): a list of the sections used most, HEARD, the settings (the
 * menu's first page, which leaves out the sections that are in this list) and UTILITIES, the apps. */
enum { G_APP, G_SEC, G_SETTINGS, G_NONE };   /* what a row opens; at: the app, the section */
typedef struct { uint8_t kind, at, icon, color; const char *name; } GridItem_t;

/* one of words ("SDR|SPECTRUM") is in s */
static bool name_has(const char *s, const char *words)
{
	for (; *s; s++)
		for (const char *w = words; ; w++) {
			unsigned i = 0;
			while (w[i] && w[i] != '|' && s[i] == w[i])
				i++;
			w += i;
			if (!*w || *w == '|')
				return true;
			while (*w && *w != '|')
				w++;
			if (!*w)
				break;
		}
	return false;
}

static const GridItem_t TOP[] = {        /* the colors are ui/island.c's, by number */
	{ G_SEC, SEC_CHANNEL, ISL_S_CHANNEL, 1, "Channel" },
	{ G_APP, 0, ISL_S_HEARD, 2, "Heard" },
	{ G_SEC, SEC_RADIO_PG, ISL_S_RADIO, 0, "Radio" },
	{ G_SEC, SEC_APPS, ISL_S_APPS, 3, "Utilities" },
	{ G_SETTINGS, 0, ISL_S_SYSTEM, 6, "Settings" },
	{ G_SEC, SEC_SCAN_PG, ISL_S_SCAN, 6, "Scan" },
	{ G_SEC, SEC_BT, ISL_S_BT, 0, "BT link" },
};
#define TOP_N (sizeof TOP / sizeof TOP[0])

static unsigned grid_count(void) { return TOP_N - !util_heard(); }

static GridItem_t grid_item(unsigned i)
{
	GridItem_t g = { G_NONE, 0, 0, 0, 0 };

	i += i && !util_heard();             /* no HEARD in this radio: its row is left out */
	if (i < TOP_N)
		g = TOP[i];
	if (g.kind == G_APP)
		while (MODULES_At(false, g.at) != MODULES_Find(MOD_HEARD))
			g.at++;
	return g;
}

/* UTILITIES' rows in their order: the apps with one of these words in their name, by the first row that has one. The
 * other apps come after them, with four squares. */
static const struct { const char *words; uint8_t icon, color; } UTIL[] = {
	{ "FM RADIO", ISL_S_FM, 7 },
	{ "WEATHER|WX ", ISL_S_WEATHER, 4 },  /* WX ALERT took WEATHER's place in Bandit 1.25 */
	{ "BANK|ZONE", ISL_S_ZONES, 1 },         /* BANKS was ZONES until 1.8, and the store's is ZONES+ */
	{ "SDR|SPECTRU|WATERFALL", ISL_S_SCOPE, 8 },
	{ "THEME", ISL_S_THEME, 3 },
	{ "COPY", ISL_S_COPY, 4 },
	{ "AES|LOCKEE", ISL_S_LOCK, 9 },
	{ "TEXT|CHAT|PAGER", ISL_S_TEXT, 1 },
	{ "BT |BLE", ISL_S_BT, 0 },
	{ "MORSE|CW ", ISL_S_MORSE, 8 },
	{ "DMR|P25|NXDN|MPT|MDC|TONE|AUDIO|BEEP|RICK", ISL_S_VOICE, 5 },
	{ "APRS|ANTENNA|SUB-GHZ|SAT|TNC|NEAR", ISL_S_TX, 0 },
	{ "MARINE", ISL_S_ANCHOR, 4 },
	{ "CHANNELS|FREQ|HAM REF", ISL_S_CHANNEL, 2 },
	{ "TIMER", ISL_S_TIMER, 2 },
	{ "METER|LEVEL|METRO", ISL_S_GAUGE, 7 },
	{ "CALC", ISL_S_CALC, 6 },
	{ "RADIO ID|FLASHMAP", ISL_S_ABOUT, 6 },
	{ "BREAKOUT|DODGE|FOUR|MINE|SIEGE|REFLEX|BATTLE|SNAKE", ISL_S_GAME, 3 },
};
#define UTIL_N (sizeof UTIL / sizeof UTIL[0])

static unsigned util_place(int k)        /* the k-th app's row in UTIL; UTIL_N: none */
{
	unsigned j = 0;

	while (j < UTIL_N && !name_has(MODULES_At(false, k)->name, UTIL[j].words))
		j++;
	return j;
}

static uint8_t s_util[64], s_util_n;     /* the apps in that order, and how many there were (0: to be made) */
static int util_app(int r)               /* row r: which of MODULES_At(false, ) */
{
	int n = MODULES_Count(false);

	if (n > (int)sizeof s_util)
		return r;
	if (s_util_n != n) {
		int at = 0;
		for (unsigned j = 0; j <= UTIL_N; j++)
			for (int k = 0; k < n; k++)
				if (MODULES_At(false, k) != MODULES_Find(MOD_HEARD) && util_place(k) == j)
					s_util[at++] = (uint8_t)k;
		while (at < n)                   /* HEARD, past the last row */
			s_util[at++] = 0;
		s_util_n = (uint8_t)n;
	}
	return s_util[r];
}

/* The first page's rows: every section, then ABOUT (SEC_TOP). ISLAND leaves out what its menu's list opens, and
 * has the battery's page (PAGE_BATT) */
#define PAGE_BATT (SEC_TOP + 1)
static const struct { uint8_t sec, icon, color; } ISL_PAGE[] = {
	{ SEC_TX_PG,    ISL_S_TX,      2 },
	{ SEC_DISP_PG,  ISL_S_DISPLAY, 0 },
	{ SEC_POWER_PG, ISL_S_POWER,   5 },
	{ PAGE_BATT,    ISL_S_BATTERY, 1 },
	{ SEC_SYSTEM,   ISL_S_SYSTEM,  6 },
	{ SEC_TOP,      ISL_S_ABOUT,   4 },
};

static int page_count(void) { return gUiStyle == UI_STYLE_ISLAND ? (int)(sizeof ISL_PAGE / sizeof ISL_PAGE[0]) : SEC_TOP + 1; }
static int page_sec(int row) { return gUiStyle == UI_STYLE_ISLAND ? ISL_PAGE[row].sec : row; }

static int page_row(int sec)             /* the row of a section, the first one's if it has none */
{
	for (int i = 0; i < page_count(); i++)
		if (page_sec(i) == sec)
			return i;
	return 0;
}

/* The battery's page (ISLAND): the values of the top bar and SYSTEM INFO on one screen */
static bool s_batt_page;
static void menu_tiles(void)             /* the menu opens: ISLAND's list, or the first page */
{
	s_grid = gUiStyle == UI_STYLE_ISLAND;
	s_grid_sel = 0;                      /* on CHANNEL */
	s_util_n = 0;
	s_batt_page = false;
}

static void draw_battery(bool full)
{
	int  pc = BATTERY_Raw() ? BATTERY_Percent() : -1;
	bool low = BATTERY_Low();

	if (pc < 0)
		ISL_BatteryDraw(-1, 0, "No data", COLOR_SOFT, full);
	else if (BATTERY_Charging())
		ISL_BatteryDraw(pc, BATTERY_Millivolts(), "Charging", COLOR_RX, full);
	else
		ISL_BatteryDraw(pc, BATTERY_Millivolts(), low ? "Low" : pc < 40 ? "Fair" : "Good", low ? COLOR_TX : pc < 40 ? COLOR_WARN : COLOR_RX, full);
}

/* OFF or ON and nothing else: ISLAND shows a switch, and MENU turns it over */
static bool menu_onoff(int id)
{
	return id == M_SCANADD ? s_mr && s_ch >= 0 : id >= M_SET0 && id < M_SETEND && SET_ITEMS[id - M_SET0].style == SET_CHOICES && SET_ITEMS[id - M_SET0].list == L_ONOFF;
}

static uint8_t menu_top(uint8_t sel, bool list)
{
	if (gUiStyle == UI_STYLE_ISLAND)
		return sel < ISL_LIST_ROWS ? 0u : (uint8_t)(sel - ISL_LIST_ROWS + 1u);
	return UI_MenuTopSys(sel, list);
}

static void menu_paint(const UiMenuSys_t *m)
{
	if (gUiStyle == UI_STYLE_ISLAND)
		ISL_MenuDraw(m, s_redraw);
	else
		UI_MenuDrawSys(m, s_redraw);
}

static void draw_menu(void)
{
	UiMenuSys_t m;
	char b[18];                          /* CH ZONES while choosing: a 12-letter name and " OUT" */
	/* the small text at the right of each row on screen: a section's number range, an app's version, a setting's
	 * value. On the stack, once per draw: .data and .bss fill the RAM region to its end (__bss_end = 0x22000) */
	char rt[UI_MENU_LIST_ROWS][ROW_TEXT];
	char *p;

	if (s_batt_page) {
		draw_battery(s_redraw);
		return;
	}
	m.edit = s_menu_edit != 0;
	m.list = m.raw_name = m.app = false;
	m.note = 0;
	m.warn = false;
	m.cursor = -1;
	m.corner_warn = s_menu_num_len != 0;
	for (int r = 0; r < UI_MENU_LIST_ROWS; r++) {
		m.name[r] = m.right[r] = 0;
		m.num[r] = 0;
		m.hidden[r] = m.raw[r] = m.onoff[r] = false;
		m.icon[r] = m.color[r] = 0;
	}
	if (s_grid && s_menu_sec < 0) {      /* ISLAND's menu: each row with its key */
		m.title = "MENU";
		m.count = (uint8_t)grid_count();
		if (s_grid_sel >= m.count)
			s_grid_sel = 0;              /* an app went away */
		m.sel = s_grid_sel;
		m.top = menu_top(m.sel, false);
		m.value = "";
		for (int r = 0; r < ISL_LIST_ROWS && m.top + r < m.count; r++) {
			GridItem_t g = grid_item((unsigned)(m.top + r));
			m.name[r] = g.name;
			m.icon[r] = (uint8_t)(g.icon + 1u);
			m.color[r] = g.color;
			if (m.top + r < 9) {
				*put_num(rt[r], (unsigned)(m.top + r + 1)) = 0;
				m.right[r] = rt[r];
			}
			if (m.top + r == m.sel && g.kind == G_SEC)
				m.value = SEC_ABOUT[g.at];
		}
		if (s_menu_say) {                /* why an app did not open */
			m.value = s_menu_say;
			m.app = m.warn = true;
		}
	} else if (s_menu_sec < 0) {         /* the first page: the sections with their number ranges, then ABOUT */
		m.title = gUiStyle == UI_STYLE_ISLAND ? "SETTINGS" : "MENU";
		m.count = (uint8_t)page_count();
		m.sel = (uint8_t)page_row(s_menu_page_sel);
		s_menu_page_sel = (uint8_t)page_sec(m.sel);
		m.top = menu_top(m.sel, false);
		for (int r = 0; r < UI_MENU_SET_ROWS && m.top + r < m.count; r++) {
			int i = page_sec(m.top + r), a = i < SEC_TOP ? sec_first_num(i) : 0;
			m.name[r] = i < SEC_TOP ? SECTIONS[i].name : i == PAGE_BATT ? "BATTERY" : "ABOUT";
			if (gUiStyle == UI_STYLE_ISLAND) {     /* an icon, and a value where there is one */
				m.icon[r] = (uint8_t)(ISL_PAGE[m.top + r].icon + 1u);
				m.color[r] = ISL_PAGE[m.top + r].color;
				if (i == PAGE_BATT && BATTERY_Raw()) {
					p = put_num(rt[r], BATTERY_Percent());
					*p++ = '%';
					*p = 0;
					m.right[r] = rt[r];
				} else if (i == SEC_TOP)
					m.right[r] = VERSION_Show();
			} else if (i < SEC_TOP && sec_len(i)) {       /* "16-22", or "44" for one item */
				p = put_num(rt[r], (unsigned)a);
				if (sec_len(i) > 1) {
					*p++ = '-';
					p = put_num(p, (unsigned)(a + sec_len(i) - 1));
				}
				*p = 0;
				m.right[r] = rt[r];
			} else if (i >= SEC_TOP)
				m.right[r] = VERSION_Show();
		}
		/* what the selected one holds; the apps' count */
		if (s_menu_page_sel < SEC_TOP && !SECTIONS[s_menu_page_sel].items) {
			copy_text(put_num(b, (unsigned)MODULES_Count(SECTIONS[s_menu_page_sel].bt)), " APPS", 6);
			m.value = b;
		} else
			m.value = s_menu_page_sel < SEC_TOP ? SEC_ABOUT[s_menu_page_sel] : s_menu_page_sel == PAGE_BATT ? "CHARGE, VOLTAGE" : "VERSION, CREDITS";
	} else {
		const Section_t *sec = &SECTIONS[s_menu_sec];
		int first = sec_first_num(s_menu_sec);
		bool util = s_menu_sec == SEC_APPS && gUiStyle == UI_STYLE_ISLAND;   /* icons in place of the numbers */
		m.title = s_menu_sec == SEC_DISP_PG ? "DISP/SOUND" : util ? "UTILITIES" : sec->name;   /* room for the item number after it */
		m.count = (uint8_t)sec_len(s_menu_sec);
		m.sel = (uint8_t)sec_row(s_menu_sec, s_menu_sel);
		/* APPS is a list: every value there is OPEN, so each app's version goes at the right of its row and the rows
		 * go down to the bottom. Asking whether to delete one, or a message, brings the value back. */
		m.list = !sec->items && !sec->bt && !s_menu_del && !s_menu_say && !s_menu_rst;
		m.top = menu_top(m.sel, m.list);
		m.raw_name = !sec->items && !sec->bt && !util;
		for (int r = 0; r < UI_MENU_LIST_ROWS && m.top + r < m.count; r++) {
			int id = sec_item(s_menu_sec, m.top + r);
			m.name[r] = menu_name(id);
			m.num[r] = util ? 0 : (uint8_t)(first + m.top + r);
			if (util) {
				unsigned j = util_place(id - M_APP0);
				m.icon[r] = (uint8_t)((j < UTIL_N ? UTIL[j].icon : (uint8_t)ISL_S_APPS) + 1u);
				m.color[r] = j < UTIL_N ? UTIL[j].color : 8u;
			}
			m.raw[r] = id == M_NAME || id == M_CHNAME || id == M_ZONE || id == M_CHZONES || id >= M_APP0;
			m.hidden[r] = id == M_REGION || id == M_TXLOCK || id == M_PCINST || id == M_BATRST;
			if (id >= M_APP0 && menu_app(id)) {   /* the version: "V1.2", or the system's for an app built in */
				ModRow_t mr;
				bool mod = MODULES_RowOf(menu_app(id), &mr);
				if (mod && mr.ver) {
					copy_text(rt[r], "V", 2);
					p = put_num(rt[r] + 1, mr.ver >> 8);
					*p++ = '.';
					*put_num(p, mr.ver & 255u) = 0;
					m.right[r] = rt[r];
				} else if (!mod)
					m.right[r] = VERSION_Show();
			} else if (id < M_APP0) {
				m.right[r] = row_value(id, rt[r]);
				m.onoff[r] = menu_onoff(id);
			}
		}
		m.value = menu_value(s_menu_sel, b);
		if (s_menu_rst) {
			m.value = "RESET?";
			m.note = "MENU YES|EXIT NO";   /* personal build: key badges (ui/screen_menu.c) */
			m.warn = true;
		} else if (s_menu_del) {
			m.value = "DELETE?";
			m.note = "MENU YES|EXIT NO";   /* personal build: key badges (ui/screen_menu.c) */
			m.warn = true;
		} else if (s_menu_say) {
			m.value = s_menu_say;
			m.note = 0;
		}
		if (naming())
			m.cursor = s_name_cur;
		if (naming() && !s_menu_num_len) {   /* ABC or 123 in the corner */
			const char *q = TEXT_ModeName(&s_name_te);
			p = m.corner;
			while (*q)
				*p++ = *q++;
			*p = 0;
			m.corner_warn = true;
			menu_paint(&m);
			return;
		}
		m.corner_warn |= s_menu_sel == M_REGION || s_menu_sel == M_TXLOCK || s_menu_sel == M_PCINST || s_menu_sel == M_BATRST;
	}
	p = m.corner;
	if (s_menu_num_len) {                /* the number being typed */
		p = put_num(p, s_menu_num);
		*p++ = '_';
		*p = 0;
	} else if (s_menu_sec >= 0) {        /* NN/MM */
		char n[4];                       /* not b: the value is in it ("74" in place of every setting, Sean, 2026-11-28) */
		const char *q = UI_FormatDec(n, (uint32_t)(sec_first_num(s_menu_sec) + m.sel), 2);
		*p++ = q[0]; *p++ = q[1]; *p++ = '/';
		q = UI_FormatDec(n, (uint32_t)menu_total(), 2);
		*p++ = q[0]; *p++ = q[1]; *p = 0;
	} else
		*p = 0;
	menu_paint(&m);
}

/* A key wants the menu drawn now. If a whole screen is due anyway (s_redraw), it is left to the main loop, which draws it
 * once at the end of the tick. Before, a page change was drawn here and then again there, both times whole, and the
 * screen flickered (2026-12-05). */
static void menu_show(void)
{
	if (!s_redraw)
		draw_menu();
}
/* ------------------------------------------------------------------------------------------- keys */
static void go(Screen_t s)
{
	if (s == SCREEN_MAIN || (s == SCREEN_APP && s_over)) {
		if (naming() || s == SCREEN_APP) {
			s_menu_edit = 0;             /* a name being typed is dropped; back to the app (a call can take the menu
			                              * away with a row being set), whatever the row: the menu opened next from
			                              * the app's EXIT would be in edit with no row */
			s_freq_n = 0;
			s_ch_typed = false;
		}
		TEXT_End();
		s_menu_hidden = false;           /* the hidden items go with the menu */
		s_menu_sec = -1;                 /* the menu opens at its first page */
		s_menu_num_len = 0;
	}
	s_menu_del = s_menu_rst = false;
	s_menu_say = 0;
	if (s_over && s != SCREEN_MENU && s != SCREEN_ABOUT) {
		s_over = false;                  /* the app is on the screen again, or gone */
		RADIO_ProbeHold(false);
	}
	s_screen = s;
	s_redraw = true;
}

/* out of the menu: the main screen, or the app it was opened over */
static void menu_leave(void)
{
	go(s_over ? SCREEN_APP : SCREEN_MAIN);
}

/* A row is done and says so with a note: to the main screen, whose bottom line shows it. Over an app the menu stays,
 * and the note is the row's answer (APP_Tick, where the menu gets its keys): an app's screen has no line for it. */
static void menu_done(void)
{
	if (!s_over)
		go(SCREEN_MAIN);
}

static void freq_step(int dir)
{
	uint32_t f = RADIO_NextFreq(gVfo.freq, dir);   /* 8.33 kHz on airband with step 0 */

	if (f > FREQ_GAP_LO && f < FREQ_GAP_HI)
		f = dir > 0 ? FREQ_GAP_HI : FREQ_GAP_LO;
	if (f < FREQ_MIN || f > FREQ_MAX) {
		RADIO_Beep(400, 80);
		return;
	}
	vfo_retune(f);
	RADIO_Apply();
}

/* A channel's settings into v; own gives the step and squelch of a channel without its own */
static void channel_vfo(Vfo_t *v, const Channel_t *ch, const Vfo_t *own)
{
	uint8_t step = ch->has_ext && ch->step < RADIO_StepCount ? ch->step : own->step;
	uint8_t sq = ch->has_ext && ch->squelch <= 9u ? ch->squelch : own->squelch;

	v->freq = ch->rx;
	v->tx_freq = ch->tx;
	v->rx_only = ch->tx == 0;
	v->rx_tone = ch->rx_tone;
	v->tx_tone = ch->tx_tone;
	v->power = ch->low_power ? POWER_LOW : POWER_HIGH;
	v->ptt_id = ch->ptt_id;
	v->narrow = ch->narrow;
	/* a channel in 87.5-108 MHz is a broadcast station: WFM, as tuning there in the VFO does (bc_tick; personal build,
	 * 2026-12-18), unless W or N was chosen on it (no_wfm, kept by channel_keep_as). Not on a safe start. */
	v->wfm = APP_FM_ENABLE && ch->rx >= BCAST_AUTO_MIN && ch->rx <= BCAST_MAX && !ch->no_wfm && !CRASH_Safe();
	v->mod = ch->has_ext ? (Modulation_t)ch->mod : MOD_AUTO;   /* the memory's, not the side's (Sean) */
	v->step = step;
	v->squelch = sq;
}

/* Show channel slot n (0-based): its frequencies, tones, power and width go into the VFO. */
/* channel n into gVfo, the receiver not tuned yet */
static bool channel_set(int n)
{
	Channel_t ch;

	if (n < 0 || !CHANNEL_Load((uint16_t)n, &ch)) {
		RADIO_Beep(400, 120);
		return false;
	}
	s_ch = n;
	for (int i = 0; i < 13; i++)
		s_ch_name[i] = ch.name[i];
	s_mode[s_active] = (uint16_t)(ch.mode | (ch.mode ? ch.mode_idx : 0u) << 8);
	/* A channel without its own (from CHIRP, the CPS or stock) takes the side's VFO's, not the last channel's */
	channel_vfo(&gVfo, &ch, s_vfo_kept[s_active] ? &s_vfo_keep[s_active] : &gVfo);
	return true;
}

static void channel_show(int n)
{
	if (channel_set(n))
		RADIO_Apply();
}

/* app/memory.h: an app's writes to the memory channels. The channel on the screen follows. */
static bool memory_put(uint16_t n, const Channel_t *ch)
{
#if SETTINGS_ENABLE_SAVE
	if (!s_xf_ok || n >= CHANNEL_COUNT || PROGRAM_Busy() || RADIO_State() == RADIO_TX)
		return false;
	if (ch) {
		if (!FREQ_OK(ch->rx) || ch->rx > FREQ_SAVED_MAX || (ch->tx && (!FREQ_OK(ch->tx) || ch->tx > FREQ_SAVED_MAX)))
			return false;
		Channel_t c = *ch, old;
		c.no_wfm = CHANNEL_Load(n, &old) && old.no_wfm && old.rx == c.rx;   /* not the app's: apps built before
		                                                                          * leave this padding byte unset */
		if (CHANNEL_Save(n, &c) != 0)
			return false;
	} else if (CHANNEL_Delete(n) != 0) {
		return false;
	}
	if (s_mr && s_ch == (int)n) {
		int next = ch ? (int)n : CHANNEL_Next(s_ch, +1);

		dw_end();
		if (next >= 0) {
			channel_show(next);
		} else {                           /* no channel left: back to VFO */
			s_mr = false;
			s_ch = -1;
			gVfo.tx_freq = 0;
			gVfo.rx_only = false;
			RADIO_Apply();
		}
	}
	if (s_mr && SCAN_Active()) scan_map();
	return true;
#else
	(void)n;
	(void)ch;
	return false;
#endif
}

bool APP_MemorySave(uint16_t n, const Channel_t *ch) { return ch && memory_put(n, ch); }
bool APP_MemoryRemove(uint16_t n) { return memory_put(n, 0); }

/* app/zone.h. set is the selected side only: switch sides on the main screen to change the other. */
#if SETTINGS_ENABLE_SAVE
static void save_soon(void);
#endif
static void scan_end(void);

static Screen_t s_app_from;              /* the menu or ABOUT (SYSTEM INFO): EXIT goes back there, else to the main screen */

unsigned APP_Zone(unsigned side)
{
	return side < 2u ? zone_of(side) : 0u;
}

bool APP_ZoneSet(unsigned zone)
{
	if (!s_zones || !s_mr || zone > s_zones || (zone && ZONES_Next(zone - 1u, -1, +1) < 0))
		return false;
	dw_end();                            /* the active side's VFO in gVfo: called from an app's tick too, not only by a key */
	zone_apply(zone);
#if SETTINGS_ENABLE_SAVE
	save_soon();
#endif
	return true;
}

/* A zone chosen to be used at once: BANKS' keys and "!go b". See app/zone.h */
const char *APP_ZoneUse(unsigned zone)
{
	static char name[ZONES_NAME_LEN + 1u];
	int c;

	if (!s_xf_ok || RADIO_State() == RADIO_TX || PROGRAM_Busy())
		return "not possible now";
	if (zone > s_zones)
		return s_zones ? "no such bank" : "the radio has no banks";
	if (zone && ZONES_Next(zone - 1u, -1, +1) < 0)
		return "the bank is empty";
	if (CHANNEL_Next(-1, +1) < 0)
		return "the radio has no channels";
	dw_end();                            /* or the end of a look put the old VFO back under the new channel's name */
	scan_end();
	if (!s_mr) {                         /* from a frequency: to the zone's channel at once, not to another one first */
		c = s_ch >= 0 ? s_ch : s_ch_last[s_active];
		if (zone && (c < 0 || !ZONES_Has(zone - 1u, (unsigned)c)))
			c = ZONES_Next(zone - 1u, c, +1);
		s_ch = c;
		menu_change(M_MEM, 0);
	}
	zone_apply(zone);
	s_app_from = SCREEN_MAIN;            /* an app that is left now: to the main screen, not to the menu it came from */
	if (zone)
		ZONES_Name(zone - 1u, name);
	note(zone ? name : "ALL CHANNELS", COLOR_INFO);
#if SETTINGS_ENABLE_SAVE
	save_soon();
#endif
	return 0;
}

/* The table written (store/zones.h ZONES_Write) and read again; a side past the new count is in all channels. */
bool APP_ZoneWrite(const uint8_t *sector)
{
#if SETTINGS_ENABLE_SAVE
	uint8_t *sec;
	bool ok;

	if (!s_xf_ok || PROGRAM_Busy() || !sector)
		return false;
	sec = STORE_Sector();                /* no return from here to STORE_SectorDone() */
	for (unsigned i = 0; i < ZONES_SECTOR; i++)
		sec[i] = sector[i];
	ok = ZONES_Write(sec);
	STORE_SectorDone();
	zones_reload();
	if (s_mr && SCAN_Active()) scan_map();
	return ok;
#else
	(void)sector;
	return false;
#endif
}

static void entry_finish(void)
{
	if (s_mr) {
		uint32_t n = 0;
		for (int i = 0; i < s_entry_len; i++)
			n = n * 10 + (uint32_t)(s_entry[i] - '0');
		s_entry_len = 0;
		changed();
		channel_show(n >= 1 && n <= CHANNEL_COUNT ? (int)n - 1 : -1);
		return;
	}
	uint32_t f = 0;                      /* 10 Hz units: the MHz and five decimals */

	for (int i = 0; i < (s_entry_dot ? s_entry_dot : 3) + 5; i++)
		f = f * 10 + (uint32_t)(i < s_entry_len ? s_entry[i] - '0' : 0);
	s_entry_len = 0;
	if (!FREQ_OK(f)) {
		RADIO_Beep(400, 120);
		changed();
		return;
	}
	if (!gVfo.step && gVfo.mod != MOD_USB)   /* 8.33 kHz: a channel's name (118.010) tunes the channel */
		f = RADIO_Air833Freq(f);
	vfo_retune(f);
	RADIO_Apply();
	changed();
}

/* A frequency with 3 decimals or more is taken after ENTRY_DONE_MS without a key. Any other part of an entry is dropped
 * after ENTRY_DROP_MS, the shortest MENU time-out: while it stays, the radio does not sleep, save, lock or watch the
 * other side (Sean's 86cb0fc, Bandit 1.24). */
#define ENTRY_DONE_MS 1500u
#define ENTRY_DROP_MS 5000u

static void entry_tick(void)
{
	if (!s_entry_len)
		return;
	if (!s_mr && s_entry_len >= (s_entry_dot ? s_entry_dot : 3) + 3 && gAppsUptimeMs - s_entry_t >= ENTRY_DONE_MS)
		entry_finish();                  /* "146520" and a pause, as before; more decimals keep it open */
	else if (gAppsUptimeMs - s_entry_t >= ENTRY_DROP_MS) {
		s_entry_len = 0;
		changed();
	}
}

/* ------------------------------------------------------------------------------------------- COPY
 * FREQ COPY (F then 4, MENU -> SCAN -> FREQ COPY), one screen (SCREEN_TSCAN, ui/screen_copy.c) in two modes, 2026-12-18.
 * 0 goes from one to the other (from the first only while it seeks); TONE SCAN's own menu row and F then * went.
 *
 * The tone on the VFO (s_copy_full false; was TONE SCAN): as stock's SCAN QT. The radio core waits for a signal on the
 * VFO, restarts the chip's sub-audio scan on it and reads it while it lasts (RADIO_Tscan*). The tone found waits there:
 * MENU puts it in the receive tone, the transmit tone or both by stock setting 0x2B (0 both, 1 receive, 2 transmit)
 * and goes to the main screen; UP, DOWN or * look again; EXIT leaves with the tones as they were.
 *
 * A radio up close (s_copy_full): as stock's SEARCH (radio/fcopy.c): a radio keyed up close, its
 * frequency from the frequency counter, then its tone, then listening there. # or A/B steps the band (UHF, VHF, 350;
 * the VFO's first); UP, DOWN or * copy again; MENU picks where to save: the VFO, or a channel (UP/DOWN or three digits;
 * in channel mode the first empty one first), a channel in use asked first. */
static void copy_start(bool full)
{
	dw_end();                            /* the selected side's own VFO in gVfo: what is saved goes there */
	SCAN_Stop();
	if (s_tscan)
		tscan_stop_as(false);
	s_tscan_from = (uint8_t)(s_screen == SCREEN_MENU ? SCREEN_MENU : SCREEN_MAIN);
	copy_mode(full);
	s_tscan = true;
	s_entry_len = 0;
	go(SCREEN_TSCAN);
}

/* the mode's engine started, the VFO as it is */
static void copy_mode(bool full)
{
	s_copy_full = full;
	s_cp_ed = s_cp_saved = s_cp_digits = 0;
	if (full)
		FCOPY_Begin(FCOPY_BandOf(gVfo.freq));
	else {
		s_tscan_rx0 = gVfo.rx_tone;
		s_tscan_tx0 = gVfo.tx_tone;
		gVfo.rx_tone = 0;                /* no tone squelch while looking: any signal opens it */
		RADIO_Apply();
		RADIO_TscanBegin();
	}
}

/* 0: the other mode, on the same screen (EXIT still goes back to where FREQ COPY was opened) */
static void copy_switch(void)
{
	if (s_copy_full)
		FCOPY_End();                     /* the VFO back, as saved */
	else {
		RADIO_TscanEnd();
		gVfo.rx_tone = s_tscan_rx0;
		gVfo.tx_tone = s_tscan_tx0;
		RADIO_Apply();
	}
	copy_mode(!s_copy_full);
	RADIO_Beep(800, 40);
}

/* keep (TONE SCAN): the tone found goes in by TSCAN SAVE; else the tones as they were */
static void tscan_stop_as(bool keep)
{
	uint16_t t = RADIO_TscanTone();
	bool saved = s_cp_saved && s_cp_ok;

	if (!s_tscan)
		return;
	s_tscan = false;
	if (s_copy_full) {
		s_copy_full = false;
		FCOPY_End();                     /* the VFO back, as saved */
		if (s_screen == SCREEN_TSCAN)
			go(saved ? SCREEN_MAIN : (Screen_t)s_tscan_from);
		return;
	}
	RADIO_TscanEnd();
	gVfo.rx_tone = s_tscan_rx0;
	gVfo.tx_tone = s_tscan_tx0;
	if (keep && t) {
		if (gStock.raw[0x2B] != 2)
			gVfo.rx_tone = t;
		if (gStock.raw[0x2B] != 1)
			gVfo.tx_tone = t;
	}
	RADIO_Apply();
	if (s_screen == SCREEN_TSCAN)
		go(keep ? SCREEN_MAIN : (Screen_t)s_tscan_from);
}

static void tscan_stop(void) { tscan_stop_as(false); }

/* FREQ COPY's save: the place picked (s_cp_ch, -1 the VFO), whether it is in use, and its name or frequency */
static void cp_target_load(void)
{
	Channel_t c;

	s_cp_used = false;
	s_cp_name[0] = 0;
	if (s_cp_ch < 0 || !CHANNEL_Load((uint16_t)s_cp_ch, &c))
		return;
	s_cp_used = true;
	if (c.name[0])
		copy_text(s_cp_name, c.name, sizeof s_cp_name);
	else {
		UI_FormatFreq(s_cp_name, c.rx);
		s_cp_name[7] = 0;                /* "146.520" */
	}
}

static void cp_save(void)
{
	s_cp_ok = APP_CopySave(FCOPY_Freq(), FCOPY_Tone(), s_cp_ch);
	if (s_cp_ok)
		side_save();                     /* the side keeps it (dual watch puts the side's own back) */
	s_cp_saved = true;
	s_cp_ed = 0;
	RADIO_Beep(s_cp_ok ? 1200 : 400, s_cp_ok ? 80 : 200);
}

static void cp_menu(void)
{
	if (!FCOPY_Freq()) {
		RADIO_Beep(400, 120);
		return;
	}
	if (!s_cp_ed) {                      /* SAVE TO: the VFO; in channel mode the first empty channel */
		FCOPY_ToneDone();                /* saved without a tone if none yet */
		s_cp_ch = -1;
		if (s_mr && s_xf_ok) {
			int n;
			for (n = 0; n < (int)CHANNEL_COUNT && CHANNEL_Filled((uint16_t)n); n++)
				;
			s_cp_ch = (int16_t)(n < (int)CHANNEL_COUNT ? n : s_ch);
		}
		s_cp_ed = 1;
		s_cp_digits = 0;
		cp_target_load();
	} else if (s_cp_ed == 1) {
		if (s_cp_digits) {               /* fewer than three: as typed */
			s_cp_digits = 0;
			if (!s_cp_typed || s_cp_typed > CHANNEL_COUNT) {
				RADIO_Beep(400, 120);
				return;
			}
			s_cp_ch = (int16_t)(s_cp_typed - 1u);
			cp_target_load();
		}
		if (s_cp_used)
			s_cp_ed = 2;                 /* REPLACE IT? */
		else
			cp_save();
	} else
		cp_save();
}

static void key_fcopy(KEY_Code_t k)
{
	int d = KEY_Digit(k);

	if (k == KEY_ACT_EXIT) {
		if (s_cp_ed == 1 && s_cp_digits) {
			s_cp_digits--;
			s_cp_typed = (uint16_t)(s_cp_typed / 10u);
		} else if (s_cp_ed)
			s_cp_ed--;
		else
			tscan_stop();
	} else if (k == KEY_ACT_MENU)
		cp_menu();
	else if (s_cp_ed == 1 && (k == KEY_ACT_UP || k == KEY_ACT_DOWN)) {
		int n = s_cp_ch + (k == KEY_ACT_UP ? 1 : -1);
		s_cp_digits = 0;
		s_cp_ch = (int16_t)(n >= (int)CHANNEL_COUNT ? -1 : n < -1 ? (int)CHANNEL_COUNT - 1 : n);
		cp_target_load();
	} else if (s_cp_ed == 1 && d >= 0) {
		s_cp_typed = (uint16_t)((s_cp_digits ? s_cp_typed * 10u : 0u) + (unsigned)d);
		if (++s_cp_digits == 3u) {
			s_cp_digits = 0;
			if (s_cp_typed && s_cp_typed <= CHANNEL_COUNT) {
				s_cp_ch = (int16_t)(s_cp_typed - 1u);
				cp_target_load();
			} else
				RADIO_Beep(400, 120);
		}
	} else if (s_cp_ed)
		;                                /* the rest wait for the pick to end */
	else if (k == KEY_0 && FCOPY_State() == FCOPY_SEEK && !s_cp_saved)
		copy_switch();                   /* nothing up close: the tone on the VFO instead */
	else if (k == KEY_HASH || k == KEY_ACT_AB) {
		s_cp_saved = false;
		FCOPY_SetBand((uint8_t)(FCOPY_Band() + 1u));
	} else if (k == KEY_STAR || ((k == KEY_ACT_UP || k == KEY_ACT_DOWN) && FCOPY_State() != FCOPY_SEEK)) {
		s_cp_saved = false;
		FCOPY_Again();
	}
}

static void key_tscan(KEY_Code_t k)
{
	s_fkey = false;
	if (s_copy_full)
		key_fcopy(k);
	else if (k == KEY_ACT_MENU) {
		if (RADIO_TscanTone()) {
			tscan_stop_as(true);
			RADIO_Beep(1200, 120);
		} else
			RADIO_Beep(400, 80);         /* nothing found yet */
	} else if (k == KEY_ACT_UP || k == KEY_ACT_DOWN || k == KEY_STAR)
		RADIO_TscanBegin();              /* look again */
	else if (k == KEY_0)
		copy_switch();                   /* back to a radio up close */
	else if (k == KEY_ACT_EXIT)
		tscan_stop();
}

static void tscan_tick(void)
{
	if (s_screen == SCREEN_TSCAN && !s_tscan)   /* ended from elsewhere (PTT, an app, the help page left open) */
		go(SCREEN_MAIN);
	if (s_tscan && s_copy_full)
		FCOPY_Tick(APP_TICK_MS);
	if (s_tscan && !s_copy_full && RADIO_TscanState() == RADIO_TSCAN_FOUND && s_tscan_shown != RADIO_TscanTone()) {
		s_tscan_shown = RADIO_TscanTone();
		RADIO_Beep(1200, 60);            /* found: a short beep, MENU keeps it */
	}
	if (RADIO_TscanState() != RADIO_TSCAN_FOUND)
		s_tscan_shown = 0;
}

static uint8_t cp_lit(int raw)
{
	int lit = (raw / 2 - 160 + 130) * UI_COPY_SEGS / 80;
	return (uint8_t)(lit < 0 ? 0 : lit > UI_COPY_SEGS ? UI_COPY_SEGS : lit);
}

/* "SEEK" and up to three dots, moving */
static const char *cp_seek(char *b)
{
	char *p = b;
	const char *q = "SEEK";

	while (*q)
		*p++ = *q++;
	for (unsigned i = 0; i < s_cp_anim / 3u % 4u; i++)
		*p++ = '.';
	*p = 0;
	return b;
}

static void tone_view(UiCopy_t *v, uint16_t t, char *b)
{
	v->tag = TONE_Kind(t) == TONE_CTCSS ? "CTCSS" : "DCS";
	v->tag_color = COLOR_INFO;
	v->value = TONE_Format(b, t);
	v->unit = TONE_Kind(t) == TONE_CTCSS ? "HZ" : 0;
	v->value_color = COLOR_WARN;
}

static void draw_tscan(bool full)
{
	static const char *const STEPS[3] = { "1 FREQ", "2 TONE", "3 SAVE" };
	UiCopy_t v = { 0 };
	char fb[12], tb[12], sb[24], *p;
	const char *q;

	if (full || (s_cp_ms += APP_TICK_MS) >= 100u) {
		s_cp_ms = 0;
		s_cp_anim++;
	}
	if ((s_cp_sweep_ms += APP_TICK_MS) >= CP_SWEEP_MS) {
		s_cp_sweep_ms = 0;
		s_cp_sweep = (uint8_t)((s_cp_sweep + 1u) % (2u * (UI_COPY_SEGS - 2u)));
	}
	for (unsigned i = 0; i < 3; i++)
		v.step[i] = STEPS[i];
	v.sweep = -1;
	v.value_color = COLOR_DIM;
	if (!s_copy_full) {
		RadioTscan_t st = RADIO_TscanState();
		uint16_t t = RADIO_TscanTone();
		v.title = "FREQ COPY";
		v.right = L_TSAVE[tsave_index()];
		v.step_st[0] = COPY_DONE;
		v.step_st[1] = st == RADIO_TSCAN_FOUND ? COPY_DONE : COPY_NOW;
		v.step_st[2] = st == RADIO_TSCAN_FOUND ? COPY_NOW : COPY_WAIT;
		v.freq = vfo_freq_text(fb, &gVfo);
		v.lit = RADIO_State() == RADIO_RX_OPEN ? cp_lit((int)RADIO_Rssi()) : 0;
		v.label = "TONE";
		if (t)
			tone_view(&v, t, tb);
		else if (st == RADIO_TSCAN_LISTEN)
			v.value = cp_seek(tb), v.value_color = COLOR_SOFT;
		else
			v.value = "--";
		if (st == RADIO_TSCAN_FOUND) {   /* what MENU replaces */
			p = sb;
			for (q = "NOW RX "; *q;)
				*p++ = *q++;
			TONE_Format(p, s_tscan_rx0);
			while (*p)
				p++;
			for (q = " TX "; *q;)
				*p++ = *q++;
			TONE_Format(p, s_tscan_tx0);
			v.status = sb;
			v.status_color = COLOR_SOFT;
			v.k1 = "MENU", v.l1 = "SAVE", v.k2 = "*", v.l2 = "AGAIN";
		} else {
			v.status = st == RADIO_TSCAN_LISTEN ? "LISTENING" : "WAITING FOR A SIGNAL";
			v.status_color = st == RADIO_TSCAN_LISTEN ? COLOR_WARN : COLOR_SOFT;
			v.k1 = "0", v.l1 = "UP CLOSE", v.k2 = "EXIT", v.l2 = "BACK";
		}
		UI_CopyDraw(&v, full);
		return;
	}

	{
		FcopyState_t st = FCOPY_State();
		uint32_t f = FCOPY_Freq();
		uint16_t t = FCOPY_Tone();
		v.title = "FREQ COPY";
		v.step_st[0] = st == FCOPY_SEEK ? COPY_NOW : COPY_DONE;
		v.step_st[1] = st == FCOPY_SEEK ? COPY_WAIT : st == FCOPY_TONE ? COPY_NOW : COPY_DONE;
		v.step_st[2] = s_cp_ed ? COPY_NOW : s_cp_saved && s_cp_ok ? COPY_DONE : COPY_WAIT;
		v.freq = f ? UI_FormatFreq(fb, f) : 0;
		v.band = FCOPY_BandName(FCOPY_Band());
		v.sweep = st == FCOPY_SEEK ? (int8_t)s_cp_sweep : -1;
		v.lit = st == FCOPY_SEEK ? 0 : cp_lit(FCOPY_Rssi());
		if (s_cp_ed) {                   /* SAVE TO */
			v.label = "SAVE TO";
			v.value_color = COLOR_ACCENT;
			p = tb;
			if (s_cp_ch < 0) {
				for (q = "VFO "; *q;)
					*p++ = *q++;
				*p++ = s_active ? 'B' : 'A';
				*p = 0;
			} else {
				for (q = "CH "; *q;)
					*p++ = *q++;
				if (s_cp_digits) {
					UI_FormatDec(p, s_cp_typed, s_cp_digits);
					for (unsigned i = s_cp_digits; i < 3u; i++)
						p[i] = '-';
					p[3] = 0;
				} else {
					UI_FormatDec(p, (uint32_t)s_cp_ch + 1u, 3);
					v.tag = s_cp_used ? "IN USE" : "EMPTY";
					v.tag_color = s_cp_used ? COLOR_WARN : COLOR_RX;
				}
			}
			v.value = tb;
		} else {
			v.label = "TONE";
			if (t)
				tone_view(&v, t, tb);
			else if (st == FCOPY_LISTEN)
				v.value = "NONE", v.value_color = COLOR_SOFT;
			else if (st == FCOPY_TONE)
				v.value = cp_seek(tb), v.value_color = COLOR_SOFT;
			else
				v.value = "--";
		}
		v.status_color = COLOR_SOFT;
		if (s_cp_ed == 2) {
			v.status = "REPLACE IT?", v.status_color = COLOR_WARN;
			v.k1 = "MENU", v.l1 = "YES", v.k2 = "EXIT", v.l2 = "NO";
		} else if (s_cp_ed) {
			p = sb;
			if (s_cp_used && !s_cp_digits) {
				for (q = "NOW "; *q;)
					*p++ = *q++;
				copy_text(p, s_cp_name, 10);
				v.status_color = COLOR_WARN;
			} else if (t) {
				for (q = "WITH TONE "; *q;)
					*p++ = *q++;
				TONE_Format(p, t);
			} else
				copy_text(p, "NO TONE", 8);
			v.status = sb;
			v.k1 = "0-9", v.l1 = "CH", v.k2 = "MENU", v.l2 = "SAVE";
		} else if (s_cp_saved) {
			p = sb;
			if (s_cp_ok) {
				for (q = "SAVED TO "; *q;)
					*p++ = *q++;
				if (s_cp_ch < 0) {
					for (q = "VFO "; *q;)
						*p++ = *q++;
					*p++ = s_active ? 'B' : 'A';
					*p = 0;
				} else {
					for (q = "CH "; *q;)
						*p++ = *q++;
					UI_FormatDec(p, (uint32_t)s_cp_ch + 1u, 3);
				}
				v.status_color = COLOR_RX;
			} else {
				copy_text(p, "NOT SAVED", 10);
				v.status_color = COLOR_TX;
			}
			v.status = sb;
			v.k1 = "*", v.l1 = "AGAIN", v.k2 = "EXIT", v.l2 = "DONE";
		} else if (st == FCOPY_SEEK) {
			v.status = "KEY A RADIO UP CLOSE", v.status_color = COLOR_TEXT;
			v.k1 = "#", v.l1 = "BAND", v.k2 = "0", v.l2 = "ON VFO";
		} else {
			if (st == FCOPY_TONE)
				v.status = FCOPY_Rssi() >= 120u ? "HOLD IT KEYED" : "KEY IT AGAIN", v.status_color = COLOR_WARN;
			else
				v.status = FCOPY_Heard() ? "COPIED  HEARING IT" : "COPIED", v.status_color = COLOR_RX;
			v.k1 = "MENU", v.l1 = "SAVE", v.k2 = "*", v.l2 = "AGAIN";
		}
		UI_CopyDraw(&v, full);
	}
}

/* ------------------------------------------------------------------------------------------- scanning */
/* The VFO scan limits, whole MHz (stock setting bytes 0x2C-0x2F). False: no limits, the whole receive range. That is the
 * case when they are 0, out of order, beyond the receiver, or stock's own 400-470 default, which nobody asked for
 * (issue 137: a scan limit of one's own is back, and the default is the whole range). */
static bool scan_range(uint32_t *lo, uint32_t *hi)
{
	uint32_t l = (uint32_t)(gStock.raw[0x2C] | gStock.raw[0x2D] << 8), h = (uint32_t)(gStock.raw[0x2E] | gStock.raw[0x2F] << 8);

	if (!l || h <= l || h > FREQ_GAP_LO / 100000u || l < FREQ_MIN / 100000u || (l == 400 && h == 470))
		return false;
	*lo = l * 100000u;
	*hi = h * 100000u;
	return true;
}

/* One end of it, whole MHz. Past an end of the receiver (or typed as 0) it is the whole range; refused (a low beep) where it
 * would cross the other end. */
static void scan_range_set(bool low, uint32_t mhz)
{
	uint32_t lo, hi;

	if (!mhz) {                          /* 0: the whole range */
		gStock.raw[0x2C] = gStock.raw[0x2D] = gStock.raw[0x2E] = gStock.raw[0x2F] = 0;
		return;
	}
	if (scan_range(&lo, &hi)) {
		lo /= 100000u;
		hi /= 100000u;
	} else {
		lo = FREQ_MIN / 100000u;
		hi = FREQ_GAP_LO / 100000u;
	}
	if (low)
		lo = mhz;
	else
		hi = mhz;
	if (lo < FREQ_MIN / 100000u || hi > FREQ_GAP_LO / 100000u) {
		lo = hi = 0;
	} else if (lo >= hi) {
		RADIO_Beep(400, 80);
		return;
	}
	gStock.raw[0x2C] = (uint8_t)lo;
	gStock.raw[0x2D] = (uint8_t)(lo >> 8);
	gStock.raw[0x2E] = (uint8_t)hi;
	gStock.raw[0x2F] = (uint8_t)(hi >> 8);
}

/* Fast scanning (ENABLE_FAST_SCAN; the idea is OneOfEleven's on the UV-K5, Sean, 2026-11-28): the frequencies are
 * only looked at for their level (RADIO_Probe*, about 4 ms each, SWEEP_N a tick) until one reaches the squelch's
 * level; there the receiver is set up in full and the squelch and tone decide as ever. The channels with the scan
 * flag are noted once when the scan starts, so the empty ones cost nothing. */
#ifndef FAST_SCAN
#define FAST_SCAN 1
#endif
#define SWEEP_N 4
static bool    s_sweep;                  /* looking from one to the next, the receiver held by RADIO_Probe* */
static uint8_t s_scan_map[CHANNEL_COUNT / 8u + 1u] __attribute__((section(".ram2.scanmap")));
/* Cache the zone's filled channels too: fallback and progress need no per-hop zone/flash reads.
 * Ordinary RAM, not the nearly full RAM2 region. Rebuilt on scan start and explicit memory/zone/side changes. */
static uint8_t s_scan_zone[CHANNEL_COUNT / 8u + 1u];
static bool s_scan_fallback;
static uint16_t s_scan_wait;             /* ms waited for a tone on a carrier */
static uint8_t s_scan_sq0;               /* squelch 0: the ticks in a row the chip's squelch has read a signal */
/* Session channel bitmap and a shared 10-slot pool for VFO skips / timed channels.
 * Keep map/f/n in the scan's hot path; timer work runs separately once a second. */
static ScanSkip_t s_skip __attribute__((section(".ram2.scanskip")));

static void skip_clear(void)
{
	SCANSKIP_Clear(&s_skip, SYSTEM_Ms());
	if (s_skip_zones) {
		s_skip_zones = 0;
		if (s_mr && SCAN_Active())
			scan_map();
	}
}

static bool skip_has(unsigned ch)        /* a channel skipped for now */
{
	return (s_skip.map[ch >> 3] >> (ch & 7u) & 1u) != 0;
}

/* a channel bitmap with any channel in it. Not the bits past the last channel: scan_map never writes them, and the
 * maps' RAM is not cleared at power-on */
static bool map_any(const uint8_t *map)
{
	for (unsigned n = 0; n < CHANNEL_COUNT; n += 8u)
		if (map[n >> 3] & (CHANNEL_COUNT - n >= 8u ? 0xFFu : (1u << (CHANNEL_COUNT - n)) - 1u))
			return true;
	return false;
}

/* a channel that a scan of all channels leaves out for its zones: 1 all are marked, 2 all are marked or skipped for now, 0 not */
static uint8_t zone_left(unsigned ch)
{
	uint8_t r = 0;

	if (!(s_zone_skip | s_skip_zones))
		return 0;
	for (unsigned z = 0; z < s_zones; z++)
		if (ZONES_Has(z, ch)) {
			uint8_t k = s_zone_skip >> z & 1u ? 1u : s_skip_zones >> z & 1u ? 2u : 0u;
			if (!k)
				return 0;
			r |= k;
		}
	return r > 1u ? 2u : r;
}

static bool skipped(uint32_t f)
{
	for (unsigned i = 0; i < s_skip.n; i++)
		if (s_skip.f[i] == f)
			return true;
	return false;
}

static bool skip_this(void)
{
	unsigned minutes = s_skip_time * 5u;
	uint32_t now = SYSTEM_Ms();
	return s_mr ? s_ch >= 0 && SCANSKIP_Channel(&s_skip, (unsigned)s_ch, minutes, now)
	            : SCANSKIP_Frequency(&s_skip, gVfo.freq, minutes, now);
}

static void sweep_end(void)
{
	if (!s_sweep)
		return;
	s_sweep = false;
	if (RADIO_State() != RADIO_TX)
		RADIO_ProbeEnd();                /* on gVfo */
}

static const char NOTE_ZONES[] = "ALL BANKS SCANNED";   /* every one is marked, or holds nothing else to scan */

static void scan_map(void)
{
	unsigned z = zone_of(s_active);
	uint8_t out[ZONES_BITS_LEN];
	s_scan_fallback = false;
	for (unsigned n = 0; n < CHANNEL_COUNT; n++) {
		Channel_t ch;
		uint8_t bit = (uint8_t)(1u << (n & 7u));
		bool filled = CHANNEL_Load((uint16_t)n, &ch) && (!z || ZONES_Has(z - 1u, n));
		s_scan_map[n >> 3] &= (uint8_t)~bit;
		s_scan_zone[n >> 3] &= (uint8_t)~bit;
		if (filled) {
			s_scan_zone[n >> 3] |= bit;
			if (ch.scan)
				s_scan_map[n >> 3] |= bit;
		}
	}
	/* All channels: without those of the zones marked "Skip in scan", and of the ones skipped for now (ZONES_LeftOut). A side
	 * in a zone scans that zone, marked or not. Were there none left, the marks are not looked at and it is said; when zones
	 * are skipped for now it stays empty, and scan_next drops those first, as it does the channels' */
	if (z || !ZONES_LeftOut(s_zones, s_zone_skip | s_skip_zones, out))
		return;
	for (unsigned i = 0; i < sizeof s_scan_map; i++)
		out[i] = s_scan_map[i] & (uint8_t)~out[i];
	if (!s_skip_zones && !map_any(out)) {
		if (map_any(s_scan_map))
			note(NOTE_ZONES, COLOR_INFO);
		return;
	}
	for (unsigned i = 0; i < sizeof s_scan_map; i++)
		s_scan_map[i] = out[i];
}

static const char NOTE_SKIPPED[] = "SKIPPED (1 UNDOES)";   /* shown only while key 1 does that (APP_Tick) */
static const char NOTE_UNSKIP[] = "ALL SKIPPED: UNDONE";

/* the next frequency or channel into gVfo; false: there is none (the scan is over) */
static bool scan_next(void)
{
	if (s_mr) {
		/* in a zone: its SCAN ADD channels, or, when it has none, all of its channels. Decided from the lists as they
		 * are without the skips: with its SCAN ADD channels all skipped for now, a zone's other channels were scanned */
		const uint8_t *want = zone_of(s_active) && !map_any(s_scan_map) ? s_scan_zone : s_scan_map;
		for (unsigned again = 0; again < 2u; again++) {
			int n = s_ch;
			for (unsigned i = 0; i < CHANNEL_COUNT; i++) {
				n = (n + (int)CHANNEL_COUNT + SCAN_Dir()) % (int)CHANNEL_COUNT;
				if (!(want[n >> 3] >> (n & 7) & 1u) || skip_has((unsigned)n))
					continue;
				if (channel_set(n)) {
					s_scan_fallback = want == s_scan_zone;
					return true;
				}
			}
			/* nothing left, and channels are skipped for now: the skips are dropped and the scan goes on with them all.
			 * It ended here with a beep, and key 1 (which clears them) is a digit once no scan runs */
			if (!map_any(s_skip.map) && !s_skip_zones)
				break;
			skip_clear();
			note(NOTE_UNSKIP, COLOR_INFO);
		}
		SCAN_Stop();                     /* no channel to scan */
		RADIO_Beep(400, 150);
		return false;
	}
	/* The whole receive range, one end to the other and round again, stepping over the gap (Sean, 2026-12-16: a VFO
	 * scan is not held in a part of it), or between SCAN FROM and SCAN TO when they are set (issue 137). */
	uint32_t slo = 0, shi = 0, st = RADIO_Steps[gVfo.step], f = gVfo.freq;
	bool air = RADIO_Air833(&gVfo);      /* 8.33 kHz airband: three channels in each 25 kHz */
	bool ranged = scan_range(&slo, &shi);

	/* From between two points of the step's grid the first hop is the nearest point that way, as RADIO_NextFreq:
	 * down from 146.523 in 12.5 kHz is 146.5125 (it was 146.500, the point under it never looked at) */
	if (!air && f % st)
		f = SCAN_Dir() < 0 ? f - f % st + st : f - f % st;
	if (ranged && (gVfo.freq < slo || gVfo.freq > shi))
		f = SCAN_Dir() > 0 ? slo - st : shi + st;      /* from outside: in at the near end */
	for (unsigned i = 0; i <= SKIP_F; i++) {
		if (air) {
			f = RADIO_NextFreq(f, SCAN_Dir());
			if (f < AIR833_LO) {         /* down out of the airband: the step's own grid from its first point under 118 MHz
			                              * (117.99167 was tuned, then 117.9875: four points of the 2.5 kHz grid passed) */
				f = AIR833_LO - st;
				air = false;
			}
		} else if (SCAN_Dir() > 0)
			f += st;
		else
			f = f > FREQ_MIN ? f - st : 0u;
		if (ranged) {
			if (f < slo || f > shi)
				f = SCAN_Dir() > 0 ? slo : shi;
		} else {
			if (f > FREQ_GAP_LO && f < FREQ_GAP_HI)
				f = SCAN_Dir() > 0 ? FREQ_GAP_HI : FREQ_GAP_LO;
			if (f < FREQ_MIN || f > FREQ_MAX)
				f = SCAN_Dir() > 0 ? FREQ_MIN : FREQ_MAX;
		}
		if (!skipped(f))
			break;
	}
	vfo_retune(f);
	return true;
}

/* SCOPE VIEW while scanning: the level each look read, across the scan (a VFO scan: the receive range without its
 * gap, about 26 MHz a column; channels: the scan's channels in order, a column or more each). A column keeps the
 * strongest look since the scan came into it, until it comes round again. Levels in 1 dB (raw / 2). */

static unsigned smap_bits(unsigned b)    /* how many of a byte's bits are set */
{
	b = b - (b >> 1 & 0x55u);
	b = (b & 0x33u) + (b >> 2 & 0x33u);
	return (b + (b >> 4)) & 0x0Fu;
}

static void smap_put(uint16_t raw)
{
	unsigned c0, c1, lv = raw / 2u > 255u ? 255u : raw / 2u;

	if (s_mr) {
		/* the scan's channels: how many, and how many of them are under this one. A byte of the maps at a time: bit
		 * by bit it was 999 turns for each look, four looks a tick */
		const uint8_t *want = s_scan_fallback ? s_scan_zone : s_scan_map;
		unsigned k = 0, n = 0, ch = (unsigned)s_ch;
		for (unsigned i = 0; i < CHANNEL_COUNT; i += 8u) {
			unsigned b = want[i >> 3] & ~s_skip.map[i >> 3] & 0xFFu;
			if (i + 8u > CHANNEL_COUNT)
				b &= (1u << (CHANNEL_COUNT - i)) - 1u;
			if (ch > i)
				k += smap_bits(ch - i >= 8u ? b : b & ((1u << (ch - i)) - 1u));
			n += smap_bits(b);
		}
		if (!n)
			return;
		c0 = k * UI_SCOPE_N / n;
		c1 = (k + 1u) * UI_SCOPE_N / n;
	} else {
		uint32_t f = gVfo.freq, lo = (FREQ_GAP_LO - FREQ_MIN) / 1000u;
		uint32_t pos = f <= FREQ_GAP_LO ? (f - FREQ_MIN) / 1000u : lo + (f - FREQ_GAP_HI) / 1000u;
		c0 = pos * UI_SCOPE_N / (lo + (FREQ_MAX - FREQ_GAP_HI) / 1000u + 1u);
		c1 = c0 + 1u;
	}
	if (c0 >= UI_SCOPE_N)
		c0 = UI_SCOPE_N - 1u;
	if (c1 <= c0)
		c1 = c0 + 1u;
	if (c1 > UI_SCOPE_N)
		c1 = UI_SCOPE_N;
	for (unsigned i = c0; i < c1; i++)
		s_smap[i] = c0 != s_smap_col || lv > s_smap[i] ? (uint8_t)lv : s_smap[i];
	s_smap_col = (uint8_t)c0;
	s_smap_end = (uint8_t)(c1 - 1u);
	s_smap_lo = (uint8_t)floor_follow(s_smap_lo, scope_rank(0, s_smap, 1u), SMAP_FLOOR_HYST);   /* the quietest quarter */
}

static void scan_hop(void)
{
	s_scan_wait = 0;
	s_scan_sq0 = 0;
	if (RADIO_State() == RADIO_TX)       /* not under a transmission: scan_tick comes back here after it */
		return;
	/* Squelch 0 is looked at as squelch 1 (RADIO_ProbeHit), as any other: it was tuned in full at each hop instead,
	 * and the channel after a squelch 0 channel got that 60 ms listen too */
	if (!FAST_SCAN) {
		if (scan_next())
			RADIO_Apply();
		return;
	}
	/* The sweep only when the receiver was really given to it. Begun while transmitting, or with a transmission
	 * since, RADIO_Probe* read nothing and the scan went round deaf until it was stopped (scan audit INT-1). */
	if (!s_sweep || !RADIO_Probing()) {
		RADIO_ProbeBegin();
		s_sweep = RADIO_Probing();
	}
	for (int i = 0; i < SWEEP_N && s_sweep; i++) {
		bool stop = !scan_next() || bc_mode(&gVfo), sure = false;
		if (!stop) {
			stop = RADIO_ProbeHit();
			sure = stop && RADIO_ProbeSure();
			smap_put(RADIO_ProbeLast());
		}
		if (stop) {
			bool fm = !bc_mode(&gVfo) && gVfo.mod != MOD_USB && !RADIO_IsAm();
			sweep_end();                 /* tuned in full: the squelch decides */
			/* the short check only for an FM hit that may be noise; one far over the open level and the noise gets the
			 * whole time, as long as its level is still there when the short check would end (scan_tick) */
			if (fm && sure)
				SCAN_FoundSure();
			else
				SCAN_Found(fm);
		}
	}
}

/* A level hit is only a candidate. FM with no hardware squelch opening can leave sooner; once a carrier
 * appears, retain the full check and the existing tone allowance. Quiet fast probes never enter here. */
static void scan_tick(void)
{
	if (RADIO_OverlayOn() || !SCAN_Active() || RADIO_State() == RADIO_TX)   /* not while transmitting: it waits */
		return;
	if (s_sweep) {
		scan_hop();
		return;
	}
	bool carrier = RADIO_Carrier();
	if (carrier)
		SCAN_Carrier();
	if (!SCAN_Holding() && RADIO_State() == RADIO_RX && gVfo.rx_tone && s_scan_wait < 400u && carrier)
		s_scan_wait = (uint16_t)(s_scan_wait + APP_TICK_MS);
	else {
		/* A level hit the receiver does not open on is noise to the looks to come (RADIO_ProbeMiss, a small step).
		 * Also one the chip's squelch bit showed on: by the time it is left three readings were taken and a carrier
		 * would have opened the receiver. Counted only with no carrier seen, a bit that flickered on noise kept every
		 * such look a candidate for the whole scan (scan review, 2026-12-21). Not a carrier on a tone channel: that
		 * is a signal, shut out by its tone, and must not teach the average (scan audit M2). */
		bool noise = SCAN_Checking() && (!SCAN_CarrierSeen() || !gVfo.rx_tone);
		bool open = RADIO_State() == RADIO_RX_OPEN;
		SCAN_SetTick(APP_TICK_MS);
		if (SCAN_SureDue() && !RADIO_ProbeStill())
			SCAN_Unsure();               /* the strong reading was static: gone, so no longer wait than for any hit */
		/* Squelch 0 is always open, so there the chip's own squelch says whether a signal is there (as squelch 1
		 * would, with squelch 1's thresholds in the chip: radio.c squelch_levels): the scan stopped for good on the
		 * channel it was started on (CARRIER), or ended there (SEARCH). To stop the scan it takes three readings in
		 * a row, as the receiver takes to open at any other squelch; one reading keeps a stop that was made.
		 * A look at the other side is due: the next hop waits for it, else a hop's sweep can find the next level hit
		 * at once and its check would put the look off again, for as long as noise gives hits (on a radio) */
		if (!gVfo.squelch) {
			s_scan_sq0 = !carrier ? 0 : s_scan_sq0 < 3u ? (uint8_t)(s_scan_sq0 + 1u) : 3u;
			open = open && (SCAN_Holding() ? carrier : s_scan_sq0 >= 3u);
		}
		if (SCAN_Tick(open) == SCAN_HOP) {
			if (noise)
				RADIO_ProbeMiss();       /* left as noise: the looks to come take it as that */
			if (!(s_dw_runs && DW_Due()))
				scan_hop();
		}
	}
}

/* Shared by keypad 0 and BUTTON MAP, including = PRESS and = DOUBLE. */
static void temp_skip(void)
{
	if (!SCAN_Holding()) {
		note("SCAN NOT HOLDING", COLOR_INFO);
		return;
	}
	if (!skip_this()) {
		note("SKIP LIST FULL", COLOR_WARN);
		return;
	}
	SCAN_Skip();
	scan_hop();
	/* only while it is true: the scan goes on (key 1 is a digit otherwise) and this skip was not dropped again with
	 * the rest because nothing else was left (scan_next's own note stays then) */
	if (SCAN_Active() && (s_skip.n || map_any(s_skip.map)))
		note(NOTE_SKIPPED, COLOR_INFO);
}

/* Key 0 held on a stop, in a scan of all channels: not the channel but its zone, and with it what is in no other zone. A channel
 * in several has them all skipped, or it would be scanned on. Until key 1, as a channel (skip_clear). */
static bool zone_skips(void) { return s_mr && s_zones && !zone_of(s_active) && SCAN_Holding(); }

static void zone_skip(void)
{
	static char t[22];
	uint32_t zones = 0;
	unsigned n = 0, last = 0;

	if (!SCAN_Holding() || s_ch < 0) {
		note("SCAN NOT HOLDING", COLOR_INFO);
		return;
	}
	for (unsigned z = 0; z < s_zones; z++)
		if (ZONES_Has(z, (unsigned)s_ch)) {
			zones |= 1u << z;
			last = z;
			n++;
		}
	if (!n) {
		note("IN NO BANK", COLOR_WARN);
		return;
	}
	s_skip_zones |= zones;
	if (n == 1u) {
		char name[ZONES_NAME_LEN + 1u];
		ZONES_Name(last, name);
		copy_text(t, name, sizeof name);
	} else
		*put_num(t, n) = 0;
	{
		unsigned i = 0;
		while (t[i])
			i++;
		copy_text(t + i, n > 1u ? " BANKS SKIPPED" : i > 9u ? " SKIP" : " SKIPPED", sizeof t - i);   /* a long name leaves no room */
	}
	scan_map();
	SCAN_Skip();
	scan_hop();
	if (SCAN_Active() && s_skip_zones)       /* else nothing was left: scan_next's own note stays */
		note(t, COLOR_INFO);
}

static void scan_start(int dir)
{
	uint8_t m = gStock.raw[SET_SCAN_MODE];
	bool fresh = !SCAN_Active();

	if (RADIO_State() == RADIO_TX)       /* not while transmitting (a tail, the roger beep, VOX): it would not hear */
		return;
	SCANSKIP_Tick(&s_skip, SYSTEM_Ms()); /* catch up after sleep/TX, before the first candidate */
	if (fresh) {
		RADIO_ProbeFresh();              /* the noise the last scan's looks read, maybe on another band, is not this one's */
		if (s_mr)
			scan_map();
		for (unsigned i = 0; i < UI_SCOPE_N; i++)
			s_smap[i] = 0;
		s_smap_col = UI_SCOPE_N;
		s_smap_lo = 0;
	}

	SCAN_Start(dir, (ScanResume_t)(m <= 2 ? m : 1), APP_TICK_MS);
	s_scan_sq0 = 0;
	s_entry_len = 0;
	/* SEARCH ends on the first signal, so started again on one that stays it ended there at once and never got
	 * past it: with the squelch open where it starts, it hops once first (as UP does on a stop) */
	if (fresh && m == SCAN_RESUME_SEARCH && RADIO_State() == RADIO_RX_OPEN && (gVfo.squelch || RADIO_Carrier()))
		scan_hop();
}

static void scan_turn(int dir)
{
	SCAN_SetDir(dir);
	if (SCAN_Holding()) {
		SCAN_Skip();
		scan_hop();
	}
}

/* A scan that is not stopped on a signal: the receiver is the sweep's or a candidate's, not the user's to open */
static bool scan_moving(void)
{
	return SCAN_Active() && !SCAN_Holding();
}

/* An app (or the menu over it) tunes by hand under the scan it started: the scan ends first. It went on from
 * wherever the call put the radio, as a VFO scan if the call left channel mode (scan audit C2). */
static void scan_end(void)
{
	SCAN_Stop();
	sweep_end();
}

void APP_Scan(int dir)
{
	if (!dir)
		SCAN_Stop();
	else if (SCAN_Active())
		scan_turn(dir);
	else {
		scan_start(dir);                 /* not while transmitting */
		s_app_scan = SCAN_Active();
	}
}

int  APP_Scanning(void) { return !SCAN_Active() ? 0 : SCAN_Holding() ? 2 : 1; }
bool APP_IsHome(void) { return false; }   /* for apps (MenuFeature_t): this build has no home app */

/* The squelch held open while the key just pressed stays down (eq_tick ends it at the let-go): an app's MONITOR key */
void APP_Monitor(void)
{
	if (s_key_held != KEY_INVALID && RADIO_State() != RADIO_TX && !scan_moving()) {
		s_mon_held = s_key_held;
		RADIO_Monitor(true);
	}
}

/* An app's way into the radio's menu (app/menu.h): it then returns APPS_EXIT, and app_result opens it there. */
bool APP_MenuOpen(const char *section, int id)
{
	if (s_screen != SCREEN_APP || !section)
		return false;
	for (int sec = 0; sec < SEC_COUNT; sec++) {
		const char *a = SECTIONS[sec].name, *b = section;
		while (*a && *a == *b)
			a++, b++;
		if (*a || *b)
			continue;
		if (id < 0) {
			s_go_row = sec_len(sec) ? sec_item(sec, 0) : 0;
		} else {
			int i = 0;
			while (i < sec_len(sec) && sec_item(sec, i) != id)
				i++;
			if (i == sec_len(sec) || id == M_REGION || id == M_TXLOCK)
				return false;
			s_go_row = (uint8_t)id;
		}
		s_go_sec = (int8_t)sec;
		return true;
	}
	return false;
}

/* The key lock, for the * hold and for an app (app/menu.h): SET 0 or 1 sets it, -1 only reads. -> the state */
int APP_KeyLock(int set)
{
	if (set >= 0 && set != gStock.raw[SET_KEY_LOCK]) {
		gStock.raw[SET_KEY_LOCK] = (uint8_t)set;
		note(set ? "KEYS LOCKED" : "KEYS UNLOCKED", COLOR_WARN);
		RADIO_Beep(set ? 800 : 1200, 60);
#if SETTINGS_ENABLE_SAVE
		save_soon();
#endif
		s_idle_ms = 0;
	}
	return gStock.raw[SET_KEY_LOCK];
}

static void key_action(uint8_t a);
static void key_do(int k);
#if SETTINGS_ENABLE_SAVE
static void save_soon(void);
#endif
static void app_open(const AppDef_t *a);

/* LAMP of BUTTON MAP: off, on, strobe (stock 0x01E537C8: RAM 0x198C0+2831, mod 3). The flashlight key, pressed or held,
 * does it on every screen when it is set to it; set to something else it leaves the light alone everywhere. */
static void lamp_step(void)
{
	s_lamp_mode = (uint8_t)((s_lamp_mode + 1u) % 3u);
	s_lamp_ms = 0;
	IO_Lamp(s_lamp_mode != 0);
}

/* 5 held: SDR, by its name (a build without it may have it as an app, with any number); else SPECTRUM, or 0 */
static const AppDef_t *sdr_app(void)
{
	for (int i = 0; i < MODULES_Count(false); i++) {
		const AppDef_t *a = MODULES_At(false, i);

		if (a->name[0] == 'S' && a->name[1] == 'D' && a->name[2] == 'R' && !a->name[3])
			return a;
	}
	return MODULES_Find(MOD_SPECTRUM);
}

/* A key of BUTTON MAP held on the main screen. MONITOR: open while it is held (eq_tick) */
static void key_hold(KEY_Code_t k, int b)
{
	if (s_key_act[b] == KA_MONITOR) {
		s_mon_held = k;
		RADIO_Monitor(true);
	} else
		key_do(b);
}

/* Held, or F then the key, on the main screen: the UV-K5's (egzumer's) layout where this radio has the same thing,
 * our nearest feature where it hasn't (K5: 1 band, 4 frequency copy, 8 reverse, 9 call channel). Returns false for
 * a key with no second job, which then does its usual one. */
static bool key_fn(KEY_Code_t k, bool held)
{
	switch (k) {
	case KEY_1: {                        /* the next tuning step */
		static char t[16] = "STEP ";
		char b[12];
		menu_change(M_STEP, +1);
		copy_text(t + 5, fmt_step(b, RADIO_Step()), sizeof t - 5u);
		note(t, COLOR_INFO);
		changed();
#if SETTINGS_ENABLE_SAVE
		save_soon();
#endif
		return true;
	}
	case KEY_2: key_action(KA_AB); return true;
	case KEY_3: key_action(KA_VM); return true;
	case KEY_4: copy_start(true); return true;   /* FREQ COPY, as the UV-K5 */
	case KEY_5: app_open(sdr_app()); return true;
	case KEY_6:
		key_action(KA_POWER);
		if (!gVfo.rx_only)               /* receive only: KA_POWER said TX OFF */
			note(gVfo.power == POWER_LOW ? "POWER LOW" : "POWER HIGH", COLOR_INFO);
		return true;
	case KEY_7:                          /* VOX on / off (stock setting 0x3A): F then 7 only, never 7 held, which a
	                                      * slow 7 typed first did by accident (Sean, 2026-11-27) */
		if (held)
			return true;
		gStock.raw[0x3A] = gStock.raw[0x3A] == 1u ? 0u : 1u;
		VOX_Reset();
		note(gStock.raw[0x3A] ? "VOX ON" : "VOX OFF", COLOR_INFO);
#if SETTINGS_ENABLE_SAVE
		save_soon();
#endif
		return true;
	case KEY_8: key_action(KA_DW); return true;
	case KEY_9:
		key_action(KA_MONITOR);
		note(RADIO_MonitorOn() ? "MONITOR ON" : "MONITOR OFF", COLOR_INFO);
		return true;
	case KEY_0:
#if APP_FM_ENABLE
		if (MODULES_Find(MOD_FMRADIO))        /* FM RADIO: an app module since 1.0.22 */
			app_open(MODULES_Find(MOD_FMRADIO));
		else
			RADIO_Beep(400, 120);
#else
		RADIO_Beep(400, 120);
#endif
		return true;
	case KEY_HASH:                       /* held: F stays on (# tapped is F, taken before this) */
		if (held) {
			s_flock = s_fkey = true;
			note("F LOCKED: # ENDS IT", COLOR_WARN);
		}
		return held;
	case KEY_STAR:                       /* F then *: nothing now (was TONE SCAN: FREQ COPY's 0); held is the key lock */
		return true;
	case KEY_ACT_AB: case KEY_ACT_VM: case KEY_ACT_MENU:
		if (held) {                      /* BUTTON MAP */
			key_hold(k, k == KEY_ACT_AB ? K_AB : k == KEY_ACT_VM ? K_VM : K_MENU);
			return true;
		}
		if (k == KEY_ACT_MENU)
			return false;
		key_action(k == KEY_ACT_AB ? KA_REVERSE : KA_TOVFO);
		return true;
	case KEY_ACT_UP: key_action(KA_SQL_UP); return true;
	case KEY_ACT_DOWN: key_action(KA_SQL_DOWN); return true;
	case KEY_ACT_EXIT:                   /* F off, nothing else */
		s_flock = false;
		return true;
	default: return false;
	}
}

static void key_main(KEY_Code_t k)
{
	int d;

	if (KEY_IS_LONG(k) && !s_entry_len && !s_tscan && !SCAN_Active()) {
		key_fn(KEY_BASE(k), true);
		return;
	}
	if (k == KEY_LONG(KEY_0) && SCAN_Active()) {   /* only where key_holds waits for it */
		zone_skip();
		return;
	}
	k = KEY_BASE(k);                     /* while typing or scanning, a held key is the key */
	d = KEY_Digit(k);
	if (s_fkey && !s_entry_len && !s_tscan && !SCAN_Active()) {
		s_fkey = false;
		if (key_fn(k, false))
			return;
	}

	if (SCAN_Active()) {                 /* any key ends the scan; UP/DOWN go on that way */
		if (k == KEY_ACT_UP || k == KEY_ACT_DOWN) {
			/* also from a signal it stopped on: off it without the skip list (0 is the skip). A new start stayed
			 * there and stopped on the same signal (issue 105; the fix is cvhviz's, from pull request 101). */
			scan_turn(k == KEY_ACT_UP ? +1 : -1);
		}
		else if (k == KEY_0) {           /* same action as a mapped side button */
			temp_skip();
		} else if (k == KEY_1) {
			skip_clear();
			note("SKIPS CLEARED", COLOR_INFO);
		} else {
			SCAN_Stop();                 /* any key, EXIT too, stays on the channel or frequency the scan was on (personal
			                              * build, 2026-12-18; EXIT went back where the scan started) */
			if (k == KEY_ACT_EXIT)
				note("SCAN STOPPED", COLOR_SOFT);
		}
		return;
	}

	if (d >= 0) {
		if (!s_entry_len)
			s_entry_dot = 0;
		int m = s_entry_dot ? s_entry_dot : 3;
		if (s_entry_len < sizeof s_entry)
			s_entry[s_entry_len++] = (char)('0' + d);
		s_entry_t = gAppsUptimeMs;
		/* a channel: 3 digits; a frequency: 5 decimals (4 above 999 MHz, to fit the screen), or MENU, or a pause */
		if (s_entry_len == (s_mr ? 3 : m + (m > 3 ? 4 : 5)))
			entry_finish();
		return;
	}
	if (s_entry_len) {
		if (k == KEY_ACT_EXIT) {
			s_entry_len = 0;
			changed();
		} else if (k == KEY_STAR && !s_mr && !s_entry_dot && s_entry_len <= 4) {
			s_entry_dot = s_entry_len;       /* the point: "1296*5", "70*1" */
			s_entry_t = gAppsUptimeMs;
			changed();
		} else if (k == KEY_ACT_MENU)
			entry_finish();
		return;
	}
	if ((k == KEY_ACT_UP || k == KEY_ACT_DOWN) && s_mr)
		channel_show(ch_next(s_ch, k == KEY_ACT_UP ? +1 : -1));
	else if (k == KEY_ACT_UP)
		freq_step(+1);
	else if (k == KEY_ACT_DOWN)
		freq_step(-1);
	else if (k == KEY_ACT_MENU) {
		s_menu_edit = 0;
		s_menu_sec = -1;
		menu_tiles();
		go(SCREEN_MENU);
	} else if (k == KEY_ACT_BW) {
		menu_change(M_BW, +1);           /* W, N, and WFM where the FM receiver reaches (it tunes) */
	} else if (k == KEY_ACT_LAMP)
		lamp_step();
	else if (k == KEY_ACT_AB || k == KEY_ACT_VM) {
		menu_change(k == KEY_ACT_AB ? M_AB : M_MEM, 0);
		changed();
	}
}

bool gDebug = true;                      /* app/apps.h DEBUG_ON: only used in DEBUGGING builds */

/* MENU -> ABOUT: name, version and build; 1 opens SYSTEM INFO (ENABLE_APP_SYSINFO), any other key goes back to the
 * menu. In DEBUGGING builds MENU switches the
 * debugging aids on and off (Sean, 2026-11-27); kept with the settings (our byte 19). */
/* ABOUT as tiles (personal build, 2026-12-19), in the main screen's look: panels in the accent's faint tint with the
 * corners rounded off, the version in a pill, the keys as pills. A value too long for its tile's first line goes on
 * a second one, broken at a dash or a space (the build line is 27 characters). */
static uint16_t about_mix(uint16_t b, uint16_t a, int num, int den)
{
	static const uint16_t MASK[3] = { 0xF800, 0x07E0, 0x001F };
	uint16_t out = 0;

	for (unsigned i = 0; i < 3; i++) {
		int cb = b & MASK[i], ca = a & MASK[i];
		out |= (uint16_t)((cb + (ca - cb) * num / den) & MASK[i]);
	}
	return out;
}

static unsigned about_len(const char *s)
{
	unsigned n = 0;

	while (s[n])
		n++;
	return n;
}

/* a filled box with its four corner pixels in the background: rounded off, as the tags */
static void about_box(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint16_t fill)
{
	ST7735S_FillRect(x, y, w, h, fill);
	ST7735S_FillRect(x, y, 1, 1, COLOR_BG);
	ST7735S_FillRect((uint8_t)(x + w - 1), y, 1, 1, COLOR_BG);
	ST7735S_FillRect(x, (uint8_t)(y + h - 1), 1, 1, COLOR_BG);
	ST7735S_FillRect((uint8_t)(x + w - 1), (uint8_t)(y + h - 1), 1, 1, COLOR_BG);
}

/* a tile: the label dim at the left, the value at the right; returns the y for the next one */
/* text from x, or ending at x1 (when it is not 0) */
static void about_text(const char *s, uint8_t x, uint8_t x1, uint8_t y, uint16_t c, uint16_t tint)
{
	unsigned w = gUiStyle == UI_STYLE_ISLAND ? ISL_TextWidth(s) : 6u * about_len(s);

	if (x1)
		x = (uint8_t)(x1 - w);
	if (gUiStyle == UI_STYLE_ISLAND)
		ISL_Text(x, y, (uint8_t)w, s, c, tint, false);
	else
		UI_PrintString(s, x, y, c, tint, 1);
}

static uint8_t about_tile(uint8_t y, const char *label, const char *value, uint16_t tint)
{
	char a[22];
	unsigned lab = about_len(label), n = about_len(value), room = (118u - 6u * lab) / 6u, cut = n;
	bool two = n > room;
	uint8_t h = two ? 20u : 11u;

	if (two) {                           /* the first line up to the last dash or space that fits */
		cut = 0;
		for (unsigned i = 1; i <= room && i < n; i++)
			if (value[i] == '-' || value[i] == ' ')
				cut = value[i] == '-' ? i + 1u : i;
		for (unsigned i = 1; i + 2u < n && i <= room; i++)   /* "NRFB V0.05 HW V1.7": the hardware on its own line */
			if (value[i] == ' ' && value[i + 1] == 'H' && value[i + 2] == 'W')
				cut = i;
		if (!cut)
			cut = room;
	}
	about_box(2, y, 124, h, tint);
	about_text(label, 5, 0, (uint8_t)(y + 2), COLOR_SOFT, tint);
	for (unsigned i = 0; i < cut && i < sizeof a - 1u; i++)
		a[i] = value[i];
	a[cut < sizeof a - 1u ? cut : sizeof a - 1u] = 0;
	about_text(a, 0, 123, (uint8_t)(y + 2), COLOR_TEXT, tint);
	if (two) {
		const char *r = value + cut;
		while (*r == ' ')
			r++;
		n = about_len(r);
		if (n > 19u)
			n = 19u;
		for (unsigned i = 0; i < n; i++)
			a[i] = r[i];
		a[n] = 0;
		about_text(a, 0, 123, (uint8_t)(y + 11), COLOR_TEXT, tint);
	}
	return (uint8_t)(y + h + 3u);
}

/* a key and what it does: the key in an accent pill, the words after it */
static uint8_t about_key(uint8_t y, const char *key, const char *what, uint16_t color)
{
	uint8_t x = UI_Tag(4, y, key, COLOR_ACCENT, COLOR_BG, COLOR_BG);

	UI_PrintString(what, (uint8_t)(x + 4), (uint8_t)(y + 1), color, COLOR_BG, 1);
	return (uint8_t)(y + (gUiStyle == UI_STYLE_ISLAND && !DEBUGGING ? 12u : 11u));
}

static void draw_about(void)
{
	uint16_t tint = gUiStyle == UI_STYLE_ISLAND ? COLOR_BG : about_mix(COLOR_BG, COLOR_ACCENT, 1, 6);
	const char *v = VERSION_Show();
	uint8_t y;

	ST7735S_FillRect(0, 0, 128, 128, COLOR_BG);
	UI_TitleBar("ABOUT", 0);
	about_box(2, 14, 124, 24, tint);     /* the name, and the version in a pill under it */
	/* the edition's name (2026-12-24): BAND in the accent's blue, IT in white, as its start screen. Built on OPEN-UV5R-MINI,
	 * whose name the other screens and the update keep (FW_NAME) */
	if (gUiStyle == UI_STYLE_ISLAND) {
		UI_PrintString("BAND", 46, 17, COLOR_ACCENT, tint, 1);
		UI_PrintString("IT", 70, 17, COLOR_TEXT, tint, 1);
	} else
		UI_PrintString(FW_NAME, (uint8_t)(64u - 3u * about_len(FW_NAME)), 17, COLOR_ACCENT, tint, 1);
	ISL_Tag((uint8_t)(64u - ISL_TagWidth(14, v) / 2u), 26, 14, v, COLOR_RX, COLOR_BG, tint);   /* it has small letters */
	y = about_tile(41, "RADIO", VERSION_Radio(), tint);
	y = about_tile(y, "BUILD", VERSION_Build(), tint);
	if (gUiStyle == UI_STYLE_ISLAND) {   /* what the keys do here, apart from what it says */
		bool info = MODULES_Find(MOD_SYSINFO) != 0;
#if DEBUGGING
		(void)ISL_KeyBar(gDebug ? info ? "MENU DEBUG ON\n1 SYSTEM INFO\n* RESCUE|EXIT BACK" : "MENU DEBUG ON\n* RESCUE|EXIT BACK"
		                        : info ? "MENU DEBUG OFF\n1 SYSTEM INFO\n* RESCUE|EXIT BACK" : "MENU DEBUG OFF\n* RESCUE|EXIT BACK");
#else
		(void)ISL_KeyBar(info ? "1 SYSTEM INFO\n* RESCUE|EXIT BACK" : "* RESCUE|EXIT BACK");
#endif
		return;
	}
	y = (uint8_t)(y + 2u);
#if DEBUGGING
	y = about_key(y, "MENU", gDebug ? "DEBUG ON" : "DEBUG OFF", gDebug ? COLOR_WARN : COLOR_SOFT);
#endif
	y = about_key(y, "*", "RESCUE MODE", COLOR_SOFT);   /* every build since 1.0.0 (Sean) */
	if (MODULES_Find(MOD_SYSINFO))
		(void)about_key(y, "1", "SYSTEM INFO", COLOR_SOFT);
	UI_KeyLine("|EXIT BACK", 116);       /* the other keys go back too (personal build: the key line of every screen) */
}

/* Restart into the boot ROM's USB download mode (the rescue mode), without the USB key. In every build, not only
 * debug ones (Sean, 2026-11-27). The AC695N's boot ROM
 * (dumped from Sean's radio, read 2026-11-27) checks 8 bytes of RAM at 0x10804 before booting: "usb" 0xED 0x63 0x81
 * 0x67 0xEF means USB download mode (another tag, "uart"..., the UART one); it clears the tag once read, so the
 * next power-on boots normally. The ROM restarts the chip itself by writing 0x10 to P33 register 0xA0 (P3_PR_PWR in
 * JieLi's public BR23 SDK). The PC must be on the radio's USB lines (the rescue cable) to see it. Not run on a
 * radio yet. */
static void reboot_to_rescue(void)
{
	CRASH_CleanOff();
	IRQ_GlobalOff();
	/* Sean, 2026-11-27: the first try restarted but the PC found nothing. Our cable UART had the USB pins (D+ / D-)
	 * and the USB controller off, and the soft reset may leave those as they are: give them back, and hold off a
	 * moment so the PC sees the line let go before the ROM starts its USB device. */
	UART_Release();
	/* one * does it all (Sean, 2026-11-27: no second press, no fixed wait): the lines let go for 1 s, then the
	 * restart */
	for (unsigned i = 0; i < 1000u; i++) {
		SYSTEM_WatchdogClear();
		SYSTEM_DelayUs(1000);
	}
	*(volatile uint32_t *)0x00010804u = 0xED627375u;   /* "usb" 0xED */
	*(volatile uint32_t *)0x00010808u = 0xEF678163u;
	P33_Write(0xA0u, 0x10u);
	for (;;)
		;
}

/* ------------------------------------------------------------------------------------------- apps (app/apps.h) */
static const AppDef_t *s_app;            /* the app open (SCREEN_APP) */

/* The side leaves its VFO for a channel: where the VFO was, for when it comes back (as menu_change M_MEM) */
static void vfo_keep(void)
{
	if (s_mr)
		return;
	s_vfo_keep[s_active] = gVfo;
	s_vfo_kept[s_active] = true;
}

/* ---- for the apps (app/apps.h): the selected side, as the main screen's keys change it */
bool        APP_ChannelMode(void) { return s_mr; }
int         APP_Channel(void) { return s_mr ? s_ch : -1; }
const char *APP_ChannelName(void) { return s_ch_name; }

void APP_SetChannelMode(bool mr)
{
	dw_end();
	scan_end();
	if (mr != s_mr)
		menu_change(M_MEM, 0);
	RADIO_Apply();
}

void APP_Step(int dir)                   /* the next channel, or a frequency step */
{
	dw_end();
	scan_end();
	if (s_mr)
		channel_show(ch_next(s_ch, dir));
	else
		freq_step(dir);
}

bool APP_TuneChannel(int n)              /* 0-based; false if the slot is empty */
{
	if (!s_xf_ok || n < 0 || n >= (int)CHANNEL_COUNT || CHANNEL_Next(n - 1, +1) != n)
		return false;
	dw_end();
	scan_end();
	vfo_keep();
	s_mr = true;
	channel_show(n);
	return true;
}

bool APP_TuneFreq(uint32_t f)            /* VFO mode; false outside the receiver's range */
{
	if (!FREQ_OK(f))
		return false;
	dw_end();
	scan_end();
	if (s_mr)
		menu_change(M_MEM, 0);
	vfo_retune(f);
	RADIO_Apply();
	return true;
}

char         APP_Side(void) { return s_active ? 'B' : 'A'; }
const Vfo_t *APP_Vfo(void) { return s_peek ? &s_side[s_active].vfo : &gVfo; }
void         APP_OwnSide(void) { dw_end(); }

/* FREQ COPY's save, as the UV-K5's: the tone on receive and transmit, no shift, and (VFO) a step that fits. Called
 * while the app has the receiver: its leave tunes to the result. */
bool APP_CopySave(uint32_t f, uint16_t tone, int ch)
{
	Vfo_t keep = gVfo;

	if (!FREQ_OK(f))
		return false;
	gVfo.freq = f;
	gVfo.tx_freq = 0;
	gVfo.rx_only = false;
	gVfo.rx_tone = gVfo.tx_tone = tone;
	if (ch < 0) {
		s_mr = false;
		s_ch = -1;
		if (f % RADIO_Steps[gVfo.step])
			gVfo.step = f % 250u ? 2 : 0;    /* 6.25 or 2.5 kHz */
		return true;
	}
#if SETTINGS_ENABLE_SAVE
	if (s_xf_ok && ch < (int)CHANNEL_COUNT && channel_write(ch) == 0) {
		gVfo = keep;
		s_mr = true;
		channel_show(ch);
		return true;
	}
#endif
	gVfo = keep;
	return false;
}
static bool s_ptt_here;                  /* this PTT press transmits on the selected side (it left the spectrum) */

/* ---- receptions, for HEARD: a fixed list (HEARD_MAX rows, one a channel), so it never grows however long the radio
 * is on. In .bss, as RAM2 is full: 20 rows are 324 bytes of the main RAM's ~10 KB free (2026-12-22) */
static struct {
	Reception_t h[HEARD_MAX];
	uint8_t n;
} s_heard;

/* when each channel and frequency was last heard, for the main screen: the 48 heard last */
#define SINCE_MAX 48u
typedef struct { uint32_t freq, end; int16_t ch; } Since_t;   /* end 0: free */
static Since_t s_since[SINCE_MAX] __attribute__((section(".ram2.since")));

void APP_HeardClear(void)
{
	s_heard.n = 0;
	for (unsigned i = 0; i < SINCE_MAX; i++)
		s_since[i].end = 0;
}

static void since_put(uint32_t freq, int ch, uint32_t now)
{
	Since_t *at = &s_since[0];

	for (unsigned i = 0; i < SINCE_MAX; i++) {
		Since_t *e = &s_since[i];
		if (e->end && e->freq == freq && e->ch == ch) {
			at = e;
			break;
		}
		if (e->end < at->end)
			at = e;                      /* a free one, or the one longest ago */
	}
	at->freq = freq;
	at->ch = (int16_t)ch;
	at->end = now;
}

/* a channel: heard as that channel; a frequency: heard there either way. 0 = never */
static uint32_t since_heard(uint32_t freq, int ch)
{
	uint32_t end = 0;

	for (unsigned i = 0; i < SINCE_MAX; i++)
		if (s_since[i].end > end && s_since[i].freq == freq && (ch < 0 || s_since[i].ch == ch))
			end = s_since[i].end;
	return end;
}

bool APP_Heard(int i, Reception_t *h)
{
	if (i < 0 || i >= s_heard.n)
		return false;
	*h = s_heard.h[i];
	return true;
}

static void heard_tick(void)
{
	static uint32_t ms;
	const Side_t *o = &s_side[s_active ^ 1u];
	int16_t ch = (int16_t)(s_peek ? (o->mr ? o->ch : -1) : s_mr ? s_ch : -1);
	Reception_t *h = &s_heard.h[0];

	if (RADIO_State() != RADIO_RX_OPEN || RADIO_MonitorOn() || !gVfo.squelch) {
		ms = 0;
		return;
	}
	ms += APP_TICK_MS;
	if (ms < 500u)
		return;
	if (ms - APP_TICK_MS < 500u) {       /* long enough: a new one, unless it goes on within 5 s of the last */
		bool same = s_heard.n && h->freq == gVfo.freq && gAppsUptimeMs - h->end < 5000u;
		if (!same) {
			/* one row a channel (in VFO a frequency): heard again, its row comes to the top with the new time and
			 * length; not there, a new row, the oldest dropping off a full list */
			unsigned j = 0;
			while (j < s_heard.n && !(ch >= 0 ? s_heard.h[j].ch == ch
			                                  : s_heard.h[j].ch < 0 && s_heard.h[j].freq == gVfo.freq))
				j++;
			uint8_t times = j < s_heard.n ? s_heard.h[j].times : 0u;

			if (j == s_heard.n && s_heard.n < HEARD_MAX)
				s_heard.n++;
			if (j >= s_heard.n)
				j = s_heard.n - 1u;
			for (; j; j--)
				s_heard.h[j] = s_heard.h[j - 1u];
			h->freq = gVfo.freq;
			h->len_ms = 0;
			h->times = (uint8_t)(times < 255u ? times + 1u : 255u);
		}
		h->len_ms += 500u;
		h->ch = ch;
		h->side = (uint8_t)(s_active ^ (s_peek ? 1u : 0u));
	} else if (h->freq == gVfo.freq)
		h->len_ms += APP_TICK_MS;
	h->end = gAppsUptimeMs;
	since_put(gVfo.freq, ch, gAppsUptimeMs);
}

/* ---- a call while an app is open (call_tick below): the app's top bar shows it. One that has the receiver is left for
 * the call with its picture kept (s_paused), and entered again after it. */
#define CALL_MS 5000u                    /* the bar, and the pause, last this long after the call */
static bool     s_paused, s_ptt_call;    /* s_ptt_call: PTT answers the call without leaving the app */
static const AppDef_t *s_awake;          /* the open app that keeps the radio awake and lit (AWAKE_Hold) */
static uint16_t s_call_ms, s_pause_ms;

/* An app going on after it was left (apps.h APP_Background): its RAM is kept here and exchanged with the area the apps
 * share for each of its ticks. Not while the radio block or the scratch RAM is somebody else's. */
#define BG_RAM 256u
static const AppDef_t *s_bg, *s_leaving;
static const AppDef_t *s_scratch_by;     /* personal build: the app that took gScratch (SCRATCH_Get), while it may still use it */
static void          (*s_bg_tick)(bool run);
static uint8_t         s_bg_again;       /* the app that lost its RAM: started again when that is free */
static bool            s_bg_runs;
static uint32_t        s_bg_ram[BG_RAM / 4u];

static void bg_swap(void)
{
	const ModHead_t *h = MODULES_HeadOf(s_bg);

	if (s_bg_mode)
		return;
	uint32_t *p = (uint32_t *)(uintptr_t)(h->data_start & ~3u), *e = (uint32_t *)(uintptr_t)h->bss_end, *k = s_bg_ram;

	while (p < e) {
		uint32_t v = *p;
		*p++ = *k;
		*k++ = v;
	}
}

/* platform/jl_sdk/fm_glue.c: whose an app's malloc is; builds without FM have no app heap, so these do nothing */
#if !APP_FM_ENABLE
uint8_t gAppHeapMark;
void FMGLUE_AppBlocks(uint32_t from, uint32_t to) { (void)from; (void)to; }
#else
extern uint8_t gAppHeapMark;
void FMGLUE_AppBlocks(uint32_t from, uint32_t to);
#endif
static void bg_run(bool run)
{
	if (!s_bg || (!run && !s_bg_runs))
		return;
	s_bg_runs = run;
	bg_swap();
	gAppHeapMark = 3u;
#if INPUT_ENABLE
	INPUT_Foreground(false);             /* the contacts are the open app's, not the background's (app/input.c) */
#endif
	SERIAL_Foreground(false);            /* nor has it a session on the cable (app/serial.c) */
	IO_Foreground(false);                /* nor the pins, the wire or the clock (app/io.c) */
	RF_Foreground(false);                /* nor the radio (app/rf.c) */
	APPDATA_Foreground(false);           /* nor the open app's bytes (app/appdata.c) */
	HEAR_Running(s_bg_mode ? s_bg : 0);  /* a mode's RAM stays in place: it may hear; another's is swapped out (app/audiolink.h) */
	s_bg_tick(run);
	HEAR_Running(s_app);
#if INPUT_ENABLE
	INPUT_Foreground(true);
#endif
	SERIAL_Foreground(true);
	IO_Foreground(true);
	RF_Foreground(true);
	APPDATA_Foreground(true);
	gAppHeapMark = 2u;
	bg_swap();
}

void APP_BackgroundEnd(void)
{
	bg_run(false);
	if (s_bg && s_scratch_by == s_bg)
		s_scratch_by = 0;
	if (s_bg)
		s_bg_again = MODULES_Id(s_bg);
	HEAR_Reset(s_bg);                    /* the sound it heard goes with it (app/audiolink.h) */
	s_bg = 0;
	FMGLUE_AppBlocks(3, 0);              /* what it took and didn't give back */
}

const AppDef_t *APP_BackgroundDef(void) { return s_bg; }

void APP_Evicted(const AppDef_t *a)
{
	if (s_bg == a)
		APP_BackgroundEnd();
	if (s_news == a)
		s_news = 0;
	APPTX_End();                         /* it is out of the run slot: out of the air too (app/apptx.c) */
#if INPUT_ENABLE
	INPUT_Reset(a);                      /* and its contacts are the radio's again, not another app's (app/input.c) */
#endif
	SERIAL_Reset(a);                     /* and the cable is not its session any more (app/serial.c) */
	IO_Reset(a);                       /* the pins, the wire and the clock are the radio's again (app/io.c) */
	HEAR_Reset(a);                       /* and the sound it heard (app/audiolink.h) */
	LIGHT_Reset(s_light_on);          /* the flashlight and LEDs off, the backlight as it was (app/light.c) */
	s_lamp_mode = 0;                     /* or a strobe would start again by itself */
	RF_Reset(a);
	APPDATA_Reset(a);                    /* nor does its record follow it out of the run slot (app/appdata.c) */
}

uint8_t *SCRATCH_Get(uint32_t *len)
{
	PIC_ScratchLost();                   /* the remote's rich picture, if it had it (app/monpic.h) */
	APP_BackgroundEnd();                 /* who had it */
	PROGRAM_SectorDrop();                /* a picture or a font being written: its sector to the flash first (app/program.c) */
	s_scratch_by = s_leaving ? s_leaving : s_app ? s_app : s_bg;
	*len = SCRATCH_LEN;
	return gScratch;
}

static void app_close(AppsResult_t r);

uint8_t *SCRATCH_ForProgram(void)
{
	PIC_ScratchLost();
	if (s_scratch_by && s_scratch_by == s_bg)
		APP_BackgroundEnd();
	else if (s_scratch_by && s_scratch_by == s_app && !s_leaving)
		app_close(APPS_EXIT);            /* an app that is open (or paused for a call) and has it */
	s_scratch_by = 0;
	return gScratch;
}

uint8_t *SCRATCH_ForPicture(void)
{
	return s_scratch_by || UPD_Busy() || PROGRAM_SectorHeld() ? 0 : gScratch;
}

bool APP_Stay(bool on)
{
	uint8_t id = s_leaving && !s_bg_mode ? MODULES_Id(s_leaving) : 0;

	if (!on) {
		for (int i = 0; i < 2; i++)
			if (id && s_stay[i] == id)
				s_stay[i] = 0;
		return true;
	}
	if (!id || s_mode[s_active])
		return false;
	if (s_stay[s_active ^ 1u] == id)     /* one side at a time */
		s_stay[s_active ^ 1u] = 0;
	s_stay[s_active] = id;
	s_stay_freq[s_active] = gVfo.freq;
	s_mode_try = 0;                      /* it starts at the next tick, not 3 s later */
	return true;
}

bool APP_Background(void (*tick)(bool run))
{
	const ModHead_t *h = MODULES_HeadOf(s_leaving);

	if (s_bg || !h || (!s_bg_mode && h->bss_end - (h->data_start & ~3u) > BG_RAM))
		return false;
	s_bg = s_leaving;
	s_bg_tick = tick;
	s_bg_runs = true;
	return true;
}

static void app_leave(const AppDef_t *a)
{
	LIVE_App(0);                         /* its data (app/live.h); each says so itself in leave() too */
	if (s_app_scan) {                    /* a scan it started ends with it */
		s_app_scan = false;
		SCAN_Stop();
	}
	if (s_over) {                        /* the menu was over it: the menu alone from here */
		s_over = false;
		RADIO_ProbeHold(false);
	}
	if (a && !s_paused) {
		s_leaving = a;
		HEAR_Running(a);                 /* its leave() may stop what it hears */
		a->leave();
		HEAR_Running(s_app);
		s_leaving = 0;
		if (s_bg == a)
			bg_swap();
	}
	if (a && s_scratch_by == a && s_bg != a)
		s_scratch_by = 0;                /* gone, and its scratch RAM with it */
	/* Its contacts are the radio's again whether it has gone or gone to the background: a background app has no
	 * contacts (app/input.c, and the owner is this app, so only its own end). What it keyed goes on only for one that
	 * keeps running there (app/apptx.c). */
#if INPUT_ENABLE
	INPUT_Reset(a);
#endif
	SERIAL_Reset(a);
	IO_Reset(a);                       /* the pins, the wire and the clock are the radio's again (app/io.c) */
	if (!(a && s_bg == a && s_bg_mode))
		HEAR_Reset(a);                   /* and the sound it heard, but for a mode, whose code and RAM stay (app/audiolink.h) */
	LIGHT_Reset(s_light_on);          /* the flashlight and LEDs off, the backlight as it was (app/light.c) */
	s_lamp_mode = 0;                     /* or a strobe would start again by itself */
	RF_Reset(a);
	APPDATA_Reset(a);                    /* its bytes stay in the flash, but not open to it any more (app/appdata.c) */
	if (a && s_bg != a)
		APPTX_End();
	FMGLUE_AppBlocks(2, a && s_bg == a ? 3 : 0);   /* its memory: the background's now, or given back */
	s_paused = false;
}

/* The menu is over an app, and what was chosen there needs the receiver, the FM block or the run slot: the app
 * ends first, as leaving it does (FM RADIO: the FM receiver closed, the clock and the BK4819 back). The menu stays. */
static void over_end(void)
{
	const AppDef_t *a = s_app;

	if (!s_over)
		return;
	s_app = 0;
	app_leave(a);
}

/* DTMF that says which app what comes next is for: D, three digits made of its name, D */
static uint16_t app_code(const char *n)
{
	uint16_t h = 0;

	while (*n)
		h = (uint16_t)(h * 31u + (uint8_t)*n++);
	return h % 1000u;
}

/* FIND HUB (app/findhub.c) sends for 5 s every minute in the background: its busy() is that tick, its leave() ends it.
 * Not while the FM receiver, another Bluetooth app or an app that listens by itself needs the radio block or the time. */
uint32_t gFindHub[FINDHUB_LEN / 4u];

/* an app that needs the radio block (or is being written): those of the Bluetooth menu, the FM radio and UPDATE */
static bool bt_app(const AppDef_t *a)
{
	const ModHead_t *h = MODULES_HeadOf(a);

	return a && (h ? (h->flags & MOD_F_BT) != 0 : true);
}

static void find_free(const AppDef_t *but)
{
#ifdef MOD_FINDHUB                       /* FIND HUB is an app of the apps repo since 2026-12-03 */
	const AppDef_t *f = BT_LE_ENABLE ? MODULES_Find(MOD_FINDHUB) : 0;
#else
	const AppDef_t *f = 0;
#endif

	if (f && f != but)
		f->leave();
	if (but && !bt_app(but))
		return;
	bg_run(false);
#if MON_ENABLE
	if (gMonBt && (!but || !MODULES_Id(but)) && but != &APP_UPDATE)   /* FM: the same radio block */
		BT_Init(0);
#endif
}

/* The active side's mode: its app entered as that mode (gAppMode) and left to go on in the background. Ended when another
 * app opens, the side, its mode or its frequency changes, or the radio does something else (sends, scans, dual watch, the
 * FM receiver); started again 3 s later at most. */
/* The voice modes switch the receive filters off (REG_2B bits 8-10: high-pass, low-pass, de-emphasis) and leave them so, and
 * RADIO_Apply does not write that register: FM sounded wrong after a mode until the radio was restarted (Open-UV5R-Mini 6ca161e).
 * Kept here when a mode starts, and put back when it ends or does not start. */
static uint16_t s_mode_filters;
static void mode_filters_back(void)
{
	uint16_t r = BK4819_ReadRegister(0x2B);
	if ((r & 0x0700u) != s_mode_filters)
		BK4819_WriteRegister(0x2B, (uint16_t)((r & ~0x0700u) | s_mode_filters));
}

static void mode_stop(void)
{
	if (s_bg_mode && s_bg)
		APP_BackgroundEnd();
	if (s_bg_mode) {
		s_bg_again = 0;                  /* not started again as an app */
		mode_filters_back();
	}
	s_bg_mode = false;
	s_mode_run = 0;
}

/* why the mode doesn't run, once on the main screen (the side still shows the mode's name, so silence needs a reason) */
static void mode_why(const char *why)
{
	if (why && why != s_mode_why && s_screen == SCREEN_MAIN)
		APP_ModeSay(why, COLOR_WARN);
	s_mode_why = why;
}

static void mode_tick(void)
{
	uint16_t want;

	if (s_stay[s_active] && gVfo.freq != s_stay_freq[s_active])
		s_stay[s_active] = 0;            /* the side went somewhere else: the app that stayed goes */
	want = side_mode(s_active);
	bool ok = want && !s_app && !s_paused && !BCAST_On() && !gVfo.wfm && RADIO_State() != RADIO_TX && !SCAN_Active() && !s_tscan
	          && !s_dw_runs && !s_peek;
	const AppDef_t *a;
	const char *why;

	if (s_mode_run && (!ok || want != s_mode_run || gVfo.freq != s_mode_freq || !s_bg))
		mode_stop();
	if (want && gStock.raw[SET_DUAL_WATCH] && s_dw_said != want && s_screen == SCREEN_MAIN && any_mode_name(want)) {
		static char t[22];               /* a mode keeps its side: dual watch waits, and the bottom line says so */
		char *o = t;
		for (const char *q = "DW PAUSED: "; *q; ) *o++ = *q++;
		for (const char *q = any_mode_name(want); *q && o < t + 21; ) *o++ = *q++;
		*o = 0;
		APP_ModeSay(t, COLOR_WARN);
		s_dw_said = want;
	} else if (!want || !gStock.raw[SET_DUAL_WATCH])
		s_dw_said = 0;
	if (!want)
		s_mode_why = 0;
	else if (!s_app && !s_paused && RADIO_State() != RADIO_TX)   /* what keeps it off for longer than a moment */
		mode_why(SCAN_Active() || s_tscan ? "MODE OFF: SCANNING" : gVfo.wfm || BCAST_On() ? "MODE OFF: FM RADIO" : s_mode_why);
	if (!ok || s_mode_run || (s_mode_try && gAppsUptimeMs - s_mode_try < 3000u))
		return;
	s_mode_try = gAppsUptimeMs ? gAppsUptimeMs : 1u;
	if (!(a = MODULES_Find((uint8_t)want))) {
		mode_why("MODE APP NOT THERE");
		return;
	}
	if (!(a = MODULES_Ready(a, &why))) {
		mode_why(why);                   /* "UPDATE WAITING", "APP IS DAMAGED", ... */
		return;
	}
	if (s_bg)                            /* one app in the background: the mode */
		APP_BackgroundEnd();
	s_bg_again = 0;
	AUDIO_Release();                     /* the wire is the mode's */
	gAppMode = gVfo.freq;
	gAppModeIdx = want >> 8;
	s_bg_mode = true;
	s_mode_filters = BK4819_ReadRegister(0x2B) & 0x0700u;
	MODULES_Open(a);
	HEAR_Running(a);                     /* it may start hearing there (app/audiolink.h) */
	a->enter();
	app_leave(a);
	HEAR_Running(s_app);
	gAppMode = 0;
	if (s_bg == a) {
		s_mode_run = want;
		s_mode_freq = gVfo.freq;
		s_mode_why = 0;
	} else {
		s_bg_mode = false;
		mode_filters_back();
		mode_why("MODE DID NOT START");
	}
}

/* An app of the external flash is copied where it can run first. 0: it can't, and the screen says why */
static const AppDef_t *app_ready(const AppDef_t *a)
{
	const char *why;
	ModRow_t r;

	if (s_app || s_paused)               /* never what is open */
		return MODULES_HeadOf(a) || !MODULES_RowOf(a, &r) ? a : 0;
	a = MODULES_Ready(a, &why);
	if (!a) {
		note(why, COLOR_WARN);
		s_menu_say = why;
		s_redraw = true;
		RADIO_Beep(400, 120);
	}
	return a;
}

static void app_open(const AppDef_t *a)
{
	ModRow_t r;

	mode_stop();                         /* its RAM is the apps' */
	for (int i = 0; i < 2; i++)          /* another app: the one that stayed goes; itself, opened again, stays */
		if (s_stay[i] && (!a || MODULES_Id(a) != s_stay[i]))
			s_stay[i] = 0;
#if SETTINGS_ENABLE_SAVE
	keep_write();
#endif
	AUDIO_Release();                     /* the wire is the app's, if it wants it */
	if (!a) {                            /* not in this radio */
		note("APP NOT INSTALLED", COLOR_WARN);
		RADIO_Beep(400, 120);
		return;
	}
	if (!s_app && !MODULES_HeadOf(a) && MODULES_RowOf(a, &r))
		UI_PrintPadded("OPENING...", 2, 118, COLOR_INFO, COLOR_BG, 21);
	if (!(a = app_ready(a)))
		return;
	s_paused = false;
	find_free(a);
	if (a == &APP_UPDATE)
		APP_BackgroundEnd();
	sweep_end();                         /* before the app takes the receiver */
	BCAST_Stop();                        /* an app has the receiver (and the FM radio app the FM block) to itself */
	dw_end();
	SCAN_Stop();
	tscan_stop();
	RADIO_Monitor(false);
	s_app_from = s_screen;
	s_app = a;
	s_awake = 0;                         /* held again by its own enter(), if it wants it (AWAKE_Hold) */
	s_call_app = 0;
	if (s_news == a)
		s_news = 0;
	if (s_bg_again && s_bg_again == MODULES_Id(a))
		s_bg_again = 0;
	if (s_bg == a) {                     /* as it was left */
		bg_swap();
		s_bg = 0;
	} else
		MODULES_Open(a);
#if INPUT_ENABLE
	/* An app may claim the PTT contacts: set their pull-ups again (a paddle plugged in at power-on lost them). */
	GPIO_ConfigInput(PIN_PTT, true);
	GPIO_ConfigInput(PIN_PTT2, true);
	INPUT_Open(a);                       /* the contacts are this app's from here (app/input.c) */
#endif
	SERIAL_Open(a);                      /* and the cable's session, if it claims it (app/serial.c) */
	IO_Open(a);                          /* and the pins, the wire and the clock (app/io.c) */
	RF_Open(a);                          /* and the radio, if it declares APP_RF (app/rf.c) */
	APPDATA_Open(a);                     /* and its own bytes in the flash, if it is on the shelf (app/appdata.c) */
	LAUNCH_Opening(a);                   /* a message another app left for it (app/launch.c) */
	HEAR_Running(a);                     /* and the received sound, if it asks (app/audiolink.h) */
	a->enter();
	go(SCREEN_APP);
}

/* "D123D" heard on the main screen: the app it is for, for half a minute if nothing comes */
static void call_app(const char *d)
{
	ModRow_t r;
	unsigned n = 0;

	if (d[0] != 'D' || d[4] != 'D' || s_screen != SCREEN_MAIN || s_app || SCAN_Active() || s_tscan)
		return;
	for (int i = 1; i < 4; i++)
		n = n * 10u + (unsigned)(d[i] - '0');
	for (int i = 0; MODULES_Row(i, &r); i++) {
		if (!(r.shelf ? (r.flags & MOD_F_CALL) != 0 : r.def->ptt_stays) || app_code(r.name) != n)
			continue;
		if (s_peek) {                    /* the other side's */
			dw_end();
			side_switch();
		}
		app_open(r.def);
		if (!s_app)
			return;
		s_call_app = 30000;
		sleep_wake();
		light_wake();
		return;
	}
}

#if MON_ENABLE
#define PAIR_MS 120000u
static uint32_t s_pair_ms;               /* gAppsUptimeMs when pairing mode ends */

#define BT_APPLY_MS 400u
static uint16_t s_bt_due;                /* ms until the menu's BLUETOOTH value is applied; 0: nothing waits */

/* BLUETOOTH in the menu. On: a phone can pair for two minutes; after that the link is for those that have */
static void bt_apply(void)
{
	s_bt_due = 0;
	gMonBt = s_bt_on;
	BT_SetPairable(s_bt_on);
	s_pair_ms = gAppsUptimeMs + PAIR_MS;
	if (s_bt_on)
		note("PAIR YOUR PHONE NOW", COLOR_INFO);
	else if (!bt_app(s_app))
		BT_Init(0);
}

/* The value changed. Starting and stopping the controller stops this loop, and a key tapped meanwhile is not seen, so
 * bg_tick applies it once the keys have been let go for BT_APPLY_MS: UP or DOWN held on the row does it once too.
 * PTT counts as a key there, and so does any transmission: the start would stop the loop in the middle of one, with
 * the time-out timer, the key tones and PTT's release not looked at meanwhile. */
static void bt_switch(void)
{
	s_bt_due = BT_APPLY_MS;
}

/* Not in BT SERIAL and BT CHIRP: they have a pairing mode and a line for it, and are for anybody */
static void bt_pair_tick(void)
{
	static char pin[12] = "CODE ";
	static bool shown;
	bool theirs = s_app && (s_app == MODULES_Find(MOD_BTSERIAL) || s_app == MODULES_Find(MOD_BTCHIRP));
	int32_t pk = theirs ? -1 : BT_Passkey();

	BT_Private(gMonBt && !theirs);
	if (theirs)
		return;
	if (BT_Pairable() && BT_PairState() == BT_PAIR_PAIRED) {
		note("PHONE PAIRED", COLOR_ACCENT);
		BT_SetPairable(false);
	} else if (BT_Pairable() && pk < 0 && (int32_t)(gAppsUptimeMs - s_pair_ms) >= 0)
		BT_SetPairable(false);           /* not under a code being typed: the link would be ended 20 s after it began (bt_le.c) */
	if (pk >= 0) {                       /* typed on the phone */
		for (int i = 10; i >= 5; i--, pk /= 10)
			pin[i] = (char)('0' + pk % 10);
		note(pin, COLOR_WARN);
		sleep_wake();
		light_wake();
		if (!shown && s_app)
			app_close(APPS_EXIT);
		if (!shown && s_screen != SCREEN_MAIN)
			go(SCREEN_MAIN);
		shown = true;
	} else if (shown) {
		shown = false;
		if (s_note == pin)               /* the phone dropped the pairing before it was typed: the code stays 30 s (issue 134) */
			s_note_ms = BT_PairState() == BT_PAIR_PAIRED ? 0u : 30000u;
	}
}
#else
static void bt_switch(void) {}
#endif

/* the remote control's link, and the app in the background */
static void bg_tick(void)
{
	bool taken = BCAST_On() || bt_app(s_app);
#if MON_ENABLE
	static uint32_t alone;

	if (BT_IsConnected() || taken)
		alone = gAppsUptimeMs;
	if (s_bt_due) {
		if (s_key_held != KEY_INVALID || s_ptt_down || RADIO_State() == RADIO_TX)
			s_bt_due = BT_APPLY_MS;
		else if (s_bt_due > APP_TICK_MS)
			s_bt_due = (uint16_t)(s_bt_due - APP_TICK_MS);
		else
			bt_apply();
	}
	if (gMonBt && (!taken || s_app == &APP_UPDATE)) {
		if (gMonBt == 2 && gAppsUptimeMs - alone > 300000u)   /* on by itself, and off by itself */
			gMonBt = 0;
		BT_Init(gMonBt ? MON_BtReceive : 0);
	}
	if (gMonBt < 2 && gMonBt != s_bt_on && !s_bt_due && !CRASH_Safe())   /* BT SERIAL's 9 */
		s_bt_on = gMonBt;
	bt_pair_tick();
#endif
	if (s_bg)
		bg_run(!taken);
	else if (s_bg_again && !s_app && !taken) {
		const AppDef_t *a = MODULES_Find(s_bg_again);
		s_bg_again = 0;
		if (a && (a = app_ready(a)) != 0) {
			MODULES_Open(a);
			HEAR_Running(a);
			a->enter();
			app_leave(a);
			HEAR_Running(s_app);
		}
	}
	if (s_call_app && s_app && (s_call_app = s_call_app > APP_TICK_MS ? (uint16_t)(s_call_app - APP_TICK_MS) : 0) == 0)
		app_close(APPS_EXIT);
}

/* the app is done: its result says where to go */
static void app_close(AppsResult_t r)
{
	const AppDef_t *a = s_app;

	s_app = 0;
	TEXT_End();                          /* a field it was typing in is gone */
	app_leave(a);
	if (r == APPS_TUNE) {                /* the VFO on that frequency (VFO mode, no shift) */
		s_mr = false;
		s_ch = -1;
		gVfo.tx_freq = 0;
		gVfo.rx_only = false;
		vfo_retune(gAppsTune);
		RADIO_Apply();
		go(SCREEN_MAIN);
	} else if (r == APPS_CHANNEL && gAppsChannel >= 0) {
		vfo_keep();
		s_mr = true;
		channel_show(gAppsChannel);
		go(SCREEN_MAIN);
	} else if (r == APPS_CHANNEL || r == APPS_EXIT)
		go(a != 0 && (s_app_from == SCREEN_MENU || s_app_from == SCREEN_ABOUT) ? s_app_from : SCREEN_MAIN);
}

static void menu_open(int sec, int id);

/* MENU on a row: rows that act at once, rows that ask first (SAVE CH, DEL CH), or edit with UP/DOWN. */
static void menu_enter(void)
{
	if (s_menu_sel >= M_APP0) {
		if (s_over && menu_app(s_menu_sel) == s_app) {
			menu_leave();                /* the app the menu is over: back to it, as it is */
			return;
		}
		over_end();
		app_open(menu_app(s_menu_sel));
		return;
	}
	switch (s_menu_sel) {
#if KEYTEST_ENABLE
	case M_KEYTEST:
		KEYTEST_Run();
		s_redraw = true;
		return;
#endif
	case M_ABOUT:
		go(SCREEN_ABOUT);
		return;
	case M_BTNMAP:
		menu_open(SEC_MAP, M_EQ_PRESS);
		return;
	case M_BATRST:
		s_menu_rst = true;
		return;
	case M_CHZONES:                      /* MENU: choose a zone; MENU again puts the channel in it or takes it out */
#if SETTINGS_ENABLE_SAVE
		if (!s_xf_ok || !s_zones || !s_mr || s_ch < 0) {
			RADIO_Beep(400, 120);
			return;
		}
		if (!s_menu_edit) {
			s_menu_edit = true;
			s_zpick = 0;
			return;
		}
		if (s_zpick >= s_zones || !ZONES_Member(s_zpick, (unsigned)s_ch, !ZONES_Has(s_zpick, (unsigned)s_ch)))
			note("SAVE FAILED", COLOR_TX);
		zones_reload();
		if (s_mr && SCAN_Active()) scan_map();
		if (!s_zones)
			s_menu_edit = false;
#else
		RADIO_Beep(400, 120);
#endif
		return;
	case M_SLEEPNOW:
		s_sleep_now = true;              /* sleep_tick sleeps once MENU is let go */
		menu_leave();
		return;
	case M_NAME: case M_CHNAME:
#if SETTINGS_ENABLE_SAVE
		if (!s_xf_ok || (s_menu_sel == M_CHNAME && (!s_mr || s_ch < 0))) {
			RADIO_Beep(400, 120);
			return;
		}
		if (!s_menu_edit) {                  /* start: typing after the name as it is (ui/textentry.h) */
			const char *was = s_menu_sel == M_NAME ? gRadioName : s_ch_name;
			int k = 0;
			for (; k < 12 && was[k]; k++)
				s_name_buf[k] = was[k];
			s_name_buf[k] = 0;
			TEXT_Start(&s_name_te, s_name_buf, 12, TEXT_NAME);
			s_name_cur = (int8_t)(k < 12 ? k : 11);
			s_menu_edit = 1;
			return;
		}
		TEXT_End();
		s_menu_edit = 0;                     /* MENU again: save it (trailing spaces dropped) */
		if (put_name(s_menu_sel, s_name_buf))
			note("SAVE FAILED", COLOR_TX);
		else
			note("NAME SAVED", COLOR_ACCENT);
#else
		RADIO_Beep(400, 120);
#endif
		return;
	case M_FREQ:
		if (s_menu_edit && s_freq_n) {       /* digits typed but not all 6: the rest are 0, as on the main screen */
			uint32_t khz = s_freq_khz;
			for (int k = s_freq_n; k < 6; k++)
				khz *= 10u;
			s_freq_n = 0;
			if (FREQ_OK(khz * 100u)) {
				vfo_retune(khz * 100u);
				RADIO_Apply();
			} else
				RADIO_Beep(400, 120);
		}
		s_freq_n = 0;
		s_menu_edit = !s_menu_edit;
		return;
	case M_SCAN:
		over_end();
		scan_start(+1);
		go(SCREEN_MAIN);
		return;
	case M_TSCAN:                        /* not in the menu now (FREQ COPY's 0); the id stays for the link */
		over_end();
		copy_start(false);
		return;
	case M_FCOPY:
		over_end();
		copy_start(true);
		return;
#if SETTINGS_ENABLE_SAVE
	case M_CHSAVE:
		if (!s_xf_ok) {
			RADIO_Beep(400, 120);
			return;
		}
		if (!s_menu_edit) {
			s_ch_pick = s_mr && s_ch >= 0 ? s_ch : first_free_channel();
			s_ch_typed = false;
			s_menu_edit = 1;
			return;
		}
		s_menu_edit = 0;
		if (channel_write(s_ch_pick) == 0) {
			note("CHANNEL SAVED", COLOR_ACCENT);
			if (s_mr && s_ch_pick == s_ch)
				channel_show(s_ch);
		} else
			note("CHANNEL SAVE FAILED", COLOR_TX);
		menu_done();
		return;
	case M_CHDEL:
		if (!s_mr || s_ch < 0) {
			RADIO_Beep(400, 120);
			return;
		}
		if (!s_menu_edit) {
			s_menu_edit = 1;
			return;
		}
		s_menu_edit = 0;
		if (CHANNEL_Delete((uint16_t)s_ch) == 0) {
			int n = CHANNEL_Next(s_ch, +1);
			note("CHANNEL DELETED", COLOR_WARN);
			if (n >= 0)
				channel_show(n);
			else {                           /* no channel left: back to VFO */
				scan_end();                  /* an app's channel scan does not go on as a VFO scan */
				s_mr = false;
				s_ch = -1;
				gVfo.tx_freq = 0;
				gVfo.rx_only = false;
				RADIO_Apply();
			}
			if (s_mr && SCAN_Active()) scan_map();
		} else
			note("DELETE FAILED", COLOR_TX);
		menu_done();
		return;
	case M_SCANADD: {
		Channel_t c;
		if (!s_mr || s_ch < 0 || !CHANNEL_Load((uint16_t)s_ch, &c)) {
			RADIO_Beep(400, 120);
			return;
		}
		c.scan = !c.scan;
		if (CHANNEL_Save((uint16_t)s_ch, &c))
			note("SAVE FAILED", COLOR_TX);
		if (s_mr && SCAN_Active()) scan_map();
		return;
	}
#else
	case M_CHSAVE: case M_CHDEL: case M_SCANADD:
		RADIO_Beep(400, 120);
		return;
#endif
	default:
		s_menu_edit = !s_menu_edit;
		s_freq_n = 0;
		s_ch_typed = false;
		return;
	}
}

static void menu_open(int sec, int id)
{
	s_menu_sec = (int8_t)sec;
	s_menu_sel = (uint8_t)id;
	s_menu_edit = 0;
	s_redraw = true;
}

/* item number n (1-based, across the sections) */
static void menu_jump(int n)
{
	for (int sec = 0; sec < SEC_COUNT; sec++) {
		int first = sec_first_num(sec);
		if (n >= first && n < first + sec_len(sec)) {
			menu_open(sec, sec_item(sec, n - first));
			return;
		}
	}
	RADIO_Beep(400, 120);
}

/* MENU on DELETE?: only the radio's own key, like every write to its flash */
static void menu_delete(void)
{
	const AppDef_t *a = menu_app(s_menu_sel);
	int r = sec_row(s_menu_sec, s_menu_sel);

	if (KEYBOARD_Poll() == KEY_INVALID) {
		s_menu_say = "PRESS IT ON THE RADIO";
		return;
	}
	if (s_over && a == s_app)
		over_end();                      /* the app the menu is over: closed before it is taken out */
	s_menu_say = UPD_Delete(a);
	if (s_menu_say) {
		RADIO_Beep(400, 120);
		return;
	}
	s_menu_say = "DELETED";
	if (!sec_len(s_menu_sec))
		s_menu_sec = -1;
	else
		s_menu_sel = sec_item(s_menu_sec, r < sec_len(s_menu_sec) ? r : sec_len(s_menu_sec) - 1);
	s_redraw = true;
}

/* Learned full-battery voltage, compatible with PR #94's BATT CAL record. */
#define BATT_REC (MODE_REC + 32u)

static void batcal_load(void)
{
	uint8_t r[4];

	EXTFLASH_Read(BATT_REC, r, sizeof r);
	if (r[0] == 'B' && r[3] == 'C' && r[2] == (uint8_t)~r[1])
		(void)BATTERY_SetFull(r[1]);
}

/* Only a confirmed increase writes flash. If it fails, qualify the increase again before retrying. */
static void batcal_save(uint8_t before)
{
#if SETTINGS_ENABLE_SAVE
	uint8_t raw = BATTERY_Full();

	if (gAppsFlashOk && raw != before) {
		uint8_t r[CHANNEL_SIZE] = { 'B', raw, (uint8_t)~raw, 'C' };

		if (STORE_Put(BATT_REC, r))
			(void)BATTERY_SetFull(before);
	}
#else
	(void)before;
#endif
}

static void batcal_reset(void)
{
	if (KEYBOARD_Poll() == KEY_INVALID) {    /* a key pressed over the link does not count */
		RADIO_Beep(400, 120);
		return;
	}
	(void)BATTERY_SetFull(0);
	s_menu_say = "RESET";
#if SETTINGS_ENABLE_SAVE
	{
		uint8_t r[CHANNEL_SIZE] = { 0 };

		if (!gAppsFlashOk || STORE_Put(BATT_REC, r))
			s_menu_say = "NOT KEPT";
	}
#endif
}

/* ISLAND's list: UP and DOWN go through it and round, 1-9 open that row, # the settings, 0 and * go five rows down or up. */
static void key_grid(KEY_Code_t k)
{
	int d = KEY_Digit(k);
	unsigned n = grid_count();
	GridItem_t g = { G_NONE, 0, 0, 0, 0 };

	if (k == KEY_ACT_EXIT) {
		menu_leave();
		return;
	}
	if (k == KEY_ACT_UP || k == KEY_ACT_DOWN)
		s_grid_sel = (uint8_t)((s_grid_sel + (k == KEY_ACT_UP ? n - 1u : 1u)) % n);
	else if (k == KEY_0)                 /* a screenful down, or up */
		s_grid_sel = (uint8_t)(s_grid_sel + ISL_LIST_ROWS < n ? s_grid_sel + ISL_LIST_ROWS : n - 1u);
	else if (k == KEY_STAR)
		s_grid_sel = (uint8_t)(s_grid_sel > ISL_LIST_ROWS ? s_grid_sel - ISL_LIST_ROWS : 0);
	else if (d >= 1 || k == KEY_HASH || k == KEY_ACT_MENU) {
		unsigned i = d >= 1 ? (unsigned)d - 1u : s_grid_sel;
		if (k == KEY_HASH)
			for (i = 0; grid_item(i).kind != G_SETTINGS; i++)
				;
		g = grid_item(i);
		if (g.kind != G_NONE)
			s_grid_sel = (uint8_t)i;
	}

	switch (g.kind) {
	case G_APP:
		s_menu_sel = (uint8_t)(M_APP0 + g.at);
		menu_enter();
		break;
	case G_SEC:
		s_grid = false;
		s_grid_from = true;
		menu_open(g.at, sec_item(g.at, 0));
		break;
	case G_SETTINGS:
		s_grid = false;
		s_menu_page_sel = (uint8_t)page_sec(0);
		s_redraw = true;
		break;
	default: break;
	}
	if (s_screen == SCREEN_MENU)
		menu_show();
}

static void key_menu(KEY_Code_t k)
{
	int d = KEY_Digit(k);

	s_menu_say = 0;
	if (s_batt_page) {
		if (KEY_BASE(k) == KEY_ACT_EXIT) {
			s_batt_page = false;
			s_redraw = true;
		}
		return;
	}
	if (s_grid && s_menu_sec < 0) {
		key_grid(KEY_BASE(k));
		return;
	}
	if (s_menu_rst) {
		s_menu_rst = false;
		if (k == KEY_ACT_MENU)
			batcal_reset();
		menu_show();
		return;
	}
	if (s_menu_del) {
		s_menu_del = false;
		if (k == KEY_ACT_MENU)
			menu_delete();
		menu_show();
		return;
	}
	if (k == KEY_LONG(KEY_ACT_EXIT)) {
		ModRow_t r;
		s_menu_num_len = 0;
		s_menu_del = menu_on_app();
		if (s_menu_del && MODULES_RowOf(menu_app(s_menu_sel), &r) && MODULES_Firmware(&r)) {
			s_menu_del = false;          /* the firmware's own app: no DELETE? to say yes to (UPD_Delete refuses it too) */
			s_menu_say = "PART OF THE FIRMWARE";
			RADIO_Beep(400, 120);
		}
		menu_show();
		return;
	}

	if (s_menu_sec == SEC_APPS && gUiStyle == UI_STYLE_ISLAND && (d >= 0 || k == KEY_STAR)) {   /* as in the menu's list */
		int n = sec_len(SEC_APPS), at = sec_row(SEC_APPS, s_menu_sel);
		if (d > n)
			return;
		at = d >= 1 ? d - 1 : d == 0 ? at + ISL_LIST_ROWS : at - ISL_LIST_ROWS;
		s_menu_sel = sec_item(SEC_APPS, at < 0 ? 0 : at < n ? at : n - 1);
		if (d < 1) {
			menu_show();
			return;
		}
		k = KEY_ACT_MENU;
		d = -1;
	}

	/* An item number typed on any page (not while a value is edited): two digits, or one and MENU */
	if (s_menu_num_len && d < 0) {
		s_menu_num_len = 0;
		if (k == KEY_ACT_MENU)
			menu_jump(s_menu_num);
		menu_show();
		if (k == KEY_ACT_MENU || k == KEY_ACT_EXIT)
			return;
	}
	if (d >= 0 && !s_menu_edit) {
		s_menu_num = (uint8_t)(s_menu_num_len ? s_menu_num * 10 + d : d);
		s_menu_num_len++;
		if (s_menu_num_len >= 2 || s_menu_num * 10 > menu_total()) {
			s_menu_num_len = 0;
			menu_jump(s_menu_num);
		}
		menu_show();
		return;
	}

	if (s_menu_sec < 0) {                /* the first page */
		s_grid_from = false;
		if (k == KEY_ACT_EXIT && gUiStyle == UI_STYLE_ISLAND) {
			s_grid = true;               /* back to the list */
			s_redraw = true;
		} else if (k == KEY_ACT_EXIT)
			menu_leave();
		else if (k == KEY_ACT_MENU) {
			if (s_menu_page_sel == PAGE_BATT) {
				s_batt_page = true;
				s_redraw = true;
			} else if (s_menu_page_sel >= SEC_TOP)
				go(SCREEN_ABOUT);
			else
				menu_open(s_menu_page_sel, sec_item(s_menu_page_sel, 0));
		} else if (k == KEY_ACT_UP || k == KEY_ACT_DOWN)
			s_menu_page_sel = (uint8_t)page_sec((page_row(s_menu_page_sel) + page_count() + (k == KEY_ACT_UP ? -1 : 1)) % page_count());
		if (s_screen == SCREEN_MENU)
			menu_show();
		return;
	}

	if (k == KEY_ACT_EXIT) {
		if (s_menu_edit) {
			if (naming())
				TEXT_End();
			s_menu_edit = 0;                 /* a name or typed frequency being edited is dropped */
			s_freq_n = 0;
		} else if (s_menu_sec == SEC_MAP)
			menu_open(SEC_SYSTEM, M_BTNMAP);
		else {
			s_menu_page_sel = (uint8_t)s_menu_sec;
			s_menu_sec = -1;
			s_grid = gUiStyle == UI_STYLE_ISLAND && (s_grid_from || page_sec(page_row(s_menu_page_sel)) != s_menu_page_sel);
			s_redraw = true;
		}
	} else if (k == KEY_ACT_MENU && gUiStyle == UI_STYLE_ISLAND && !s_menu_edit && menu_onoff(s_menu_sel)) {
		menu_change(s_menu_sel, +1);
	} else if (k == KEY_ACT_MENU) {
		menu_enter();
		if (s_screen != SCREEN_MENU)
			return;
	} else if (k == KEY_ACT_UP || k == KEY_ACT_DOWN) {
		int dir = k == KEY_ACT_UP ? -1 : 1;
		if (s_menu_edit)
			menu_change(s_menu_sel, -dir);
		else {
			int n = sec_len(s_menu_sec) ? sec_len(s_menu_sec) : 1;
			int r = (sec_row(s_menu_sec, s_menu_sel) + n + dir) % n;
			s_menu_sel = sec_item(s_menu_sec, r);
		}
	} else if (naming() && (k == KEY_STAR || k == KEY_HASH || d >= 0)) {
		/* keypad letters (ui/textentry.h): digits type, * deletes, # (F) letters <-> numbers */
		TEXT_Key(&s_name_te, k, SYSTEM_Ms());
		s_name_cur = (int8_t)(s_name_te.len < 12 ? s_name_te.len : 11);
	} else if (d >= 0 && s_menu_edit && s_menu_sel == M_FREQ) {
		/* MHz then kHz, 6 digits as on the main screen; the 6th tunes */
		s_freq_khz = s_freq_n ? s_freq_khz * 10u + (uint32_t)d : (uint32_t)d;
		if (++s_freq_n == 6) {
			s_freq_n = 0;
			if (FREQ_OK(s_freq_khz * 100u)) {
				vfo_retune(s_freq_khz * 100u);
				RADIO_Apply();
			} else
				RADIO_Beep(400, 120);
		}
	} else if (d >= 0 && s_menu_edit && (s_menu_sel == M_SCANLO || s_menu_sel == M_SCANHI)) {
		/* three digits: MHz; 000 is the whole range */
		s_freq_khz = s_freq_n ? s_freq_khz * 10u + (uint32_t)d : (uint32_t)d;
		if (++s_freq_n == 3) {
			s_freq_n = 0;
			scan_range_set(s_menu_sel == M_SCANLO, s_freq_khz);
		}
	} else if (d >= 0 && s_menu_edit && s_menu_sel == M_OFFSET) {
		/* typed in kHz: 6 0 0 = 600 kHz, 5 0 0 0 = 5 MHz */
		int sh = vfo_shift();
		uint32_t khz = s_ch_typed ? vfo_offset() / 100u : 0;
		khz = khz * 10u + (uint32_t)d;
		if (khz > 99999u)
			khz = (uint32_t)d;
		s_offset = khz * 100u;
		s_ch_typed = true;
		if (sh)
			shift_set(sh);
	}
#if SETTINGS_ENABLE_SAVE
	else if (d >= 0 && s_menu_edit && s_menu_sel == M_CHSAVE) {
		/* typed channel number, 1-999 */
		int n = s_ch_typed ? s_ch_pick + 1 : 0;
		n = n * 10 + d;
		if (n > (int)CHANNEL_COUNT)
			n = d;
		s_ch_pick = n ? n - 1 : 0;
		s_ch_typed = true;
	}
#endif
	menu_show();
}
/* press events, with repeat for UP/DOWN after 0.5 s */
static KEY_Code_t s_key_held = KEY_INVALID;
#if MON_ENABLE
/* Keys pressed from the PC (!key), one after the other with a let-go between, so fast presses all count. */
#define MON_KEYS   8u
#define MON_GAP_MS 40u                   /* no key between two: longer than the debounce */
static struct { KEY_Code_t k; uint16_t ms; } s_mon_keys[MON_KEYS];
static uint8_t s_mon_w, s_mon_r;         /* counts of keys put in and done with */
static uint16_t s_mon_gap;
static bool s_key_remote;                /* the key down now came from the PC, not from the keypad (key_event) */

void APP_MonKey(KEY_Code_t k, uint16_t ms)
{
	if ((uint8_t)(s_mon_w - s_mon_r) >= MON_KEYS)
		return;
	s_mon_keys[s_mon_w % MON_KEYS].k = k;
	s_mon_keys[s_mon_w % MON_KEYS].ms = ms;
	s_mon_w++;
}

/* the key held for the PC now, else what the keypad says */
static KEY_Code_t mon_key(KEY_Code_t raw)
{
	uint16_t *ms = &s_mon_keys[s_mon_r % MON_KEYS].ms;

	if (s_mon_gap) {
		s_mon_gap = s_mon_gap > APP_TICK_MS ? (uint16_t)(s_mon_gap - APP_TICK_MS) : 0;
		return raw;
	}
	if (s_mon_r == s_mon_w)
		return raw;
	raw = s_mon_keys[s_mon_r % MON_KEYS].k;
	s_key_remote = true;
	if (*ms > APP_TICK_MS)
		*ms = (uint16_t)(*ms - APP_TICK_MS);
	else {
		s_mon_r++;
		s_mon_gap = MON_GAP_MS;
	}
	return raw;
}
#define KEY_REMOTE s_key_remote
#else
#define KEY_REMOTE false
#endif
static bool       s_wait_release;
static bool       s_key_dark;            /* the key down now only lit a dark screen: it is no one's (APP_Tick) */

/* Most keys act when pressed. Keys with a second job held act when let go if they were let go soon enough, or as
 * KEY_LONG(key) once held KEY_LONG_MS (as on the UV-K5): EXIT (held: the key help; on an app in the menu: delete it),
 * the lamp with LAMP HOLD set, * (held: the key lock, printed on the key), and on the main screen the digits, # (F;
 * held: F lock) and the keys with a hold in BUTTON MAP (key_fn). */
static bool key_holds(KEY_Code_t k)
{
	if (k == KEY_STAR || (k == KEY_ACT_LAMP && s_key_act[K_LAMPHOLD] != KA_NONE))
		return true;
	if (s_screen == SCREEN_MAIN && SCAN_Active())   /* scanning: a key stops it when it goes down, not when let go (personal
	                                      * build); 0 skips the channel, held its zone */
		return k == KEY_0 && zone_skips();
	if (k == KEY_ACT_EXIT)               /* not where it answers a question or closes the help. UPDATE takes only a key that
	                                      * is down (updater.c key): let go, its EXIT for LATER was not heard */
		return s_screen != SCREEN_HELP && !(s_screen == SCREEN_MENU && (s_menu_del || s_menu_rst || s_menu_num_len))
		       && !(s_screen == SCREEN_APP && s_app == &APP_UPDATE);
	return s_screen == SCREEN_MAIN && (KEY_Digit(k) >= 0 || k == KEY_HASH || (k == KEY_ACT_AB && s_key_act[K_AB])
	                                   || (k == KEY_ACT_VM && s_key_act[K_VM]) || (k == KEY_ACT_MENU && s_key_act[K_MENU]));
}

static KEY_Code_t key_event(void)
{
	static KEY_Code_t last = KEY_INVALID, queued = KEY_INVALID, cand = KEY_INVALID;
	static uint16_t held, rep, cand_ms, at;   /* ms; at: when the keys were last read */
	static bool pend, fired;             /* last waits for its let-go; its held job was done (or not wanted) */
	KEY_Code_t raw = KEYBOARD_Poll(), k, out = KEY_INVALID;
	uint16_t now = (uint16_t)SYSTEM_Ms(), dt = (uint16_t)(now - at);

	at = now;
	if (dt > 250u)
		dt = 250u;
#if MON_ENABLE
	raw = mon_key(raw);
#endif

	/* a new reading counts once it has stayed KEY_DEBOUNCE_MS (the loop polls every few ms now). When the last
	 * reading was long ago (a scan's sweep, a full redraw) it counts at once: the readings are then further apart
	 * than a key's bounce, and waiting for a second one lost short taps (personal build, 2026-12-18). The time is
	 * that between the two readings, not the last tick's length: the keys are read late in the tick, so a long tick
	 * could be followed by a reading 2 ms after the last one, and that counted at once with no second look */
	if (raw != cand) {
		cand = raw;
		cand_ms = dt >= KEY_DEBOUNCE_MS / 2u ? KEY_DEBOUNCE_MS : 0;
	} else if (cand_ms < KEY_DEBOUNCE_MS)
		cand_ms = (uint16_t)(cand_ms + dt);
	k = cand_ms >= KEY_DEBOUNCE_MS ? cand : last;

	s_key_held = k;
	if (k == KEY_INVALID) {
		s_key_dark = false;
#if MON_ENABLE
		s_key_remote = false;
#endif
	}
	if (s_wait_release) {                    /* a key held since power-on: nothing until it is let go */
		if (k == KEY_INVALID)
			s_wait_release = false;
		last = queued = KEY_INVALID;
		pend = false;
		return KEY_INVALID;
	}
	if (queued != KEY_INVALID) {             /* a press that came with another key's let-go */
		out = queued;
		queued = KEY_INVALID;
		return out;
	}
	if (k != last) {
		if (pend && !fired)
			out = last;                      /* let go soon enough: the tap */
		last = k;
		held = rep = 0;
		pend = fired = false;
		if (k != KEY_INVALID) {
			if (key_holds(k))
				pend = true;
			else if (out == KEY_INVALID)
				return k;
			else
				queued = k;
		}
		return out;
	}
	if (k == KEY_INVALID)
		return KEY_INVALID;
	held = (uint16_t)(held + APP_TICK_MS < 60000u ? held + APP_TICK_MS : 60000u);
	if (RADIO_State() == RADIO_TX)
		fired = true;                        /* a key held for its DTMF tone does nothing when let go */
	if ((k == KEY_ACT_UP || k == KEY_ACT_DOWN) && held >= 500u) {   /* repeat after 0.5 s, 10 a second */
		if ((rep = (uint16_t)(rep + APP_TICK_MS)) >= 100u) {
			rep = (uint16_t)(rep - 100u);
			return k;
		}
	}
	if (pend && !fired && k == KEY_STAR && held >= KEY_LOCK_MS) {
		fired = true;
		return KEY_ACT_LOCK;                 /* * held: lock or unlock the keys */
	}
	if (pend && !fired && k != KEY_STAR && held >= KEY_LONG_MS) {
		fired = true;
		return KEY_LONG(k);
	}
	return KEY_INVALID;
}

/* ------------------------------------------------------------------------------------------- key help */
/* EXIT held, on any screen: what the keys do there (Sean, 2026-11-27; the lamp key until 2026-12-23, which has a hold of
 * its own in BUTTON MAP now). EXIT goes back. On an app in the menu EXIT held deletes it instead. */
static Screen_t s_help_from;
static uint8_t  s_help_top, s_help_rows;     /* the table's first row on the screen, and how many it has */

static bool help_key(KEY_Code_t k)
{
	return k == KEY_LONG(KEY_ACT_EXIT) && !(s_screen == SCREEN_MENU && menu_on_app());
}

static void help_open(void)
{
	if (s_screen != SCREEN_HELP)
		s_help_from = s_screen;
	s_help_top = 0;
	s_screen = SCREEN_HELP;
	s_redraw = true;
}

static void help_close(void)
{
	s_screen = s_help_from;
	s_redraw = true;
}

static const char HELP_MAIN[] =
	"HOLD, OR F THEN KEY:\n"
	"1  STEP\n"
	"2  A/B\n"
	"3  VFO/MR\n"
	"4  FREQ COPY\n"
	"5  SDR\n"
	"6  POWER\n"
	"7  VOX (F ONLY)\n"
	"8  VIEW\n"
	"9  MONITOR\n"
	"0  FM RADIO\n"
	"F UP/DN  SQUELCH\n"
	"SHORT PRESS:\n"
	"#  F\n"
	"*  W/N\n"
	"WHILE SCANNING:\n"
	"UP/DN  GO ON THAT WAY\n"
	"0  SKIP\n"
	"HOLD 0  SKIP ITS BANK\n"
	"1  UNSKIP\n"
	"AFTER F:\n"
	"A/B  REVERSE\n"
	"V/M  CH TO VFO\n"
	"HOLD #  F LOCK\n"
	"HOLD *  KEY LOCK\n"
	"HOLD EXIT  THIS PAGE";

static const char HELP_TSCAN[] =
	"THE TONE ON THE VFO:\n"
	"WAITS FOR A SIGNAL\n"
	"MENU  SAVE THE TONE\n"
	"  (TONE SAVE: RX/TX)\n"
	"UP/DN  LOOK AGAIN\n"
	"0  A RADIO UP CLOSE\n"
	"EXIT  BACK, TONES\n"
	"  AS THEY WERE\n"
	"HOLD EXIT  THIS PAGE";

static const char HELP_FCOPY[] =
	"KEY A RADIO UP CLOSE:\n"
	"ITS FREQUENCY, TONE\n"
	"#  BAND UHF VHF 350\n"
	"0  THE TONE ON THE VFO\n"
	"MENU  SAVE: VFO OR CH\n"
	"  UP/DN 0-9  CHANNEL\n"
	"* UP/DN  COPY AGAIN\n"
	"EXIT  BACK\n"
	"HOLD EXIT  THIS PAGE";

static const char HELP_MENU[] =
	"UP/DN  MOVE\n"
	"0-9  ITEM NUMBER\n"
	"MENU  OPEN / SET\n"
	"EXIT  BACK\n"
	"HOLD EXIT  DELETE APP\n"
	"#  F ON/OFF\n"
	"HOLD *  KEY LOCK\n"
	"HOLD EXIT  THIS PAGE";

/* added under every app's own */
static const char HELP_APP[] =
	"#  F ON/OFF";

/* BUTTON MAP's buttons as rows of the help. app 0: every one that does something, as on the main screen; else only
 * those that open this app, which work from the main screen. */
static void help_buttons(const AppDef_t *app)
{
	static const char *const KEY[K_COUNT] = { "=  ", "X2 =  ", "HOLD =  ", "LAMP  ", "HOLD A/B  ", "HOLD V/M  ",
	                                          "HOLD MENU  ", "HOLD LAMP  " };
	static const uint8_t ORDER[K_COUNT] = { K_EQ, K_EQ2, K_EQHOLD, K_LAMP, K_LAMPHOLD, K_AB, K_VM, K_MENU };   /* as BUTTON MAP */
	bool head = false;

	for (int o = 0; o < K_COUNT; o++) {
		int k = ORDER[o];
		uint8_t a = s_key_act[k];
		SetItem_t it = { .var = &s_key_act[k], .list = L_KEYACT, .style = SET_KEYS };
		char line[40], b[8];
		int i;

		if (a == KA_NONE || (app && (a < KA_APP0 || MODULES_Find((uint8_t)(a - KA_APP0)) != app)))
			continue;
		i = set_index(&it);
		if (i < 0)                       /* an app that is not in the radio now */
			continue;
		if (!head)
			UI_HelpAdd(app ? "FROM MAIN SCREEN:" : "YOUR BUTTONS:");
		head = true;
		copy_text(line, KEY[k], 16);
		unsigned n = 0;
		while (line[n])
			n++;
		copy_text(line + n, a == KA_LAMP ? "LIGHT" : set_label(&it, (uint8_t)i, b), sizeof line - n - 1u);
		UI_HelpAdd(line);
	}
}

static void draw_help(void)
{
	const char *lines = HELP_MAIN, *more = 0, *title = "MAIN";

	if (s_help_from == SCREEN_MENU || s_help_from == SCREEN_ABOUT) {
		lines = HELP_MENU;
		title = "MENU";
	} else if (s_help_from == SCREEN_TSCAN) {
		lines = s_copy_full ? HELP_FCOPY : HELP_TSCAN;
		title = "FREQ COPY";
	} else if (s_help_from == SCREEN_APP && s_app) {
		title = s_app->name;
		lines = s_app->help;
		more = HELP_APP;
	}
	UI_HelpBegin(title, s_help_top);
	if (lines == HELP_MAIN)
		help_buttons(0);
	UI_HelpAdd(lines);
	UI_HelpAdd(more);
	if (more || lines == HELP_MENU) {
		if (s_key_act[K_LAMP] == KA_LAMP)
			UI_HelpAdd("LAMP  LIGHT");
		if (s_key_act[K_LAMPHOLD] == KA_LAMP)
			UI_HelpAdd("HOLD LAMP  LIGHT");
	}
	if (more)
		help_buttons(s_app);
	s_help_rows = (uint8_t)UI_HelpEnd();
}

/* ------------------------------------------------------------------------------------------- entry points */
/* Start where we (or the stock app) left off: squelch and the other settings, both sides' VFOs, the active side,
 * and channel mode for a side that was in it. Our own bytes (gStock.ext, saved with the settings) add what stock's
 * records have no place for: the channel each side was on, the volume, and each side's modulation. Without them
 * (a log written by stock), channel mode starts at the first filled channel. */
enum {
	EXT_MAGIC = 0,                   /* EXT_MAGIC_VALUE once we have saved; stock leaves it 0 */
	EXT_VOLUME = 1,                  /* 0-15 */
	EXT_CH_A = 2,                    /* 2 bytes each, little-endian, 0-998; FFFF none (A at 2, B at 4) */
	EXT_MOD_A = 6,                   /* Modulation_t (A at 6, B at 7) */
	EXT_TXLOCK = 8,                  /* TxLock_t + 1 (radio/txlock.h); 0 = not set */
	EXT_REGION = 9,                  /* Region_t + 1; 0 = not set */
	EXT_BATT = SETTINGS_EXT_BATT,    /* 10: bits 0-1 battery on the status bar: 0 icon, 1 percent, 2 volts; bits 2-3 PC INSTALL: 2 apps, 3 apps + system, bit 4 LOCK PTT,
	                                  * 5 the power-on picture was sent (SETTINGS_PIC_OWN), 6 BLUETOOTH, 7 CHG SLEEP off */
	EXT_EQ = 11,                     /* = key actions + 1 (press 11, double 12, hold 13) in bits 0-5; 0 = the default.
	                                  * The other keys of BUTTON MAP, 6 bits each, are where there was room: LAMP in bits
	                                  * 2-7 of EXT_DEBUG, A/B and V/M in those of EXT_MOD_A's two, MENU in bits 6-7 here */
	EXT_SLEEP = 14,                  /* bits 0-5: sleep time index + 1 (L_SLEEP), 0 = the default; bit 6: AWAKE LED on; bit 7: MIC METER off */
	EXT_BSAVE = 15,                  /* bits 0-2: battery save ratio + 1 (L_BSAVE), 0 = from stock's on/off byte; bits 3-7: MIC GAIN + 1 (the steps off the calibrated gain + 16), 0 = as calibrated */
	EXT_FM = 16,                     /* the FM radio's station, 10 kHz, little-endian (16, 17); 0 = not set */
	EXT_FM_VOL = 18,                 /* bits 0-4: the FM radio's volume + 1, 0 = not set; bit 5: SWAP PTT on; bits 6-7: the backlight's level */
	EXT_DEBUG = 19,                  /* MENU -> ABOUT's debug switch + 1 (DEBUGGING builds), bits 0-1; 0 = not set (on) */
	EXT_APRS = 20,                   /* the APRS settings, 10 bytes (20-29, radio/aprs.h APRS_Pack); 0s = not set */
	EXT_MAGIC_VALUE = 0xA5,
};

static bool ext_ok(void)
{
	return gStock.ext[EXT_MAGIC] == EXT_MAGIC_VALUE;
}

/* BUTTON MAP's keys as the settings keep them: 6 bits each, the action + 1, 0 = the default (all 0 before we saved) */
static void key_codes(uint8_t c[])
{
	const uint8_t *e = gStock.ext;
	bool ok = ext_ok();

	c[K_EQ] = ok ? e[EXT_EQ] & 63u : 0u;
	c[K_EQ2] = ok ? e[EXT_EQ + 1] & 63u : 0u;
	c[K_EQHOLD] = ok ? e[EXT_EQ + 2] & 63u : 0u;
	c[K_LAMP] = ok ? e[EXT_DEBUG] >> 2 : 0u;
	c[K_AB] = ok ? e[EXT_MOD_A] >> 2 : 0u;
	c[K_VM] = ok ? e[EXT_MOD_A + 1] >> 2 : 0u;
	c[K_MENU] = ok ? (uint8_t)(e[EXT_EQ] >> 6 | (e[EXT_EQ + 1] >> 6) << 2 | (e[EXT_EQ + 2] >> 6) << 4) : 0u;
}

static void start_side(uint8_t side);

/* no VIEW kept yet: the one WATCH MODE had until 2026-12-23, which showed both sides with dual watch on and one without */
static void view_start(void)
{
	if (!s_view_kept && gStock.raw[SET_DUAL_WATCH])
		s_view_now = VIEW_SPLIT;
}

/* The FM radio's station and volume, kept with the settings (Sean, 2026-11-27): saved once they have stayed the
 * same FM_SAVE_WAIT_MS (a seek or held UP changes them every tick), or at power-off. */
#define FM_SAVE_WAIT_MS 5000u
static uint16_t s_fm_10k;                /* 10 kHz units; 0 = none yet */
static uint8_t  s_fm_vol = 0xFFu;        /* 0-15; 0xFF = none yet */
static uint16_t s_fm_wait;               /* ms until saved; 0 = nothing to save */

uint32_t APP_FmKhz(void) { return (uint32_t)s_fm_10k * 10u; }
uint8_t  APP_FmVolume(void) { return s_fm_vol; }

/* The APRS settings (call sign, position, icon, beacon), kept with the settings as 10 packed bytes */
static uint8_t s_aprs[10];
static bool    s_hold_saves;             /* an app has the VFO on its own frequency: no saving until it leaves */

void APP_AprsConf(uint8_t out[10])
{
	for (int i = 0; i < 10; i++)
		out[i] = s_aprs[i];
}

void APP_SetAprsConf(const uint8_t in[10])
{
	bool same = true;
	for (int i = 0; i < 10; i++) {
		same = same && s_aprs[i] == in[i];
		s_aprs[i] = in[i];
	}
#if SETTINGS_ENABLE_SAVE
	if (!same)
		save_soon();
#endif
}

void APP_HoldSaves(bool on)
{
	s_hold_saves = on;
}

void APP_SetFm(uint32_t khz, uint8_t vol)
{
	uint16_t f = (uint16_t)(khz / 10u);

	if (f != s_fm_10k || vol != s_fm_vol) {
		s_fm_10k = f;
		s_fm_vol = vol;
		s_fm_wait = FM_SAVE_WAIT_MS;
	}
}

/* What the radio shows at power-on: the logo (ui/island.c), or the picture that was sent to it since Bandit 1.16. That
 * one is in the external flash at 0x0C0000, 128 x 128 RGB565, low byte first. Stock keeps its own there (it reads
 * these 32 KB at power-on, EMULATOR.md), and nothing tells that one from a picture of the user's, so the radio notes
 * when one comes in (SETTINGS_PIC_OWN, program.c). One sent as blank, all 0xFF, brings the logo back. Only read here. */
#define SPLASH_ADDR   0x0C0000u
#define SPLASH_MIN_MS 1500u

static void splash(void)
{
	uint8_t *const b = gScratch;         /* 8 rows a piece; only at power-on, when nothing has the scratch RAM yet
	                                      * (a buffer of its own made the build with FM transmit too big for the RAM) */
	enum { SPLASH_PIECE = 2048 };

	/* drawn in the dark, then the backlight on, so it shows all at once (drawn in sight it built up row by row,
	 * Sean, 2026-11-27) */
	BACKLIGHT_Set(false);
	if (!(gStock.ext[EXT_BATT] & SETTINGS_PIC_OWN)) {
		ISL_LogoDraw();
		BACKLIGHT_Set(true);
		return;
	}
	/* a few rows at a time: the flash and the LCD share SPI1 (the LCD's pixels go out by DMA), so each read finishes
	 * before its rows are drawn and each window ends before the next read (Sean, 2026-11-27: reading inside one
	 * open window drew two white rows, then black, then the radio restarted) */
	for (uint32_t a = 0; a < 128u * 128u * 2u; a += SPLASH_PIECE) {
		EXTFLASH_Read(SPLASH_ADDR + a, b, SPLASH_PIECE);
		ST7735S_SetWindow(0, (uint8_t)(a / 256u), 128, (uint8_t)(SPLASH_PIECE / 256u));   /* 256 bytes a row */
		for (unsigned i = 0; i < SPLASH_PIECE; i += 2u)
			ST7735S_PushPixel((uint16_t)(b[i] | b[i + 1u] << 8));
		ST7735S_End();
		SYSTEM_WatchdogClear();
	}
	BACKLIGHT_Set(true);
}

static void start_from_stock(void)
{
	SETTINGS_Defaults();
	s_active = 0;
	side_save();                            /* without stock settings both sides start as the default VFO */
	s_side[1] = s_side[0];
	s_zname.zone[0] = s_zname.zone[1] = 0;
	s_zones = s_xf_ok ? (uint8_t)ZONES_Check() : 0u;
	s_zone_skip = ZONES_Skips(s_zones);
	if (!s_xf_ok || !SETTINGS_Load()) {
		view_start();
		return;
	}
	/* A setting byte outside its menu range shows as the menu's first value (set_value), so it acts as that too:
	 * Sean's VOX byte read OFF in the menu while the VOX code took any non-zero byte as on, and blowing on the mic
	 * keyed the radio (2026-11-27). */
	for (int i = 0; i < SET_COUNT; i++)
		if (SET_ITEMS[i].style != SET_KEYS && *SET_ITEMS[i].var >= SET_ITEMS[i].count)   /* not BUTTON MAP: an app's number is over it */
			*SET_ITEMS[i].var = 0;
	view_start();
	if (gStock.raw[SET_SQUELCH] <= 9)
		gVfo.squelch = gStock.raw[SET_SQUELCH];
	if (ext_ok() && gStock.ext[EXT_VOLUME] <= 15)
		gVfo.volume = gStock.ext[EXT_VOLUME];
	/* stored + 1, so the 0 of a log saved before these bytes existed means "not set"; bad values fall back to HAM */
	if (ext_ok() && gStock.ext[EXT_TXLOCK] && gStock.ext[EXT_REGION])
		TXLOCK_Set((TxLock_t)(gStock.ext[EXT_TXLOCK] - 1u), (Region_t)(gStock.ext[EXT_REGION] - 1u));
	if (ext_ok() && (gStock.ext[EXT_BATT] & 3u) <= 2)
		s_batt_show = gStock.ext[EXT_BATT] & 3u;
	gUpdAuto = ext_ok() && (gStock.ext[EXT_BATT] >> 2 & 3u) >= 2u ? (gStock.ext[EXT_BATT] >> 2 & 3u) - 1u : 0;
	s_bt_on = ext_ok() && (gStock.ext[EXT_BATT] & 0x40u) ? 1 : 0;
	s_chg_sleep = !(ext_ok() && (gStock.ext[EXT_BATT] & 0x80u));
	s_lock_ptt = ext_ok() && (gStock.ext[EXT_BATT] & 0x10u) ? 1 : 0;
	if (ext_ok() && (gStock.ext[EXT_SLEEP] & 0x3Fu) && (gStock.ext[EXT_SLEEP] & 0x3Fu) <= SLEEP_N)
		s_sleep_set = (uint8_t)((gStock.ext[EXT_SLEEP] & 0x3Fu) - 1u);
	if (ext_ok()) {                      /* the FM radio's last station and volume */
		uint16_t f = (uint16_t)(gStock.ext[EXT_FM] | gStock.ext[EXT_FM + 1] << 8);
		if (f >= 6400u && f <= 10800u)
			s_fm_10k = f;
		if ((gStock.ext[EXT_FM_VOL] & 31u) && (gStock.ext[EXT_FM_VOL] & 31u) <= 16u)
			s_fm_vol = (uint8_t)((gStock.ext[EXT_FM_VOL] & 31u) - 1u);
		s_swap_ptt = gStock.ext[EXT_FM_VOL] >> 5 & 1u;
		gBacklightLevel = gStock.ext[EXT_FM_VOL] >> 6;
		if (DEBUGGING && (gStock.ext[EXT_DEBUG] & 3u))
			gDebug = (gStock.ext[EXT_DEBUG] & 3u) == 2u;   /* as it was left (Sean, 2026-11-27) */
		for (int i = 0; i < 10; i++)
			s_aprs[i] = gStock.ext[EXT_APRS + i];
	}
	if (ext_ok() && (gStock.ext[EXT_BSAVE] & 7u) && (gStock.ext[EXT_BSAVE] & 7u) <= BSAVE_N)
		s_bsave = (uint8_t)((gStock.ext[EXT_BSAVE] & 7u) - 1u);
	else
		s_bsave = gStock.raw[SET_POWER_SAVE] ? 3 : 0;
	s_mic_on = ext_ok() && (gStock.ext[EXT_SLEEP] & 0x80u) ? 0u : 1u;
	s_awake_led = ext_ok() && (gStock.ext[EXT_SLEEP] & 0x40u) ? 1u : 0u;
	gRadioMicTrim = ext_ok() && (gStock.ext[EXT_BSAVE] >> 3) ? (uint8_t)((gStock.ext[EXT_BSAVE] >> 3) - 1u) : 15u;
	uint8_t c[K_COUNT] = { 0 };
	if (ext_ok()) {
		key_codes(c);
		for (int i = 0; i < K_REC; i++)
			if (c[i]) {
				uint8_t a = (uint8_t)(c[i] - 1u);      /* four apps had numbers of their own */
				s_key_act[i] = a == 10u ? KA_APP0 + MOD_SPECTRUM : a == 11u ? KA_APP0 + MOD_METER
				             : a == 14u ? KA_APP0 + MOD_FCOPY : a == 17u ? KA_APP0 + MOD_WEATHER : a;
			}
		keys_load(c);
		vm_moves();
	}
	for (int i = 0; i < K_COUNT; i++)
		if (s_key_act[i] == KA_ZONE_GONE)
			s_key_act[i] = KA_NONE;
		else if (s_key_act[i] >= KA_APP0)    /* a key set to an app that is built in now (SDR) */
			s_key_act[i] = (uint8_t)(KA_APP0 + MODULES_Moved((uint8_t)(s_key_act[i] - KA_APP0)));
	s_side[0].vfo = s_side[1].vfo = gVfo;
	s_side[0].ch = s_side[1].ch = -1;
	for (uint8_t side = 0; side < 2; side++) {
		s_active = side;
		start_side(side);
		side_save();
	}
	s_active = gStock.raw[SET_ACTIVE_SIDE] ? 1 : 0;
	gVfo = s_side[s_active].vfo;
	s_mr = s_side[s_active].mr;
	s_ch = s_side[s_active].ch;
	for (int i = 0; i < 13; i++)
		s_ch_name[i] = s_side[s_active].name[i];
	RADIO_Apply();
}

/* One side from the stock VFO log and work mode, into the working copy. */
static void start_side(uint8_t side)
{
	gVfo = s_side[side].vfo;
	s_mr = false;
	s_ch = -1;
	s_ch_name[0] = 0;
	if (gStock.have_vfo) {
		const StockVfo_t *v = &gStock.vfo[side];
		gVfo.freq = v->freq;
		gVfo.rx_tone = v->rx_tone;
		gVfo.tx_tone = v->tx_tone;
		gVfo.power = v->power ? POWER_LOW : POWER_HIGH;
		gVfo.narrow = v->narrow;
		gVfo.step = v->step < RADIO_StepCount ? v->step : 4;
		if (v->shift && v->offset)
			gVfo.tx_freq = v->shift > 0 ? v->freq + v->offset : v->freq - v->offset;
		gVfo.rx_only = v->rx_only;       /* POWER OFF, as it was left (the shift under it is kept, as in the menu) */
		/* This side's own squelch (record byte 31); else the shared byte. That one is the active side's as saved
		 * (save_now), so when the two differ a PC program (CHIRP, the CPS) has changed SQUELCH since: it counts for both
		 * sides. Until 2026-12-23 the sides' own won, and SQUELCH set on the PC did nothing. */
		const StockVfo_t *act = &gStock.vfo[gStock.raw[SET_ACTIVE_SIDE] ? 1 : 0];
		bool by_pc = act->squelch <= 9u && gStock.raw[SET_SQUELCH] <= 9u && act->squelch != gStock.raw[SET_SQUELCH];
		if (v->squelch <= 9u && !by_pc)
			gVfo.squelch = v->squelch;
	}
	if (ext_ok())
		gVfo.mod = (Modulation_t)(gStock.ext[EXT_MOD_A + side] & 3u);
	RADIO_Apply();
	if ((gStock.raw[SET_WORK_MODE] >> (side ? 4 : 0) & 0xFu) == 1) {
		int saved = ext_ok() ? (int)(gStock.ext[EXT_CH_A + 2 * side] | gStock.ext[EXT_CH_A + 2 * side + 1] << 8) : -1;
		int n = saved >= 0 && saved < (int)CHANNEL_COUNT && CHANNEL_Next(saved - 1, +1) == saved
		        ? saved : CHANNEL_Next(-1, +1);     /* the saved channel if it is still filled, else the first */
		if (n >= 0) {
			s_vfo_keep[side] = gVfo;         /* the VFO from the stock log, for VFO/MR later */
			s_vfo_kept[side] = true;
			s_mr = true;
			channel_show(n);
		}
	}
}

/* ------------------------------------------------------------------------------------------- A/B and dual watch */
static void side_save(void)
{
	Side_t *s = &s_side[s_active];

	s->vfo = gVfo;
	s->mr = s_mr;
	s->ch = s_ch;
	for (int i = 0; i < 13; i++)
		s->name[i] = s_ch_name[i];
}

/* the side's own on the screen and in gVfo; the receiver is not tuned to it yet */
static void side_put(uint8_t side)
{
	const Side_t *s = &s_side[side];
	uint8_t volume = gVfo.volume;

	s_active = side;
	gVfo = s->vfo;                          /* each side has its own squelch (Sean, 2026-11-27, release 1.0.0) */
	gVfo.volume = volume;                   /* one volume for both sides, as stock */
	s_mr = s->mr;
	s_ch = s->ch;
	for (int i = 0; i < 13; i++)
		s_ch_name[i] = s->name[i];
	if (s_mr && SCAN_Active()) scan_map();
	changed();
}

static void side_load(uint8_t side)
{
	side_put(side);
	RADIO_Apply();
}

static void side_switch(void)
{
	dw_end();
	side_save();
	side_load(s_active ^ 1u);
}

/* The one-side views (VIEW) show side A large, so that PTT-A always sends on what is shown and PTT-B on the other side,
 * named on the bottom line (2026-12-15: with B shown, PTT-A sent on the hidden A). A/B there exchanges what the two
 * sides hold: the channel or VFO with its squelch, the zone, the mode, the kept VFO and the channel VFO/MR goes back
 * to. The keys' BUTTON MAP stays with the keys. Ends with A tuned and shown. */
static void sides_exchange(void)
{
	Side_t t;
	Vfo_t kv;
	bool kk;
	uint16_t m;
	uint8_t z;
	int16_t c;
	bool tuned;

	dw_end();
	/* from B (VIEW to one side with B selected): A gets what the receiver is tuned to already, so it is not
	 * started again under a station being heard. Not when it is somewhere else: a scan's sweep, asleep. */
	tuned = s_active && !s_sweep && !RADIO_RxAsleep();
	side_save();
	t = s_side[0]; s_side[0] = s_side[1]; s_side[1] = t;
	z = s_zone[0]; s_zone[0] = s_zone[1]; s_zone[1] = z;
	m = s_mode[0]; s_mode[0] = s_mode[1]; s_mode[1] = m;
	{
		uint8_t st = s_stay[0];
		uint32_t sf = s_stay_freq[0];
		s_stay[0] = s_stay[1]; s_stay_freq[0] = s_stay_freq[1];
		s_stay[1] = st; s_stay_freq[1] = sf;
	}
	m = s_vfo_mode[0]; s_vfo_mode[0] = s_vfo_mode[1]; s_vfo_mode[1] = m;
	kv = s_vfo_keep[0]; s_vfo_keep[0] = s_vfo_keep[1]; s_vfo_keep[1] = kv;
	kk = s_vfo_kept[0]; s_vfo_kept[0] = s_vfo_kept[1]; s_vfo_kept[1] = kk;
	c = s_ch_last[0]; s_ch_last[0] = s_ch_last[1]; s_ch_last[1] = c;
	side_put(0);
	if (!tuned)
		RADIO_Apply();
#if SETTINGS_ENABLE_SAVE
	save_soon();
#endif
}

/* Tune the other side for a moment. Only the radio settings are swapped in; the screen keeps the active side
 * until the other side opens. */
static void dw_begin(void)
{
	Vfo_t keep = gVfo;

	sweep_end();                         /* a moving scan: the receiver back from its sweep, gVfo where it got to */
	side_save();
	gVfo = s_side[s_active ^ 1u].vfo;
	gVfo.volume = keep.volume;            /* one volume for both, as stock; the squelch is the other side's own */
	RADIO_Apply();
	s_peek = true;
	s_peek_held = false;
}

static void prio_end(void);

static void dw_end(void)
{
	prio_end();                          /* every caller wants the active side's own VFO in gVfo */
	if (!s_peek)
		return;
	s_peek = s_peek_held = false;
	DW_Reset();
	gVfo = s_side[s_active].vfo;
	RADIO_Apply();
	s_spec_turn = SPEC_TURN_OWED;
}

/* scanning: the active side's scan moves on by itself, so a carrier there neither holds dual watch nor starts its
 * 2 s wait (a stop on a signal is busy); a level hit being checked only delays the next look, its time still counts */
static void dw_tick(bool busy, bool scanning)
{
	if (RADIO_State() == RADIO_TX)
		DW_Pause();                      /* a reply comes on the same side */
	if (scanning && !busy && !s_peek && SCAN_Checking()) {
		DW_Defer(APP_TICK_MS);
		return;
	}
	/* a side whose squelch is about to open is not left: a look or its end waits (2026-12-25: with squelch 1 to 3, where the opening
	 * takes a few readings, a weak station never opened where a pass of the main loop takes 50 ms) */
	if (!busy && gStock.raw[SET_DUAL_WATCH] && RADIO_Opening() && !RADIO_Carrier()) {
		DW_Defer(APP_TICK_MS);
		return;
	}
	/* SCOPE VIEW: the spectrum's burst (spec_tick) comes at the end of the time on the active side, just before the look
	 * at the other one, so neither side's listening is broken in two. The look waits this one tick for it, no longer:
	 * spec_tick may not want it (a level over the floor, a name scrolling) */
	if (s_spec_turn == SPEC_TURN_OWED && !busy && !s_peek && s_screen == SCREEN_MAIN && scope_spec_on() && DW_Due() && !RADIO_Carrier()) {
		s_spec_turn = SPEC_TURN_NOW;
		DW_Defer(APP_TICK_MS);
		return;
	}
	switch (DW_Tick(gStock.raw[SET_DUAL_WATCH] != 0, busy, (s_peek || !scanning) && RADIO_Carrier(), APP_TICK_MS)) {
	case DW_BEGIN:
		dw_begin();
		break;
	case DW_END:
		dw_end();
		break;
	case DW_HELD:
		s_peek_held = true;
		break;
	default:
		break;
	}
}

/* ---- PRIORITY CH: with nothing heard, the priority channel is listened to for 200 ms each second (each 3 s while a
 * signal is heard where the radio is), the first 40 ms not believed (dual watch's settling). A carrier there holds it,
 * shown on the active side, until it has been gone for 2 s; PTT-A meanwhile sends on it. Not while the side is on that
 * channel, dual watch looks at the other side, a scan or a key entry runs, or off the main screen. */
#define PRIO_IDLE_MS 1000u
#define PRIO_BUSY_MS 3000u
#define PRIO_SETTLE  40u
#define PRIO_LOOK_MS 200u
#define PRIO_HANG_MS 2000u
static uint16_t s_prio_ms;               /* since the look began; once a signal holds it, since that signal went */

static void prio_end(void)
{
	if (!s_prio_on)
		return;
	/* being sent on (PTT-A in answer to it): it stays, or the screen named another frequency than the one on the air. It ends
	 * in prio_tick, some time after the transmission */
	if (s_prio_held && (RADIO_State() == RADIO_TX || s_tail_ms || s_eot))
		return;
	s_prio_on = s_prio_held = false;
	s_prio_ms = 0;
	gVfo = s_side[s_active].vfo;
	for (int i = 0; i < 13; i++)
		s_ch_name[i] = s_side[s_active].name[i];
	RADIO_Apply();
}

static bool prio_begin(void)
{
	Channel_t ch;
	Vfo_t v;

	if (!s_xf_ok || !CHANNEL_Load((uint16_t)s_prio, &ch) || (ch.has_ext && ch.mode))   /* an app's mode: not here */
		return false;
	v = gVfo;
	channel_vfo(&v, &ch, &gVfo);
	if (bc_mode(&v))
		return false;
	side_save();                         /* the side's own VFO and name, as for dual watch's look */
	gVfo = v;
	for (int i = 0; i < 13; i++)
		s_ch_name[i] = ch.name[i];
	RADIO_Apply();
	s_prio_on = true;
	s_prio_held = false;
	s_prio_ms = 0;
	return true;
}

static void light_wake(void);
static void rx_light(void);

static void prio_tick(bool busy)
{
	if (s_prio_held && (RADIO_State() == RADIO_TX || s_tail_ms || s_eot || s_ptt_down)) {
		s_prio_ms = 0;                   /* sending on it: the hang starts when that ends */
		return;
	}
	if (s_prio < 0 || busy || s_peek || (!s_prio_on && s_mr && s_ch == s_prio)) {
		prio_end();
		s_prio_ms = 0;
		return;
	}
	s_prio_ms = (uint16_t)(s_prio_ms < 60000u ? s_prio_ms + APP_TICK_MS : s_prio_ms);
	if (!s_prio_on) {
		if (s_prio_ms >= (RADIO_State() == RADIO_RX_OPEN ? PRIO_BUSY_MS : PRIO_IDLE_MS) && !prio_begin())
			s_prio_ms = 0;
		return;
	}
	if (!s_prio_held) {
		if (s_prio_ms >= PRIO_SETTLE && RADIO_Carrier()) {
			s_prio_held = true;
			s_prio_ms = 0;
			rx_light();
		} else if (s_prio_ms >= PRIO_LOOK_MS && !RADIO_Opening())
			prio_end();
		return;
	}
	if (RADIO_Carrier())
		s_prio_ms = 0;
	else if (s_prio_ms >= PRIO_HANG_MS)
		prio_end();
}

/* ---- REPLY SIDE: after a signal heard on a side ends, PTT-A sends on that side for 5 s, 10 s or until a key (PTT-B
 * stays B's). END BEEP: a short beep here when a signal of at least half a second ends (not while scanning). */
static uint8_t  s_reply_side;
static uint16_t s_reply_ms;              /* left of the reply time; 0 none, 0xFFFF until a key */

/* END BEEP's sounds (personal build): BEEP one note; TWO-TONE high then low, as many handhelds' roger; CHIRP a quick
 * rise. The MCU's DAC plays the notes in turn, each at its exact length (RADIO_BeepSeq); a new signal fades the
 * sound out. */
static const BeepNote_t EB_BEEP[] = { { 880, 60 } };
static const BeepNote_t EB_TWO[] = { { 1000, 70 }, { 750, 90 } };
static const BeepNote_t EB_CHIRP[] = { { 700, 20 }, { 900, 20 }, { 1100, 20 }, { 1300, 40 } };
static const BeepNote_t *s_eb;           /* the sound last started; 0 none */

static void end_beep_start(void)
{
	static const BeepNote_t *const SOUND[] = { EB_BEEP, EB_TWO, EB_CHIRP };
	static const uint8_t N[] = { 1, 2, 4 };
	uint8_t k = (uint8_t)(s_end_beep - 1u);

	s_eb = SOUND[k];
	RADIO_BeepSeq(s_eb, N[k]);
}

static void rx_end_tick(void)
{
	static bool     open;
	static uint8_t  side;
	static uint16_t open_ms;
	bool now = RADIO_State() == RADIO_RX_OPEN && !RADIO_MonitorOn() && !s_prio_on && !bc_mode(&gVfo);

	if (now && s_eb) {                   /* a new signal: END BEEP out */
		RADIO_BeepSeqStop(s_eb);
		s_eb = 0;
	}
	if (now) {
		side = (uint8_t)(s_active ^ (s_peek ? 1u : 0u));
		open_ms = (uint16_t)(open_ms < 60000u ? open_ms + APP_TICK_MS : open_ms);
		open = gVfo.squelch != 0;        /* squelch 0 is open on noise: no end to mark */
		return;
	}
	if (open && RADIO_State() != RADIO_TX) {
		if (s_reply) {
			s_reply_side = side;
			s_reply_ms = s_reply == 1u ? 5000u : s_reply == 2u ? 10000u : 0xFFFFu;
		}
		if (s_end_beep && open_ms >= 500u && !SCAN_Active() && s_screen == SCREEN_MAIN)
			end_beep_start();
	}
	open = false;
	open_ms = 0;
	if (s_reply_ms && s_reply_ms != 0xFFFFu)
		s_reply_ms = (uint16_t)(s_reply_ms > APP_TICK_MS ? s_reply_ms - APP_TICK_MS : 0u);
}

#if SETTINGS_ENABLE_SAVE
/* ------------------------------------------------------------------------------------------- saving
 * Only with SETTINGS_ENABLE_SAVE (store/settings.h). As soon as a change is done (the key let go, nothing typed half
 * way, no PTT or scan), the state goes back into the stock layout and both logs are written; an unchanged log is not
 * written, so held keys and repeats don't wear the flash (Sean, 2026-11-22: save at once, not 3 s later). A side in channel mode keeps its stock VFO
 * record: only the work-mode bit says it is in channel mode (the channel number is not known to us yet). */
static bool     s_save_due;

static void save_now(void)
{
	s_save_due = false;
	mode_save();                         /* BUTTON MAP's whole bytes, the modes, PRIORITY CH, REPLY SIDE, END BEEP, TONE SEEN */
	side_save();
	gStock.ext[EXT_MAGIC] = EXT_MAGIC_VALUE;
	gStock.ext[EXT_VOLUME] = gVfo.volume;
	gStock.ext[EXT_TXLOCK] = (uint8_t)(TXLOCK_Mode() + 1u);
	gStock.ext[EXT_REGION] = (uint8_t)(TXLOCK_Region() + 1u);
	gStock.ext[EXT_BATT] = (uint8_t)(s_batt_show | (gUpdAuto ? (gUpdAuto + 1u) << 2 : 0) | (s_lock_ptt ? 0x10u : 0) | (gStock.ext[EXT_BATT] & SETTINGS_PIC_OWN)
	                                 | (s_bt_on ? 0x40u : 0) | (s_chg_sleep ? 0 : 0x80u));
	gStock.ext[EXT_SLEEP] = (uint8_t)((s_sleep_set + 1u) | (s_mic_on ? 0u : 0x80u) | (s_awake_led ? 0x40u : 0u));   /* bit 7: MIC METER off; bit 6: AWAKE LED on */
	gStock.ext[EXT_BSAVE] = (uint8_t)((s_bsave + 1u) | (gRadioMicTrim == 15u ? 0u : ((gRadioMicTrim + 1u) << 3)));   /* bits 3-7: MIC GAIN + 1, 0 = as calibrated */
	gStock.ext[EXT_FM] = (uint8_t)s_fm_10k;
	gStock.ext[EXT_FM + 1] = (uint8_t)(s_fm_10k >> 8);
	gStock.ext[EXT_FM_VOL] = (uint8_t)((s_fm_vol <= 15u ? s_fm_vol + 1u : 0u) | (s_swap_ptt ? 0x20u : 0u) | gBacklightLevel << 6);
	gStock.ext[EXT_DEBUG] = (uint8_t)((DEBUGGING ? gDebug + 1u : gStock.ext[EXT_DEBUG] & 3u) | key6(s_key_act[K_LAMP]) << 2);
	for (int i = 0; i < 10; i++)
		gStock.ext[EXT_APRS + i] = s_aprs[i];
	s_fm_wait = 0;
	gStock.raw[SET_POWER_SAVE] = s_bsave != 0;    /* stock's Save Mode as on/off, as CHIRP shows it */
	for (int i = 0; i < 3; i++)
		gStock.ext[EXT_EQ + i] = (uint8_t)(key6(s_key_act[i]) | (key6(s_key_act[K_MENU]) >> (2 * i) & 3u) << 6);
	for (int i = 0; i < 2; i++) {
		uint16_t ch = s_side[i].ch < 0 ? 0xFFFFu : (uint16_t)s_side[i].ch;
		gStock.ext[EXT_CH_A + 2 * i] = (uint8_t)ch;
		gStock.ext[EXT_CH_A + 2 * i + 1] = (uint8_t)(ch >> 8);
		gStock.ext[EXT_MOD_A + i] = (uint8_t)((unsigned)(s_side[i].mr && s_vfo_kept[i] ? s_vfo_keep[i] : s_side[i].vfo).mod
		                                      | key6(s_key_act[K_AB + i]) << 2);
	}
	/* the active side's VFO's (not a channel's), for stock and CHIRP; each side's in its VFO record */
	gStock.raw[SET_SQUELCH] = s_mr && s_vfo_kept[s_active] ? s_vfo_keep[s_active].squelch : gVfo.squelch;
	gStock.raw[SET_ACTIVE_SIDE] = s_active;
	gStock.raw[SET_WORK_MODE] = (uint8_t)((s_side[0].mr ? 0x01u : 0u) | (s_side[1].mr ? 0x10u : 0u));
	for (int i = 0; i < 2; i++) {
		const Vfo_t *v = s_side[i].mr && s_vfo_kept[i] ? &s_vfo_keep[i] : &s_side[i].vfo;   /* the VFO's, not a channel's */
		StockVfo_t *sv = &gStock.vfo[i];
		sv->squelch = v->squelch;        /* kept in channel mode too: it is the side's, not the VFO frequency's */
		if (!((s_side[i].mr && !s_vfo_kept[i]) || v->freq > FREQ_SAVED_MAX)) {
			sv->freq = v->freq;
			sv->rx_tone = v->rx_tone;
			sv->tx_tone = v->tx_tone;
			sv->power = v->power == POWER_LOW;
			sv->narrow = v->narrow;
			sv->step = v->step;
			sv->rx_only = v->rx_only;
			if (v->tx_freq && v->tx_freq != v->freq) {
				sv->shift = v->tx_freq > v->freq ? 1 : -1;
				sv->offset = v->tx_freq > v->freq ? v->tx_freq - v->freq : v->freq - v->tx_freq;
			} else {
				sv->shift = 0;
				sv->offset = 0;
			}
		}
		/* No VFO log was read (blank, a bad CRC, or a record with no frequency): the VFOs were never written again,
		 * and nothing said so. A record that the lines above did not fill gets the VFO of a radio with no log
		 * (RADIO_Init), since one with no frequency makes the next load refuse both. */
		if (!gStock.have_vfo && (!FREQ_OK(sv->freq) || sv->freq > FREQ_SAVED_MAX)) {
			sv->freq = 14552000u;
			sv->rx_tone = sv->tx_tone = 0;
			sv->power = 1;
			sv->narrow = sv->rx_only = false;
			sv->step = 4;
			sv->shift = 0;
			sv->offset = 0;
		}
	}
	int rs = s_xf_ok ? SETTINGS_SaveSettings() : -1;
	int rv = s_xf_ok ? SETTINGS_SaveVfos() : 0;
	if (s_xf_ok && !rv)
		gStock.have_vfo = true;          /* the log holds two good records now (CHIRP reads them encoded, program.c) */
	if (rs || rv) {
		/* "SAVE FAIL S1 V0 E5 ST1C": which log failed, the flash driver's reason (extflash.h), status register */
		static char m[24];
		char *p = m, b[4];
		const char *q = "SAVE FAIL S";
		while (*q)
			*p++ = *q++;
		*p++ = rs ? '1' : '0'; *p++ = ' '; *p++ = 'V'; *p++ = rv ? '1' : '0'; *p++ = ' '; *p++ = 'E';
		*p++ = (char)('0' + (s_xf_ok ? EXTFLASH_LastError() % 10u : 9u)); *p++ = ' '; *p++ = 'S'; *p++ = 'T';
		UI_FormatHex(b, EXTFLASH_ReadStatus(), 2);
		*p++ = b[0]; *p++ = b[1]; *p = 0;
		note(m, COLOR_TX);
		RADIO_Beep(300, 400);
	}
	/* a save that worked says nothing: one follows every key press (save_tick), and most change nothing, so "SAVED"
	 * stood on the bottom line after every press. A failure still says so. */
}

static void save_tick(bool busy)
{
	if (!s_save_due || busy || s_hold_saves || s_key_held != KEY_INVALID)
		return;
	save_now();
}

static void save_soon(void)
{
	s_save_due = true;
}
#endif

/* Every RADIO_Beep passes here first (radio.c beep), on the DAC or not: key_beep_end leaves a key beep out when a
 * warning or another tone started in the same pass */
static bool s_toned;

static bool beep_hook(uint16_t hz, uint16_t ms)
{
	s_toned = true;
#if APP_FM_ENABLE
	return FMRX_Beep(hz, ms);            /* key beeps on the MCU's DAC, as stock; not the BK4819 (it blipped on the air) */
#else
	(void)hz;
	(void)ms;
	return false;
#endif
}

static void lcd_after(void);

#if APP_FM_ENABLE
static bool beep_seq_hook(const BeepNote_t *n, uint8_t count)
{
	s_toned = s_toned || count;          /* a sound started: no key beep over it in this pass */
	return FMRX_BeepSeq(n, count);
}
#endif

void APP_Init(void)
{
	skip_clear();                       /* .ram2 is not cleared at start-up */
	MODULES_Init();
	APP_HeardClear();
	BOARD_Init();
	IO_BootGuard();                     /* PC6 input/no-pulls, before any app or the wire (app/io.c) */
	ST7735S_KeepDark(true);             /* lit once, with the picture or the main screen (below) */
	ST7735S_Init();
	KEYBOARD_Init();
#ifndef SPLIT_IMAGE                          /* the core does it first (core/core.c) */
	if (UPDATE_Requested()) {
		BACKLIGHT_Set(true);
		UPDATE_Mode();          /* PTT-A + '=' at power-on, as the stock app; does not return */
	}
#endif
	CRASH_Init();               /* exception handlers, the restart record, a safe start after restarts in a row */
	RF_Init();                  /* .ram2 is not cleared: no stale session at power-on */
	APPDATA_Init();             /* nor a stale record owner (app/appdata.c) */
	SERIALGUARD_Reset();        /* no cable session at power-on (app/serialguard.c) */
#if APP_FM_ENABLE
	gRadioToneHook = FMRX_Tone2; /* sent tones heard locally on the DAC too (issue 96: the BK4819's monitor gave a pop) */
#endif
	gRadioBeepHook = beep_hook;
#if APP_FM_ENABLE
	gRadioBeepSeqHook = beep_seq_hook;
#endif
#if PROGRAM_ENABLE && SETTINGS_ENABLE_SAVE
	gProgramStart = keep_write;
#endif
	gLcdAfter = lcd_after;
	BK4819_Init();
	/* = held at power-on without PTT-A (the update mode's check, update_radio.c, without the PTT): the menu, opened
	 * at its hidden items (region, TX lock). Read here, as UPDATE_Requested reads it: rows all low, PC2 low. */
	bool hidden_menu = !KEYBOARD_IsPttPressed() && !GPIO_CheckBit(PIN_KEY_COL0);
	s_boot_eq = hidden_menu;             /* also lets the radio transmit under 5 % battery */
#if KEYTEST_ENABLE
	/* a top-row key (wired to GND) held at power-on, PTT not held: the key test */
	if (!hidden_menu && !KEYBOARD_IsPttPressed()) {
		KEY_Code_t k0 = KEYBOARD_Poll();
		if (k0 == KEY_DIRECT0 || k0 == KEY_VM || k0 == KEY_AB || k0 == KEY_LAMP) {
			BACKLIGHT_Set(true);
			KEYTEST_Run();
		}
	}
#endif
	s_ptt_v10 = VERSION_Hardware() == 2u;   /* the main loop puts the PTTs round, before they count */
	EXTFLASH_Init();
	s_xf_ok = EXTFLASH_ReadId() == EXTFLASH_ID;
	/* The screen's colors (ui/theme.c): the record, or the defaults when EXIT is held at power-on, which is the
	 * way back from a record that cannot be read. Scanned here, as the key test does, because this is before the
	 * main loop. */
	THEME_Init(s_xf_ok && KEYBOARD_Poll() != KEY_EXIT);   /* and with it the two fonts (ui/userfont.c) */
	SHELF_Init();
	MODULES_Reshelve();
	gAppsFlashOk = s_xf_ok;
	if (gAppsFlashOk) {
		mode_load();
		batcal_load();
	}
	if (s_xf_ok) {
		uint8_t *cal = gScratch;         /* copied by CALIB_Set; nothing has the scratch RAM yet at power-on */
		EXTFLASH_Read(CALIB_ADDR, cal, CALIB_LEN);
		CALIB_Set(cal);
		NAME_Load();
	}
	BK4819_Filters();                    /* once: NRFB's per-radio filter sets, from the calibration just read */
	ADC_Init();
	BATTERY_Set(ADC_Read(ADC_CH_BATTERY, 8));
	RADIO_Init();
	start_from_stock();
	{
		/* "LOAD S1 V1 X1": settings log, VFO log, our extra bytes (channel numbers, volume) found at start-up */
		static char m[] = "LOAD S0 V0 X0";
		m[6] = gStock.have_settings ? '1' : '0';
		m[9] = gStock.have_vfo ? '1' : '0';
		m[12] = ext_ok() ? '1' : '0';
		note(s_xf_ok ? m : "NO EXT FLASH", s_xf_ok ? COLOR_SOFT : COLOR_TX);
		if (CRASH_Safe())                /* restarted early twice in a row: nothing starts by itself this time */
			note("SAFE START", COLOR_TX);
		else if (CRASH_Restarted())
			note(CRASH_Text(), COLOR_WARN);
	}
#if PROGRAM_ENABLE
	if (s_xf_ok)
		PROGRAM_Init();         /* CHIRP over the cable (app/program.c) */
#endif
#if PROGRAM_ENABLE && PROGRAM_BT && !BT_LE_ENABLE
	BT_Init(PROGRAM_BtReceive);  /* CHIRP over Bluetooth SPP (Bluetooth edition) */
#else
	BT_Init(0);
#endif
	/* The logo or the picture sent to the radio, while the beeps' audio starts (Sean, 2026-11-27; ROADMAP 4.8). After
	 * PROGRAM_Init, which starts the LCD again (its pin check) and so cleared a picture drawn before it. */
	bool splash_on = s_xf_ok && !CRASH_Safe();
	if (splash_on)
		splash();
	uint32_t splash_t0 = SYSTEM_Ms();    /* held from when it shows */
#if APP_FM_ENABLE
	if (!CRASH_Safe())
		FMRX_BeepPrepare();              /* the beeps' DAC, with everything else ready (behind the picture) */
#endif
	while (splash_on && SYSTEM_Ms() - splash_t0 < SPLASH_MIN_MS)
		SYSTEM_DelayMs(10);
	ST7735S_KeepDark(false);
	BACKLIGHT_Set(true);          /* no picture: the light comes on with the main screen */
#if MON_ENABLE
	gMonBt = s_bt_on && !CRASH_Safe();   /* bg_tick starts it */
#endif
	go(SCREEN_MAIN);
	if (hidden_menu) {
		s_menu_hidden = true;
		s_menu_sec = SEC_SYSTEM;             /* SYSTEM, at the first hidden item */
		s_menu_sel = M_REGION;
		s_menu_edit = 0;
		s_wait_release = true;               /* the = still held is not a press */
		go(SCREEN_MENU);
	}
#if APP_FM_ENABLE && FM_DEV_AUTOSTART
	else if (MODULES_Find(MOD_FMRADIO))
		app_open(MODULES_Find(MOD_FMRADIO));
#endif
}

/* Backlight as the stock setting 0x03: 0 always on, 1-4 = 5/10/15/20 s after the last key, PTT or signal. */
static void doze_end(void);              /* below, with the sleep */
static uint16_t s_panel_ms;

static void light_wake(void)
{
	s_light_ms = 0;
	s_warn_lit = s_warn_pulse = false;
	if (!s_light_on) {
		s_light_on = true;
		doze_end();
		if (!s_panel_ms)                 /* else with the picture, in panel_tick */
			BACKLIGHT_Set(true);
	}
}

/* A reception wants the light. LIGHT ON RX off: only a screen that is lit keeps it (its time starts again); a dark
 * one stays dark. The sleep warning blinks the backlight with s_light_on false: a screen it found lit counts as lit,
 * and on one it found dark a pulse that is on now is put out, as nothing else would. */
static void rx_light(void)
{
	if (s_rx_lit || s_light_on || s_warn_lit)
		light_wake();
	else if (s_warn_pulse) {
		s_warn_pulse = false;
		BACKLIGHT_Set(false);
	}
}

/* The sleep warning is over without a sleep and without a key, PTT or reception (a save, a scan from the PC, an
 * app's RF session, the charger, SLEEP changed): the backlight as it was before the blinking, not as the last pulse
 * left it with s_light_on false, lit for good or dark with s_warn_lit still set. */
static void warn_end(void)
{
	if (s_warn_lit)
		light_wake();
	else if (s_warn_pulse) {
		s_warn_pulse = false;
		BACKLIGHT_Set(false);
	}
}

static void light_tick(void)
{
	uint8_t bl = gStock.raw[SET_BACKLIGHT];

	if (!bl || bl >= sizeof BACKLIGHT_S / sizeof BACKLIGHT_S[0] || !s_light_on)
		return;
	if ((s_light_ms += APP_TICK_MS) >= 1000u * BACKLIGHT_S[bl]) {
		s_light_on = false;
		BACKLIGHT_FadeOut();
	}
}

/* Transmit refusals from the stock settings: busy lockout in VFO mode (0x0F) refuses PTT while a signal is
 * heard; the time-out timer (0x05, n x 15 s) ends a long transmission until PTT is let go. */
/* Under 5 %: transmit refused, unless the radio was switched on with = held (Sean, 2026-11-24) */
static bool tx_batt_locked(void)
{
	return !s_boot_eq && BATTERY_Raw() && BATTERY_Percent() < 5;
}

static bool tx_busy_locked(void)
{
	return !s_mr && gStock.raw[SET_BCL] && RADIO_State() == RADIO_RX_OPEN && (gVfo.squelch || RADIO_Carrier());
}

/* The = key: one press, two presses (the second within EQ_DOUBLE_MS of letting go) and held (EQ_HOLD_MS), each
 * with the action chosen in BUTTON MAP. Only on the main screen with the keys unlocked; a press waits EQ_DOUBLE_MS
 * for a second one only when a double-press action is set. While transmitting, = sends 1750 Hz (app_tick). */
#define EQ_HOLD_MS   500u
#define EQ_DOUBLE_MS 300u

/* The key beep, once a pass of the main loop: a key that BUTTON MAP gives an action asks twice (the key, then its
 * action), and the second start set the tone back to its beginning. It waits for the key's work to be done
 * (key_beep_end, after the keys and = in APP_Tick, and at the top of the next pass) and is left out when that work
 * started a warning or another tone (beep_hook): until 2026-12-22 the key beep went into the DAC's ring first and
 * the warning cut it, 2-20 ms of 1000 Hz, a click, then the 400 Hz error. A key whose work draws at once (an app's
 * key, an app opened from flash) has it at the LCD's first block instead (lcd_after), not after the whole draw. */
static bool s_key_beeped, s_key_due;

static void key_beep(void)
{
	if (!gStock.raw[SET_BEEP] || s_key_beeped)
		return;
	s_key_beeped = true;
	s_key_due = true;                    /* a tone started after this leaves the beep out (key_beep_end) */
}

static void key_beep_end(void)
{
	if (s_key_due && !s_toned)
		RADIO_KeyBeep();
	s_key_due = s_toned = false;
}

/* The LCD's driver calls this after every block it sends (gLcdAfter, set once in APP_Init; main loop only), so a
 * long draw holds no sound up: the key beep asked for in this pass, the DAC's ring fed (FMRX_Pump), and while
 * transmitting the roger's next note when it is due (RADIO_TonePoll). Until 2026-12-22 beep_start and key_beep put
 * their own functions on the hook and took them off again. */
static void lcd_after(void)
{
	if (s_key_due)
		key_beep_end();
#if APP_FM_ENABLE
	FMRX_Pump();
#endif
	RADIO_TonePoll();
	RADIO_Sample();                      /* the squelch goes by readings 10 ms apart, also while a draw takes 50 */
#if MON_ENABLE
	MON_PumpSound();                     /* Listen by cable: a whole screen takes longer to draw than the sound can wait */
#endif
}

/* A beep on the MCU's DAC, or the silence behind it with the amp still on (RADIO_Beeping is the BK4819's tone) */
static bool dac_beeping(void)
{
#if APP_FM_ENABLE
	return FMRX_Beeping();
#else
	return false;
#endif
}

static void key_action(uint8_t a)
{
	/* = and the lamp key do not pass key_main, which ends a scan on any key before it acts. So here: what would
	 * change the settings of whichever channel the scan is on, or leave channel mode under it, ends the scan and
	 * does nothing more, as a key of the keypad does (scan audit W6, C1) */
	if (SCAN_Active() && (a == KA_SQL_UP || a == KA_SQL_DOWN || a == KA_REVERSE || a == KA_TOVFO)) {
		SCAN_Stop();
		note("SCAN STOPPED", COLOR_SOFT);
		key_beep();
		light_wake();
		changed();
		return;
	}
	/* nor its dw_end: dual watch or the priority channel may be having its look now, with the other VFO in gVfo. What is
	 * changed here, and saved, is the active side's (2026-12-25: POWER, W/N, SQUELCH and VFO/MR on = went to the other side
	 * and into this one's channel). A call being heard goes on under the light, the lock and MONITOR. */
	if (a != KA_LAMP && a != KA_LOCK && !(a == KA_MONITOR && (s_peek_held || s_prio_held)))
		dw_end();
	switch (a) {
	case KA_MONITOR:
		/* not on a scan that is moving: the open squelch made it stop on the next level hit and stay (INT-4) */
		if (scan_moving())
			return;
		RADIO_Monitor(!RADIO_MonitorOn());
		break;
	case KA_TEMP_SKIP: temp_skip(); break;
	case KA_FCOPY:                       /* its own screen; EXIT comes back */
		copy_start(true);
		return;
	case KA_TSCAN:                       /* the tone on the VFO, its own screen, as the menu's link; EXIT comes back */
		over_end();
		copy_start(false);
		return;
	case KA_SCAN:
		if (SCAN_Active())
			SCAN_Stop();
		else
			scan_start(+1);
		break;
	case KA_AB:    key_main(KEY_ACT_AB); break;
	case KA_VM:    key_main(KEY_ACT_VM); break;
	case KA_BW:    key_main(KEY_ACT_BW); break;
	case KA_LAMP:  lamp_step(); break;
	case KA_POWER:
		if (gVfo.rx_only) {              /* TX POWER OFF: no level to switch, and the hidden one stays as it is */
			note("TX OFF", COLOR_WARN);
			RADIO_Beep(400, 120);
			light_wake();
			changed();
			return;                      /* not the tail below: its beep would replace this one, and nothing is to save */
		}
		menu_change(M_POWER, 0);         /* transmit's only: the receiver is left alone */
		break;
	case KA_DW:    menu_change(M_DW, 0); break;
	case KA_DUAL:
		menu_change(M_SET0 + 43, 0);
		note(gStock.raw[SET_DUAL_WATCH] ? "DUAL WATCH ON" : "DUAL WATCH OFF", COLOR_INFO);
		break;
	case KA_LOCK:
		gStock.raw[SET_KEY_LOCK] = 1;
		note("KEYS LOCKED", COLOR_WARN);
		break;
	case KA_SQL_UP:
	case KA_SQL_DOWN: {                  /* squelch one step, shown on the bottom line (K5 feature 4.19) */
		static char t[12] = "SQUELCH ";
		if (a == KA_SQL_UP ? gVfo.squelch < 9 : gVfo.squelch > 0) {
			gVfo.squelch = (uint8_t)(a == KA_SQL_UP ? gVfo.squelch + 1u : gVfo.squelch - 1u);
			RADIO_Apply();               /* not at either end: nothing changed there */
		}
		channel_keep();
		t[8] = (char)('0' + gVfo.squelch);
		t[9] = 0;
		note(t, COLOR_INFO);
		break;
	}
	case KA_REVERSE:                     /* listen on a repeater's input, send on its output; again: back */
		if (gVfo.rx_only || !gVfo.tx_freq || gVfo.tx_freq == gVfo.freq) {
			note("NO SHIFT HERE", COLOR_WARN);
			RADIO_Beep(400, 120);
			return;
		} else {
			uint32_t f = gVfo.freq;
			uint16_t t = gVfo.rx_tone;
			gVfo.freq = gVfo.tx_freq;
			gVfo.tx_freq = f;
			gVfo.rx_tone = gVfo.tx_tone;
			gVfo.tx_tone = t;
			RADIO_Apply();
			note("REVERSE", COLOR_INFO);
		}
		break;
	case KA_TOVFO:                       /* the channel as a VFO that can be tuned and changed */
		if (!s_mr) {
			RADIO_Beep(400, 120);
			return;
		}
		s_mr = false;
		s_ch = -1;
		s_ch_name[0] = 0;
		s_vfo_mode[s_active] = s_mode[s_active];
		mode_save();
		note("CHANNEL TO VFO", COLOR_INFO);
		break;
	default:
		if (a >= KA_APP0)
			app_open(MODULES_Find((uint8_t)(a - KA_APP0)));
		return;
	}
	key_beep();
	light_wake();
	changed();
#if SETTINGS_ENABLE_SAVE
	save_soon();
#endif
}

/* the action of a BUTTON MAP key, with its shortcut */
static void key_do(int k)
{
	uint8_t a = s_key_act[k];

	if (a >= KA_APP0 && s_key_sub[k]) {
		const AppDef_t *app = MODULES_Find((uint8_t)(a - KA_APP0));

		if (app)
			LAUNCH_Shortcut((uint8_t)(a - KA_APP0), s_key_sub[k]);
	}
	key_action(a);
}

static void eq_tick(bool ptt)
{
	static uint8_t  taps;
	static uint16_t ms;
	static bool     held, was, block;
	bool down;

	if (s_mon_held != KEY_INVALID && s_key_held != s_mon_held) {
		s_mon_held = KEY_INVALID;
		RADIO_Monitor(false);
	}
	down = s_key_held == KEY_EQUALS && !s_wait_release && s_screen == SCREEN_MAIN && !ptt
	            && RADIO_State() != RADIO_TX && !gStock.raw[SET_KEY_LOCK] && !s_entry_len;

	/* a = still down from something else (the 1750 Hz tone, the menu, the lock) counts only after it is let go */
	if (s_key_held != KEY_EQUALS)
		block = false;
	else if (!down && !was)
		block = true;
	down = down && !block;
	if (down && !was && !taps && !held && SCAN_Active()
	    && (s_key_act[K_EQ] == KA_SCAN || (s_key_act[K_EQ] == KA_FCOPY && s_key_act[K_EQ2] == KA_SCAN))) {
		/* scanning, with = PRESS on SCAN, or on FREQ COPY with SCAN on a double press: it stops at once, with no wait
		 * for a second press or a hold (personal build); = mapped otherwise (TEMP SKIP) keeps its timing */
		light_wake();
		key_action(KA_SCAN);
		block = true;
		down = false;
	}

	if (ms < 0xFFFFu - APP_TICK_MS)
		ms += APP_TICK_MS;
	if (down != was)
		ms = 0;
	if (down && !was)
		light_wake();
	if (down && !was && !held)
		taps++;
	if (down && taps == 1 && !held && ms >= EQ_HOLD_MS) {
		held = true;
		taps = 0;
		if (s_key_act[K_EQHOLD] == KA_MONITOR) {
			if (!scan_moving())
				RADIO_Monitor(true);     /* open while held */
		} else
			key_do(K_EQHOLD);
	}
	if (!down && held) {
		held = false;
		if (s_key_act[K_EQHOLD] == KA_MONITOR)
			RADIO_Monitor(false);
	}
	if (!down && taps) {
		if (taps >= 2) {
			taps = 0;
			key_do(K_EQ2);
		} else if (s_key_act[K_EQ2] == KA_NONE || ms >= EQ_DOUBLE_MS) {
			taps = 0;
			key_do(K_EQ);
		}
	}
	was = down;
}

/* ------------------------------------------------------------------------------------------- power saving
 * One receiver duty cycle for both, as on the UV-K5 (its app/app.c, FUNCTION_POWER_SAVE): the BK4819 asleep
 * (RADIO_RxSleep: REG_30 = 0, REG_37 = 0x1D00) for an off time, then awake to listen, on A and B in turn when dual
 * watch is on. A carrier keeps it listening up to DUTY_HOLD_MS so a tone can be checked; the squelch opening makes
 * sleep_tick busy, which ends the duty cycle and the radio receives as usual.
 *  - Battery save (MENU -> BAT SAVE): after BSAVE_IDLE_MS idle on the main screen, listen 100 ms, off n x 100 ms;
 *    not while SCOPE VIEW shows the spectrum (it needs the receiver awake).
 *  - Sleep, after F4HWN's SetOff (MENU -> SLEEP, or SLEEP NOW): after the set time the last 10 s blink the
 *    backlight; then the panel sleeps, the backlight is off, listen SLEEP_LISTEN_MS, off SLEEP_OFF_MS; the red
 *    LED blinks every 5 s (F4HWN blinks its red one every 2 s; AWAKE LED blinks the green one awake). A key wakes it (and is not acted on), as does PTT.
 *    The charger wakes it too. With CHG SLEEP off the time does not run while it is charged (SLEEP NOW still works): it
 *    does from the unplugging on, SLEEP_AGAIN_MS of it if the charger had woken it.
 *    A signal wakes it too; SLEEP_AGAIN_MS after that signal it sleeps again (2026-11-29: before, it stayed up for the
 *    whole time set, so with a busy channel it hardly ever slept). An open app that only uses the receiver (SPECTRUM)
 *    is left and entered again at waking; one that plays or records something (FM RADIO, WEATHER, MARINE, APRS,
 *    SUB-GHZ, FREQ COPY, MORSE, BT CHIRP) keeps the receiver on, and so does broadcast FM in the VFO.
 * Asleep, the main loop runs every SYSTEM_REST_MS and the CPU stops in between (gSystemRest).
 *  - Bandit 1.10, with BAT SAVE on: the CPU stops between two passes awake as well (nap_ok). In battery save with the screen
 *    dark the loop runs at the sleep's pace while the receiver is off, and after DOZE_MS the panel sleeps and the beeps'
 *    DAC is closed (doze). BAT SAVE OFF: none of it. */
#define SLEEP_OFF_MS    3000u
#define SLEEP_LISTEN_MS  200u
#define SLEEP_WARN_MS  10000u
#define SLEEP_AGAIN_MS 15000u
#define BSAVE_IDLE_MS  10000u
#define BSAVE_LISTEN_MS  100u
#define DUTY_HOLD_MS    1000u
#define DOZE_MS        60000u
#define PANEL_MS         120u           /* after SLPOUT, before DISPON (driver/st7735s.c) */

static uint32_t s_cable_ms;             /* when bytes last came in on the cable */
static bool     s_cable_used;

/* Every core refusal that applies to an app's own transmission, in the voice PTT's order, and the cable and key
 * lock too (the goal's phase 4 list). app/rf.c calls this for a request and for every key, the same checks the PTT
 * path runs in this file. A string is the reason; 0 means the radio's own checks are the only ones left.
 *
 * The cable is the serial guard's (app/serialguard.h), not "any byte in 5 s": an unplugged plug's isolated 00/FF is
 * contact noise and must not stop a CW session, while a programming hello or a monitor command (and any other byte,
 * while it is unqualified) must. The voice PTT keeps the plain 5 s rule below, as before. */
AppTxRefusal_t APP_TxRefusal(void)
{
	if (UPD_Busy())
		return APP_TX_UPDATING;
	if (tx_busy_locked())
		return APP_TX_BUSY;
	if (tx_batt_locked())
		return APP_TX_BATTERY;
	if (gStock.raw[SET_KEY_LOCK])
		return APP_TX_LOCK;
	if (SERIALGUARD_Confirmed(SYSTEM_Ms()))
		return APP_TX_CABLE;
	if (SERIALGUARD_Blocked(SYSTEM_Ms()))
		return APP_TX_SERIAL;
	return APP_TX_OK;
}

/* An app that declares APP_RF drives the radio itself: what it hears is its own business. */
#define IS_RF_APP (s_app && MODULES_RfAllowed(s_app))
#if INPUT_ENABLE
/* An app that claims both PTT contacts has them as paddles: raw levels, and it debounces them itself. */
#define PTT_PADDLE INPUT_Claimed(INPUT_PTT)

/* The core's contacts during a bounded radio wait (radio.h, APP_ContactPoll): a CW session's tick is 2 ms, but a mark's
 * 4 ms ramp and its 1 + 5 ms settle run inside RADIO_CwKeyTx, and a tap there must still reach the app. Reads the
 * keyboard and the core's own RAM only: no UART, display or BK4819 work. An edge seen here carries the current tick's
 * time. The same startup, LOCK PTT and paddle-claim gates as APP_Tick decide the level the app sees. */
void APP_ContactPoll(void)
{
	uint32_t raw = INPUT_PttMask(KEYBOARD_IsPttPressed(), KEYBOARD_IsPtt2Pressed());
	uint32_t shown = INPUT_PttShown(raw, s_ptt_filtered, PTT_PADDLE, s_ptt_armed, PTT_LOCKED);

	INPUT_Tick(gAppsUptimeMs, s_key_dark ? KEY_INVALID : s_key_held, shown, raw | s_ptt_filtered);
}
#endif
static bool     s_asleep;
static uint32_t s_idle_sleep_ms;        /* how long nothing has happened (sleep_tick) */
static uint16_t s_blink_ms;
static uint16_t s_phase_ms;             /* time in this off or listen phase */
static bool     s_listening;            /* the receiver is awake for a listen window */
static bool     s_listen_other;         /* this window is on the other side (dual watch) */
static bool     s_listen_prio;          /* this one is on the PRIORITY CH, right behind one of the others */
static uint16_t s_prio_due_ms;          /* since the last of those */
static bool     s_by_signal;            /* woken by a signal, no key since: asleep again SLEEP_AGAIN_MS after it */
static bool     s_sleep_paused;         /* the open app was left for the sleep (s_paused) */
static bool     s_dark_rx;              /* LIGHT ON RX off, asleep: a signal was heard with the screen off; the receiver
                                         * stays on SLEEP_AGAIN_MS after it (for the answer), then its duty cycle again */
static bool     s_dark_call;            /* and an open app was left for it (a call): it comes back while still asleep */

/* Back to the active side: end a listen window on the other side first. */
static void duty_rx_active(void)
{
	if (s_peek)
		dw_end();                        /* the active side again (RADIO_Apply) */
}

static void duty_start(void)
{
	if (s_duty_on)
		return;
	prio_end();                          /* a look of prio_tick's: from here on duty_tick has its turns */
	s_duty_on = true;
	s_listen_prio = false;
	s_phase_ms = 0;
	s_listening = false;
	s_listen_other = false;
	RADIO_Monitor(false);
	duty_rx_active();
	RADIO_RxSleep();
}

static void duty_stop(void)
{
	if (!s_duty_on)
		return;
	s_duty_on = false;
	s_listening = false;
	if (s_listen_prio) {                 /* heard on the priority channel: held as after a look of prio_tick's */
		s_listen_prio = false;
		if (RADIO_State() == RADIO_RX_OPEN)
			s_prio_held = true, s_prio_ms = 0;
		else
			prio_end();
	}
	/* a signal heard on the other side: back to the active side, and dual watch finds it again within its cycle */
	duty_rx_active();
	DW_Reset();
	if (RADIO_RxAsleep())
		RADIO_Apply();
}

static void duty_tick(uint16_t off_ms, uint16_t listen_ms)
{
	s_phase_ms = (uint16_t)(s_phase_ms + APP_TICK_MS);
	s_prio_due_ms = (uint16_t)(s_prio_due_ms < 60000u ? s_prio_due_ms + APP_TICK_MS : s_prio_due_ms);
	if (!s_listening) {
		if (s_phase_ms >= off_ms) {          /* listen: the next side in turn with dual watch on, else this one */
			s_phase_ms = 0;
			s_listening = true;
			s_listen_other = gStock.raw[SET_DUAL_WATCH] && s_side[s_active ^ 1u].vfo.squelch && !s_listen_other;
			if (s_listen_other)
				dw_begin();              /* the other side's settings, receiver awake (RADIO_Apply) */
			else
				RADIO_Apply();
		}
	} else if (s_phase_ms >= (RADIO_Carrier() || RADIO_Opening() ? DUTY_HOLD_MS : listen_ms)) {
		s_phase_ms = 0;                      /* nothing for this radio: off again */
		duty_rx_active();
		/* PRIORITY CH: its window right behind this one, once a second or each time where they are further apart. The sides'
		 * own windows come as often as without it (until 2026-12-25 it was not listened to at all in here) */
		if (s_listen_prio) {
			s_listen_prio = false;
			prio_end();
		} else if (s_prio >= 0 && s_prio_due_ms >= PRIO_IDLE_MS && s_screen == SCREEN_MAIN && !(s_mr && s_ch == s_prio)
		           && !bc_mode(&gVfo) && prio_begin()) {
			s_prio_due_ms = 0;
			s_listen_prio = true;
			return;
		}
		s_listening = false;
		RADIO_RxSleep();
	}
}

static bool sleep_rx_free(void);         /* below */

/* Nobody sees a dark screen: not lit, by the core or by an app, and not dimming out. */
static bool screen_dark(void) { return !s_light_on && !BACKLIGHT_Lit() && !BACKLIGHT_Fading(); }

/* The CPU may stop until the next pass: nothing polls in the wait, nothing counts on the CPU's own time. Not while something comes in
 * on the cable, transmitting, or while the receive wire is sampled (its interrupt would find the CPU stopped now and then, and
 * the sound is taken at even times). */
static bool nap_ok(void)
{
	return s_bsave && !gSystemIdle && !RF_SessionActive() && !UPD_Busy() && !WIRE_On() && RADIO_State() != RADIO_TX
#if MON_ENABLE
	       && !REMSET_Busy()
#endif
	       && !(s_cable_used && gAppsUptimeMs - s_cable_ms < 5000u);
}

/* The receiver off, nothing coming in on the cable and no Bluetooth: the loop may run at the sleep's pace too. */
static bool rest_ok(void)
{
	return RADIO_RxAsleep() && !gSystemIdle && !UPD_Busy()
	       && !(s_cable_used && gAppsUptimeMs - s_cable_ms < 5000u)
#if BT_LE_ENABLE
	       && !BTLE_IsOn()
#endif
	       ;
}

/* The panel asleep and the DAC closed under a dark screen, DOZE_MS after the last key or signal. The radio is awake: the receiver
 * goes on as before. The light wakes it (light_wake) and waits for nothing: PANEL_MS after SLPOUT the picture and the backlight come,
 * and PTT transmits meanwhile. */
static bool     s_doze;                  /* the panel is asleep */
static uint16_t s_panel_ms;              /* it wakes: this long until DISPON (declared above light_wake) */

static void doze_tick(void)
{
	static bool done;

	if (s_idle_sleep_ms < DOZE_MS || !screen_dark() || s_panel_ms) {
		done = false;
		return;
	}
	if (done)
		return;
	done = true;                         /* once each time: a beep in between (END BEEP) opens the DAC again */
	if (!s_doze) {
		s_doze = true;
		ST7735S_Sleep(true);
	}
#if APP_FM_ENABLE
	if (!WIRE_On())
		FMRX_BeepOff();
#endif
}

static void doze_end(void)
{
	if (!s_doze)
		return;
	s_doze = false;
	s_panel_ms = (uint16_t)(PANEL_MS + APP_TICK_MS);   /* panel_tick takes this pass's own time off yet */
	ST7735S_Wake(false);
}

/* every tick: the panel's time is up */
static void panel_tick(void)
{
	if (!s_panel_ms || (s_panel_ms = s_panel_ms > APP_TICK_MS ? (uint16_t)(s_panel_ms - APP_TICK_MS) : 0))
		return;
	ST7735S_Wake(true);
	s_redraw = true;
	if (s_light_on)
		BACKLIGHT_Set(true);
#if APP_FM_ENABLE
	/* the DAC for the key beeps again, as after a sleep. While something is heard or sent the first beep opens it */
	if (s_light_on && RADIO_State() == RADIO_RX && !s_app
#if BT_LE_ENABLE
	    && !BTLE_IsOn()                  /* open all the while under Bluetooth (FMRX_BeepOff) */
#endif
	    )
		FMRX_BeepPrepare();
#endif
}

/* It has to be one thing now: awake with its time waited out, or left to the sleep. */
static void doze_drop(void)
{
	s_doze = false;
	s_panel_ms = 0;
}

static void sleep_enter(void)
{
	if (s_panel_ms)
		SYSTEM_DelayMs(s_panel_ms);      /* SLPIN not sooner after SLPOUT */
	doze_drop();
	s_asleep = true;
	s_by_signal = false;
	s_dark_rx = s_dark_call = false;
	if (s_screen == SCREEN_APP && s_app && RADIO_Probing() && sleep_rx_free()) {
		TEXT_End();
		s_app->leave();
#if INPUT_ENABLE
		INPUT_Reset(s_app);              /* asleep is not open: its contacts are the radio's (app/input.c) */
#endif
		SERIAL_Reset(s_app);             /* nor is the cable its session (app/serial.c) */
	IO_Reset(s_app);                       /* the pins, the wire and the clock are the radio's again (app/io.c) */
	HEAR_Reset(s_app);                   /* and the sound it heard (app/audiolink.h) */
	LIGHT_Reset(s_light_on);          /* the lights, and the backlight as it was (app/light.c) */
		RF_Reset(s_app);
		APPDATA_Reset(s_app);
		s_paused = s_sleep_paused = true;
	}
	s_blink_ms = 0;
	BATTERY_Slept();
	BACKLIGHT_Set(false);
	s_light_on = false;
	s_warn_lit = s_warn_pulse = false;
	ST7735S_Sleep(true);
#if APP_FM_ENABLE
	FMRX_BeepOff();                      /* no DAC current while asleep (an open FM radio keeps it) */
#endif
	if (sleep_rx_free())
		duty_start();
}

static void sleep_wake(void)
{
	s_idle_sleep_ms = 0;
	duty_stop();
	if (!s_asleep)
		return;
	s_asleep = false;
	s_dark_rx = s_dark_call = false;
	if (s_sleep_paused && s_paused)
		s_pause_ms = s_by_signal ? 0 : CALL_MS;   /* a key: the app at once; a signal: 5 s after it */
	s_sleep_paused = false;
	if (RADIO_State() != RADIO_RX_OPEN)
		IO_LedRx(false);
	IO_LedTx(false);
	ST7735S_Sleep(false);
#if APP_FM_ENABLE
	FMRX_BeepPrepare();                  /* the beeps' DAC again */
#endif
	s_redraw = true;                     /* the panel kept its picture, but draw it all again anyway */
	s_light_on = false;
	light_wake();
}

/* ---- The time of day and the awake hold (Bandit 1.25; app/apps.h, SYS_FEATURE_CLOCK and SYS_FEATURE_AWAKE) */
#define CLOCK_FIRST 1577836800u          /* 2020-01-01 00:00:00 UTC */
#define CLOCK_LAST  4102444799u          /* 2099-12-31 23:59:59 UTC */
static uint32_t s_utc, s_utc_ms;         /* unix seconds UTC when SYSTEM_Ms() was s_utc_ms; 0: not known */

uint32_t CLOCK_Now(void)
{
	uint32_t s;

	if (!s_utc)
		return 0;
	s = (SYSTEM_Ms() - s_utc_ms) / 1000u;
	if (s >= 3600u) {                    /* moved on, so the 49.7-day wrap of the milliseconds never matters */
		s_utc += s;
		s_utc_ms += s * 1000u;
		s = 0;
	}
	return s_utc + s;
}

bool CLOCK_Set(uint32_t unix)
{
	if (unix < CLOCK_FIRST || unix > CLOCK_LAST)
		return false;
	s_utc = unix;
	s_utc_ms = SYSTEM_Ms();
	return true;
}

/* From the open app's own code: not from another's, a mode's or the background's */
void AWAKE_Hold(bool on)
{
	if (s_app && HEAR_Whose() == (const void *)s_app)
		s_awake = on ? s_app : 0;
}

/* the hold counts while its app is open on the screen and not left for a call or the sleep */
static bool awake_held(void) { return s_awake && s_awake == s_app && s_screen == SCREEN_APP && !s_paused; }

static uint16_t s_news_ms;

/* an app has news: the screen on, the green LED three times */
void APP_Notify(void)
{
	sleep_wake();
	light_wake();
	s_news_ms = 600;
	s_call_app = 0;
	if (s_bg)
		s_news = s_bg;
}

/* busy: something that keeps the radio awake (a key down, PTT, transmit, an open squelch, scanning, typing).
 * rx: nothing but an open squelch does. */
static void sleep_tick(bool busy, bool rx)
{
	uint32_t limit = (uint32_t)SLEEP_S[s_sleep_set < SLEEP_N ? s_sleep_set : SLEEP_DEFAULT] * 1000u;
	uint8_t bs = s_bsave < BSAVE_N ? BSAVE_OFF[s_bsave] : 0;

	gSystemRest = false;
	gSystemNap = nap_ok();
	if (s_doze && s_screen != SCREEN_MAIN)
		doze_end();                      /* an app may light the screen by itself */
	if (busy) {
		if (s_awake_blink) {
			s_awake_blink = false;
			if (RADIO_State() != RADIO_RX_OPEN)
				IO_LedRx(false);
		}
		if (rx && s_asleep && !s_rx_lit) {
			/* LIGHT ON RX off: the signal is heard, the panel and the lights stay off. The receiver is on for
			 * it (no duty cycle), and the red sleep flash gives way to the green LED the radio core lights */
			s_idle_sleep_ms = 0;
			duty_stop();
			IO_LedTx(false);
			s_dark_rx = true;
			return;
		}
		if (RADIO_State() == RADIO_RX)
			s_by_signal = false;         /* a key or the like */
		else if (s_asleep)
			s_by_signal = RADIO_State() == RADIO_RX_OPEN;
		if (!s_asleep && RADIO_State() != RADIO_RX_OPEN)
			warn_end();                  /* a reception: rx_light, which knows LIGHT ON RX */
		sleep_wake();                    /* SLEEP NOW stays pending until the keys are let go */
		return;
	}
	if (s_sleep_now) {
		s_sleep_now = false;
		sleep_enter();
		return;
	}
	if (s_asleep) {                      /* the red LED on for 50 ms every 5 s */
		s_blink_ms = (uint16_t)(((unsigned)s_blink_ms + APP_TICK_MS) % 5000u);
		IO_LedTx(s_blink_ms < 50u);
		if (s_dark_rx) {                 /* after a signal heard in the dark: listening all the time for a while */
			if ((s_idle_sleep_ms += APP_TICK_MS) < SLEEP_AGAIN_MS)
				return;
			s_dark_rx = false;
#if APP_FM_ENABLE
			FMRX_BeepOff();              /* a beep in between (END BEEP) opened the DAC: no current for it asleep */
#endif
			if (sleep_rx_free())
				duty_start();
		}
		if (sleep_rx_free())
			duty_tick(SLEEP_OFF_MS, SLEEP_LISTEN_MS);
		/* the charger comes: the screen on, as with a signal. 300 ms after a listen window the battery is calm again */
		static uint16_t look_ms;
		if (s_duty_on && !s_listening && s_phase_ms >= 300u && !BCAST_On() && (look_ms = (uint16_t)(look_ms + APP_TICK_MS)) >= 100u) {
			look_ms = 0;
			if (BATTERY_WatchSleep(ADC_Sum(ADC_CH_BATTERY, 16))) {
				s_by_signal = true;      /* asleep again after a while */
				sleep_wake();
				return;
			}
		}
		gSystemRest = rest_ok();
		return;
	}
	s_blink_ms = (uint16_t)(((unsigned)s_blink_ms + APP_TICK_MS) % 5000u);
	if (s_awake_led && !s_news_ms && RADIO_State() == RADIO_RX) {      /* AWAKE LED: the green one, 50 ms every 5 s */
		s_awake_blink = s_blink_ms < 50u;
		IO_LedRx(s_awake_blink);
	} else if (s_awake_blink) {
		s_awake_blink = false;
		IO_LedRx(false);
	}
	if (BATTERY_Charging() && !s_chg_sleep)
		s_idle_sleep_ms = 0;             /* and no battery save: the receiver's going on and off would hide the unplugging */
	else if (s_idle_sleep_ms < 0xFFFF0000u)
		s_idle_sleep_ms += APP_TICK_MS;
	if (s_by_signal && (!limit || limit > SLEEP_AGAIN_MS))
		limit = SLEEP_AGAIN_MS;          /* also after SLEEP NOW with SLEEP off */
	bool warning = limit && !s_by_signal && s_idle_sleep_ms + SLEEP_WARN_MS >= limit && s_idle_sleep_ms < limit;
	if (limit) {
		if (warning) {
			/* the last 10 s: the backlight on for 0.5 s every 2 s (as F4HWN) */
			doze_end();
			s_warn_lit = s_warn_lit || s_light_on;   /* for LIGHT ON RX off: whether it was lit (rx_light) */
			s_warn_pulse = (limit - s_idle_sleep_ms) % 2000u >= 1500u;
			BACKLIGHT_Set(s_warn_pulse);
			s_light_on = false;          /* a key then lights it again (light_wake) */
		} else if (s_idle_sleep_ms < limit)
			warn_end();
		if (s_idle_sleep_ms >= limit) {
			sleep_enter();
			return;
		}
	}
	if (!limit)
		warn_end();                      /* SLEEP set to OFF in the warning */
	if (bs && s_screen == SCREEN_MAIN && !BCAST_On() && !s_mode_run && !scope_spec_on() && s_idle_sleep_ms >= BSAVE_IDLE_MS) {
		duty_start();
		duty_tick((uint16_t)(bs * 100u), BSAVE_LISTEN_MS);
		if (!warning)                    /* it blinks: the panel has its picture */
			doze_tick();
		/* the off time in the dark, as asleep. Not with VOX, which listens to the microphone every pass */
		gSystemRest = rest_ok() && screen_dark() && gStock.raw[0x3A] != 1u
#if APP_FM_ENABLE
		              && !FMRX_Beeping()
#endif
		              ;
	} else
		duty_stop();
}

/* A PTT pin counts as changed only after PTT_STABLE_MS of the same readings (it bounced on a radio). One reading never
 * stands for more than PTT_READ_MS: after a slow tick a single low one used to be enough, and with the remote control
 * busy PTT-B keyed by itself (Sean, radio, 2026-11-28). A press after a slow tick is looked at for 8 ms more, and while
 * bytes come in on the cable (its contacts are beside the speaker-mic's PTT) it has to stay longer. */
#define PTT_STABLE_MS 40u
#define PTT_CABLE_MS  150u
#define PTT_READ_MS   5u
#define PTT_ARM_MS    1000u        /* both PTTs released this long after power-on before either works */
static bool     s_tx_swapped;      /* the side a PTT transmits on was swapped in; swapped back when TX ends */
static uint16_t s_ptt_arm_ms;
static bool ptt_debounced(bool raw, unsigned i)
{
	static bool    state[2];
	static uint8_t ms[2];
	uint8_t step = (uint8_t)(APP_TICK_MS < PTT_READ_MS ? APP_TICK_MS : PTT_READ_MS);
	uint8_t need = raw && s_cable_used && gAppsUptimeMs - s_cable_ms < 500u ? PTT_CABLE_MS : PTT_STABLE_MS;

	if (raw && !state[i] && APP_TICK_MS > 2u * PTT_READ_MS) {
		for (unsigned k = 0; k < 16u && raw; k++) {
			SYSTEM_DelayUs(500);
			raw = i ? KEYBOARD_IsPtt2Pressed() : KEYBOARD_IsPttPressed();
		}
		step = (uint8_t)(APP_TICK_MS < 20u ? APP_TICK_MS : 20u);
	}
	if (raw == state[i])
		ms[i] = 0;
	else if ((ms[i] = (uint8_t)(ms[i] + step)) >= need) {
		state[i] = raw;
		ms[i] = 0;
	}
	return state[i];
}

/* The battery is empty (app/flat.h). Counted once a second while nothing transmits: FLAT_WARN_S seconds low, then it says so for as long
 * again, asleep it doesn't; then everything goes off. A key or PTT while it says so: FLAT_MORE_MS more, as often as one likes. */
#define FLAT_WARN_S  30u
#define FLAT_MORE_MS 300000u
static uint8_t  s_flat_s;
static bool     s_flat_more;
static uint32_t s_flat_until;

static void flat_enter(void)
{
	sweep_end();
	SCAN_Stop();
	tscan_stop();
	if (s_app) {
		const AppDef_t *a = s_app;
		s_app = 0;
		TEXT_End();
		app_leave(a);
	}
	APP_BackgroundEnd();
	BCAST_Stop();
	dw_end();
	duty_rx_active();
#if SETTINGS_ENABLE_SAVE
	keep_write();
	if (s_save_due || s_fm_wait)
		save_now();
#endif
	BACKLIGHT_Set(false);
	doze_drop();
	ST7735S_Sleep(true);
	IO_Lamp(false);
	s_lamp_mode = 0;
	IO_LedRx(false);
	IO_LedTx(false);
#if APP_FM_ENABLE
	FMRX_BeepOff();
#endif
	RADIO_RxSleep();
	IO_Amp(0xFF, false);
#if BT_LE_ENABLE
	BT_Init(0);
	for (unsigned i = 0; i < 30u; i++) {     /* the link gets to say so */
		SYSTEM_DelayMs(10);
		BTLE_Tick();
	}
#endif
	FLAT_Run();
}

/* once a second */
static void flat_tick(void)
{
	uint16_t mv = BATTERY_Millivolts();

	if (s_flat_more && (int32_t)(gAppsUptimeMs - s_flat_until) >= 0)
		s_flat_more = false;
	if (mv < FLAT_MIN_MV || mv > FLAT_MV || s_flat_more || BATTERY_Charging() || UPD_Busy()
#if MON_ENABLE
	    || REMSET_Busy()
#endif
	    ) {
		s_flat_s = 0;
		return;
	}
	s_flat_s++;
	if (s_flat_s >= FLAT_WARN_S * (s_asleep ? 1u : 2u))
		flat_enter();
	if (s_flat_s >= FLAT_WARN_S && !s_asleep) {
		if (s_flat_s == FLAT_WARN_S)
			light_wake();
		note("EMPTY: KEY = 5 MIN", COLOR_TX);
		if (s_flat_s % 5u == 0)
			RADIO_Beep(500, 200);
	}
}

/* a key or PTT */
static void flat_key(void)
{
	if (s_flat_s >= FLAT_WARN_S) {
		s_flat_more = true;
		s_flat_until = gAppsUptimeMs + FLAT_MORE_MS;
		note("ON FOR 5 MIN MORE", COLOR_WARN);
	}
	s_flat_s = 0;
}

/* what an app's key or tick returned */
/* Broadcast FM in the VFO (bc_mode): tuning into 87.5-108 MHz picks WFM by itself, leaving 64-108 MHz drops it;
 * the FM receiver plays while the selected side is on WFM on the main screen or in the menus, and stops for an
 * app, a scan, a tone scan, dual watch's look at the other side or a transmission (PTT is refused on WFM by
 * RADIO_Park). It starts once the frequency has stayed BC_SETTLE_MS (starting takes about a second; then retuning
 * is quick). A start that fails is not tried again on that frequency. */
#define BC_SETTLE_MS 300u
static uint32_t s_bc_last[2];            /* each side's frequency at the last tick */
static uint32_t s_bc_fail;               /* the frequency a start failed on */
static uint32_t s_bc_freq;               /* where the FM receiver is tuned */
static uint8_t  s_bc_vol;
static uint16_t s_bc_wait;

/* The volume with the level a program set on the remote's link (radio/radio.h RADIO_SetLevel) */
static uint8_t bc_level(void) { return (uint8_t)(gVfo.volume * RADIO_Level() / 15u); }

static void bc_tick(void)
{
	bool want;

	if (!APP_FM_ENABLE)
		return;
	if (!s_peek) {
		uint32_t f = gVfo.freq, was = s_bc_last[s_active];
		bool auto_now = f >= BCAST_AUTO_MIN && f <= BCAST_MAX, auto_was = was >= BCAST_AUTO_MIN && was <= BCAST_MAX;
		if (f < BCAST_MIN || f > BCAST_MAX)
			gVfo.wfm = false;            /* tuned away: the BK4819 again, on W or N as before */
		else if (auto_now && !auto_was && !s_mr && !CRASH_Safe())
			gVfo.wfm = true;             /* into the broadcast band: WFM (not on a safe start); a channel has its own */
		if (f != was)
			s_bc_wait = 0;
		s_bc_last[s_active] = f;
	}
	want = bc_mode(&gVfo) && !s_peek && s_screen != SCREEN_APP && !s_app && !SCAN_Active() && !s_tscan
	       && RADIO_State() != RADIO_TX && gVfo.freq != s_bc_fail;
	if (!want) {
		if (BCAST_On())
			BCAST_Stop();
		if (!bc_mode(&gVfo))
			s_bc_fail = 0;
		s_bc_wait = 0;
		return;
	}
	if (!BCAST_On()) {
		if ((s_bc_wait = (uint16_t)(s_bc_wait + APP_TICK_MS)) < BC_SETTLE_MS)
			return;
		s_bc_wait = 0;
		find_free(0);
		dw_end();
		RADIO_Monitor(false);
		if (!BCAST_Start(gVfo.freq, bc_level())) {
			s_bc_fail = gVfo.freq;
			note("FM RECEIVER FAILED", COLOR_TX);
			return;
		}
		s_bc_freq = gVfo.freq;
		s_bc_vol = bc_level();
		s_redraw = true;                 /* the start took about a second */
	}
	if (gVfo.freq != s_bc_freq) {
		s_bc_freq = gVfo.freq;
		BCAST_Tune(s_bc_freq);
	}
	if (bc_level() != s_bc_vol) {
		s_bc_vol = bc_level();
		BCAST_Volume(s_bc_vol);
	}
	BCAST_Tick();
}

/* Receive priority (ENABLE_RX_PRIORITY): a call on the selected side (or, with dual watch on, the other one) while an
 * app is open takes over the app's top bar, and the app stays open (Sean, 2026-11-29; before, the main screen came up).
 * An app that leaves the receiver on gVfo: the squelch opening (RADIO_RX_OPEN, tone included) is enough, and it goes on
 * underneath. An app that has the receiver (spectrum, FM: RADIO_Probe*): once a second and side a few ms there
 * (RADIO_ProbePeek), two hits in a row; FM RADIO, which only has the MCU's receiver: all the time (fm_watch). It is left, so the call is heard, and entered again CALL_MS after it.
 * Programming over the cable is never interrupted (a CHIRP session runs inside PROGRAM_Poll); neither is
 * transmitting. */
#ifndef RX_PRIORITY
#define RX_PRIORITY 1
#endif

/* which app is open; a build without that app: never */
#define IS_METER (s_app && s_app == MODULES_Find(MOD_METER))
#define IS_APRS (s_app && s_app == MODULES_Find(MOD_APRS))
#define IS_SUBGHZ (s_app && s_app == MODULES_Find(MOD_SUBGHZ))
#define IS_FCOPY (s_app && s_app == MODULES_Find(MOD_FCOPY))
#define IS_TEXT (s_app && s_app == MODULES_Find(MOD_TEXT))
/* people's own (USER_APP_RX): an app with busy(), but for FIND HUB, whose it is another thing */
#define IS_OWN_RX (s_app && s_app->busy && s_app != MODULES_Find(MOD_FINDHUB))
#define IS_BTCHIRP (s_app && s_app == MODULES_Find(MOD_BTCHIRP))

/* an app with the selected side (APP_RF, SIGNAL METER) or the receiver on its own frequency (APRS, SUB-GHZ, FREQ
 * COPY) or the selected side's modem (TEXT): what it hears is its own business, so it is left open */
/* What is heard goes to a phone or a computer that listens (app/audiolink.h): on the main screen, and in the apps that hear with the
 * system's own receivers and never take the wire. Another app may want the wire at any time */
static bool sound_ours(void)
{
	return !gAppMode && (!s_app || s_app == MODULES_Find(MOD_WEATHER) || s_app == MODULES_Find(MOD_SDR) || s_app == MODULES_Find(MOD_FMRADIO));
}

static bool hears(void) { return s_app == &APP_UPDATE || IS_RF_APP || IS_METER || IS_APRS || IS_SUBGHZ || IS_FCOPY || IS_TEXT || IS_OWN_RX; }

/* the receiver is free for the duty cycle: no app plays or records with it */
static bool sleep_rx_free(void)
{
	if (BCAST_On() || s_over)            /* the menu over an app: the app still has what it had */
		return false;
	if (s_screen != SCREEN_APP || !s_app || s_paused)
		return true;
	return !(hears() && !IS_METER) && !IS_BTCHIRP && !RADIO_ProbeListening()
#if APP_FM_ENABLE
	       && s_app != MODULES_Find(MOD_FMRADIO)
#endif
	       ;
}

/* dual watch in the open app: not in one that has the receiver or its own frequency, nor the signal meter (the level
 * would jump), nor while BT CHIRP reads the settings. APP_RF: after 5 s without a signal, so a message isn't cut. */
static bool dw_in_app(void)
{
	static uint16_t quiet_ms;

	if (!s_app || RADIO_Probing() || RADIO_State() == RADIO_TX)
		return false;
	if (IS_BTCHIRP)
		return false;
	if (IS_RF_APP) {                     /* dual watch after 5 s with nothing heard, sent or busy */
		if (s_peek)
			return true;
		if (RADIO_Carrier() || RADIO_CwActive() || (s_app->busy && s_app->busy()))
			quiet_ms = 0;
		else if (quiet_ms < 5000u)
			quiet_ms = (uint16_t)(quiet_ms + APP_TICK_MS);
		return quiet_ms >= 5000u;
	}
	return !hears();
}

#if APP_FM_ENABLE
/* the BK4819 listens to the selected side while FM RADIO plays; with dual watch to both by turns, staying where a signal is
 * looked at (a tone takes a moment) */
static bool fm_watch(void)
{
	static uint8_t at, ms10;
	const Vfo_t *o = &s_side[s_active ^ 1u].vfo;
	bool dw = gStock.raw[SET_DUAL_WATCH] != 0, hit;

	if (!dw)
		at = 0;
	if (dw && ++ms10 >= (RADIO_ProbeWatchBusy() ? 60u : 15u)) {
		ms10 = 0;
		at ^= 1u;
	}
	if (bc_mode(at ? o : &gVfo))         /* broadcast FM: not the BK4819's */
		return false;
	if (at) {
		Vfo_t keep = gVfo;
		side_save();
		gVfo = *o;
		hit = RADIO_ProbeWatch();
		gVfo = keep;
	} else
		hit = RADIO_ProbeWatch();
	return hit;
}
#endif

static bool incoming(void)
{
	static uint16_t ms;
	static uint8_t  hits[2];
	static bool     other;
	uint8_t i;
	bool dw = gStock.raw[SET_DUAL_WATCH] != 0, hit;
	const Vfo_t *o = &s_side[s_active ^ 1u].vfo;

	if (!RX_PRIORITY || s_app_calls == APP_CALLS_OFF || RADIO_State() == RADIO_TX || s_ptt_here || (hears() && !s_peek_held)) {
		hits[0] = hits[1] = 0;
		return false;
	}
#if APP_FM_ENABLE
	if (s_app && s_app == MODULES_Find(MOD_FMRADIO)) {
		static uint16_t step;            /* it counts in steps of 10 ms, and this comes each pass (radio.c RADIO_ProbeWatch) */

		if ((step = (uint16_t)(step + APP_TICK_MS)) < 10u)
			return false;
		step = 0;
		return s_app_calls == APP_CALLS_ALL && fm_watch();   /* CALL BREAK-IN NOT FM APP: FM RADIO plays on */
	}
#endif
	if ((ms = (uint16_t)(ms + APP_TICK_MS)) < (dw ? 500u : 1000u))
		return false;
	ms = 0;
	other = dw && !other;
	i = other;
	if (bc_mode(other ? o : &gVfo))      /* broadcast FM: not the BK4819's */
		return false;
	if (other) {
		Vfo_t keep = gVfo;
		side_save();
		gVfo = *o;
		hit = RADIO_ProbePeek();
		gVfo = keep;
	} else
		hit = RADIO_ProbePeek();
	hits[i] = hit ? (uint8_t)(hits[i] + 1u) : 0;
	if (hits[i] < 2u)
		return false;
	hits[0] = hits[1] = 0;
	return true;
}

static bool in_app(void) { return s_app && (s_screen == SCREEN_APP || s_screen == SCREEN_HELP); }

/* no ticks and keys for the app: it was left for a call, the call is on the other side and the app listens to the
 * receiver itself (APP_RF), or the call is being answered */
static bool app_frozen(void) { return s_paused || s_ptt_call || (IS_RF_APP && s_peek_held); }

/* the games and the like: their keys have nothing to do with the sides, so a call on the other one goes on, and so does
 * looking there (in a game keys come faster than DW_ACTIVE_MS: it never got to look) */
static bool key_keeps_call(KEY_Code_t k)
{
	static const uint8_t IDS[] = { MOD_SNAKE, MOD_TIMER, MOD_HAMREF };

	if (s_screen != SCREEN_APP || !s_app || KEY_BASE(k) == KEY_ACT_EXIT)
		return false;
	for (unsigned i = 0; i < sizeof IDS; i++)
		if (s_app == MODULES_Find(IDS[i]))
			return true;
	{
		const ModHead_t *h = MODULES_HeadOf(s_app);
		return h && (h->flags & MOD_F_QUIET);
	}
}

/* the top bar: side and name or frequency, and the strength */
static void call_show(void)
{
	UiStatus_t *u = &gUiStatus;
	const Side_t *o = &s_side[s_active ^ 1u];
	bool mr = s_peek ? o->mr : s_mr;
	const char *n = s_peek ? o->name : s_ch_name;
	char b[12], *p = u->call;

	*p++ = (char)('A' + (s_active ^ (s_peek ? 1u : 0u)));
	*p++ = ':';
	*p++ = ' ';
	if (!(mr && n[0])) {
		int k = 8;
		n = UI_FormatFreq(b, gVfo.freq);
		while (*n == ' ')
			n++;
		while (k > 6 && b[k] == '0')     /* 462.5625, 146.520 */
			b[k--] = 0;
	}
	copy_text(p, n, (unsigned)(u->call + sizeof u->call - p));
}

static void call_tick(bool ptt)
{
	UiStatus_t *u = &gUiStatus;
	bool tx = RADIO_State() == RADIO_TX;

	if (s_ptt_call && !ptt && !tx && !s_tx_swapped && !s_tail_ms && !s_eot)
		s_ptt_call = false;
	if (!RX_PRIORITY || !in_app()) {
		s_call_ms = 0;
		s_paused = s_ptt_call = false;
		u->call[0] = 0;
		return;
	}
	if (s_ptt_call && tx) {
		s_call_ms = CALL_MS;
		call_show();
		u->call_tx = true;
		u->call_bars = UI_CALL_BARS;
	} else if (!tx && !RADIO_Probing() && RADIO_State() == RADIO_RX_OPEN && gVfo.squelch && !RADIO_MonitorOn()
	           && !(hears() && !s_peek_held)) {
		s_call_ms = CALL_MS;
		call_show();
		u->call_tx = false;
		u->call_bars = meter_bars();
		s_pause_ms = 0;
	} else if (s_call_ms) {
		u->call_tx = false;
		u->call_bars = 0;
		if (!s_ptt_call)
			s_call_ms = s_call_ms > APP_TICK_MS ? (uint16_t)(s_call_ms - APP_TICK_MS) : 0;
	}
	if (!s_call_ms)
		u->call[0] = 0;
	if (!s_paused || (s_asleep && !s_dark_call))   /* left for a call, or for the sleep (sleep_enter) */
		return;
	if (ptt || RADIO_State() != RADIO_RX || s_peek_held || s_tx_swapped || s_tail_ms || s_eot || s_screen != SCREEN_APP) {
		s_pause_ms = 0;                  /* still talking, or answering */
		return;
	}
	if ((s_pause_ms = (uint16_t)(s_pause_ms + APP_TICK_MS)) < CALL_MS)
		return;
	s_paused = false;
	s_dark_call = false;
	dw_end();
	BCAST_Stop();
#if INPUT_ENABLE
	INPUT_Open(s_app);                   /* back from the call or the sleep: the contacts are its own (app/input.c) */
#endif
	SERIAL_Open(s_app);                  /* and it may claim the cable again (app/serial.c) */
	IO_Open(s_app);                      /* and the pins, the wire and the clock (app/io.c) */
	RF_Open(s_app);                      /* and the radio, if it declares APP_RF (app/rf.c) */
	APPDATA_Open(s_app);                 /* and its own bytes again (app/appdata.c) */
	HEAR_Running(s_app);                 /* and it may hear again (app/audiolink.h) */
	s_app->enter();
	s_redraw = true;
}

static void find_tick(void)
{
#ifdef MOD_FINDHUB                       /* FIND HUB is an app of the apps repo since 2026-12-03 */
	const AppDef_t *f = BT_LE_ENABLE ? MODULES_Find(MOD_FINDHUB) : 0;
#else
	const AppDef_t *f = 0;
#endif

	if (!f || s_app == f || s_app == &APP_UPDATE || UPD_Busy())   /* it may be written just now (app_open ended it) */
		return;
	if (BCAST_On() || hears() || bt_app(s_app))
		f->leave();
	else
		f->busy();
}

static void app_result(AppsResult_t r)
{
	if (r == APPS_RELOAD) {              /* BT CHIRP wrote new channels and settings: as after a cable upload */
		start_from_stock();
		if (s_mr && SCAN_Active()) scan_map();
		return;
	}
	if (r == APPS_MENU && s_app) {       /* the system menu over the app, which stays open (s_over) */
		TEXT_End();
		s_menu_edit = 0;
		s_menu_sec = -1;
		s_menu_num_len = 0;
		s_menu_hidden = false;
		menu_tiles();
		go(SCREEN_MENU);
		s_over = true;
		RADIO_ProbeHold(true);           /* a setting changed there waits for the app's RADIO_ProbeEnd */
		return;
	}
	if (r != APPS_STAY) {
		const AppDef_t *next;
		app_close(r);
		if ((next = TASKS_Chosen()) != 0 || (next = LAUNCH_Next()) != 0)   /* TASK MANAGER, or the app asked for one */
			app_open(next);
		else if (r == APPS_EXIT && s_go_sec >= 0) {
			if (s_screen != SCREEN_MENU)
				go(SCREEN_MENU);         /* the app asked for a place in the menu (MenuFeature_t open) */
			menu_open(s_go_sec, s_go_row);
		}
		s_go_sec = -1;
	}
}

/* ------------------------------------------------------------------------------------------- SCOPE VIEW */
#define SCOPE_WAVE_MS    500u            /* AUTO: the wave stays this long after a signal (3 s was the whole wave going by) */
#define WAVE_COL_MS       60u            /* a wave column: the loudest of this long; 42 of them are 2.5 s */
#define WAVE_FRAME_MS     40u            /* BARS: worked out again this often */
/* personal build (2026-12-19): the height from how this sound has been, not from fixed dB. Broadcast FM is
 * compressed, and a scale from the loudest down stayed at the top; one against the average (in 16ths of a step it
 * also stuck up to 4 steps off: the division rounded toward zero) was red most of the time on a radio, as a column is
 * the loudest of 60 ms and real sound swings widely in that. Now two levels are followed on the columns themselves:
 * the one a tenth of them stay under (WAVE_LO_H, near the bottom) and the one a tenth go over (WAVE_HI_H, where red
 * starts), at least 3 dB apart (a steady sound stays green). A model gave 61-67 % green, 21-27 % yellow and 10-11 %
 * red for sounds swinging 3 to 14 dB. */
#define WAVE_LO_H         16             /* the lower level's height, 16ths of a pixel of UI_WAVE_MAX's (80) */
#define WAVE_HI_H         72             /* the upper level's: red from here (rounded to 5 of 5 pixels) */
#define WAVE_SPAN_LEAST  128             /* the two at least 2 steps (3 dB) apart, 64ths of a step */
/* personal build (2026-12-20): a burst of 8 columns every 100 ms left the frequency about 70 ms at a time, each
 * ending in a new calibration, and on a radio a modest repeater (443.375 MHz, no tone) never opened the squelch in
 * SCOPE VIEW; MONITOR held opened it, and SINGLE VFO and DUAL WATCH (300 and 200 ms a side) heard it by themselves.
 * So the frequency now gets SPEC_DWELL_MS unbroken after each burst, and no burst starts while its own level stands
 * over what it has been (SPEC_OVER), for up to SPEC_HOLD_MS. */
#define SPEC_DWELL_MS    400u            /* on the frequency, untouched, after each burst of the spectrum */
#define SPEC_BURST        14u            /* a burst's columns, every third one: about 50 ms off the frequency */
#define SPEC_FIELDS (UI_SCOPE_N / SPEC_BURST)   /* bursts to a sweep (3 of about 450 ms: about 1.35 s) */
#define SPEC_OVER          6u            /* the frequency's level 3 dB over its own floor: no burst yet */
#define SPEC_HOLD_MS    1000u            /* for this long at most; then that level is the floor */
#define SPEC_FALL_MS     100u            /* the peak hold falls this often, between bursts too */
#define SPEC_SETTLE_US  3200u            /* as the spectrum app (F4HWN's scan delay) */
#define SPEC_QUIET_MS   1000u            /* and only once nothing has been heard for this long */

/* a level in 1.5 dB steps from the BK4819's voice amplitude (REG_64), as the microphone meter: 6 dB a bit from 8 */
static uint8_t voice_steps(uint16_t a)
{
	unsigned b = 4;

	if (a < 8u)
		return 0;
	while (b < 15u && (a >> b))
		b++;
	return (uint8_t)((b - 3u) * 4u + ((a >> (b - 3u)) & 3u));
}

static uint8_t  s_mic_now;               /* the microphone's level as read this tick (the meter's read, APP_Tick), 0 = not read */
static uint8_t  s_wave_raw, s_bars_raw;  /* the loudest of this column, of this BARS frame (1.5 dB steps) */
static uint8_t  s_wave_src;              /* whose level it is (1 FM RADIO, 2 sending, 3 broadcast FM, 4 a signal) */
static int32_t  s_wave_q_lo, s_wave_q_hi;   /* the levels a tenth of the columns stay under, go over (64ths of a step; 0 none) */
static uint16_t s_wave_ms, s_bars_ms;

/* The voice's level: while sending the microphone's (REG_64), while broadcast FM plays its loudest sample
 * (FMRX_AudioPeak), while a signal is heard REG_6F's low 7 bits taken as dB
 * (on one NRFB radio, 2026-12-17, REG_6F moved with the received voice and REG_64 did not); its height between the
 * levels it has lately kept under and gone over (WAVE_LO_H, WAVE_HI_H), so any voice shows how it moves.
 * WAVE: a column every WAVE_COL_MS, the loudest of it, the newest at the right (2.5 s across).
 * BARS: every WAVE_FRAME_MS each bar takes the loudest of it, 60 % at the ends to all of it in the middle, a random
 * 50-100 % of that its own (so they move apart); up at once, down a third of the way a frame (personal build,
 * 2026-12-19: bars that moved outward from the middle were not liked). */
/* a level (1.5 dB steps) as a height in 16ths of a pixel, 0 to UI_WAVE_MAX's 80, between the levels followed */
static uint16_t wave_h16(uint8_t raw)
{
	int32_t r = (int32_t)raw << 6, span, h;

	if (!raw)
		return 0;
	if (!s_wave_q_hi) {                  /* the first: a little room either way until the levels have settled */
		s_wave_q_lo = r - (2 << 6);
		s_wave_q_hi = r + (1 << 6);
	}
	span = s_wave_q_hi - s_wave_q_lo < WAVE_SPAN_LEAST ? WAVE_SPAN_LEAST : s_wave_q_hi - s_wave_q_lo;
	h = WAVE_LO_H + (r - s_wave_q_lo) * (WAVE_HI_H - WAVE_LO_H) / span;
	return (uint16_t)(h < 0 ? 0 : h > UI_WAVE_MAX * 16 ? UI_WAVE_MAX * 16 : h);
}

static void wave_tick(bool fmapp)
{
	uint8_t lv = 0, c;
	bool tx = RADIO_State() == RADIO_TX, rx = RADIO_State() == RADIO_RX_OPEN && (!s_peek || s_peek_held);   /* either side */
	bool fm = !tx && BCAST_On();         /* broadcast FM: the FM receiver's sound, in the same 1.5 dB steps (2026-12-18) */

	if (fmapp) {                         /* FM RADIO open: its sound, for its panel (APP_ScopeCols) */
#if APP_FM_ENABLE
		lv = voice_steps(FMRX_AudioPeak());
#endif
	} else if (tx)
		lv = s_mic_now;                  /* read once a tick, for the meter too; MIC METER OFF: no read, a flat line */
	else if (fm)
		lv = voice_steps(BCAST_AudioPeak());
	else if (rx)
		lv = (uint8_t)((BK4819_GetAfLevel() & 0x7Fu) * 2u / 3u);
	if (tx || rx || fm)
		s_wave_left = SCOPE_WAVE_MS;
	else if (s_wave_left)
		s_wave_left = s_wave_left > APP_TICK_MS ? (uint16_t)(s_wave_left - APP_TICK_MS) : 0u;
	{
		uint8_t src = fmapp ? 1u : tx ? 2u : fm ? 3u : rx ? 4u : s_wave_src;
		if (src != s_wave_src) {         /* another source measures in its own way: its own levels from now */
			s_wave_src = src;
			s_wave_q_lo = s_wave_q_hi = 0;
		}
	}
	if (lv > s_wave_raw)
		s_wave_raw = lv;
	if (lv > s_bars_raw)
		s_bars_raw = lv;
	if ((s_wave_ms += APP_TICK_MS) >= WAVE_COL_MS) {
		uint8_t raw = s_wave_raw;
		s_wave_ms = 0;
		s_wave_raw = 0;
		c = (uint8_t)((wave_h16(raw) + 8u) / 16u);
		if (raw) {                       /* the levels follow: up 9 parts and down 1 (a tenth over), the other way */
			int32_t r = (int32_t)raw << 6;
			s_wave_q_hi += r > s_wave_q_hi ? 18 : -2;
			s_wave_q_lo += r > s_wave_q_lo ? 2 : -18;
		}
		for (unsigned i = 0; i + 1u < UI_SCOPE_N; i++)
			s_wave[i] = s_wave[i + 1u];
		s_wave[UI_SCOPE_N - 1u] = c;
	}
	if (s_scope_kind != SCOPE_BARS && !fmapp)
		s_bars_raw = 0;                  /* no BARS shown: nothing kept for them */
	if ((s_scope_kind != SCOPE_BARS && !fmapp) || (s_bars_ms += APP_TICK_MS) < WAVE_FRAME_MS)
		return;
	s_bars_ms = 0;
	uint16_t lv16 = wave_h16(s_bars_raw);   /* the loudest of this frame, 16ths of a pixel */
	s_bars_raw = 0;
	for (unsigned i = 0; i < UI_SCOPE_N; i++) {
		int k = 2 * (int)i - (UI_SCOPE_N - 1);                               /* -41..41: from the middle */
		uint32_t shape = 256u - (uint32_t)(k * k) * 102u / (uint32_t)((UI_SCOPE_N - 1) * (UI_SCOPE_N - 1));
		uint32_t jit, want;
		s_wave_rng = s_wave_rng * 1103515245u + 12345u;
		jit = 128u + (s_wave_rng >> 16) % 129u;                            /* 50-100 % */
		want = ((uint32_t)lv16 * shape * jit + (1u << 15)) >> 16;      /* 16ths of a pixel */
		s_bars16[i] = want >= s_bars16[i] ? (uint8_t)want : (uint8_t)(s_bars16[i] - (s_bars16[i] - want + 2u) / 3u);
		s_bars[i] = (uint8_t)((s_bars16[i] + 8u) / 16u);
	}
}

static uint8_t  s_spec_pos;
static bool     s_spec_swept;
/* A burst blocks its tick for about 50 ms, and on a radio the next tick is told that as its APP_TICK_MS (main.c). The
 * receiver was away for it, so that one length is counted neither as time listened (it made the listen about 345 ms,
 * not 400) nor as radio.c's 10 ms steps: five or six RADIO_Ticks ran at once just after the calibration, and the
 * lock watch's 30 ms wait was over in the first three, the lock bit then read twice within microseconds of each
 * other (two low reads are a new calibration and an RX RELOCKED note; docs/RE-NOTES.md has the lock visible only by
 * 2 ms). 2: a burst ended this tick; APP_Tick's radio steps make it 1, spec_tick 0. */
static uint8_t  s_spec_away;
static uint16_t s_spec_ms, s_spec_quiet, s_spec_lo, s_spec_top;   /* s_spec_top: the strongest lately (auto scale) */
static uint16_t s_spec_own;              /* the frequency's own level between bursts, 8ths of raw RSSI; 0 = not known */

_Static_assert(SPEC_BURST * SPEC_FIELDS == UI_SCOPE_N, "a sweep is a whole number of bursts");

/* the peak hold: up at once, down fall 16ths of a pixel */
static void spec_peaks(unsigned fall)
{
	for (unsigned j = 0; j < UI_SCOPE_N; j++)
		s_spec_pk[j] = s_spec_pk[j] > s_spec_h[j] * 16u + fall ? (uint8_t)(s_spec_pk[j] - fall) : (uint8_t)(s_spec_h[j] * 16u);
}

/* The spectrum: UI_SCOPE_N frequencies one step apart, the active side's in the middle, measured through the spectrum
 * app's probe SPEC_BURST at a time, every third column so each burst moves the whole width. Only while nothing at all
 * is heard on the frequency (no carrier, tone or not, for SPEC_QUIET_MS), and not while anything else has the
 * receiver. Between two bursts the frequency is listened to for SPEC_DWELL_MS with nothing written to the chip (about
 * 89 % of the time on it; the first version was away 30 % in 70 ms pieces and a modest signal never opened), and the
 * next burst waits while the frequency's own level is over its floor: a signal on its way to opening the squelch.
 * The spectrum's floor is the typical column, moved only past SPEC_FLOOR_HYST (2026-12-17: it bobbed a pixel as the
 * quietest column changed). */
static void spec_tick(bool want)
{
	uint32_t step = RADIO_Air833(&gVfo) ? 833u : RADIO_StepAt(gVfo.step);
	bool busy = RADIO_State() != RADIO_RX || RADIO_Carrier() || RADIO_MonitorOn();
	uint16_t was = s_spec_ms, own;
	bool turn = s_spec_turn == SPEC_TURN_NOW;   /* dual watch waits this one tick for a burst */

	if (turn)
		s_spec_turn = SPEC_TURN_HAD;
	if (s_peek) {                        /* gVfo is the other side's: the picture stays as it is */
		s_spec_ms = 0;
		if (s_peek_held)
			s_spec_quiet = 0;
		return;
	}
	if (gVfo.freq != s_spec_f || step != s_spec_step) {
		s_spec_f = gVfo.freq;
		s_spec_step = step;
		s_spec_pos = 0;
		s_spec_swept = false;
		s_spec_lo = s_spec_top = 0;
		s_spec_own = 0;
		s_spec_mark = UI_SCOPE_N;
		for (unsigned i = 0; i < UI_SCOPE_N; i++)
			s_spec[i] = 0, s_spec_h[i] = 0, s_spec_pk[i] = 0;
	}
	s_spec_quiet = busy ? 0u : s_spec_quiet < SPEC_QUIET_MS ? (uint16_t)(s_spec_quiet + APP_TICK_MS) : s_spec_quiet;
	if (!want || busy || !(s_light_on || MON_ScopeOn()) || RADIO_Beeping() || dac_beeping() || RADIO_RxAsleep() || RADIO_Probing()
	    || RADIO_OverlayOn() || SCAN_Active() || s_tscan || s_prio_on || s_entry_len || side_mode(s_active)
	    || s_duty_on || s_tail_ms || cw_shown() || bc_mode(&gVfo) || BCAST_On() || s_app) {
		s_spec_ms = 0;                   /* the receiver was not listening there: the whole time again */
		return;
	}
	/* s_spec_ms: how long the frequency has been listened to since the last burst or anything else */
	if (s_spec_away)
		s_spec_away = 0;                 /* this tick's length is the burst's: not listened */
	else if (s_spec_ms < SPEC_DWELL_MS + SPEC_HOLD_MS)
		s_spec_ms = (uint16_t)(s_spec_ms + APP_TICK_MS);
	if (s_spec_quiet < SPEC_QUIET_MS) {
		if (s_spec_ms > SPEC_DWELL_MS)
			s_spec_ms = SPEC_DWELL_MS;   /* the wait for a level over the floor starts when the sweep may */
		return;
	}
	if (s_spec_ms / SPEC_FALL_MS != was / SPEC_FALL_MS)
		spec_peaks(SPEC_PK_FALL);        /* a pixel in about half a second, the sweep waiting or not */
	if (RADIO_Opening()) {               /* the chip hears something, the squelch is about to open: a burst would start that again */
		if (s_spec_ms > SPEC_DWELL_MS)
			s_spec_ms = SPEC_DWELL_MS;
		return;
	}
	if (s_dw_runs ? !turn : s_spec_ms < SPEC_DWELL_MS)   /* with dual watch a burst a turn, after DW_ACTIVE_MS */
		return;
	if (ISL_Rolling()) {                 /* a long name scrolls through, once: a burst would stop it for 50 ms */
		s_spec_ms = SPEC_DWELL_MS;
		return;
	}
	/* the frequency's own level, read by RADIO_Tick this tick and settled long ago: over what it has been, something
	 * is there that the chip's squelch has not opened for yet, and going away now would start that again */
	own = RADIO_Rssi();
	/* waited long enough for it: with dual watch in turns, as each one starts the time again */
	static uint8_t over;
	bool late = s_dw_runs ? over >= SPEC_HOLD_MS / DW_ACTIVE_MS : s_spec_ms >= SPEC_DWELL_MS + SPEC_HOLD_MS;
	if (s_spec_own && own >= s_spec_own / 8u + SPEC_OVER && !late) {
		over += turn;
		return;
	}
	over = 0;
	if (!s_spec_own || late)
		s_spec_own = (uint16_t)(own * 8u);   /* the first, or a carrier that never opens: the floor from here on */
	else if (own * 8u < s_spec_own)
		s_spec_own = (uint16_t)((s_spec_own + own * 8u) / 2u);   /* down fast, up an eighth of the way */
	else
		s_spec_own = (uint16_t)(s_spec_own - s_spec_own / 8u + own);
	gRdsAt = 'V';
	RADIO_ProbeBegin();
	for (unsigned n = 0; n < SPEC_BURST; n++) {
		/* every third column: 0, 3, .. 39, then 1, 4, .. 40, then 2, 5, .. 41 */
		uint8_t i = (uint8_t)(s_spec_pos % SPEC_BURST * SPEC_FIELDS + s_spec_pos / SPEC_BURST);
		int32_t f = (int32_t)s_spec_f + ((int32_t)i - (int32_t)(UI_SCOPE_N / 2u)) * (int32_t)step;
		uint16_t r = f > 0 && FREQ_OK((uint32_t)f) ? RADIO_ProbeRssi((uint32_t)f, SPEC_SETTLE_US) : 0u;
		/* a rise shows at once, a fall leaves a quarter of the gap each sweep (the app halves it, twice as often) */
		s_spec[i] = r >= s_spec[i] || !s_spec_swept ? r : (uint16_t)((s_spec[i] + 3u * r) / 4u);
		if (++s_spec_pos >= UI_SCOPE_N) {
			uint16_t best = 0;
			uint32_t sum = 0;
			unsigned k = 0, m = 0;
			s_spec_pos = 0;
			s_spec_swept = true;
			for (unsigned j = 0; j < UI_SCOPE_N; j++)
				if (s_spec[j]) {
					sum += s_spec[j];
					k++;
					if (s_spec[j] > best)
						best = s_spec[j], m = j;
				}
			if (k) {
				/* the floor: the typical column (the middle one), moved only past SPEC_FLOOR_HYST */
				s_spec_lo = floor_follow(s_spec_lo, scope_rank(s_spec, 0, 2u), SPEC_FLOOR_HYST);
				s_spec_mark = best >= sum / k + 20u ? (uint8_t)m : UI_SCOPE_N;   /* 10 dB over the average */
				/* auto scale: the strongest at once, then down a quarter of the way each sweep */
				s_spec_top = best >= s_spec_top ? best : (uint16_t)(s_spec_top - (s_spec_top - best + 3u) / 4u);
			}
		}
	}
	RADIO_ProbeBack();                   /* the frequency alone put back: one calibration, nothing else written */
	gRdsAt = 'O';
	s_spec_ms = 0;
	s_spec_away = 2;
	/* the height: from the floor to the strongest lately, at least SPEC_SPAN_MIN (the noise not blown up) and at most
	 * SPEC_SPAN_RAW (a strong station does not flatten the rest) */
	int span = s_spec_top > s_spec_lo ? (int)(s_spec_top - s_spec_lo) : 0;
	span = span < (int)SPEC_SPAN_MIN ? (int)SPEC_SPAN_MIN : span > (int)SPEC_SPAN_RAW ? (int)SPEC_SPAN_RAW : span;
	for (unsigned j = 0; j < UI_SCOPE_N; j++) {
		int h = s_spec[j] && s_spec_lo ? ((int)s_spec[j] - (int)s_spec_lo - (int)SPEC_NOISE_RAW) * UI_SPEC_MAX / span : 0;
		s_spec_h[j] = h < 0 ? 0u : h > UI_SPEC_MAX ? UI_SPEC_MAX : (uint8_t)h;
	}
	spec_peaks(0);
}

/* every tick: what SCOPE VIEW's panel shows, while it is on the main screen; and FM RADIO's wave and bars, the same
 * code fed with the FM receiver's sound, while FM RADIO is open (personal build) */
static void scope_tick(void)
{
	bool on = s_screen == SCREEN_MAIN && (s_view_now == VIEW_SCOPE || MON_ScopeOn());

	if (s_screen == SCREEN_APP && s_app && s_app == MODULES_Find(MOD_FMRADIO)) {
		wave_tick(true);
		return;
	}
	if (!on) {
		s_wave_left = 0;
		return;
	}
	wave_tick(false);
	spec_tick(!s_wave_left);
}

const uint8_t *APP_ScopeCols(bool bars) { return bars ? s_bars : s_wave; }
bool APP_ScopeBars(void) { return s_scope_kind == SCOPE_BARS; }

RDS_AT_DEFINE;                           /* personal build: where the main loop is, for RDS (radio/rds.h) */

void APP_Tick(void)
{
	KEY_Code_t k;
	bool ptt;

	gRdsAt = 'O';
	RADIO_TonePoll();                    /* the roger's next note, first thing after a long pass */
	key_beep_end();                      /* one asked for after the last pass's key_beep_end */
	s_key_beeped = false;
	SYSTEM_WatchdogClear();
	if (RF_SessionActive())
		gSystemRest = gSystemNap = false;   /* the real-time session keeps the 2 ms loop; never rest */
	if (UPD_WantsScreen() && RADIO_State() != RADIO_TX) {   /* the PC has an update: ask (app/updater.h) */
		if (s_app && s_app != &APP_UPDATE)
			app_close(APPS_EXIT);
		if (s_app != &APP_UPDATE) {
			app_open(&APP_UPDATE);
			s_app_from = SCREEN_MAIN;
			light_wake();
		}
	}
#if BT_LE_ENABLE
	if (!RF_SessionActive() || RF_ServiceDue(RF_SERVICE_BT))
	{
		gRdsAt = 'B';
		BTLE_Tick();                     /* the Bluetooth controller, while an app has it on (10 ms while in a session) */
		gRdsAt = 'O';
	}
#endif
#if INPUT_ENABLE
	/* A guarded RF app that owns both paddle inputs has the accessory to itself. */
	bool pause_cable = INPUT_Claimed(INPUT_PTT) && s_app && MODULES_RfAllowed(s_app)
	                   && !UPD_Busy() && !REMSET_Busy();
#else
	const bool pause_cable = false;
#endif
	if (PROGRAM_ENABLE)
		PROGRAM_PauseCable(pause_cable);

	if (PROGRAM_ENABLE && s_xf_ok && RADIO_State() != RADIO_TX
	    && (!RF_SessionActive() || RF_ServiceDue(RF_SERVICE_SERIAL))) {
#if MON_ENABLE
		int p = PROGRAM_IDLE;
		gRdsAt = 'P';
#if PROGRAM_BT
		if (gMonBt && !s_app && !UPD_Busy() && !REMSET_Busy())
			p = PROGRAM_PollBt();        /* programming on the remote's link (MON_BtReceive); a BT app polls its own */
#endif
		if (p == PROGRAM_IDLE && !pause_cable) {
			uint8_t mb[32];
			int mn = UART_Receive(mb, sizeof mb, 0);
			if (mn > 0) {
				s_cable_ms = gAppsUptimeMs;
				s_cable_used = true;
			}
			MON_Feed(mb, mn);           /* monitor commands first, then CHIRP sees the same bytes */
			for (int more = 0; (UPD_Busy() || REMSET_Busy()) && mn > 0 && more < 64; more++) {
				mn = UART_Receive(mb, sizeof mb, 0);
				MON_Feed(mb, mn);
			}
			p = UPD_Busy() || REMSET_Busy() ? PROGRAM_IDLE : PROGRAM_PollBytes(mb, mn);
		}
		if (UPD_Busy() || REMSET_Busy() || p != PROGRAM_IDLE) {
			SERIAL_LinkTaken();          /* an update, a picture or a session (Bluetooth too) has the link (app/serial.c) */
			IO_LinkTaken();              /* and the app's pin, stream and fast clock go with it (app/io.c) */
			RF_LinkTaken();              /* and the radio (app/rf.c) */
		}
#else
		int p = PROGRAM_Poll();          /* a whole CHIRP session runs inside this call */
#endif
		if (p == PROGRAM_IDLE)
			MON_PUMP();
		gRdsAt = 'O';
		/* An app that is open ends with a programming session: left for a call already (app_leave does not leave it
		 * twice), on the screen, or under the menu. Until 2026-12-20 only the paused one did, and the main screen
		 * came with FM RADIO still playing and the two-way receiver off under it. Before the new settings are
		 * read: what its leave() stores (FM RADIO's station) is the old one. */
		if (p != PROGRAM_IDLE && s_app) {
			const AppDef_t *a = s_app;
			s_app = 0;
			TEXT_End();
			app_leave(a);
		}
		if (p == PROGRAM_DONE_WRITTEN) {
			start_from_stock();          /* new channels and settings */
			if (s_mr && SCAN_Active()) scan_map();
		}
		if (p != PROGRAM_IDLE) {
			go(SCREEN_MAIN);
			return;
		}
	}

	/* power switch: PB11 high = off (stock sub_01E4C978); act after 0.2 s */
	if (POWER_SWITCH_OFF()) {             /* the FM transmitter drives PB11: read it as an input for a moment */
		if ((s_off_ticks = (uint16_t)(s_off_ticks + APP_TICK_MS)) >= 200u) {
			RADIO_EndTx();
			if (s_app) {                 /* its leave puts back what it changed (the APRS app's VFO) */
				const AppDef_t *a = s_app;
				s_app = 0;
				app_leave(a);
			}
#if SETTINGS_ENABLE_SAVE
			keep_write();
			if (s_save_due || s_fm_wait) {   /* a change not saved yet (key still held): save it now */
				dw_end();
				save_now();
			}
#endif
			IO_Amp(0xFF, false);
			BACKLIGHT_FadeOut();         /* the screen dims out, then the power goes */
			uint8_t back = 0;
			while (BACKLIGHT_Fading()) {
				SYSTEM_DelayMs(10);
				SYSTEM_WatchdogClear();
				BACKLIGHT_Refresh(10);
				/* switched on again while it dims (Sean, 2026-12-17): restart now, don't wait for the fade. The power
				 * latch is still held, so the chip's own restart (as updater.c's) is a power-on. Two reads in a row, so that
				 * contact bounce is not taken for it. */
				back = POWER_SWITCH_OFF() ? 0u : (uint8_t)(back + 1u);
				if (back >= 2u) {
					CRASH_CleanOff();
					IRQ_GlobalOff();
					P33_Write(0xA0u, 0x10u);
					for (;;)
						;
				}
			}
			CRASH_CleanOff();            /* switched off: not a crash */
			BOARD_PowerOff();
		}
	} else
		s_off_ticks = 0;

	/* PTT; PTT-A transmits on side A and PTT-B on side B (see below). Neither counts until both have read released for
	 * PTT_ARM_MS since power-on: on a radio (2026-11-24) the radio switched to B and keyed 1-3 short blips at every
	 * start-up, so PTT-B (PA12) reads low for a while as the board powers up. A PTT held at power-on is ignored
	 * until it is let go. */
	bool raw_a = KEYBOARD_IsPttPressed(), raw_b = KEYBOARD_IsPtt2Pressed();
	if (!raw_a && !raw_b)                /* never under a finger: a PTT that is held stays on its side */
		KEYBOARD_SwapPtt((SWAP_PTT || s_ptt_v10) != (s_swap_ptt != 0u));
#if INPUT_ENABLE
	/* A paddle app debounces for itself. The 40/150 ms voice filter can miss taps and hide release gaps. */
	bool paddle = PTT_PADDLE;
	uint32_t raw_ptt = INPUT_PttMask(raw_a, raw_b);
#else
	const bool paddle = false;
#endif
	bool ptt_a = ptt_debounced(raw_a && !paddle, 0), ptt_b = ptt_debounced(raw_b && !paddle, 1);
#if INPUT_ENABLE
	s_ptt_filtered = INPUT_PttMask(ptt_a, ptt_b);
#endif
	if (!s_ptt_armed) {
		if (raw_a || raw_b)
			s_ptt_arm_ms = 0;
		else if ((s_ptt_arm_ms += APP_TICK_MS) >= PTT_ARM_MS)
			s_ptt_armed = true;
		ptt_a = ptt_b = false;
	}
	/* LOCK PTT on and the keys locked: PTT does nothing (said once a press) */
	bool ptt_locked = PTT_LOCKED;
	if (ptt_locked) {
		static bool said;
		if ((ptt_a || ptt_b) && !said)
			note("LOCKED: HOLD *", COLOR_WARN);
		said = ptt_a || ptt_b;
		ptt_a = ptt_b = false;
	}
#if INPUT_ENABLE
	uint32_t app_ptt = INPUT_PttShown(raw_ptt, INPUT_PttMask(ptt_a, ptt_b), paddle, s_ptt_armed, ptt_locked);
	/* An app that claimed one reads it through the feature's down() and edges() instead: it does not key the radio,
	 * leave the app or answer a call, and one held since the app left (INPUT_Reset) is not the radio's until it has been
	 * let go. */
	ptt_a = ptt_a && !INPUT_Taken(INPUT_BIT(INPUT_PTT_A));
	ptt_b = ptt_b && !INPUT_Taken(INPUT_BIT(INPUT_PTT_B));
#endif
	ptt = ptt_a || ptt_b;
	if (ptt && s_screen == SCREEN_APP && s_app && s_call_ms && !s_ptt_down && !RADIO_Probing())
		s_ptt_call = true;               /* answering a call shown on the app's bar: each PTT its side, the app stays */
	if (s_ptt_call)
		;
	else if (ptt && s_screen == SCREEN_APP && s_app && s_app->ptt_stays)
		s_ptt_here = true;               /* the signal meter: transmit on its side, the screen stays */
	else if (ptt && (s_screen == SCREEN_APP || s_over)) { /* PTT leaves an app (the spectrum has the receiver),
	                                      * under the menu too */
		const AppDef_t *a = s_app;
		bool tunes = a && a->ptt_tunes && !s_paused;
		s_app = 0;
		app_leave(a);
		if (tunes) {
			/* the spectrum: transmit where it is tuned, on the selected side, whichever PTT (Sean, 2026-11-24) */
			if (gAppsTune && gAppsTune != gVfo.freq) {
				s_mr = false;
				s_ch = -1;
				gVfo.tx_freq = 0;
				gVfo.rx_only = false;
				vfo_retune(gAppsTune);
				RADIO_Apply();
			}
			s_ptt_here = true;
		}
		go(SCREEN_MAIN);
	}
	/* PTT-A while the priority channel is heard (or in its hang): sent on it, the active side's own kept aside */
	bool on_prio = ptt && s_prio_held && ptt_a && !s_ptt_here && !s_ptt_call;
	if (ptt) {
		if (!on_prio)
			dw_end();
		tscan_stop();
	}
	if (ptt && !s_ptt_down && (s_tail_ms || s_eot)) {   /* pressed again during the tail: start over */
		s_tail_ms = 0;
		s_eot = false;
		DTMFSEQ_Stop();
		RADIO_EndTx();
	}
	if (ptt && !s_ptt_down) {
		/* each PTT transmits on its own side (A wins if both), without changing the selection: the other side is
		 * swapped in for the transmission and swapped back when it ends (s_tx_swapped). Only A/B changes the
		 * selected side (Sean, 2026-11-24: PTT-B used to make B the selected side, and PTT-A sent on B then). */
		uint8_t want = s_ptt_here ? s_active : ptt_a ? 0u : 1u;
		if (ptt_a && !s_ptt_here && s_reply_ms && !on_prio)   /* REPLY SIDE: where the last signal was heard */
			want = s_reply_side;
		if (s_active != want && !on_prio) {
			side_switch();
			s_tx_swapped = !s_tx_swapped;
		}
		if (BCAST_On() && !bc_mode(&gVfo))   /* a broadcast station plays on the side that was left: the BK4819 is this one's */
			BCAST_Stop();
		light_wake();
		gTotTx.tot_hit = false;
		/* PTT takes a VOX transmission over (Sean's 8663bde, 3b9fa07): the radio is already sending, so nothing is
		 * refused or started again, and the PTT-ID up code goes out as for any PTT */
		bool by_vox = s_vox == 1u && RADIO_State() == RADIO_TX;
		gTotTx.tx_why = by_vox ? 0 : UPD_Busy() ? "NO TX: UPDATING" : tx_busy_locked() ? "NO TX: BUSY" : tx_batt_locked() ? "NO TX: BATTERY LOW" : RADIO_TxRefusal();
		gTotTx.tx_refused = gTotTx.tx_why || (!by_vox && !RADIO_StartTx());
		if (gTotTx.tx_refused)
			RADIO_Beep(400, 150);
		else {
			ptt_id_start(1);                 /* the up code also when PTT takes over a VOX transmission */
			if (DEBUG_ON && !by_vox)        /* what keyed it (Sean, 2026-11-27: TX on EXIT and on blowing into the mic) */
				note(ptt_a && ptt_b ? "TX BY PTT-A+B" : ptt_a ? "TX BY PTT-A" : "TX BY PTT-B", COLOR_WARN);
		}
	} else if (!ptt && s_ptt_down) {
		if (RADIO_State() == RADIO_TX) {
			DTMFSEQ_Stop();                /* an up code still going is cut short */
			RADIO_TxToneOff();
			s_eot = ptt_id_start(2);
			if (!s_eot)
				tx_release();
		}
		gTotTx.tx_refused = gTotTx.tot_hit = false;
	}
	s_ptt_down = ptt;
	if (!ptt)
		s_ptt_here = false;

	if (RADIO_State() != RADIO_TX) {
		DTMFSEQ_Stop();
		s_eot = false;
	} else
		ptt_id_tick();
	if (s_tail_ms && RADIO_RogerBusy())
		s_tail_ms = RADIO_TX_TAIL_MS(gStock.raw[SET_STE]);    /* a late pass lengthens a roger's note: the tail waits for its end */
	else if (s_tail_ms && (s_tail_ms = s_tail_ms > APP_TICK_MS ? (uint16_t)(s_tail_ms - APP_TICK_MS) : 0) == 0) {
		RADIO_EndTx();
		/* stock 0x01E4FF94: setting 0x15 x 100 ms with the receive audio held off */
		RADIO_MuteRx((uint16_t)((gStock.raw[SET_RPT_CLEAR] < 30 ? gStock.raw[SET_RPT_CLEAR] : 30) * 100u));
	}
	if (s_tx_swapped && !ptt && !s_tail_ms && !s_eot && RADIO_State() != RADIO_TX) {
		side_switch();                     /* the transmission on the other side is over: back to the selected one */
		s_tx_swapped = false;
		if (gStock.raw[SET_DUAL_WATCH] && (s_screen == SCREEN_MAIN || s_ptt_call)) {   /* the reply comes there: listen a moment more */
			dw_begin();
			s_peek_held = true;
			DW_HoldOther();
		}
	}
	{
		/* radio.c counts in 10 ms steps (beep length, squelch open / close, tone checks): one step each 10 ms of real
		 * time, however often this tick runs (Sean, 2026-11-27: at 2 ms ticks the beeps ran 5x long) */
		static uint16_t radio_ms;
		if (s_spec_away == 2)
			s_spec_away = 1;             /* the spectrum's burst made this length: the receiver was not on the frequency */
		else
			radio_ms = (uint16_t)(radio_ms + APP_TICK_MS);
		/* A slow tick (a menu or a whole screen drawn after a key, a flash sector erased) owes several steps. Only
		 * the last one reads the chip: run back to back they counted one reading of the squelch or the lock bit as
		 * 30 ms or 150 ms of it, and a station being heard was cut at the key press (radio.h, RADIO_TickLate). */
		while (radio_ms >= 10u) {
			radio_ms = (uint16_t)(radio_ms - 10u);
			if (radio_ms >= 10u)
				RADIO_TickLate();
			else
				RADIO_Tick();
		}
	}
	{
		/* the synthesizer's lock in receive (radio.c, rx_lock_tick): said on the bottom line, so a deaf channel can be told
		 * from a quiet one */
		static uint16_t fixed;
		static bool failed;
		bool f = RADIO_RxUnlocked();
		if (RADIO_RxRelocks() != fixed) {
			fixed = RADIO_RxRelocks();
			note("RX RELOCKED", COLOR_WARN);
		}
		if (f && !failed)
			note("RX NO LOCK: RETUNE", COLOR_TX);
		failed = f;
	}
	AUDIO_Tick(sound_ours());            /* the wire's sound, or a station's, to the phone (app/audiolink.h) */
	gAppsUptimeMs += APP_TICK_MS;
	CRASH_Tick(gAppsUptimeMs);
	CRASH_Where(s_view_now, (uint8_t)s_screen);
#if APP_FM_ENABLE
	FMRX_BeepTick(APP_TICK_MS);          /* keeps the beep's samples coming; the DAC off after 3 s quiet */
#endif
	{
		static RadioState_t last;
		RadioState_t st = RADIO_State();
		if (st != last)
			s_trx_ms = 0;
		else if (st != RADIO_RX && s_trx_ms < 0xFFFF0000u)
			s_trx_ms += APP_TICK_MS;
		last = st;
	}
	if (TOT_AppTick(&s_tx_ms, &s_tot_left_s, RADIO_State() == RADIO_TX, gStock.raw[SET_TOT], APP_TICK_MS) && s_vox == 1u)
		s_vox = 2;                       /* timed out: the sound that held it on must end before VOX keys again */
	/* What is keyed because an app asked for it: not while PTT is held (voice, even under a ptt_stays app) and not
	 * through the tail or the PTT-ID code after it. That is what the ceiling counts, so the radio's own
	 * transmissions keep the TX TIMEOUT rule and nothing else (app/apptx.c). */
	bool app_tx = (s_app != 0 || s_bg != 0) && !s_ptt_down && !s_tail_ms && !s_eot;
	if (APPTX_Tick(APP_TICK_MS, app_tx, gStock.raw[SET_TOT])) {
		gTotTx.tot_hit = gTotTx.tx_refused = true;
		gTotTx.tx_why = "TX TIME OUT";
		RADIO_Beep(400, 300);
		if (s_vox == 1u)
			s_vox = 2;
	}
	APPTX_Guard();                       /* the PA off behind a transmission that ended without RADIO_EndTx */
	RF_Tick();                           /* the app RF deadline, and the core taking the radio (app/rf.c) */
	tscan_tick();
	entry_tick();
	heard_tick();
	dtmf_tick();
	cw_tick();
#if RADIO_ENABLE_TX
	/* VOX (stock setting 0x3A), not while PTT is held, scanning or in a menu, nor before PTT is armed at start-up.
	 * It ends only a transmission it started itself (s_vox 1): PTT's tail, roger and end code, and an app's
	 * transmission, were ended here in the tick after PTT was let go, because the mic was quiet. A PTT pressed during
	 * a VOX transmission takes it over. */
	bool vox_tx = RADIO_State() == RADIO_TX;
	if (s_vox == 1u && (!vox_tx || ptt))
		s_vox = 0;
	if (gStock.raw[0x3A] == 1u && s_ptt_armed && !ptt && !SCAN_Active() && !s_tscan && s_screen == SCREEN_MAIN &&
	    (!vox_tx || s_vox == 1u)) {
		uint16_t a = ADC_Read(ADC_CH_PA1, 1);
		uint8_t mic = a == 0xFFFFu ? 0 : (uint8_t)(a >> 2);

		bool sound = RADIO_Beeping() || RADIO_MonitorOn() ||
		             (RADIO_State() == RADIO_RX_OPEN && (gVfo.squelch || RADIO_Carrier()));
#if APP_FM_ENABLE
		sound = sound || FMRX_Beeping();     /* a beep on the MCU's DAC */
#endif
		if (!vox_tx && sound) {
			/* the speaker is a few centimeters from the mic: a station heard or a beep is not a voice. Squelch 0
			 * with no signal is left as it was, or VOX could never start there.
			 * The hold is cleared only when the wait starts here: the beep of a time-out must not throw away the
			 * hold the voice loaded, or the first quiet reading after the beep would end the wait. */
			if (s_vox != 2u)
				VOX_Reset();
			s_vox = 2;
		} else if (s_vox == 2u) {
			/* after the speaker's sound or a time-out: the hold (the VOX DELAY, from the last loud reading) has to
			 * run out first, against the level that starts VOX (VOX_Quiet). At once if the mic never passed it. */
			if (VOX_Quiet(mic, gStock.raw[0x02], gStock.raw[0x20], APP_TICK_MS))
				s_vox = 0;
		} else {
			VoxAction_t v = VOX_Tick(mic, gStock.raw[0x02], gStock.raw[0x20], vox_tx, APP_TICK_MS);

			if (v == VOX_START && !UPD_Busy() && !tx_busy_locked() && !tx_batt_locked()) {
				dw_end();
				if (RADIO_StartTx())
					s_vox = 1;
				if (DEBUG_ON)
					note("TX BY VOX", COLOR_WARN);
			} else if (v == VOX_STOP)
				RADIO_EndTx();
		}
	}
#endif
	BT_Quiet(RADIO_State() == RADIO_TX);   /* the Bluetooth chip's advertising is heard in the transmitted audio */
#if MON_ENABLE
	BT_KeepFast(AUDIO_On());
#endif
	/* the microphone meter (the signal bar while sending), after the MIC GAIN: the BK4819's voice amplitude (REG_64, which the UV-K5
	 * firmware also reads for its transmit bar), on a log scale: 6 dB a segment from 8, a quarter segment a step, kept at
	 * its peak and let fall by a step a tick. Not measured on a radio: the scale is a guess. */
	{
		bool tx = RADIO_State() == RADIO_TX, meter = tx && s_mic_on && s_screen == SCREEN_MAIN;
		bool voice = tx && !s_app && !s_tail_ms && !s_eot && !RADIO_TxToneOn();   /* and nothing else is sent (app/mictrace.h) */
		uint16_t v = meter || (voice && MICTRACE_Wanted()) ? BK4819_ReadRegister(0x64) : 0;

		if (meter) {
			uint8_t m = s_mic_now = voice_steps(v & 0x7FFFu);   /* BK4819_GetVoiceLevel; 8..15 = 4..7 */

			s_mic = m > s_mic ? m : (uint8_t)(s_mic ? s_mic - 1u : 0u);
		} else
			s_mic = s_mic_now = 0;
		MICTRACE_Tick(tx, voice, v);
	}
	bc_tick();
	/* Squelch 0 on the active side is a signal that never ends, so dual watch stays on it, as stock does (issue 89).
	 * A side at squelch 0 that isn't the active one is not jumped to either: it would be noise every time (Sean,
	 * 2026-12-16). The active side's own squelch: during a peek gVfo holds the other side's. */
	bool sq_open = !(s_peek ? s_side[s_active].vfo.squelch : gVfo.squelch) || !s_side[s_active ^ 1u].vfo.squelch;
	/* A moving scan lets dual watch look at the other side once a second (the scan waits meanwhile, scan_tick); one
	 * stopped on a signal keeps it away. A level hit being checked only delays the look (dw_tick). */
	bool scanning = SCAN_Active();
	bool scan_dw = scanning && SCAN_Holding();
	DW_SetActiveMs(SCAN_Active() ? DW_SCAN_ACTIVE_MS : DW_ACTIVE_MS);
	DW_SetHangMs(SCAN_Active() ? DW_SCAN_HANG_MS : DW_HANG_MS);   /* scanning: the scan goes on soon after */
	/* shown on the main screen: paused by a key entry, a scan, a signal, the 2 s after one... (battery save looks at both
	 * sides in turn by itself) */
		s_dw_runs = gStock.raw[SET_DUAL_WATCH] && !RADIO_OverlayOn() && !(ptt || RADIO_MonitorOn() || s_tscan || scan_dw || s_entry_len || side_mode(s_active)
	            || RADIO_State() == RADIO_TX || s_tail_ms || s_peek_held || s_prio_on || (!scanning && (DW_Waiting() || (!s_peek && RADIO_Carrier())))
	            || sq_open || cw_shown() || bc_mode(&gVfo) || bc_mode(&s_side[s_active ^ 1u].vfo));
	{
		/* what keeps both dual watch's and the priority channel's looks away; a mode keeps its side */
		bool held = ptt || RADIO_MonitorOn() || s_tscan || SCAN_Active() || s_entry_len || side_mode(s_active)
		            || RADIO_State() == RADIO_TX;
		bool dw_held = ptt || RADIO_MonitorOn() || s_tscan || scan_dw || s_entry_len || side_mode(s_active)
		               || RADIO_State() == RADIO_TX;
		const Vfo_t *own = s_prio_on ? &s_side[s_active].vfo : &gVfo;   /* the active side's own, while the priority is tuned */

		if (!s_duty_on && !RADIO_OverlayOn()) /* not while broadcast FM or the APP_RF overlay owns receive */
			dw_tick(dw_held || sq_open || !(s_screen == SCREEN_MAIN || (s_screen == SCREEN_APP && dw_in_app()))
			        || s_prio_on                 /* the priority channel is tuned: its look or its signal first */
			        || (s_screen == SCREEN_MAIN && cw_shown()) || bc_mode(&gVfo) || bc_mode(&s_side[s_active ^ 1u].vfo),
			        scanning);
		if (!s_duty_on)                    /* in the battery save the turns are duty_tick's */
			prio_tick(held || !own->squelch || SCAN_Holding() || s_screen != SCREEN_MAIN || s_tail_ms || s_eot || s_tx_swapped
			          || cw_shown() || RADIO_OverlayOn() || bc_mode(own));
	}
	rx_end_tick();
	if (RADIO_State() == RADIO_RX_OPEN)
		rx_light();                      /* LIGHT ON RX off: a dark screen stays dark */
	else
		light_tick();
	panel_tick();
	BACKLIGHT_Refresh(APP_TICK_MS);
	if (UPD_KeepsLight())
		light_wake();
	if (ptt)
		SCAN_Stop();
	else if (!s_peek)                    /* dual watch is looking at the other side: the scan waits where it is */
		scan_tick();
	if (!SCAN_Active()) {
		sweep_end();
		if (s_note == NOTE_SKIPPED)      /* "1 UNDOES" is true only while a scan runs: 1 is a digit now */
			s_note_ms = 0;
	}
	scope_tick();

	/* battery about once a second, never while transmitting (the voltage sags) */
	if (RADIO_State() == RADIO_TX) {
		BATTERY_Sagged();
		s_flat_s = 0;
	}
	if ((s_batt_ticks = (uint16_t)(s_batt_ticks + APP_TICK_MS)) >= 1000u && RADIO_State() != RADIO_TX) {
		/* A reading holds the receive wire's sampling for about 10 ms (driver/wire.h): once a second that put a hole in every
		 * decoder's audio (P25 lost frames, 2026-12-11). While the wire is in use, read about every 10 s, the last value between. */
		uint32_t sum = WIRE_On() && gAppsUptimeMs % 10000u >= 1500u && BATTERY_Raw() ? (uint32_t)BATTERY_Raw() * 128u
		             : ADC_Sum(ADC_CH_BATTERY, 32);
		s_batt_ticks = 0;
		SCANSKIP_Tick(&s_skip, SYSTEM_Ms());
		BATTERY_Set(sum == 0xFFFFFFFFu ? 0xFFFF : (uint16_t)(sum / 32u));
		/* what draws current: while a station is heard or an app plays it changes all the time */
		bool was = BATTERY_Charging();
		uint8_t full = BATTERY_Full();
		BATTERY_Watch(sum, s_asleep || s_app || RADIO_State() == RADIO_RX_OPEN ? 0
		              : 1u | (uint32_t)RADIO_State() << 1 | (uint32_t)s_light_on << 5 | (uint32_t)s_lamp_mode << 6 | (uint32_t)SCAN_Active() << 8
		                | (uint32_t)s_screen << 9);
		batcal_save(full);
		if (BATTERY_Charging() && !was)
			light_wake();
		flat_tick();
	}
	{
		/* under 5 %: "BATTERY LOW" and a low beep at once, then every minute (not while transmitting or asleep) */
		static uint32_t warn_ms = 60000u;
		if (BATTERY_Raw() && BATTERY_Percent() < 5 && s_flat_s < FLAT_WARN_S) {
			if ((warn_ms += APP_TICK_MS) >= 60000u && RADIO_State() != RADIO_TX && !s_asleep) {
				warn_ms = 0;
				note("BATTERY LOW", COLOR_TX);
				RADIO_Beep(500, 300);
			}
		} else
			warn_ms = 60000u;
	}

	k = key_event();
	/* The first key on a dark screen only lights it (personal build, 2026-12-21): asleep (as before), and now also
	 * awake with the backlight timed out, kept off by LIGHT ON RX off, or blinking in the sleep warning. The whole
	 * press is no one's: its hold, repeat and let-go (s_wait_release), = and its double press (eq_tick), and an app
	 * that reads the keys itself (INPUT_Tick below) see nothing. Not PTT, which is not a key here. Not while the
	 * backlight is still dimming out: the screen can be read, so the key acts. Not, awake, a key pressed from the PC:
	 * its user looks at the screen's picture there, not at the backlight. The press still says that someone is
	 * there: it gives the empty battery's 5 minutes (flat_key) and starts the menu's and the auto lock's time again.
	 * Dark is what the eye sees, not s_light_on alone:
	 * - an app that lit the screen itself after the core's time ran out (LIGHT_Backlight, LIGHT_Level) has a lit
	 *   screen, and its keys act (BACKLIGHT_Lit);
	 * - the sleep warning blinks with s_light_on false. A screen it found lit (BACKLIGHT ALWAYS, a long time) was
	 *   read a moment ago and its keys act (s_warn_lit); one it found dark is dark, in the pulse too (s_warn_pulse).
	 * Not while transmitting or with PTT down: the backlight's time runs on through a transmission (PTT lights it
	 * only when it goes down), and a digit, *, # or = late in a long one is a DTMF tone or the 1750 Hz burst that
	 * has to go out. */
	bool lit_only = false;
	if ((s_asleep || (!s_light_on && !s_warn_lit && (s_warn_pulse || !BACKLIGHT_Lit()) && !BACKLIGHT_Fading() && !KEY_REMOTE
	                  && !ptt && RADIO_State() != RADIO_TX))
	    && (k != KEY_INVALID || s_key_held != KEY_INVALID)) {
		sleep_wake();
		light_wake();
		k = KEY_INVALID;
		s_wait_release = s_key_dark = lit_only = true;
	}
#if INPUT_ENABLE
	INPUT_Tick(gAppsUptimeMs, s_key_dark ? KEY_INVALID : s_key_held, app_ptt, raw_ptt | s_ptt_filtered);
	/* a key an app claimed is that app's: it is read through the feature's down() and edges() and goes no further here
	 * (EXIT cannot be claimed). s_key_held still knows it is down, and the feature has its edge. */
	if (k != KEY_INVALID && (unsigned)KEY_BASE(k) < 32u && INPUT_Taken(INPUT_BIT((unsigned)KEY_BASE(k))))
		k = KEY_INVALID;
#endif
	/* while transmitting, a held digit, * or # sends its DTMF pair (stock 0x01E5457E / 0x01E5072C) */
	if (RADIO_State() == RADIO_TX && DTMFSEQ_Busy())
		k = KEY_INVALID;                   /* keys wait while a PTT-ID is sent */
	else if (RADIO_State() == RADIO_TX) {
		/* the tone starts when the key goes down: digits on the main screen have a held job, so their key event
		 * only comes when they are let go (1.0.20: no DTMF from the keypad at all) */
		static KEY_Code_t tone_key = KEY_INVALID;
		KEY_Code_t held = s_key_dark ? KEY_INVALID : s_key_held;   /* not the key that only lit the screen */
		int d = KEY_Digit(held);

		if (held == KEY_STAR)
			d = 14;
		else if (held == KEY_HASH)
			d = 15;
		else if (held == KEY_EQUALS)
			d = 19;                        /* = held: the 1750 Hz repeater tone burst (K5 feature 1.14) */
		if (d >= 0) {
			if (held != tone_key)
				RADIO_TxTone((uint8_t)d, gStock.raw[SET_DTMF_MON] & 1u);
			k = KEY_INVALID;
		} else {
			if (tone_key != KEY_INVALID && RADIO_TxToneOn())   /* only the tone a key started: not the roger */
				RADIO_TxToneOff();
			if (KEY_Digit(k) >= 0 || k == KEY_STAR || k == KEY_HASH || k == KEY_EQUALS)
				k = KEY_INVALID;           /* its let-go event: the tone was its job */
		}
		tone_key = d >= 0 ? held : KEY_INVALID;
	}
	if (k != KEY_INVALID || ptt || lit_only)
		flat_key();
	if (k != KEY_INVALID || s_key_held != KEY_INVALID)   /* a press on a lit screen keeps it lit and does its job */
		light_wake();
	/* Key lock (stock setting 0x1B, kept across power-off): * held 1 s locks and unlocks; while locked, only PTT
	 * works. Auto lock (setting 0x10): locks after KEY_AUTOLOCK_MS on the main screen with no key (our timing). */
	if (k == KEY_ACT_LOCK) {
		APP_KeyLock(!gStock.raw[SET_KEY_LOCK]);
		k = KEY_INVALID;
	} else if (k != KEY_INVALID && gStock.raw[SET_KEY_LOCK] && !(k == KEY_ACT_LAMP && s_key_act[K_LAMP] == KA_LAMP)
	           && !(k == KEY_LONG(KEY_ACT_LAMP) && s_key_act[K_LAMPHOLD] == KA_LAMP) && !help_key(k)
	           && !(s_screen == SCREEN_HELP && k == KEY_ACT_EXIT)) {
		/* the flashlight and the key help still work while locked */
		if (k != KEY_STAR)
			note("LOCKED: HOLD *", COLOR_WARN);
		k = KEY_INVALID;
	}
	if (k != KEY_INVALID || s_key_dark || ptt || s_screen != SCREEN_MAIN || s_entry_len)
		s_idle_ms = 0;                     /* s_key_dark: the key that lit the screen says its user is at the keys */
	else if (gStock.raw[SET_AUTO_LOCK] && !gStock.raw[SET_KEY_LOCK] && (s_idle_ms += APP_TICK_MS) >= KEY_AUTOLOCK_MS) {
		gStock.raw[SET_KEY_LOCK] = 1;
		note("KEYS LOCKED", COLOR_WARN);
#if SETTINGS_ENABLE_SAVE
		save_soon();
#endif
	}
	/* menu time-out (stock setting 0x21: 5-50 s in 5 s steps, then 60 s), not while a value is being edited */
	if (k != KEY_INVALID || lit_only || s_screen == SCREEN_MAIN || s_screen == SCREEN_APP || s_screen == SCREEN_HELP
	    || s_menu_edit || s_menu_hidden)
		s_menu_ms = 0;
	else if ((s_menu_ms += APP_TICK_MS) >= (gStock.raw[0x21] < 10 ? 5000u * (gStock.raw[0x21] + 1u) : 60000u)) {
		s_menu_ms = 0;
		menu_leave();
	}
	if (k != KEY_INVALID) {
		if (!key_keeps_call(k))
			dw_end();                      /* keys act on the active side */
		sweep_end();                       /* and find the receiver tuned, scanning or not */
	}
	if (k != KEY_INVALID || ptt)
		s_by_signal = false;
	if (s_flock) {                       /* F again for the next key; left with the main screen */
		s_flock = s_screen == SCREEN_MAIN;
		s_fkey = s_flock;
	}
	if (!s_bg && !s_bg_again)
		find_tick();
	mode_tick();
	bg_tick();
	if (k != KEY_INVALID || ptt)
		s_call_app = 0;
	if (!RADIO_OverlayOn())
		call_tick(ptt);
	if (timer_tick()) {
		sleep_wake();
		light_wake();
	}
#if SETTINGS_ENABLE_SAVE
	if (k != KEY_INVALID)
		save_soon();
	if (s_fm_wait && (s_fm_wait = s_fm_wait > APP_TICK_MS ? (uint16_t)(s_fm_wait - APP_TICK_MS) : 0) == 0)
		save_soon();                     /* the FM station has settled */
	gRdsAt = 'S';
	save_tick(ptt || s_tx_swapped || s_peek || s_prio_on || s_tscan || SCAN_Active() || s_entry_len);
	keep_tick(ptt || RADIO_State() == RADIO_TX);
	gRdsAt = 'O';
#endif
	if (s_note_ms)
		s_note_ms = s_note_ms > APP_TICK_MS ? s_note_ms - APP_TICK_MS : 0;
	if (s_lamp_mode == 2 && (s_lamp_ms += APP_TICK_MS) >= LAMP_STROBE_MS) {
		s_lamp_ms = 0;
		IO_Lamp(!IO_LampIsOn());
	}
	if (k != KEY_INVALID)
		s_reply_ms = 0;                  /* REPLY SIDE: a key ends it */
	if (k != KEY_INVALID && (k != KEY_EQUALS || s_screen == SCREEN_APP) && !ptt && !s_tx_swapped) {
		/* = is eq_tick's on the main screen; an app gets it as a key */
		key_beep();
		if (KEY_BASE(k) == KEY_ACT_LAMP) {       /* what BUTTON MAP says; off the main screen only the light */
			int b = KEY_IS_LONG(k) ? K_LAMPHOLD : K_LAMP;

			if (s_screen != SCREEN_MAIN) {
				if (s_key_act[b] == KA_LAMP)
					lamp_step();
			} else if (s_entry_len)
				;
			else if (b == K_LAMPHOLD)
				key_hold(KEY_ACT_LAMP, b);
			else
				key_do(b);
		} else if (help_key(k))
			help_open();
		else if (s_screen == SCREEN_HELP) {
			if (k == KEY_ACT_EXIT)
				help_close();
			else if (k == KEY_ACT_UP && s_help_top) {
				s_help_top--;
				s_redraw = true;
			} else if (k == KEY_ACT_DOWN && s_help_top + UI_HELP_ROWS < s_help_rows) {
				s_help_top++;
				s_redraw = true;
			}
		} else if (k == KEY_HASH && !gTextActive && !(s_screen == SCREEN_TSCAN && s_copy_full)
		           && !(s_screen == SCREEN_MENU && s_grid && s_menu_sec < 0))   /* its settings */
			s_fkey = !s_fkey, s_flock = false;   /* F; while typing (ui/textentry.h) # is the field's letters/numbers;
			                                      * FREQ COPY's # is its band, as stock */
		else if (s_screen == SCREEN_MAIN)
			key_main(k);
		else if (s_screen == SCREEN_TSCAN)
			key_tscan(KEY_BASE(k));
		else if (s_screen == SCREEN_APP) {
			KEY_Code_t a = KEY_BASE(k);
			AppsResult_t r;
			if (s_fkey && a == KEY_ACT_UP)       /* F in an app: UP / DOWN are the app's # and * */
				a = KEY_HASH;
			else if (s_fkey && a == KEY_ACT_DOWN)
				a = KEY_STAR;
			s_fkey = false;                      /* F is for one key, then off */
			if (s_app && app_frozen()) {     /* a call: EXIT closes the app, MENU to the main screen; the rest waits */
				if (a == KEY_ACT_MENU)
					s_app_from = SCREEN_MAIN;
				r = a == KEY_ACT_EXIT || a == KEY_ACT_MENU ? APPS_EXIT : APPS_STAY;
			} else
			{
				gRdsAt = 'K';
				r = s_app ? s_app->key(a) : APPS_EXIT;
				gRdsAt = 'O';
			}
			app_result(r);
		} else if (s_screen == SCREEN_ABOUT) {
			s_fkey = false;
			if (k == KEY_STAR) {             /* rescue mode, every build: the serial (USB) lines let go, then the restart */
				UI_PrintPadded("RESCUE MODE...", 16, 118, COLOR_WARN, COLOR_BG, 16);   /* on the bottom line (ABOUT as tiles) */
				reboot_to_rescue();
			}
			if (MODULES_Find(MOD_SYSINFO) && k == KEY_1) {   /* SYSTEM INFO lives here since 1.0.0 (Sean); EXIT comes back */
				over_end();
				app_open(MODULES_Find(MOD_SYSINFO));
			} else if (DEBUGGING && k == KEY_ACT_MENU) {   /* the debug switch, kept with the settings */
				gDebug = !gDebug;
				s_redraw = true;
#if SETTINGS_ENABLE_SAVE
				save_soon();
#endif
			} else
				go(SCREEN_MENU);
		}
		else {
			s_fkey = false;
			if (s_over)
				s_note_ms = 0;           /* a note from here on is this key's */
			key_menu(k == KEY_LONG(KEY_ACT_EXIT) ? k : KEY_BASE(k));
			if (s_over && s_note_ms && s_screen == SCREEN_MENU) {
				/* over an app no main screen comes to show a note (CHANNEL SAVED, SAVE FAILED): it is the row's
				 * answer, until the next key */
				s_note_ms = 0;
				if (!s_menu_say) {
					s_menu_say = s_note;
					draw_menu();
				}
			}
		}
	}

	eq_tick(ptt);
	key_beep_end();                      /* the keys' and ='s work is done: their beep, unless they started a tone */

	{
		bool saving = false;
#if SETTINGS_ENABLE_SAVE
		saving = s_save_due || s_keep_n >= 0;   /* a change still to be written: stay awake until it is */
#endif
		/* every screen sleeps the same way (Sean, 2026-11-27); an app keeps running with its screen off */
		bool held = awake_held();        /* an app keeps the radio awake and lit (AWAKE_Hold) */
		bool other = RF_SessionActive() || UPD_KeepsLight() || ptt || s_key_held != KEY_INVALID || RADIO_State() == RADIO_TX
		             || SCAN_Active() || s_tscan || s_entry_len || s_eot || s_tail_ms || saving || held;

		(void)CLOCK_Now();               /* moved on at least hourly (CLOCK_Now) */
		if (held)
			light_wake();
		sleep_tick(other || RADIO_State() != RADIO_RX, !other && RADIO_State() == RADIO_RX_OPEN);
	}
	if (s_news_ms) {
		s_news_ms = s_news_ms > APP_TICK_MS ? (uint16_t)(s_news_ms - APP_TICK_MS) : 0;
		IO_LedRx(s_news_ms % 200u >= 100u || RADIO_State() == RADIO_RX_OPEN);
	}
	status_fill();
	if (s_redraw)
	{
		UI_StatusHide();                   /* the screen draws its bar again, or has none */
		ISL_BarHide();
	}
	if ((s_screen == SCREEN_APP || s_over) && s_app && RADIO_Probing() && incoming()) {   /* a call: the receiver goes to it */
		if (s_over) {                    /* the menu was over the app: the call is shown over the app, as always */
			if (s_screen == SCREEN_HELP)
				s_screen = s_help_from;
			menu_leave();
		}
		TEXT_End();
		s_app->leave();
#if INPUT_ENABLE
		INPUT_Reset(s_app);              /* the call takes the app away: its claims end with it (app/input.c) */
#endif
		SERIAL_Reset(s_app);             /* and the cable is not its session (app/serial.c) */
	IO_Reset(s_app);                       /* the pins, the wire and the clock are the radio's again (app/io.c) */
	HEAR_Reset(s_app);                   /* and the sound it heard (app/audiolink.h) */
	LIGHT_Reset(s_light_on);          /* the lights, and the backlight as it was (app/light.c) */
		RF_Reset(s_app);
		APPDATA_Reset(s_app);
		s_paused = true;
		s_pause_ms = 0;
		if (s_asleep && !s_rx_lit)
			s_dark_call = true;          /* LIGHT ON RX off: the call is heard, the screen stays off (sleep_tick) */
		else if (s_asleep)
			sleep_tick(true, false);     /* wake the screen for it */
		rx_light();
	}
	if (s_screen == SCREEN_APP) {          /* asleep too: the FM radio plays on */
		if (s_app && app_frozen() && !(s_redraw && !s_paused)) {
			if (s_redraw && !s_asleep) {     /* back from the help page or sleep with the app left: a bar and nothing else */
				ST7735S_FillRect(0, 0, LCD_WIDTH, LCD_HEIGHT, COLOR_BG);
				UI_TitleBar(s_app->name, "");
				s_redraw = false;
			}
		} else {
			bool full = s_redraw && !s_asleep;
			s_redraw = false;            /* an app that closes here leaves the next screen to be drawn whole */
			{
				AppsResult_t r;

				gRdsAt = 'T';
				r = s_app ? s_app->tick(full) : APPS_EXIT;
				gRdsAt = 'O';
				app_result(r);
			}
		}
		if (!s_asleep && s_screen == SCREEN_APP) {
			UI_StatusRefresh();
			ISL_BarRefresh();            /* over an app's list (UI_MenuDraw) */
		}
		return;
	} else if (s_asleep || s_panel_ms)
		;                                  /* the panel is off, or about to come on: nothing drawn */
	else if (s_screen == SCREEN_MAIN && (!RF_SessionActive() || RF_ServiceDue(RF_SERVICE_DISPLAY))) {
		/* Not on a dark screen, where nobody sees it, unless the picture or the data of it goes to a program. The light finds
		 * what has changed in the pass it comes on in. */
		if ((!screen_dark() || gPicOn || MON_LiveOn()) && main_draw_due())
			draw_main();
	} else if (s_screen == SCREEN_TSCAN)
		draw_tscan(s_redraw);
	else if (s_redraw && s_screen == SCREEN_ABOUT)
		draw_about();
	else if (s_redraw && s_screen == SCREEN_HELP)
		draw_help();
	else if (s_redraw && s_screen != SCREEN_HELP)
		draw_menu();
	if (!s_asleep && s_screen != SCREEN_MAIN) {
		UI_StatusRefresh();
		ISL_BarRefresh();
		if (s_screen == SCREEN_MENU && s_batt_page)
			draw_battery(false);         /* it changes while it is looked at */
	}
	s_redraw = false;
}

#if MON_ENABLE
/* ------------------------------------------------------------------------------------------- settings over the link
 * app/remset.h: what the web page's Tools tab lists. The rows come from the menu's own sections, so a new menu row is
 * there by itself: as a list if it is one of SET_ITEMS or known to list_info, else with a + and a - (menu_change).
 * Settings an app keeps with the radio's (they are not in the menu) are in EXTRA, shown only while the app is in the
 * radio. */
enum { X_FM = 200, X_FMVOL, X_CALL, X_SSID, X_ICON, X_EVERY, X_LAT, X_LON };
typedef struct { uint8_t id, bt, mod; const char *name; } Extra_t;   /* bt: under BLUETOOTH; mod: the app it needs, 0 = none */
static const Extra_t EXTRA[] = {
#if APP_FM_ENABLE
	{ X_FM,    0, 0, "FM RADIO STATION" },
	{ X_FMVOL, 0, 0, "FM RADIO VOLUME" },
#endif
#if APRS_SETTINGS
	{ X_CALL,  0, MOD_APRS, "APRS CALL SIGN" },
	{ X_SSID,  0, MOD_APRS, "APRS SSID" },
	{ X_ICON,  0, MOD_APRS, "APRS ICON" },
	{ X_EVERY, 0, MOD_APRS, "APRS BEACON" },
	{ X_LAT,   0, MOD_APRS, "APRS LATITUDE" },
	{ X_LON,   0, MOD_APRS, "APRS LONGITUDE" },
#endif
	{ 0, 0, 0, 0 },
};

static bool is_setting(int id)           /* a menu row that is a value to change, now */
{
	switch (id) {
	case M_SCAN: case M_TSCAN: case M_FCOPY: case M_CHSAVE: case M_CHDEL: case M_SLEEPNOW: case M_TASKS: case M_BTNMAP: case M_ABOUT:
#if KEYTEST_ENABLE
	case M_KEYTEST:
#endif
	case M_PCINST: case M_BATRST: case M_ZONE: case M_PRIO: case M_CHZONES:   /* not over the link */
		return false;
	case M_NAME:
		return SETTINGS_ENABLE_SAVE && s_xf_ok;
	case M_CHNAME: case M_SCANADD:       /* the channel the radio is on */
		return SETTINGS_ENABLE_SAVE && s_xf_ok && s_mr && s_ch >= 0;
	case M_REGION:
		return !TXLOCK_RegionFixed();
	default:
		return true;
	}
}

int         SETLIST_Sections(void) { return SEC_COUNT; }
const char *SETLIST_Section(int sec) { return SECTIONS[sec].name; }

int SETLIST_Row(int sec, int r)
{
	if (SECTIONS[sec].items) {
		for (int i = 0; i < sec_len(sec); i++)
			if (is_setting(sec_item(sec, i)) && r-- == 0)
				return sec_item(sec, i);
		return -1;
	}
	if (SECTIONS[sec].bt && BT_ROW && r-- == 0)
		return SI(29);
	for (const Extra_t *x = EXTRA; x->name; x++)
		if (x->bt == SECTIONS[sec].bt && (!x->mod || MODULES_Find(x->mod)) && r-- == 0)
			return x->id;
	return -1;
}

static const Extra_t *extra(int id)
{
	for (const Extra_t *x = EXTRA; x->name; x++)
		if (x->id == id)
			return x;
	return 0;
}

static bool listed(int id)               /* one of the rows there are now */
{
	const Extra_t *x = extra(id);

	if (x)
		return !x->mod || MODULES_Find(x->mod);
	if (id == SI(29))
		return BT_ROW;
	for (int sec = 0; sec < SEC_COUNT; sec++)
		for (int i = 0; SECTIONS[sec].items && i < sec_len(sec); i++)
			if (sec_item(sec, i) == id)
				return is_setting(id);
	return false;
}

/* 1/100000 as text with a point: "145.5", "-12.25" (zeros at the end left out) */
static char *put_dec(char *p, int32_t v)
{
	uint32_t a = (uint32_t)(v < 0 ? -v : v), f = a % 100000u, d = 10000u;

	if (v < 0)
		*p++ = '-';
	p = put_num(p, (unsigned)(a / 100000u));
	*p++ = '.';
	do {
		*p++ = (char)('0' + f / d);
		f %= d;
		d /= 10u;
	} while (f);
	*p = 0;
	return p;
}

static bool get_dec(const char *s, int32_t *v)
{
	bool neg = *s == '-', any = false;
	int32_t x = 0, d = 100000;

	if (neg)
		s++;
	for (; *s >= '0' && *s <= '9'; s++, any = true)
		if ((x = x * 10 + (*s - '0')) > 2000)
			return false;
	x *= 100000;
	if (*s == '.')
		for (s++; *s >= '0' && *s <= '9'; s++, any = true)
			x += (*s - '0') * (d /= 10);
	while (*s == ' ')
		s++;
	*v = neg ? -x : x;
	return any && !*s;
}

static bool get_int(const char *s, int *v)
{
	int x = 0;

	if (*s < '0' || *s > '9')
		return false;
	for (; *s >= '0' && *s <= '9'; s++)
		if ((x = x * 10 + (*s - '0')) > 99999)
			return false;
	*v = x;
	return !*s;
}

#if APRS_SETTINGS
static AprsConf_t aprs_conf(void)
{
	AprsConf_t c;

	aprsconf_unpack(s_aprs, &c);
	return c;
}
static const char *const L_EVERY[] = { "OFF", "10 MIN", "20 MIN", "30 MIN" };
#endif

/* how many choices a list row has and which is set; 0 = not a list */
static int list_info(int id, int *at)
{
	if (id >= M_SET0 && id < M_SETEND) {
		*at = set_index(&SET_ITEMS[id - M_SET0]);
		return set_count(&SET_ITEMS[id - M_SET0]);
	}
	switch (id) {
	case M_AB:       *at = s_active; return 2;
	case M_DW:       *at = s_view_now; return VIEW_COUNT;
	case M_MEM:      *at = s_mr; return 2;
	case M_SCANMODE: *at = scanmode_index(); return 3;
	case M_TSCANSAVE: *at = tsave_index(); return 3;
	case M_SQL:      *at = gVfo.squelch; return 10;
	case M_VOL:      *at = gVfo.volume; return 16;
	case M_STEP:     *at = gVfo.step; return RADIO_StepCount;
	case M_BW:       *at = bw_index(); return bw_count();
	case M_MOD:      *at = mode_index(s_mode[s_active]) >= 0 ? 4 + mode_index(s_mode[s_active]) : (int)gVfo.mod; return 4 + mode_count();
	case M_RXTONE:   *at = TONE_Index(gVfo.rx_tone); return TONE_INDEXES;
	case M_TXTONE:   *at = TONE_Index(gVfo.tx_tone); return TONE_INDEXES;
	case M_SHIFT:    *at = gVfo.rx_only ? -1 : vfo_shift() > 0 ? 1 : vfo_shift() < 0 ? 2 : 0; return 3;
	case M_POWER:    *at = power_index(); return 3;
	case M_SCANADD: {
		Channel_t c;
		*at = s_ch >= 0 && CHANNEL_Load((uint16_t)s_ch, &c) && c.scan;
		return 2;
	}
	case X_FMVOL:    *at = s_fm_vol <= 15u ? s_fm_vol : -1; return 16;
#if APRS_SETTINGS
	case X_SSID:     *at = aprs_conf().ssid; return 16;
	case X_ICON:     *at = aprs_conf().icon; return (int)APRS_ICONS;
	case X_EVERY:    *at = aprs_conf().every; return 4;
#endif
	default:         return 0;
	}
}

const char *SETLIST_Option(int id, int k, char b[24])
{
	if (id >= M_SET0 && id < M_SETEND)
		return set_label(&SET_ITEMS[id - M_SET0], (uint8_t)k, b);
	switch (id) {
	case M_AB:       return L_AB[k];
	case M_DW:       return L_VIEW[k];
	case M_SCANADD:  return L_ONOFF[k];
	case M_MEM:      return L_MEM[k];
	case M_SCANMODE: return L_SCANMODE[k];
	case M_TSCANSAVE: return L_TSAVE[k];
	case M_STEP:                         /* 2.5 kHz is 8.33 kHz on airband (radio.h RADIO_Air833) */
		if (!k && gVfo.mod != MOD_USB && gVfo.freq >= AIR833_LO && gVfo.freq < AIR833_HI)
			return "8.33K";
		return fmt_step(b, (uint16_t)(RADIO_Steps[k] / (gVfo.mod == MOD_USB ? 25u : 1u)));
	case M_BW:       return L_BW[k];
	case M_MOD:
		return k < 4 ? L_MOD[k] : mode_at(k - 4, b) ? b : "";
	case M_RXTONE: case M_TXTONE: return TONE_Format(b, TONE_Step(0, k));
	case M_SHIFT:    return L_SHIFT[k];
	case M_POWER:    return L_POWER[k];
#if APRS_SETTINGS
	case X_ICON:     return APRSCONF_ICONS[k].name;
	case X_EVERY:    return L_EVERY[k];
#endif
	default:         *put_num(b, (unsigned)k) = 0; return b;   /* a plain number: squelch, volume, SSID */
	}
}

bool SETLIST_Get(int id, SetRow_t *o)
{
	const Extra_t *x = extra(id);
	int n, at = 0;

	if (!listed(id))
		return false;
	dw_end();                            /* gVfo is the active side's */
	o->name = x ? x->name : menu_name(id);
	o->value = "";
	o->buf[0] = 0;
	o->a = o->b = 0;
	n = list_info(id, &at);
	if (n) {
		o->kind = SETK_LIST;
		o->a = n;
		o->b = at;
		o->value = at >= 0 ? SETLIST_Option(id, at, o->buf) : id < M_APP0 ? menu_value(id, o->buf) : "NOT SET";
		return true;
	}
	o->kind = SETK_DEC;
	switch (id) {
	case M_FREQ:
		o->a = (int)(FREQ_MIN / 100000u);
		o->b = (int)(FREQ_MAX / 100000u);
		copy_text(put_dec(o->buf, (int32_t)gVfo.freq), " MHZ", 5);
		break;
	case M_OFFSET:
		o->b = 99;
		copy_text(put_dec(o->buf, (int32_t)vfo_offset()), " MHZ", 5);
		break;
	case M_SCANLO: case M_SCANHI: {
		uint32_t lo, hi;
		bool on = scan_range(&lo, &hi);
		o->kind = SETK_NUM;
		o->a = (int)(FREQ_MIN / 100000u);
		o->b = (int)(FREQ_GAP_LO / 100000u);
		if (on)
			copy_text(put_num(o->buf, (unsigned)((id == M_SCANLO ? lo : hi) / 100000u)), " MHZ", 5);
		else
			copy_text(o->buf, "ALL", 4);
		break;
	}
	case M_NAME: case M_CHNAME:
		o->kind = SETK_TEXT;
		o->a = 12;
		o->value = id == M_NAME ? gRadioName : s_ch_name;
		return true;
	case X_FM:
		o->a = 64;
		o->b = 108;
		if (s_fm_10k)
			copy_text(put_dec(o->buf, (int32_t)s_fm_10k * 1000), " MHZ", 5);
		break;
#if APRS_SETTINGS
	case X_CALL:
		o->kind = SETK_TEXT;
		o->a = 6;
		copy_text(o->buf, aprs_conf().call, 7);
		break;
	case X_LAT: case X_LON:              /* 1/100 minute to 1/100000 degree */
		o->b = id == X_LAT ? 90 : 180;
		o->a = -o->b;
		n = id == X_LAT ? aprs_conf().lat : aprs_conf().lon;
		put_dec(o->buf, (n * 50 + (n < 0 ? -1 : 1)) / 3);
		break;
#endif
	default:                             /* a row this code has not heard of */
		o->kind = SETK_STEP;
		o->value = menu_value(id, o->buf);
		return true;
	}
	o->value = o->buf;
	return true;
}

static const char *put_list(int id, int k)
{
	int at = 0, n = list_info(id, &at);

	if (k >= n)
		return "not one of its values";
	if (id >= M_SET0 && id < M_SETEND) {
		set_to(&SET_ITEMS[id - M_SET0], k);
		set_changed(&SET_ITEMS[id - M_SET0]);
#if MON_ENABLE
		if (s_bt_due)
			bt_apply();                  /* no key to miss here: at once, as before */
#endif
		return 0;
	}
	switch (id) {
	case M_RXTONE: gVfo.rx_tone = TONE_Step(0, k); RADIO_Apply(); return 0;
	case M_TXTONE: gVfo.tx_tone = TONE_Step(0, k); return 0;
	case M_STEP:   gVfo.step = (uint8_t)k; channel_keep(); return 0;
	case M_SQL:    gVfo.squelch = (uint8_t)k; RADIO_Apply(); channel_keep(); return 0;
	case M_VOL:    gVfo.volume = (uint8_t)k; RADIO_Apply(); return 0;
	case M_SCANADD:
#if SETTINGS_ENABLE_SAVE
		{
			Channel_t c;
			if (!CHANNEL_Load((uint16_t)s_ch, &c))
				return "no channel there";
			c.scan = k != 0;
			return CHANNEL_Save((uint16_t)s_ch, &c) ? "the flash did not take it" : 0;
		}
#else
		return "built without saving";
#endif
	case X_FMVOL:  APP_SetFm(APP_FmKhz(), (uint8_t)k); return 0;
#if APRS_SETTINGS
	case X_SSID: case X_ICON: case X_EVERY: {
		AprsConf_t c = aprs_conf();
		uint8_t p[APRS_PACK_LEN];
		*(id == X_SSID ? &c.ssid : id == X_ICON ? &c.icon : &c.every) = (uint8_t)k;
		aprsconf_pack(&c, p);
		APP_SetAprsConf(p);
		return 0;
	}
#endif
	default:                             /* as the menu does it, one step at a time */
		for (int i = 0; i < n && at != k; i++) {
			menu_change(id, 1);
			list_info(id, &at);
		}
		return at == k ? 0 : "not possible now";
	}
}

static const char *put_other(int id, const char *v)
{
	int32_t d = 0;
	int n = 0;

	switch (id) {
	case M_FREQ:
		if (!get_dec(v, &d) || d < 0 || !FREQ_OK((uint32_t)d))
			return "outside the receiver";
		vfo_retune((uint32_t)d);
		RADIO_Apply();
		return 0;
	case M_OFFSET:
		if (!get_dec(v, &d) || d < 0 || d >= 10000000)
			return "0 to 99 MHz";
		n = vfo_shift();
		s_offset = (uint32_t)d;
		if (n)
			shift_set(n);
		return 0;
	case M_SCANLO: case M_SCANHI: {
		uint32_t lo, hi;
		if (!get_int(v, &n))
			return "whole MHz, 0 is all";
		scan_range_set(id == M_SCANLO, (uint32_t)n);
		if (!n)
			return 0;
		return scan_range(&lo, &hi) && (id == M_SCANLO ? lo : hi) == (uint32_t)n * 100000u ? 0 : "out of range";
	}
	case M_NAME: case M_CHNAME:
#if SETTINGS_ENABLE_SAVE
		return put_name(id, v);
#else
		return "built without saving";
#endif
	case X_FM:
		if (!get_dec(v, &d) || d < 6400000 || d > 10800000)
			return "64 to 108 MHz";
		APP_SetFm((uint32_t)d / 100u, s_fm_vol);
		return 0;
#if APRS_SETTINGS
	case X_CALL: case X_LAT: case X_LON: {
		AprsConf_t c = aprs_conf();
		uint8_t p[APRS_PACK_LEN];
		if (id == X_CALL) {
			for (n = 0; v[n]; n++) {
				char ch = v[n] >= 'a' && v[n] <= 'z' ? (char)(v[n] - 32) : v[n];
				if (n >= 6 || !((ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9')))
					return "6 letters and digits at most";
				c.call[n] = ch;
			}
			c.call[n] = 0;
		} else {
			int32_t lim = id == X_LAT ? 9000000 : 18000000;
			if (!c.call[0])
				return "set the call sign first";   /* without one nothing is kept (aprsconf_unpack) */
			if (!get_dec(v, &d) || d < -lim || d > lim)
				return "degrees, as 12.345 or -12.345";
			d = d * 3;
			d = (d + (d < 0 ? -25 : 25)) / 50;
			*(id == X_LAT ? &c.lat : &c.lon) = d;
		}
		aprsconf_pack(&c, p);
		APP_SetAprsConf(p);
		return 0;
	}
#endif
	default:
		if ((v[0] != '+' && v[0] != '-') || v[1])
			return "+ or -";
		menu_change(id, v[0] == '+' ? 1 : -1);
		return 0;
	}
}

static const char *set_put(int id, const char *v, bool by_app)
{
	const char *why;
	int at, k;

	if (!listed(id))
		return "not in this radio";
	if (RADIO_State() == RADIO_TX || s_ptt_down || s_tx_swapped)
		return "the radio is transmitting";
	if (SCAN_Active() || s_tscan)
		return "the radio is scanning";
	if (s_entry_len || (s_screen == SCREEN_MENU && s_menu_edit))
		return "typing on the radio";
	if (!by_app
	    && ((s_screen == SCREEN_APP && (id < M_SET0 || id >= M_APP0 || id == M_REGION || id == M_TXLOCK))
	        || (s_over && id >= M_APP0)))
		return "an app is open";   /* it has the VFO, or keeps its own copy (that also under the menu over it) */
	sleep_wake();
	dw_end();
	sweep_end();
	if (list_info(id, &at))
		why = get_int(v, &k) ? put_list(id, k) : "a number";
	else
		why = put_other(id, v);
	if (!why) {
		s_redraw = true;
#if SETTINGS_ENABLE_SAVE
		save_soon();
#endif
	}
	return why;
}
#endif

const char *SETLIST_Put(int id, const char *v) { return set_put(id, v, false); }

const char *APP_MenuPut(int id, const char *v)
{
	if (id == M_REGION || id == M_TXLOCK)
		return "not for an app";         /* where it may transmit is the owner's */
	return set_put(id, v, true);
}

/* ui/theme.c: the colors changed, so the screen in sight is drawn again. */
void APP_ThemeChanged(void) { s_redraw = true; }

#if MON_ENABLE
void APP_MonRedraw(void) { s_redraw = true; }

static const char *const SCR[] = { "MAIN", "MENU", "ABOUT", "APP", "HELP", "TSCAN" };

/* !live (app/live.h) */
void APP_Live(Live_t *l)
{
	l->v = s_screen == SCREEN_MAIN ? &s_view : 0;
	l->screen = SCR[s_screen];
	l->app = (s_screen == SCREEN_APP || s_over) && s_app ? s_app->name : "";
	for (unsigned i = 0; i < 2u; i++)
		l->zone[i] = zone_of(i) ? zone_name(i) : "";
	l->spec_f = s_spec_f;
	l->spec_step = s_spec_step;
	l->battery = BATTERY_Raw() ? (int8_t)BATTERY_Percent() : -1;
	l->view = s_view_now;
	l->volume = RADIO_Level();
	l->dual = gStock.raw[SET_DUAL_WATCH] != 0;
	l->monitor = RADIO_MonitorOn();
	l->spec = s_spec;
	l->scope.scope = UI_SCOPE_NONE;
	if (l->v && s_view_now == VIEW_SCOPE) {   /* as last drawn */
		l->scope.scope = s_view.scope;
		l->scope.col_mark = s_view.col_mark;
		l->scope.pk_freq = s_view.pk_freq;
		l->scope.pk_dbm = s_view.pk_dbm;
		for (unsigned i = 0; i < UI_SCOPE_N; i++)
			l->scope.col[i] = s_view.col[i];
	} else if (l->v && MON_ScopeOn())
		scope_now(&l->scope);
}

/* !go (app/live.h). what 0: only whether anything may be done now, for the app that is open */
const char *APP_Go(char what, int32_t v)
{
	if (RADIO_State() == RADIO_TX || s_ptt_down || s_tx_swapped)
		return "the radio is transmitting";
	if (s_entry_len || (s_screen == SCREEN_MENU && s_menu_edit) || naming())
		return "typing on the radio";
	sleep_wake();
	light_wake();
	if (!what)
		return s_screen == SCREEN_APP ? 0 : "the menu is open on the radio";   /* the app would draw over it */
	if (what == 'x') {
		const AppDef_t *a = s_app;

		if (a || s_screen != SCREEN_MAIN) {
			s_app = 0;
			TEXT_End();
			if (a)
				app_leave(a);
			go(SCREEN_MAIN);
		}
		if (v >= 0 && !(a = MODULES_Find((uint8_t)v)))
			return "no such app";
		if (v >= 0)
			app_open(a);
		return 0;
	}
	if (s_screen != SCREEN_MAIN)
		return "not on the main screen";
	dw_end();
	sweep_end();
	switch (what) {
	case 'a':                            /* that side itself, in every VIEW: not the exchange A/B does with one shown */
		if ((v != 0) != (s_active != 0))
			side_switch();
		break;
	case 'f': if (!APP_TuneFreq((uint32_t)v)) return "outside the receiver's range"; break;
	case 'c': if (!APP_TuneChannel((int)v - 1)) return "no such channel"; break;
	case 'm': if ((v != 0) != s_mr) menu_change(M_MEM, 0); break;
	case 'b': {
		const char *why = APP_ZoneUse(v < 0 ? ~0u : (unsigned)v);

		if (why)
			return why;
		break;
	}
	case 'u': key_main(v < 0 ? KEY_ACT_DOWN : KEY_ACT_UP); break;
	case 's':
		if (!v)
			SCAN_Stop();
		else if (!SCAN_Active())
			scan_start(+1);
		break;
	case 'v':                            /* before the knob, not kept: nothing to save */
		if (v < 0 || v > 15)
			return "0 to 15";
		RADIO_SetLevel((uint8_t)v);
		return 0;
	case 'o':
		if (scan_moving())
			return "the radio is scanning";
		RADIO_Monitor(v != 0);
		break;
	default: return "not a letter it knows";
	}
	changed();
	s_redraw = true;
#if SETTINGS_ENABLE_SAVE
	save_soon();
#endif
	return 0;
}

/* !state on the cable (app/monitor.h) */
void APP_MonState(char *out, unsigned max)
{
	char b[160], *o = b;
	const char *q;
	uint16_t r = RADIO_Rssi();

	for (q = "screen "; *q; ) *o++ = *q++;
	for (q = SCR[s_screen]; *q; ) *o++ = *q++;
	if ((s_screen == SCREEN_APP || s_over) && s_app) {   /* "screen MENU app FM_RADIO": the menu over it */
		for (q = " app "; *q; ) *o++ = *q++;
		for (q = s_app->name; *q; q++)
			*o++ = *q == ' ' ? '_' : *q;
	}
	if (s_mode_run && any_mode_name(s_mode_run)) {   /* an app running as the main screen's mode, or one that stayed */
		for (q = " mode "; *q; ) *o++ = *q++;
		for (q = any_mode_name(s_mode_run); *q; q++)
			*o++ = *q == ' ' ? '_' : *q;
	}
	for (q = " freq "; *q; ) *o++ = *q++;
	o = APPS_FormatMhz(o, gVfo.freq);
	for (q = RADIO_State() == RADIO_TX ? " TX" : " RX"; *q; ) *o++ = *q++;
	for (q = " rssi "; *q; ) *o++ = *q++;
	o = APPS_PutInt(o, r ? (int)(r / 2u) - 160 : -160);
	for (q = RADIO_Carrier() ? " carrier" : " quiet"; *q; ) *o++ = *q++;
	for (q = s_mr ? " MR " : " VFO "; *q; ) *o++ = *q++;
	o = APPS_PutInt(o, s_ch);
	for (q = " up_ms "; *q; ) *o++ = *q++;
	o = APPS_PutInt(o, (int)gAppsUptimeMs);
	for (q = " tick "; *q; ) *o++ = *q++;
	o = APPS_PutInt(o, gAppTickMs);
	*o = 0;
	{
		unsigned i = 0;
		for (; i + 1u < max && b[i]; i++)
			out[i] = b[i];
		out[i] = 0;
	}
}
#endif
