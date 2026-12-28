/* PC test of the remote link's line reader (feed() in app/monitor.c), with the commands behind it stood in for
 * (tests/monitor_host.py builds and runs it, and checks the real reasons' lengths in the source).
 *
 * What it asserts:
 *  - a refused command that gives a reason answers "@err " and the reason, one line, on the cable and over Bluetooth;
 *  - the longest reason the link has ('!font' with nothing it knows, 90 characters) arrives whole;
 *  - a reason longer than the answer's buffer (MON_WHY_MAX characters) is cut there and nothing past it is sent.
 *    Before 2026-12-20 the copy had no limit and the buffer was 64 bytes: '!font' alone wrote 32 bytes past it;
 *  - a command that works answers "@ok", one that nobody knows the list of commands, and a line too long for the
 *    reader is cut and still answered;
 *  - a fresh '!pic s' while a sound line (Listen) is part sent over Bluetooth: the rest of that line goes out first,
 *    on the sound's way, then "@stream 1" on a line of its own. With the '!pic s' over Bluetooth and on the cable.
 *    Before 2026-12-22 the rest was thrown away: the page got "%...@stream 1" and lost both. Only Bluetooth sends part
 *    of a line (20 bytes a call); the UART takes all it is given (640 bytes at most, and MON_Pump never gives more)
 *    or none, so the cable has no such case;
 *  - the sound turned off first (nothing streams): the rest is dropped, not sent on the cable as a junk line;
 *  - the picture's answers without "x" are exactly those of before the rich picture ("@stream 1", "@stream"), its
 *    old lines keep their 126 characters, and "!caps" says "picx";
 *  - "!pic s [1] x" streams the rich lines ("@stream 1 x", "~Nx...", up to 241 characters after "~N") only while
 *    the scratch RAM is free, else the old ones; a change of picture is a fresh start; a rich line part sent over
 *    Bluetooth when the scratch RAM is taken goes out whole before "@stream 1"; polled "!pic", "!pic 0" and the 5 s
 *    without "!pic" end the rich picture;
 *  - over Bluetooth (and with the sound on) a rich line is at most 113 characters after "~N", 117 bytes, the 6
 *    notifications the controller takes at once;
 *  - a line part sent ends on the way it started on: after "!pic 0", "!audio 1" on the cable gets none of a
 *    Bluetooth line, and after the 5 s timeout (PIC_ScratchLost, no keep-alive) the rest of that line still goes
 *    first, then the next answer on a line of its own (before 2026-12-23 the rest was dropped and the answer ran
 *    into the half line);
 *  - "!caps" says "picx picx2 picx3 live bank scope appsound clock"; "!pic s [1] x2" turns the ends of frames on ("@stream 1 x2", "@stream x2"), a
 *    plain "!pic s [1] x" (the Mac app of 2026-12-22) turns them off again and gets exactly the answers of before;
 *    "!pic s [1] x3" turns the moves on too ("@stream 1 x3", "@stream x3"), and x2 after it turns them off, fresh;
 *  - by cable without the sound the rich lines are packed: one UART_SendStart takes 384 bytes, a line and a shorter
 *    one made for the room left; every start ends at a line's end, every byte goes out once and in order; with the
 *    sound on they are not;
 *  - lines waiting for the UART: an answer goes out alone, before them, and they follow whole ("!pic s x"); "!pic s 1
 *    x" drops them (made before every tile goes again) and the next line has the sequence digit the first dropped
 *    one had, so the page sees no gap; the 5 s timeout drops them too.
 */
#include <stdio.h>
#include <string.h>
#include "app/monitor.h"
#include "app/audiolink.h"
#include "app/remset.h"
#include "app/updater.h"
#include "app/version.h"
#include "bt/bt.h"
#include "driver/bk4819.h"
#include "driver/uart.h"

static int fails;

static void ok(bool cond, const char *what)
{
	printf("%s %s\n", cond ? "ok  " : "FAIL", what);
	if (!cond)
		fails++;
}

/* ------------------------------------------------------------------------------------------- what went out */
static char s_cable[2048], s_air[2048];
static unsigned s_cable_n, s_air_n;

static void take(char *to, unsigned *n, const uint8_t *p, uint32_t len)
{
	for (uint32_t i = 0; i < len && *n < 2047u; i++)
		to[(*n)++] = (char)p[i];
	to[*n] = 0;
}

/* the room Bluetooth's send that doesn't wait has (MON_Pump): all of it unless a test gives less */
static unsigned s_air_room = ~0u;

static unsigned some(unsigned *room, unsigned n)
{
	if (n > *room)
		n = *room;
	*room -= n;
	return n;
}

void UART_Send(const uint8_t *p, uint32_t n) { take(s_cable, &s_cable_n, p, n); }
/* as driver/uart.c: at most 640 bytes a call; with s_uart_tick, nothing more until the test's next tick */
static bool     s_uart_tick, s_uart_busy;
static unsigned s_uart_calls, s_uart_last, s_uart_cut;   /* s_uart_cut: starts that did not end at a line's end */
bool PROGRAM_Busy(void) { return false; }
bool AUDIO_FromOut(void) { return false; }
unsigned WIRE_Masks(void) { return 0; }
bool UART_Sending(void) { return s_uart_busy; }
uint32_t UART_SendStart(const uint8_t *p, uint32_t n)
{
	if (s_uart_busy)
		return 0;
	if (n > 640u)
		n = 640u;
	s_uart_cut += n && p[n - 1u] != '\n';
	take(s_cable, &s_cable_n, p, n);
	s_uart_busy = s_uart_tick;
	s_uart_calls++;
	s_uart_last = n;
	return n;
}
int  BT_Send(const uint8_t *p, uint16_t n) { take(s_air, &s_air_n, p, n); return 0; }
void BTLE_Pump(void) {}
unsigned BT_Room(void) { return 20; }    /* an empty queue (bt/bt.h) */
int  BT_SendStart(const uint8_t *p, uint16_t n)
{
	n = (uint16_t)some(&s_air_room, n);
	take(s_air, &s_air_n, p, n);
	return n;
}

/* ------------------------------------------------------------------------------------------- the commands */
#define USAGE "font r SLOT OFF, font w SLOT OFF base64, font x SLOT, font use N [sys], font get, font end"
static char s_long[301];                 /* a reason nobody should write: 300 characters */

const char *REMSET_Font(const char *a)
{
	return !strcmp(a, "get") ? 0 : !strcmp(a, "long") ? s_long : !strcmp(a, "short") ? "no" : USAGE;
}
const char *REMSET_Boot(const char *a) { (void)a; return "boot r OFF"; }
const char *REMSET_Command(const char *a) { (void)a; return 0; }
bool REMSET_Busy(void) { return false; }
bool UPD_Busy(void) { return false; }
bool UPD_Command(const char *a) { (void)a; return false; }
const char *VERSION_Build(void) { return "test"; }

uint32_t gAppsUptimeMs;
/* app/app.c's time of day (Bandit 1.25): the same rules, on a clock the test moves */
static uint32_t s_utc;
uint32_t CLOCK_Now(void) { return s_utc; }
bool CLOCK_Set(uint32_t t) { if (t < 1577836800u || t > 4102444799u) return false; s_utc = t; return true; }
static uint8_t s_level = 15;             /* before the knob: back to 15 when the program's link is gone */
uint8_t RADIO_Level(void) { return s_level; }
void RADIO_SetLevel(uint8_t level) { s_level = level; }
bool     gPicOn;
void LIVE_Start(void) {}
volatile uint8_t gRdsAt = 'O';
void CRASH_Command(const char *line) { (void)line; }
void LIVE_Crash(char *o, unsigned max) { snprintf(o, max, "@crash R|0|"); }
const char *LIVE_Go(const char *s) { (void)s; return "no"; }
static unsigned s_live_len;              /* the main screen's next line as data: so long after "~L", once; 0 none (live.c: live_emu.mjs) */
bool LIVE_Line(char *o, unsigned max)
{
	unsigned n = s_live_len;
	if (!n || n >= max)
		return false;
	s_live_len = 0;
	memset(o, '1', n);
	o[0] = 'H';
	o[n] = 0;
	return true;
}
void APP_MonState(char *out, unsigned max) { (void)max; out[0] = 0; }
void APP_MonRedraw(void) { }
void APP_MonKey(KEY_Code_t k, uint16_t ms) { (void)k; (void)ms; }
/* the sound: on after !audio 1; its lines as s_plan says, a bit a call from the lowest (1 = a line, 0 = none yet) */
static bool     s_sound;
static unsigned s_plan;
static bool s_fast;
void AUDIO_StartAt(bool fast) { s_sound = true; s_fast = fast; }
bool AUDIO_Fast(void) { return s_sound && s_fast; }
void AUDIO_Stop(void) { s_sound = false; }
bool AUDIO_On(void) { return s_sound; }
unsigned AUDIO_Waits(void)               /* the lines that come one after the other from here */
{
	unsigned n = 0;
	while (s_plan >> n & 1u)
		n++;
	return n;
}
bool AUDIO_Line(char *out)
{
	bool one = s_plan & 1u;
	s_plan >>= 1;
	if (!one)
		return false;
	out[0] = '%';
	for (unsigned i = 1; i < AUDIO_LINE; i++)
		out[i] = (char)('A' + i % 26u);
	out[AUDIO_LINE] = 0;
	return true;
}
/* the picture: which one runs, how often each was started, and the lines each has to send */
static bool     s_rich, s_frames, s_moves;
static unsigned s_starts, s_rich_starts, s_alls, s_tile_max, s_rich_max;
static unsigned s_old_lines, s_rich_lines, s_rich_len = 100;
static bool     s_new_colors;
static uint8_t  s_frame[16], *s_free = s_frame;    /* SCRATCH_ForPicture's answer */
void PIC_Start(void) { gPicOn = true; s_rich = s_frames = s_moves = false; s_starts++; }
void PIC_StartRich(uint8_t *f) { (void)f; gPicOn = true; s_rich = true; s_frames = s_moves = false; s_rich_starts++; }
bool PIC_Rich(void) { return s_rich; }
void PIC_Frames(bool on) { if (s_rich) s_frames = on; s_moves = false; }
bool PIC_FramesOn(void) { return s_rich && s_frames; }
void PIC_Moves(bool on) { s_moves = on && s_rich && s_frames; }
bool PIC_MovesOn(void) { return s_moves; }
void PIC_ScratchLost(void)
{
	if (s_rich)
		gPicOn = s_rich = s_frames = s_moves = false;
}
void PIC_Stop(void) { gPicOn = s_rich = s_frames = s_moves = false; }
void PIC_All(void) { s_alls++; }
bool PIC_Dirty(void) { return false; }
bool PIC_NewColors(void) { return s_new_colors; }
void PIC_PaletteLine(char *out) { s_new_colors = false; strcpy(out, "p0000FFFF"); }
bool PIC_TileLine(char *out, unsigned max, unsigned *tiles, bool small)
{
	(void)tiles; (void)small;
	s_tile_max = max;
	out[0] = 0;
	if (!s_old_lines)
		return false;
	s_old_lines--;
	strcpy(out, "t 001");
	return true;
}
bool PIC_RichLine(char *out, unsigned max)
{
	s_rich_max = max;
	if (!s_rich || !s_rich_lines)
		return false;
	s_rich_lines--;
	out[0] = 'x';
	for (unsigned i = 1; i < s_rich_len && i < max; i++)
		out[i] = (char)('A' + (i + s_rich_lines) % 26u);   /* each line its own letters */
	out[s_rich_len < max ? s_rich_len : max] = 0;
	return true;
}
uint8_t *SCRATCH_ForPicture(void) { return s_free; }
uint16_t BK4819_ReadRegister(uint8_t reg) { (void)reg; return 0; }

/* ------------------------------------------------------------------------------------------- the test */
static const char *cable(const char *line)
{
	s_cable_n = 0;
	s_cable[0] = 0;
	MON_Feed((const uint8_t *)line, (int)strlen(line));
	return s_cable;
}

static void air(const char *line) { MON_BtReceive((const uint8_t *)line, (uint16_t)strlen(line)); }

static void clear(void)
{
	s_cable_n = s_air_n = 0;
	s_cable[0] = s_air[0] = 0;
}

/* the sound's line as AUDIO_Line writes it, with its CR LF */
static void sound_line(char *out)
{
	s_plan = 1;
	(void)AUDIO_Line(out);
	out[AUDIO_LINE] = '\r';
	out[AUDIO_LINE + 1u] = '\n';
	out[AUDIO_LINE + 2u] = 0;
}

/* !audio 1 over Bluetooth, then a pump that can send only 40 bytes of its first line */
static void half_a_line(void)
{
	air("!audio 1\r");
	clear();
	s_plan = 1;
	s_air_room = 40;
	MON_Pump();
	s_air_room = ~0u;
}

static void sound_off(void)
{
	cable("!audio 0\r");
	cable("!pic 0\r");
	s_plan = 0;
	clear();
}

/* one pump of the stream; what went out on the cable */
static const char *pump(void)
{
	clear();
	MON_Pump();
	return s_cable;
}

#define HEX "0123456789ABCDEF"

static void picture_tests(void)
{
	char want[400], rich[300];

	sound_off();
	ok(!strcmp(cable("!caps\r"), "@caps picx picx2 picx3 live bank scope appsound clock\r\n@ok\r\n"), "!caps: @caps picx picx2 picx3");
	ok(strstr(cable("!what\r"), " caps ") != 0, "the list of commands has caps");

	/* the old picture: the answers and lines as before */
	ok(!strcmp(cable("!pic s\r"), "@stream 1\r\n@ok\r\n"), "!pic s: exactly \"@stream 1\" the first time");
	ok(!strcmp(cable("!pic s\r"), "@stream\r\n@ok\r\n"), "and exactly \"@stream\" after it");
	ok(!strcmp(cable("!pic s 1\r"), "@stream\r\n@ok\r\n") && s_alls, "!pic s 1: every tile, \"@stream\"");
	s_new_colors = true;
	s_old_lines = 1;
	pump();
	ok(strlen(s_cable) == 22u && s_cable[0] == '~' && !strncmp(s_cable + 2, "p0000FFFF\r\n~", 12)
	   && !strcmp(s_cable + 15, "t 001\r\n"), "the stream: the palette line, then a tile line");
	ok(s_tile_max == 126u, "the old tile lines: at most 126 characters, as before");
	ok(!s_rich_starts, "no rich picture without x");

	/* x, the scratch RAM free: the rich lines */
	cable("!pic 0\r");
	ok(!strcmp(cable("!pic s 1 x\r"), "@stream 1 x\r\n@ok\r\n") && s_rich_starts == 1u && s_rich,
	   "!pic s 1 x: \"@stream 1 x\", the rich picture started");
	s_rich_lines = 1;
	s_rich_len = 241;
	snprintf(rich, sizeof rich, "x");
	for (unsigned i = 1; i < 241u; i++)
		rich[i] = (char)('A' + i % 26u);
	rich[241] = 0;
	pump();
	snprintf(want, sizeof want, "%s\r\n", rich);
	ok(s_cable[0] == '~' && !strcmp(s_cable + 2, want) && s_rich_max == 241u,
	   "a rich line of 241 characters after ~N goes out whole (245 bytes)");
	ok(!strcmp(cable("!pic s x\r"), "@stream x\r\n@ok\r\n") && s_rich_starts == 1u, "!pic s x again: \"@stream x\", not fresh");
	s_alls = 0;
	ok(!strcmp(cable("!pic s x 1\r"), "@stream x\r\n@ok\r\n") && s_alls == 1u, "!pic s x 1: every tile too");

	/* without x while rich: fresh, the old picture */
	ok(!strcmp(cable("!pic s\r"), "@stream 1\r\n@ok\r\n") && !s_rich && s_starts, "!pic s while rich: fresh, the old picture");
	s_old_lines = 1;
	ok(!strcmp(pump() + 2, "t 001\r\n"), "and old lines next");

	/* x, the scratch RAM taken: the old picture */
	cable("!pic 0\r");
	s_free = 0;
	ok(!strcmp(cable("!pic s 1 x\r"), "@stream 1\r\n@ok\r\n") && !s_rich, "!pic s 1 x with the scratch RAM taken: the old picture");
	s_free = s_frame;
	ok(!strcmp(cable("!pic s x\r"), "@stream 1 x\r\n@ok\r\n") && s_rich, "free again: the next keep-alive starts the rich one, fresh");

	/* a rich line part sent over Bluetooth, then an app takes the scratch RAM */
	cable("!pic 0\r");
	clear();
	air("!pic s 1 x\r");
	ok(!strcmp(s_air, "@stream 1 x\r\n@ok\r\n"), "Bluetooth: !pic s 1 x answers \"@stream 1 x\"");
	s_rich_lines = 1;
	s_rich_len = 100;
	clear();
	s_air_room = 40;
	MON_Pump();
	s_air_room = ~0u;
	ok(s_air_n == 40u && s_air[0] == '~' && s_air[2] == 'x', "Bluetooth: a rich line part sent (40 bytes)");
	PIC_ScratchLost();
	s_free = 0;
	air("!pic s x\r");
	snprintf(want, sizeof want, "%.62s\r\n@stream 1\r\n@ok\r\n", rich + 38);   /* 2 + 38 sent of ~N and 100 */
	ok(!strcmp(s_air + 40, want), "Bluetooth: the scratch RAM taken, the rest of the rich line first, then \"@stream 1\"");
	s_free = s_frame;

	/* the rich picture ends */
	cable("!pic s x\r");
	ok(s_rich, "rich again");
	ok(!strcmp(cable("!pic\r"), "@more\r\n@ok\r\n") && !s_rich && gPicOn, "polled !pic while rich: @more, the old picture");
	cable("!pic s x\r");
	cable("!pic 0\r");
	ok(!s_rich && !gPicOn, "!pic 0: the rich picture ends");
	cable("!pic s x\r");
	gAppsUptimeMs += 6000u;
	cable("");
	ok(!s_rich && !gPicOn, "5 s without !pic: the rich picture ends");
	cable("!pic 0\r");

	/* Bluetooth: the rich lines are short ones */
	clear();
	air("!pic s 1 x\r");
	s_rich_lines = 1;
	s_rich_len = 241;
	clear();
	MON_Pump();
	ok(s_rich_max == 113u && s_air_n == 117u && s_air[0] == '~' && s_air[2] == 'x' && !strcmp(s_air + 115, "\r\n"),
	   "Bluetooth: a rich line is at most 113 characters after ~N, 117 bytes");
	air("!pic 0\r");

	/* a rich line part sent over Bluetooth, the picture stopped from the cable, then Listen asked for on the cable */
	air("!pic s 1 x\r");
	s_rich_lines = 1;
	s_rich_len = 100;
	clear();
	s_air_room = 40;
	MON_Pump();
	s_air_room = ~0u;
	cable("!pic 0\r");
	ok(!strcmp(cable("!audio 1\r"), "@audio 1 at 6\r\n@ok\r\n"), "!audio 1 on the cable after !pic 0: none of the Bluetooth line on the cable");
	clear();
	s_plan = 0;
	MON_Pump();
	ok(s_air_n == 64u && !s_cable_n, "and the pump ends that line on Bluetooth, not on the sound's way");
	cable("!audio 0\r");

	/* 8 kHz only by cable, and only for one that asks */
	ok(!strcmp(cable("!audio 1 8\r"), "@audio 1 at 8\r\n@ok\r\n") && AUDIO_Fast(), "!audio 1 8 on the cable: 8 kHz");
	cable("!audio 0\r");
	ok(!strcmp(cable("!audio 1 80\r"), "@audio 1 at 6\r\n@ok\r\n"), "!audio 1 80: a rate it has not: 6 kHz");
	ok(!strcmp(cable("!audio 0\r"), "@audio 0\r\n@ok\r\n"), "!audio 0");
	clear();
	air("!audio 1 8\r");
	ok(!AUDIO_Fast(), "!audio 1 8 by Bluetooth: 6 kHz");
	air("!audio 0\r");

	/* the scratch RAM taken while a rich line is part sent, and no keep-alive comes: the timeout drops its rest */
	air("!pic s 1 x\r");
	s_rich_lines = 1;
	clear();
	s_air_room = 40;
	MON_Pump();
	s_air_room = ~0u;
	PIC_ScratchLost();
	gAppsUptimeMs += 6000u;
	cable("");
	clear();
	air("!caps\r");
	snprintf(want, sizeof want, "%.62s\r\n@caps picx picx2 picx3 live bank scope appsound clock\r\n@ok\r\n", rich + 38);
	ok(!strcmp(s_air, want), "5 s after PIC_ScratchLost without !pic: the stream ends, the rest of its line first, then the answer");

	/* the ends of frames: asked for with x2 only; a plain x client gets them off and the answers of before */
	cable("!pic 0\r");
	ok(!strcmp(cable("!pic s 1 x2\r"), "@stream 1 x2\r\n@ok\r\n") && s_rich && s_frames, "!pic s 1 x2: \"@stream 1 x2\", frames on");
	ok(!strcmp(cable("!pic s x2\r"), "@stream x2\r\n@ok\r\n") && s_frames, "!pic s x2 again: \"@stream x2\", not fresh");
	s_alls = 0;
	ok(!strcmp(cable("!pic s 1 x\r"), "@stream 1 x\r\n@ok\r\n") && s_rich && !s_frames && s_alls == 1u,
	   "then !pic s 1 x: \"@stream 1 x\", frames off, every tile again");
	ok(!strcmp(cable("!pic s x\r"), "@stream x\r\n@ok\r\n") && !s_frames, "and !pic s x: \"@stream x\" as before");
	ok(!strcmp(cable("!pic s x2\r"), "@stream 1 x2\r\n@ok\r\n") && s_frames, "x2 after x: fresh");
	s_free = 0;
	cable("!pic 0\r");
	ok(!strcmp(cable("!pic s 1 x2\r"), "@stream 1\r\n@ok\r\n") && !s_rich && !s_frames, "x2 with the scratch RAM taken: the old picture");
	s_free = s_frame;
	cable("!pic 0\r");
	ok(!strcmp(cable("!pic s 1\r"), "@stream 1\r\n@ok\r\n") && !s_frames, "!pic s 1: no frames");

	/* the moves: asked for with x3 only (x2 with them); x2 after them turns them off, fresh */
	cable("!pic 0\r");
	ok(!strcmp(cable("!pic s 1 x3\r"), "@stream 1 x3\r\n@ok\r\n") && s_rich && s_frames && s_moves,
	   "!pic s 1 x3: \"@stream 1 x3\", frames and moves on");
	ok(!strcmp(cable("!pic s x3\r"), "@stream x3\r\n@ok\r\n") && s_moves, "!pic s x3 again: \"@stream x3\", not fresh");
	ok(!strcmp(cable("!pic s x2\r"), "@stream 1 x2\r\n@ok\r\n") && s_frames && !s_moves, "x2 after x3: fresh, moves off");
	ok(!strcmp(cable("!pic s x3\r"), "@stream 1 x3\r\n@ok\r\n") && s_moves, "x3 after x2: fresh, moves on");
	ok(!strcmp(cable("!pic s x\r"), "@stream 1 x\r\n@ok\r\n") && !s_frames && !s_moves, "x after x3: fresh, no frames, no moves");
	s_free = 0;
	cable("!pic 0\r");
	ok(!strcmp(cable("!pic s 1 x3\r"), "@stream 1\r\n@ok\r\n") && !s_rich && !s_moves, "x3 with the scratch RAM taken: the old picture");
	s_free = s_frame;
	cable("!pic 0\r");

	/* the cable packs rich lines: 241 characters, 135 (the room left of 384), 241, in two calls, 384 and 245, in order */
	cable("!pic 0\r");
	cable("!pic s 1 x\r");
	{
		static const unsigned LEN[3] = { 241, 135, 241 };
		char all[800];
		unsigned n = 0;
		s_rich_lines = 3;
		s_rich_len = 241;
		for (unsigned l = 0; l < 3u; l++) {
			all[n++] = '~';
			all[n++] = 'X';
			all[n++] = 'x';
			for (unsigned i = 1; i < LEN[l]; i++)
				all[n++] = (char)('A' + (i + 2u - l) % 26u);
			all[n++] = '\r';
			all[n++] = '\n';
		}
		all[n] = 0;
		s_uart_tick = true;
		s_uart_calls = s_uart_cut = 0;
		s_uart_busy = false;
		clear();
		MON_Pump();
		ok(s_uart_calls == 1u && s_uart_last == 384u && s_rich_max == 135u,
		   "the cable: one UART_SendStart takes 384 bytes, a line and one made for the room left");
		s_uart_busy = false;
		MON_Pump();
		s_uart_busy = false;
		MON_Pump();
		s_cable[1] = s_cable[246] = s_cable[385] = 'X';   /* the sequence digits */
		ok(s_uart_calls == 2u && s_cable_n == 629u && !strcmp(s_cable, all) && !s_uart_cut,
		   "  then the rest, 245: the three lines whole and in order, every start ending at a line's end");

		/* lines waiting for the UART: an answer goes alone, then they follow whole */
		s_rich_lines = 2;
		s_rich_len = 100;
		s_uart_busy = true;
		clear();
		MON_Pump();
		ok(!s_cable_n, "the UART busy: two lines wait");
		ok(!strcmp(cable("!pic s x\r"), "@stream x\r\n@ok\r\n"), "  an answer goes out alone, not after them");
		s_uart_busy = false;
		ok(strlen(pump()) == 208u && s_cable[0] == '~' && s_cable[104] == '~' && !strcmp(s_cable + 206, "\r\n") && !s_uart_cut,
		   "  then the two lines, whole, in one start");
		/* "!pic s 1 x" drops them, and the sequence goes on from the first dropped */
		s_rich_lines = 2;
		s_uart_busy = true;
		clear();
		MON_Pump();
		{
			char seq;
			s_uart_busy = false;
			s_rich_lines = 1;
			ok(!strcmp(cable("!pic s 1 x\r"), "@stream x\r\n@ok\r\n"), "  !pic s 1 x: the waiting lines dropped, the answer alone");
			s_rich_lines = 1;
			seq = pump()[1];
			s_rich_lines = 1;
			s_uart_busy = true;
			clear();
			MON_Pump();
			s_uart_busy = false;
			s_rich_lines = 0;
			cable("!pic s 1 x\r");
			s_rich_lines = 1;
			ok(strchr(HEX, pump()[1]) - strchr(HEX, seq) == 1 || (seq == 'F' && s_cable[1] == '0'),
			   "  the next line has the sequence digit the dropped one had: no gap");
		}
		/* the 5 s timeout drops waiting lines too: the next answer is clean */
		s_rich_lines = 2;
		s_uart_busy = true;
		clear();
		MON_Pump();
		s_uart_busy = false;
		gAppsUptimeMs += 6000u;
		cable("");
		ok(!strcmp(cable("!caps\r"), "@caps picx picx2 picx3 live bank scope appsound clock\r\n@ok\r\n") && !strlen(pump()), "  the 5 s timeout drops them, the answer is clean");
		cable("!pic s 1 x\r");
		/* with the sound on, the lines are short and go behind the sound's, one start as long as the UART is busy with it */
		s_rich_lines = 2;
		s_rich_len = 100;
		cable("!audio 1\r");
		s_plan = 0;
		s_uart_calls = 0;
		s_uart_busy = false;
		clear();
		MON_Pump();
		ok(s_uart_calls == 1u && s_uart_last == 208u && s_rich_max == 113u, "the sound on, none of it waiting: the short lines in one start");
		s_rich_lines = 3;
		s_plan = 3;
		s_uart_calls = 0;
		s_uart_busy = true;
		clear();
		MON_Pump();
		ok(!s_uart_calls && !s_cable_n, "the UART busy: nothing is made ready ahead of the sound");
		s_uart_busy = false;
		MON_Pump();
		ok(s_uart_calls == 1u && s_cable[0] == '%' && s_cable[AUDIO_LINE + 2u] == '%' && s_cable[2u * (AUDIO_LINE + 2u)] == '~'
		   && !s_uart_cut, "then two lines of the sound first, and the picture behind them");
		s_plan = 1;
		s_uart_busy = false;
		s_uart_calls = 0;
		clear();
		MON_PumpSound();
		ok(s_uart_calls == 1u && s_cable_n == AUDIO_LINE + 2u, "in the middle of a draw: only the sound");

		/* a line of the data too long to go behind three of the sound: it waited while they came so (~LH, 1.7 and before) */
		const unsigned one = AUDIO_LINE + 2u;
		s_rich_lines = s_plan = 0;
		s_uart_busy = false;
		MON_Pump();                          /* what the checks before left */
		s_uart_busy = false;
		MON_Pump();
		s_uart_busy = false;
		cable("!live 1\r");
		s_plan = 7;
		s_live_len = 131;                    /* 135 bytes with "~L" and its end */
		s_uart_busy = false;
		s_uart_calls = 0;
		clear();
		MON_Pump();
		ok(s_uart_calls == 1u && s_cable_n == 3u * one + 135u && !s_uart_cut, "three lines of the sound and a data line of 135 bytes behind them, in one start");
		s_live_len = 131;
		s_plan = 0;
		s_uart_busy = true;                  /* the UART still sends: the line is made and waits */
		MON_Pump();
		s_plan = 7;
		s_uart_busy = false;
		clear();
		MON_PumpSound();
		ok(s_cable_n == 3u * one && !s_plan, "in the middle of a draw all of the sound goes, and no data");
		s_plan = 7;
		s_uart_busy = false;
		clear();
		MON_Pump();
		ok(s_cable_n == 3u * one + 135u && s_cable[3u * one] == '~' && s_cable[3u * one + 1u] == 'L' && !AUDIO_Waits() && !s_uart_cut,
		   "the next start takes all three and the line");
		s_plan = 7;
		s_live_len = 131;
		s_uart_busy = false;
		clear();
		MON_Pump();
		s_plan = 31;
		s_uart_busy = false;
		clear();
		MON_Pump();
		ok(s_cable_n >= 5u * one && !AUDIO_Waits() && !s_uart_cut, "with five waiting all five go at once");
		s_plan = 7;
		s_uart_busy = false;
		clear();
		MON_Pump();
		ok(s_cable_n >= 3u * one && !AUDIO_Waits() && !s_uart_cut, "and three");
		cable("!live 0\r");
		s_plan = 0;
		s_uart_tick = false;
		s_uart_busy = false;
		cable("!audio 0\r");
		cable("!pic 0\r");
	}
}

int main(void)
{
	char want[400];

	memset(s_long, 'x', 300);

	ok(!strcmp(cable("!font get\r"), "@ok\r\n"), "a command that works: @ok");
	ok(!strcmp(cable("!time\r"), "@time 0\r\n@ok\r\n"), "!time before it is set: @time 0");
	ok(!strcmp(cable("!time 1798470000\r"), "@time 1798470000\r\n@ok\r\n") && s_utc == 1798470000u, "!time N sets it and says it");
	ok(!strcmp(cable("!time\r"), "@time 1798470000\r\n@ok\r\n"), "  and !time says it again");
	ok(!strcmp(cable("!time 99\r"), "@err time: unix seconds, 2020 to 2099\r\n") && s_utc == 1798470000u, "a time before 2020: refused, kept");
	ok(!strcmp(cable("!time 1798470000 5\r"), "@err time: unix seconds, 2020 to 2099\r\n"), "something after it: refused");
	ok(!strcmp(cable("!time x\r"), "@err time: unix seconds, 2020 to 2099\r\n"), "not a number: refused");
	ok(!strcmp(cable("!font short\r"), "@err no\r\n"), "a refused one: @err and the reason");
	ok(!strcmp(cable("!boot\n"), "@err boot r OFF\r\n"), "the same for !boot");
	snprintf(want, sizeof want, "@err %s\r\n", USAGE);
	ok(!strcmp(cable("!font\r"), want), "'!font' alone: the 90 characters of its commands, whole");
	ok(!strcmp(cable("!font nonsense\r"), want), "and '!font nonsense'");
	ok(strlen(USAGE) <= MON_WHY_MAX_TEST, "the longest reason fits the answer");

	cable("!font long\r");
	snprintf(want, sizeof want, "@err %.*s\r\n", MON_WHY_MAX_TEST, s_long);
	ok(!strcmp(s_cable, want), "a reason of 300 characters: cut at the answer's length");
	ok(s_cable_n == 5u + MON_WHY_MAX_TEST + 2u, "and nothing after it");
	ok(!strcmp(cable("!font get\r"), "@ok\r\n"), "the link goes on after it");

	/* over Bluetooth: the same answer, there and not on the cable */
	s_cable_n = s_air_n = 0;
	s_cable[0] = s_air[0] = 0;
	MON_BtReceive((const uint8_t *)"!font long\r", 11);
	ok(!strcmp(s_air, want) && !s_cable_n, "Bluetooth: the cut reason goes back over Bluetooth");

	ok(!strncmp(cable("!what\r"), "@err ? (", 8), "a command nobody knows: the list");
	{
		char big[400];
		memset(big, 'y', sizeof big);
		memcpy(big, "!font ", 6);
		big[398] = '\r';
		big[399] = 0;
		snprintf(want, sizeof want, "@err %s\r\n", USAGE);
		ok(!strcmp(cable(big), want), "a line of 398 characters: cut by the reader and answered");
	}
	ok(!strcmp(cable("no command\r"), ""), "a line without '!': no answer");

	/* Listen on and a sound line part sent, then the page starts the picture: the line ends first */
	{
		char line[AUDIO_LINE + 3u];
		size_t n;

		sound_line(line);
		n = strlen(line);
		snprintf(want, sizeof want, "%s@stream 1\r\n", line);

		half_a_line();
		ok(s_air_n == 40u && s_air[0] == '%', "Bluetooth: the sound line part sent (40 bytes)");
		air("!pic s\r");
		ok(!strncmp(s_air, want, strlen(want)),
		   "Bluetooth: a fresh '!pic s' sends the rest of the line, then \"@stream 1\" on a line of its own");
		ok(!s_cable_n, "Bluetooth: nothing on the cable");
		sound_off();

		half_a_line();
		MON_Feed((const uint8_t *)"!pic s\r", 7);
		ok(s_air_n == n && !strcmp(s_air, line),
		   "the sound on Bluetooth, '!pic s' on the cable: the line ends whole on Bluetooth");
		ok(!strncmp(s_cable, "@stream 1\r\n", 11), "and \"@stream 1\" goes back on the cable");
		sound_off();

		half_a_line();
		air("!audio 0\r");
		clear();
		MON_Feed((const uint8_t *)"!pic s\r", 7);
		ok(!strncmp(s_cable, "@stream 1\r\n", 11),
		   "the sound off over Bluetooth, then '!pic s' on the cable: no rest of its line on the cable");
		ok(!s_air_n, "and nothing more over Bluetooth");
		sound_off();
	}

	picture_tests();

	printf(fails ? "FAIL: %d\n" : "all ok\n", fails);
	return fails != 0;
}
