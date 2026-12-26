/* Open-UV5R-Mini: the apps' screens (MENU -> APPS). Like the other screens they are drawn from what the app hands
 * them and never read the radio, so tests/ui_preview.py can draw them on the PC.
 *
 * Spectrum (128 x 128):
 *   y 0-10    title bar: "SPECTRUM" and the step ("12.5K")
 *   y 13-96   UI_SPECTRUM_N columns 2 px wide, the level as a bar; the centre column marked, the peak in yellow
 *   y 98-107  the left edge's offset ("-400K"), the centre frequency, the right edge's offset
 *   y 110-127 the peak: frequency and level, or "FROZEN"
 *
 * Signal meter (the fox hunt):
 *   y 0-10    title bar: the mode ("MR 005", "VFO") and the channel's name (or the frequency in VFO mode)
 *   y 14-45   the level, large ("-87"), with "dBm", and the S-units ("S7", "S9+20")
 *   y 48-57   a bar from -130 to -40 dBm; the peak as a tick
 *   y 60-111  history: one column a sample, newest at the right
 *   y 116-127 the peak level and the tick sound; the digits being typed; why transmit was refused
 *
 * Info page (system info): a title and up to 9 label / value rows. */
#ifndef UI_SCREEN_APPS_H
#define UI_SCREEN_APPS_H

#include <stdbool.h>
#include <stdint.h>

#define UI_SPECTRUM_N   64
#define UI_SPECTRUM_TOP 13
#define UI_SPECTRUM_H   84               /* rows for the bars */

/* The frame: title bar, frequency labels and the peak line. */
void UI_SpectrumFrame(const char *step, const char *left, const char *centre, const char *right);
void UI_SpectrumPeak(const char *text, bool warn);
/* Column i: a bar h rows high (0..UI_SPECTRUM_H); peak = in the peak colour. */
void UI_SpectrumBar(uint8_t i, uint8_t h, bool peak);

#define UI_METER_HIST 124

typedef struct {
	char    left[8];                     /* "MR 005", "VFO" */
	char    right[13];                   /* the channel's name, or "145.52000" */
	char    bottom[22];                  /* typed digits or a TX refusal; "" = the peak line */
	bool    tx;                          /* transmitting: "TX" instead of the level */
	int16_t dbm;                         /* now */
	int16_t peak_dbm;
	char    sunits[7];                   /* "S9+20" */
	uint8_t hist[UI_METER_HIST];         /* heights 0..50, oldest first */
	uint8_t hist_n;                      /* samples in hist */
	bool    tick_sound;
	bool    open;                        /* squelch open: the level in green */
} UiMeter_t;

void UI_MeterDraw(const UiMeter_t *m, bool full);

#define UI_INFO_ROWS 9

typedef struct {
	const char *title;
	const char *label[UI_INFO_ROWS];     /* 0 = no row */
	const char *value[UI_INFO_ROWS];
	const char *hint;                    /* bottom line */
} UiInfo_t;

void UI_InfoDraw(const UiInfo_t *p, bool full);

/* A small game board: cells of UI_GAME_CELL pixels under the title bar. */
#define UI_GAME_CELL 6
#define UI_GAME_W    21
#define UI_GAME_H    19
void UI_GameFrame(const char *title);
void UI_GameCell(uint8_t x, uint8_t y, uint16_t color);
void UI_GameScore(const char *text);

/* FM broadcast radio (the look of 2026-12-20, as the main screen's one-side view):
 *   y 0-10    title bar: "FM RADIO" and the station's time
 *   y 12-61   a display window: the frequency as the main screen's ("101.50" large at y 16, "000" small on its
 *             baseline), and under it (y 42-59) the station's name, large; NO RDS (dim) without one
 *   y 64-67   the signal bar, 31 segments from x 2, the peak hold white
 *   y 70-89   a panel: the sound as bars, or the dial (dial below)
 *   y 92-100  tags: STEREO or MONO, the call sign, the program type
 *   y 103-112 a strip: the radio text
 *   y 116-124 typed digits, a message, or the keys
 * With diagnostics (how far the receiver got, interrupts, DAC: a debug build, the start, on air) their three lines
 * (dim) take the panel's and the tags' place, y 70-100. */
typedef struct {
	char    freq[8];                     /* "101.5": drawn as "101.50" and a small "000" */
	bool    stereo;
	uint8_t level;                       /* 0..100 */
	uint8_t vol;                         /* 0..15 */
	char    diag[3][22];
	char    ps[9];                       /* RDS station name, "" for none */
	char    rt[22];                      /* RDS radio text, the part shown */
	char    bottom[22];
	bool    bottom_warn;
	char    call[5];                     /* personal build, from RDS: the call sign ("WOPN") or the PI ("7B33"), "" */
	char    pty[9];                      /* the programme type's name ("COUNTRY"), "" */
	char    clock[6];                    /* the station's local time ("14:05", in the title bar), "" */
	char    title[11];                   /* personal build: 10 characters shown large in the name's place, from the
	                                      * left (the radio text scrolling there), "" for the name in ps */
	uint8_t level_pk;                    /* personal build: the signal's peak hold, 0..100, as the SDR app's meter */
	uint16_t dial;                       /* FM RADIO 2.8: 0 for the bars; else the frequency in 100 kHz (640..1080),
	                                      * and the panel is a tuning dial: its scale with that frequency under the
	                                      * needle in the middle, and a glow behind the needle from level and stereo
	                                      * (the tuning eye). Any other value is
	                                      * the bars: an older module's UiFm_t ends before it */
	uint16_t roll_mark;                  /* FM RADIO 2.13: UI_FM_ROLL, and roll is the whole radio text, which scrolls a */
	const char *roll;                    /* pixel at a time where its part is: title's place, or without one rt's. 0: none.
	                                      * Any other mark: an older module */
} UiFm_t;

#define UI_FM_ROLL 0x524Fu
/* Both are in the FM RADIO app (ui/screen_fm.c), under names of its own: the system's entries UI_FmDraw and UI_RdsDraw stay
 * where they were in the table (modules.def) and do nothing. No app of the apps repo calls them. */
#ifdef THEME_LIVE
#define UI_FmDraw  FMUI_Draw
#define UI_RdsDraw FMUI_RdsDraw
#endif
void UI_FmDraw(const UiFm_t *f, bool full);
/* Personal build: FM RADIO's panel under the frequency shows what SCOPE SHOWS says, BARS or WAVE: the main screen's own
 * (app.c wave_tick, fed with the FM receiver's sound while FM RADIO is open), so they move the same. The app draws
 * every tick, and a few of the panel's columns change a call. A bottom line with
 * "|" in it is keys: "=SEEK|A/B VIEW" draws each key in a tag and its words after it
 * (a key of one sign may stand against its word: "=SEEK"). */

/* FM radio, all of RDS (A/B on the FM screen): title bar "RDS" and the frequency, then what the app hands over in
 * 12 lines of up to 21 characters. Where each is drawn is at rds_draw (ui/screen_apps.c). */
#define UI_RDS_LINES 12
/* The lines: 0 the station name; 1 tags, "|" between them: the call sign or PI, the program type, then the flags TP,
 * TA, M or S (music or speech; MUSIC or SPEECH from a module before 2.10); 2-4 the radio text; 5 "PI|7B33 ECC A0"; 6-8 the rows "PTYN|value", "TIME|value", "AF|value"
 * (an empty value is drawn as a waiting mark, and the words NOT SENT, RECEIVING and NO OTHER dim); 9 the decoder's
 * count ("G108D S3 D420"); 10 "SP" flags, '1' when the RDS sync, the stereo pilot are there; 11 the share of bad
 * blocks ("BAD 3%", FM RADIO 2.10; "" from an older module), drawn before line 9. The lines' meaning has not changed
 * since 2.2, so any module draws on any system. */
typedef struct {
	char right[8];
	char line[UI_RDS_LINES][22];
} UiRds_t;

void UI_RdsDraw(const UiRds_t *r, bool full);

#endif
