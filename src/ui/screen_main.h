/* Open-UV5R-Mini: the main screen. Both sides, A and B, are shown at once, each in its own panel.
 *
 *   y 0-10    status bar, in a color of its own: the radio's name first, then F, dual watch, lamp, warning and
 *             lock packed to the right, battery (ui/status.h)
 *   y 13-60   side A: badge, the channel number in a tag ("005", "VFO") and the zone, frequency or name after it,
 *             receive/transmit icon and S-meter;
 *             the frequency or the name, large (a name of more than 10 characters cut to 10); mode tags with the tone, ID and SKIP, squelch at the right; at the left edge a green
 *             (receiving) or red (sending) bar
 *   y 64-111  side B: the same. The selected side's panel is on a faint tint of the accent color
 *   y 116-127 bottom line: DTMF heard and notifications (TX refused, tone match); else the signal heard
 *             ("A S9+10 -79 DBM"); blank otherwise
 *
 * With `single` set only the active side is shown, on the whole screen (WATCH MODE SINGLE VFO):
 *
 *   y 14      badge, the channel number in a tag as on two sides, the zone after it; at the right only the time since
 *             something was last heard (no icon)
 *   y 24-55   the name or the frequency, three times the font where it fits (a frequency as "146.52" with "000"
 *             small after it), else twice; a long name on two lines
 *   y 58      what the bar shows, named in gray ("RSSI"; "MIC" or "TX" while sending, "FM" on broadcast FM), then
 *             the signal bar from x 29: the level while receiving or with MONITOR held, the microphone's while
 *             sending; while nothing is received it is empty (personal build, 2026-12-20: before, the whole row,
 *             with the noise floor in gray)
 *   y 69      the mode tags, SKIP (not in the scan list) and ID (a PTT-ID is sent), squelch at the right (the
 *             tones are in the rows below)
 *   y 81-106  RX and TX frequency, each with its tone; the step and the repeater offset
 *   y 116     the bottom line as on both sides; when it has nothing, the other side in gray ("B 446.00625")
 *
 * SINGLE VFO in the personal build (`single` and `simple` set, 2026-12-19): the name and frequency larger, the badges
 * kept. From the header down:
 *   y 14      as above
 *   y 23-76   one display window: the name or the frequency as above (y 24-55), then a channel's frequency twice the
 *             font ("146.550"), or a VFO's step ("STEP 12.5K") in gray
 *   y 79      the signal bar, 9 pixels high, after its label as above
 *   y 90      the tags with the tone (as on two sides), squelch at the right
 *   y 101     the TX row, with its tone
 *   y 116     the bottom line as above
 *
 * SCOPE VIEW (`single` and `scope` set): the one-side view down to the tags, then in place of the TX and STEP rows
 *   y 80      the RX row as one side has it, with its tone
 *   y 89      the STEP row as one side has it (the repeater offset at its right)
 *   y 98-108  UI_SCOPE_N columns 2 px wide, 3 apart: the voice's level going by (the newest at the right; BARS:
 *             jumping in place, tallest in the middle; mirrored about y 103), or the spectrum around the frequency (its
 *             own column in the accent color, the strongest in yellow); while scanning the scan map (UI_SCOPE_MAP:
 *             the levels read across the scan, turned so that where the scan is stays at the right edge, in blue);
 *             while scanning a SCAN tag at the right of the selected side's header; SCOPE VIEW's header: the number tag,
 *             then TX and the transmit frequency (the zone or name it had goes)
 *
 * A side with nothing on it now shows how long ago it was last heard where its receive icon and S-meter would be.
 *
 * The app fills a UiMain_t with what should be on screen and calls UI_MainDraw; only what changed is drawn again
 * (the LCD is slow). Nothing here reads the radio: the screen can be drawn on the PC (tests/ui_preview.py). */
#ifndef UI_SCREEN_MAIN_H
#define UI_SCREEN_MAIN_H

#include <stdbool.h>
#include <stdint.h>

enum { UI_STATE_IDLE = 0, UI_STATE_RX = 1, UI_STATE_TX = 2 };
enum { UI_TONE_NONE = 0, UI_TONE_CTCSS = 1, UI_TONE_DCS = 2 };

#define UI_METER_BARS 7
#define UI_NUM_NONE   0xFFFFu   /* UiSide_t.num: no number tag (broadcast FM's station name) */
#define UI_SCOPE_N    42   /* SCOPE VIEW: the panel's columns */
#define UI_WAVE_MAX    5   /* a wave column's half height (0 = quiet: a dot on the middle line) */
#define UI_SPEC_MAX   11   /* a spectrum column's height */
enum { UI_SCOPE_NONE = 0, UI_SCOPE_WAVE = 1, UI_SCOPE_SPEC = 2, UI_SCOPE_MAP = 3 };   /* MAP: scanning */
#define UI_MIC_FULL   48   /* UiSide_t.mic: the microphone level at the top of the bar (quarter steps of 6 dB) */

typedef struct {
	uint32_t freq;          /* receive frequency, 10 Hz units */
	char     big[13];       /* shown instead of the frequency when set (channel name or number): large up to 9
	                         * characters, longer on two smaller lines */
	char     label[13];     /* small text by the badge: channel name or "CH-012"; "" shows "VFO" */
	uint16_t num;           /* both sides' header: the channel number in a tag (1-999), 0 "VFO", UI_NUM_NONE no tag */
	char     sub[13];       /* both sides' header, after the number: the zone, the frequency or the name */
	char     tone[14];      /* tone text ("88.5", "D023N", "88.5/D023N"); "" when none */
	uint8_t  tone_kind;     /* UI_TONE_* */
	int8_t   shift;         /* repeater shift: -1, 0, +1 */
	uint8_t  am;                         /* 0 FM, 1 AM, 2 USB */
	bool     narrow, high_power;
	bool     rx_only;       /* a channel (or VFO) with no transmit: a red TX tag, and on one side the TX row's name in red */
	uint8_t  squelch;       /* this side's own, 0..9: the "SQ3" tag */
	bool     wfm;           /* broadcast FM on the MCU's FM receiver: one "WFM" tag instead of FM/AM and W/N */
	char     mode[9];       /* an app's mode (MODULATION): its name instead of FM/AM; "" = none */
	uint8_t  state;         /* UI_STATE_IDLE, UI_STATE_RX, UI_STATE_TX */
	char     since[5];      /* how long ago something was heard there: "42S", "5M", "2H"; "" = not since power-on */
	bool     since_new;     /* less than a minute */
	int8_t   meter;         /* 0..UI_METER_BARS bars lit; -1 = this side isn't tuned now, no meter */
	uint8_t  scan_skip;     /* a SKIP tag (both views, where it fits): 1 = a channel left out of the scan list (SCAN
	                         * ADD off), 2 = in the list but skipped for now (key 0 on a scan stop), in another color */
	bool     ptt_id;        /* a PTT-ID will be sent on this side: an ID tag (both views, where it fits) */
	char     heard[7];      /* no receive tone set: the CTCSS or DCS heard on the signal now ("100.0", "D023N"), in green
	                         * where the receive tone goes; "" = none */
	bool     air833;        /* 8.33 kHz airband: freq and tx_freq are channel names, shown with 3 decimals ("118.010") */
	uint8_t  mic;           /* sending with MIC METER on: 1 + the microphone level (0..UI_MIC_FULL), shown in the signal
	                         * bar; 0 = no meter (the bar all red while sending) */
	/* for the one-side view only */
	char     head[13];      /* the text after the number tag there: the zone, the name (frequency shown large), the RDS
	                         * name; "" with the name large (the frequency has its own row) */
	uint32_t tx_freq;       /* transmit frequency, 10 Hz units (the receive one when there is no shift) */
	char     rx_tone[7];    /* "100.0", "D023N"; "" = none */
	char     tx_tone[7];
	uint16_t step;          /* tuning step, 10 Hz units; 0 = not shown */
	int16_t  dbm;           /* signal heard, dBm, smoothed (the numbers); 0 = none */
	int16_t  dbm_now;       /* the same as read now (the bars); 0 = none */
	uint8_t  fm_level;      /* broadcast FM playing: the FM receiver's level, 1-60 (no dBm); 0 = none */
	bool     fm_on;         /* broadcast FM playing (fm_level may be 0) */
	int16_t  noise;         /* the noise floor while nothing is heard, dBm; 0 = not known (app.c: the number at the
	                         * bottom line's right; no bar shows it) */
	uint8_t  pk;            /* personal build: the signal bar's peak hold, 0..100 of the bar (as FM RADIO's); 0 = none */
} UiSide_t;

typedef struct {
	UiSide_t side[2];       /* 0 = A, 1 = B */
	uint8_t  active;        /* the side keys act on */
	uint32_t ms;            /* the time, for a name that scrolls (ISLAND) */
	bool     still;         /* it stays at its start: scanning, or the backlight off */
	bool     single;        /* WATCH MODE SINGLE VFO or SCOPE VIEW: only the active side is drawn, with more room */
	bool     simple;        /* personal build: WATCH MODE SINGLE VFO (with single), the name and frequency larger */
	char     entry[10];     /* typed digits, shown large on the active side; "" when not typing */
	char     name[13];      /* the radio's name, in the middle of the top bar (store/name.h) */
	uint8_t  fkey;          /* UI_F_ (ui/status.h) */
	bool     dual_watch, scan, scan_hold, lamp, strobe, warning, locked;
	int8_t   battery;       /* 0..4 bars, -1 unknown */
	bool     battery_low, battery_hide;
	uint16_t timer;         /* as in UiStatus_t */
	char     battery_text[6];   /* "84%" or "4.1V" shown instead of the battery icon; "" = the icon */
	char     bottom[22];
	uint16_t bottom_color;
	uint8_t  bottom_split;             /* not 0: from this character on, bottom_color2 (DTMF heard beside the RX time) */
	uint16_t bottom_color2;
	uint8_t  bottom_side;              /* 1 A, 2 B: that side's badge, in bottom_color, over the line's first two
	                                    * characters (spaces), as the panels show it; 0 none */
	uint16_t bottom_num;               /* with bottom_side: the number tag after the badge, over characters 2-5 (spaces),
	                                    * as UiSide_t.num ("003", 0 "VFO"); UI_NUM_NONE none */
	/* SCOPE VIEW (with single): UI_SCOPE_WAVE or UI_SCOPE_SPEC in the panel under the tags; UI_SCOPE_NONE = the
	 * RX/TX/STEP rows */
	uint8_t  scope;
	uint32_t pk_freq;                  /* the spectrum's station (its yellow column), 0 = none: in the STEP row's place */
	int16_t  pk_dbm;
	uint8_t  pk[UI_SCOPE_N];           /* the spectrum's peak hold: the highest a column was lately (0 = none) */
	uint8_t  col[UI_SCOPE_N];          /* wave: half heights 0..UI_WAVE_MAX (going by: oldest first); spectrum: 0..UI_SPEC_MAX */
	uint8_t  col_mark;                 /* spectrum: the strongest column, in yellow; UI_SCOPE_N = none */
	bool     col_tx;                   /* wave: the microphone's level (sending) */
	char     chan[2][13];              /* each side's channel name, whatever is large (ui/island.c); "" = none, or a VFO */
} UiMain_t;

/* Draw what differs from the last call; full = everything (after another screen was shown). */
void UI_MainDraw(const UiMain_t *v, bool full);

/* "145.52000" from 10 Hz units (9 characters, a leading space below 100 MHz). */
char *UI_FormatFreq(char *buf, uint32_t freq);
char *UI_FormatSignal(char *p, int dbm);   /* "S9+10 -79"; returns the end */

#endif
