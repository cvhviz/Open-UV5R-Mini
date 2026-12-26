/* Open-UV5R-Mini: the main screen as data (Island edition, 2026-12-23), for a program that draws an interface of its own
 * instead of the radio's picture (app/monpic.h). "!live 1" on the remote's link starts it, "!live" at least every 5 s
 * keeps it going, "!live 0" ends it (app/monitor.h). A line goes out when what it says has changed, each kind at most
 * every 90 ms, and all of them after "!live 1". While another screen is open only ~LM goes.
 *
 * Fields are apart by '|', the first right after the kind; a '|' in a name comes as '?'. Frequencies in 10 Hz, 0 none.
 *   ~LM  screen (MAIN MENU ABOUT APP HELP TSCAN) | app open, "" none | side in use, 0 A 1 B | view, 0 scope 1 single 2
 *        split | dual watch set | dual watch running | scan, 0 no 1 yes 2 held | monitor | keys locked | F, 0 to 2 |
 *        battery %, -1 not known | level | light, 0 1 2 strobe | digits being typed | the radio's name | the bottom line
 *   ~L0, ~L1  side A, side B:
 *        receive | transmit | channel, 0 VFO | its name (broadcast FM: the station's) | zone, "" all | FM AM USB WFM or an
 *        app's mode | narrow | high power | receive only | receive tone | transmit tone | squelch | step | SKIP, 0 1 2
 *   ~L2, ~L3  side A, side B, now:
 *        0 quiet 1 receiving 2 sending | dBm, 0 none | peak hold, 0-100 | noise floor, dBm, 0 none | broadcast FM's level,
 *        0-60 | microphone, 0 off, else 1 + level | tone heard | heard how long ago
 *   ~LS  the panel of SCOPE VIEW, and after "!scope 1" what it would show in the other views, the radio's own screen as it is: 0 none 1 sound 2 spectrum 3 scan | strongest column, 42 none | frequency of column 21 |
 *        a column's width | strongest station | its dBm | 42 columns, a letter each: the spectrum '0' + (dBm + 132) / 2, 0 not
 *        measured; else '0' + height (sound 0-5, scan 0-11)
 *   ~LH, ~LI  the last receptions, the newest first, five in each: receive | when it ended, s since power-on | how long,
 *        1/10 s | channel, 0 none | side | how many times (up_ms of !state is the time now)
 *   ~LT  only with the sound on (app/audiolink.h): what the receiver read about the squelch (radio/radio.h TailTrace_t). In each: ms
 *        since power-on | frequency, and at the end how the squelch is set, SET: the level, 0-9 | REG_78 4F 4D 4E, 4 hex digits
 *        each | the radio's own table, bytes C1 to C9 of its calibration, hex. A reading is 6 hex digits: dBm + 160; noise, + 80 with
 *        the chip's squelch open; glitch / 2, + 80 with the audio cut; FFFFFF: the chip was not read
 *          C | number | 0 | ms | frequency | readings | noise with no station, 0 not known | with this one | its dBm + 160 | SET
 *          C | number | 1, 2, 3 | 16 readings each, the last before the squelch closed, 10 ms apart, the oldest first
 *          O | 0 | ms | frequency | 10 ms steps between the opening and the first of them | SET
 *          O | 1 | the first 10 readings
 *          Q | ms | frequency | of 48 readings, how many with the chip's squelch open | RSSI (REG_67: half a dB, 0 is -160 dBm),
 *              least | middle | most | noise, the three | glitch, the three | SET: of one second, every 5 s with the squelch shut or 0
 *        and of the microphone (app/mictrace.h), with the sound or this data on, once a voice transmission is over:
 *          M | which transmission | its second from 1, 0 the whole | ms since power-on | readings | REG_64, least | middle | most | %
 *              of them over 16384 | over 28672 | over 32767 | REG_7D, hex | calibration byte 210, hex | MIC GAIN, -15 to 15
 *        and of how the last run ended (driver/crash.h), when the sound begins and every minute with it; "!crash" says it any time:
 *          R | 0 at the switch, 1 an exception, 2 a hang | its number | its address, hex | the return address, hex | a hang's address if
 *              the sound was on, hex | where the main loop was, a letter | ms it had run | least stack left | failed checks in the
 *              libraries | where the last was, hex | view, as in ~LM | screen, 0 MAIN 1 MENU 2 ABOUT 3 APP | the last command that came
 *              (but ping, live, state) | ms before the end | and of this run: least stack left | failed checks
 *   ~LA  the app that is open, in its own words (src/app/fmradio.c, weather.c, sdr.c: their live()); others say nothing
 *
 *   ~LB  since Bandit 1.16, more of FM RADIO: the station's code (RDS PI), 0 none | 1 a stereo pilot, 2 its data comes, 4 traffic
 *        programs, 8 a traffic announcement now, 16 music (else speech) | its data that came whole, %, -1 none yet | country code, 0
 *        none | its own word for its programs | its other frequencies, 100 kHz, spaces between; and of WEATHER: how often it looked
 *        at all channels | their seven levels then, dBm
 *
 * "!scope 1": the spectrum is swept for the program alone, in every view and with the backlight off too, by SCOPE VIEW's rules (app.c
 * spec_tick). Nothing on the radio changes and nothing is kept. "!scope 0" ends it, and so does the end of this data (!live 0, 5 s
 * without an !live) and each "!live 1". Without this data it is refused. In !caps: scope.
 *
 * "!go L N" acts at once, as the keys would: "@ok", or "@err" and why (transmitting, a frequency being typed on the radio).
 * There is no letter that transmits.
 *   x  an app by its number (39 41 of !up info, SDR 43), -1 the main screen
 *   on the main screen:  a side, 0 A 1 B | f frequency, 10 Hz | c channel | b bank, 0 all channels (caps: bank) | m channel mode 0 1 | u a step or channel up 1,
 *        down -1 | s scan 0 1 | o monitor 0 1 | v level 0-15, before the knob: 15 as the knob has it, 0 silent, 15 again
 *        at power-on.  The rest is in the menu's settings (!set)
 *   in SDR:  f listen there | l listening 0 1 | r the middle of the band | z wider 1, narrower -1 | m mode 0 NFM 1 FM 2 AM
 *        3 USB 4 WFM | b band 0-6 | a AUTO 0 1 | p peak hold 0 1 | q squelch, dBm
 *   in WEATHER:  c channel 1-7 | s look at all seven again: 0 and stay, 1 and go to the strongest (~LB says it)
 *   in FM RADIO:  f frequency | k seek 0 1 | v volume 0-15 */
#ifndef APP_LIVE_H
#define APP_LIVE_H

#include <stdbool.h>
#include <stdint.h>
#include "ui/screen_main.h"

void LIVE_Start(void);                    /* everything goes again */
void LIVE_Crash(char *o, unsigned max);   /* "@crash R|..." */
bool LIVE_Line(char *o, unsigned max);    /* called every tick: the next line that has changed, without its end; false: none */

/* SYS_Feature(SYS_FEATURE_LIVE, 2), for the firmware's own apps: an app gives a function when it opens (forgotten when it is
 * left); it is called for ~LA and says its fields with the other three. */
typedef struct {
	uint16_t size, rev;
	void (*app)(void (*fill)(void));
	void (*num)(int32_t v);
	void (*text)(const char *t);
	void (*bytes)(const uint8_t *b, unsigned n);   /* a letter each: '0' + b, 75 at most */
	void (*go)(bool (*act)(char what, int32_t v));   /* revision 2: what "!go" calls while the app is open; false: not that */
	void (*more)(void (*fill)(void));    /* revision 3: a second line, ~LB */
} LiveFeature_t;
extern const LiveFeature_t LIVE_FEATURE;
void LIVE_App(void (*fill)(void));        /* the same; 0: none, and no act and no second line either */
const char *LIVE_Go(const char *s);       /* "!go": 0, or why not */
const char *APP_Go(char what, int32_t v);   /* app.c: on the main screen, and x */

/* SCOPE VIEW's panel (ui/screen_main.h UiMain_t says what each is) */
typedef struct {
	uint8_t  scope, col_mark;
	bool     col_tx;
	int16_t  pk_dbm;
	uint32_t pk_freq;
	uint8_t  col[UI_SCOPE_N], pk[UI_SCOPE_N];
} LiveScope_t;

/* app.c: what the main screen shows, and the rest */
typedef struct {
	const UiMain_t *v;                   /* as last drawn; 0 while another screen is open */
	const char *screen, *app, *zone[2];
	uint32_t    spec_f, spec_step;
	int8_t      battery;                 /* % */
	uint8_t     view, volume;
	bool        dual, monitor;
	const uint16_t *spec;                /* the spectrum's columns, raw RSSI */
	LiveScope_t scope;                   /* the panel, or with "!scope 1" what it would show */
} Live_t;
void APP_Live(Live_t *l);

#endif
