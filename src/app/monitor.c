/* Open-UV5R-Mini: the remote-control monitor on the cable. See app/monitor.h. */
#include "app/program.h"
#include "app/monitor.h"
#include "app/apps.h"
#include "app/audiolink.h"
#include "app/live.h"
#if MON_ENABLE
#include "app/version.h"
#include "app/updater.h"
#include "app/remset.h"
#include "app/scratch.h"
#include "bt/bt.h"
#include "radio/rds.h"
#include "driver/bk4819.h"
#include "driver/crash.h"
#include "driver/uart.h"
#include "driver/wire.h"
#include "platform/jl_sdk/bt_le.h"

bool (*gMonApp)(const char *args);

typedef struct { char line[200]; uint8_t n; } Link_t;
static Link_t  s_cable, s_bt;
static const char *s_why;                 /* what a refused command answers, if it says */
#define MON_WHY_MAX 106u                 /* its longest, in characters; a longer one is cut (feed) */
static bool    s_on_bt;                  /* the command being run came over Bluetooth: its replies go back there */
static bool    s_events = true;
#if SCREEN_PICTURE
#define PIC_WORD "pic "
#else
#define PIC_WORD ""
#endif
static uint32_t s_pic_ms;                /* when !pic last came */
uint8_t        gMonBt;
static uint8_t  s_stream;                /* the picture goes out by itself (!pic s): 1 cable, 2 Bluetooth */
static uint8_t  s_audio;                 /* the sound (app/audiolink.h) asked for by !audio 1: 1 cable, 2 Bluetooth */
static uint8_t  s_live;                  /* the main screen as data (app/live.h) goes out: 1 cable, 2 Bluetooth */
static uint32_t s_live_ms;               /* when !live last came */
static bool     s_scope;                 /* !scope 1: only as long as s_live */
static uint8_t  s_seq;
/* its lines on the way out: a rich picture line ("!pic s x") is up to 245 bytes (RICH_LINE characters after "~N"); the
 * old picture's lines keep the limit they had (OLD_LINE), so they are the same bytes as before. On the cable without
 * the sound, rich lines are packed (MON_Pump): whole lines, each made as long as the room left in PACK_OUT, the most
 * one UART_SendStart sends (driver/uart.c s_tx). Each start then ends at a line's end, as an unpacked line did, so
 * whatever else writes to the cable (MON_Line, SERIAL_Write, the hello's answer) lands between lines. One 245-byte
 * line every 3 ticks was 8 KB/s of the cable's 11.5 */
#define RICH_LINE 241u
#define PACK_OUT  384u
static char     s_out[PACK_OUT];
_Static_assert(RICH_LINE + 4u <= PACK_OUT, "a rich line in one start");
#define OLD_LINE 132u
/* a rich line where its sending may wait (Bluetooth, or the cable with the sound on): 113 characters after "~N", 117
 * bytes with CR LF, 6 notifications at most, the 6 the Bluetooth controller takes at once (bt_le.c CREDITS). A reply
 * that has to finish its rest first (MON_Line) then does not wait for the phone, and the sound waits no longer than
 * for an old line */
#define SHORT_LINE 113u
static uint16_t s_out_n, s_out_i;
static uint8_t  s_out_w;                 /* the way the line on its way out started on: 1 cable, 2 Bluetooth */
/* the sound by cable: up to 5 lines in one go (the UART takes one chunk a tick; one line a tick was a quarter of the sound
 * with a DMR app decoding, Sean 2026-12-03), and in the room behind them the picture's (sound_by_cable) */
#define PACK_LINES 5u
#define PACK_CABLE 640u                  /* and 200 bytes for the main screen's data behind them: at 8 kHz they are all needed (1.14) */
static char     s_pack[PACK_CABLE] __attribute__((section(".lowram.monpack")));   /* only the CPU reads it: UART_SendStart copies */
_Static_assert(PACK_LINES * (AUDIO_LINE + 2u) + 1u + 190u <= PACK_CABLE, "5 lines of the sound and a line of data in one start");

/* where a streamed line goes: the sound's way (the page's, or Bluetooth when the AUDIO LINK app turned it on), else the picture's */
static uint8_t way(void) { return AUDIO_On() ? (s_audio ? s_audio : 2u) : s_stream; }

/* the LCD text shadow: 21 columns of 6 px, 32 rows of 4 px */
#define SH_COLS 21u
#define SH_ROWS 32u
static char s_shadow[SH_ROWS][SH_COLS];

void MON_Char(char c, uint8_t x, uint8_t y, uint8_t scale)
{
	unsigned col = x / 6u, row = (y + 2u) / 4u;
	if (c >= 'a' && c <= 'z')
		c = (char)(c - 32);
	if (col < SH_COLS && row < SH_ROWS) {
		/* the character covers 8 * scale pixel rows: older text there (drawn on another row grid) is gone */
		for (unsigned r = y / 4u; r < (y + 8u * scale + 3u) / 4u && r < SH_ROWS; r++)
			for (unsigned k = 0; k < scale && col + k < SH_COLS; k++)
				s_shadow[r][col + k] = 0;
		s_shadow[row][col] = c == ' ' ? 0 : c;
	}
}

void MON_Clear(uint8_t x, uint8_t y, uint8_t w, uint8_t h)
{
	unsigned c0 = (x + 3u) / 6u, c1 = (x + w + 3u) / 6u, r0 = (y + 2u) / 4u, r1 = (y + h + 2u) / 4u;
	for (unsigned r = r0; r < r1 && r < SH_ROWS; r++)
		for (unsigned c = c0; c < c1 && c < SH_COLS; c++)
			s_shadow[r][c] = 0;
}

bool MON_OnBt(void) { return s_on_bt; }

/* where the line part sent in s_out ends (s_out_i if none is): a line on the wire is finished before anything else */
static uint16_t part_end(void)
{
	unsigned e = s_out_i;
	if (e && s_out[e - 1u] != '\n')
		while (e < s_out_n && s_out[e++] != '\n')
			;
	return (uint16_t)e;
}

#if SCREEN_PICTURE
/* the rest of the line part sent, on its way w; the lines after it, not started, are dropped with their sequence
 * numbers (nothing of them went out) */
static void finish_part(uint8_t w)
{
	uint16_t e = part_end();
	if (e > s_out_i) {
		const uint8_t *p = (const uint8_t *)s_out + s_out_i;
		if (w == 2u)
			(void)BT_Send(p, (uint16_t)(e - s_out_i));
		else
			UART_Send(p, (uint16_t)(e - s_out_i));
	}
	for (unsigned j = e; j < s_out_n; j++)
		if (s_out[j] == '~' && (j == e || s_out[j - 1u] == '\n') && s_out[j + 1u] != 'L')   /* not live.h's: no number */
			s_seq--;
	LIVE_Start();                        /* one of its lines may be among them */
	s_out_n = s_out_i = 0;
}
#endif

void MON_Line(const char *s)
{
	unsigned n = 0;
	while (s[n])
		n++;
	if (s_out_i < s_out_n && s_out_w == (s_on_bt ? 2u : 1u)) {   /* not into the middle of the picture's or the sound's line */
		/* only the line part sent: the whole ones after it go with MON_Pump, so an answer waits for no more than
		 * one line */
		const uint8_t *p = (const uint8_t *)s_out + s_out_i;
		uint16_t e = part_end(), k = (uint16_t)(e - s_out_i);
		s_out_i = e;
		if (k && s_on_bt)
			(void)BT_Send(p, k);
		else if (k)
			UART_Send(p, k);
	}
	if (s_on_bt) {                       /* the line's end in the last packet, not in one of its own */
		uint8_t t[22];
		unsigned whole = n - n % 20u, k = 0;
		if (whole)
			(void)BT_Send((const uint8_t *)s, (uint16_t)whole);
		while (whole + k < n) {
			t[k] = (uint8_t)s[whole + k];
			k++;
		}
		t[k++] = '\r';
		t[k++] = '\n';
		(void)BT_Send(t, (uint16_t)k);
		return;
	}
	UART_Send((const uint8_t *)s, n);
	UART_Send((const uint8_t *)"\r\n", 2);
}

void MON_Event(const char *kind, const char *text)
{
	char b[200];
	unsigned n = 0;
	if (!s_events)
		return;
	b[n++] = '#';
	while (*kind && n < 20u)
		b[n++] = *kind++;
	b[n++] = ' ';
	while (*text && n < sizeof b - 1u)
		b[n++] = *text++;
	b[n] = 0;
	MON_Line(b);
}

/* ------------------------------------------------------------------ parsing and printing */
static const char *skip(const char *s) { while (*s == ' ') s++; return s; }

static bool hex(const char **s, uint32_t *v)
{
	const char *p = skip(*s);
	uint32_t x = 0;
	unsigned n = 0;
	if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X'))
		p += 2;
	for (;; p++, n++) {
		char c = *p;
		if (c >= '0' && c <= '9') x = x << 4 | (uint32_t)(c - '0');
		else if (c >= 'a' && c <= 'f') x = x << 4 | (uint32_t)(c - 'a' + 10);
		else if (c >= 'A' && c <= 'F') x = x << 4 | (uint32_t)(c - 'A' + 10);
		else break;
	}
	*s = p;
	*v = x;
	return n > 0;
}

static bool dec(const char **s, uint32_t *v)
{
	const char *p = skip(*s);
	uint32_t x = 0;
	unsigned n = 0;
	for (; *p >= '0' && *p <= '9'; p++, n++)
		x = x * 10u + (uint32_t)(*p - '0');
	*s = p;
	*v = x;
	return n > 0;
}

static char *put(char *o, const char *s) { while (*s) *o++ = *s++; *o = 0; return o; }

static char *phex(char *o, uint32_t v, unsigned digits)
{
	for (unsigned k = digits; k; k--) {
		unsigned d = v >> (4u * (k - 1u)) & 15u;
		*o++ = (char)(d < 10u ? '0' + d : 'A' + d - 10u);
	}
	*o = 0;
	return o;
}

/* "word" == s up to a space or the end */
static bool is(const char *s, const char *word)
{
	while (*word)
		if (*s++ != *word++)
			return false;
	return *s == 0 || *s == ' ';
}

static const char *after(const char *s) { while (*s && *s != ' ') s++; return skip(s); }

static const struct { const char *name; KEY_Code_t k; } KEYS[] = {
	{ "0", KEY_0 }, { "1", KEY_1 }, { "2", KEY_2 }, { "3", KEY_3 }, { "4", KEY_4 }, { "5", KEY_5 }, { "6", KEY_6 },
	{ "7", KEY_7 }, { "8", KEY_8 }, { "9", KEY_9 }, { "*", KEY_STAR }, { "#", KEY_HASH }, { "MENU", KEY_MENU },
	{ "UP", KEY_UP }, { "DOWN", KEY_DOWN }, { "EXIT", KEY_EXIT }, { "VM", KEY_VM }, { "AB", KEY_AB },
	{ "LAMP", KEY_LAMP }, { "EQ", KEY_EQUALS },
};

/* ------------------------------------------------------------------ commands */
static bool run(const char *s)
{
	char b[128], *o;
	uint32_t a, v = 0, n;
	(void)v;                             /* only the DEBUGGING writes use it */

	if (is(s, "up"))                     /* updates (app/updater.h) */
		return UPD_Command(after(s));
	if (is(s, "set")) {                  /* settings (app/remset.h) */
		s_why = REMSET_Command(after(s));
		return !s_why;
	}
	if (is(s, "boot")) {                 /* the power-on picture */
		s_why = REMSET_Boot(after(s));
		return !s_why;
	}
	if (is(s, "font")) {                 /* a channel-name font (app/remset.h) */
		s_why = REMSET_Font(after(s));
		return !s_why;
	}
	if (is(s, "caps")) {                 /* what this build offers beyond the commands: picx, the rich picture; picx2, its
		                                  * frames; picx3, its moves */
#if SCREEN_PICTURE
		MON_Line("@caps picx picx2 picx3 live bank scope appsound clock");
#else
		MON_Line("@caps live bank scope appsound clock");
#endif
		return true;
	}
	if (is(s, "time")) {                 /* the time of day, UTC (Bandit 1.25, app/apps.h CLOCK_Now): "time N" sets it to
		                                  * unix seconds N, as Bandit Control does when it connects; both answer it, 0 not known */
		const char *p = after(s);
		uint32_t t;
		char d[12], *q = d + sizeof d;

		if (*p && (!dec(&p, &t) || *skip(p) || !CLOCK_Set(t))) {
			s_why = "time: unix seconds, 2020 to 2099";
			return false;
		}
		t = CLOCK_Now();
		*--q = 0;
		do
			*--q = (char)('0' + t % 10u);
		while ((t /= 10u) != 0u);
		put(put(b, "@time "), q);
		MON_Line(b);
		return true;
	}
	if (is(s, "crash")) {                /* how the last run ended, as ~LTR of app/live.h */
		LIVE_Crash(b, sizeof b);
		MON_Line(b);
		return true;
	}
	if (is(s, "ping")) {
		put(put(b, "@pong "), VERSION_Build());
		MON_Line(b);
		return true;
	}
#if BT_LE_ENABLE
	if (is(s, "bt")) {                   /* links, packets in, out, dropped; right, twice, lost, wrong, reason of the last end (bt_le.h) */
		const uint32_t v8[8] = { gBtLe.conns, gBtLe.acl_in, gBtLe.acl_out, gBtLe.acl_dropped, gBtMic.ok, gBtMic.twice, gBtMic.lost, gBtMic.bad };
		o = put(b, "@bt");
		for (unsigned i = 0; i < 8u; i++) {
			*o++ = ' ';
			o = phex(o, v8[i], 5);
		}
		*o++ = ' ';
		o = phex(o, gBtMic.reason, 2);
		*o++ = ' ';
		o = phex(o, gBtMic.slip, 2);
		*o++ = ' ';
		o = phex(o, gBtMic.last_slip_ok, 5);
		*o = 0;
		MON_Line(b);
		return true;
	}
#endif
	if (is(s, "state")) {
		o = put(b, "@");
		APP_MonState(o, sizeof b - 1u);
		MON_Line(b);
		return true;
	}
	if (is(s, "live")) {                 /* the main screen as data (app/live.h) */
		const char *arg = after(s);
		s_live = *arg == '0' ? 0u : s_on_bt ? 2u : 1u;
		s_live_ms = gAppsUptimeMs;
		if (*arg) {
			s_scope = false;             /* whoever begins says it again */
			LIVE_Start();
		}
		return true;
	}
	if (is(s, "scope")) {                /* the spectrum for the program alone (app/live.h) */
		const char *arg = after(s);

		if ((*arg != '0' && *arg != '1') || arg[1]) {
			s_why = "scope 0 or 1";
			return false;
		}
		if (!s_live && *arg == '1') {
			s_why = "live 1 first";
			return false;
		}
		s_scope = *arg == '1';
		return true;
	}
	if (is(s, "go")) {                   /* tuning and the like, directly (app/live.h) */
		s_why = LIVE_Go(after(s));
		return !s_why;
	}
	if (is(s, "screen")) {
		for (unsigned r = 0; r < SH_ROWS; r++) {
			bool any = false;
			for (unsigned c = 0; c < SH_COLS; c++)
				any = any || s_shadow[r][c];
			if (!any)
				continue;
			o = phex(put(b, "@"), r * 4u, 2);       /* the pixel row, hex */
			*o++ = '|';
			for (unsigned c = 0; c < SH_COLS; c++)
				*o++ = s_shadow[r][c] ? s_shadow[r][c] : ' ';
			*o++ = '|';
			*o = 0;
			MON_Line(b);
		}
		return true;
	}
#if SCREEN_PICTURE
	if (is(s, "pic")) {                  /* a line at most a couple of 100 ms long in all: the main loop waits for it */
		unsigned tiles = s_on_bt ? 8u : 24u;
		const char *arg = after(s);
		bool all = *arg == '1';

		if (*arg == '0') {
			PIC_Stop();
			s_stream = 0;
			return true;
		}
		s_pic_ms = gAppsUptimeMs;
		if (*arg == 's') {
			/* "pic s [1] [x|x2|x3]": x asks for the rich picture (app/monpic.h), granted while the 16 KB it needs are
			 * free; x2 for it with the ends of frames (PIC_Frames), only for a client that saw picx2 in !caps (older ones
			 * drop a line with a record they do not know); x3 for that with the moves of a name that scrolls (PIC_Moves),
			 * for one that saw picx3. Without x, or without the 16 KB, the old lines as before. A change of picture, of
			 * frames or of moves is a fresh start. */
			const char *w1 = after(arg), *w2 = after(w1);
			bool x3 = is(w1, "x3") || is(w2, "x3"), x2 = x3 || is(w1, "x2") || is(w2, "x2");
			uint8_t *fb = x2 || is(w1, "x") || is(w2, "x") ? SCRATCH_ForPicture() : 0;
			bool rich = fb != 0, frames = rich && x2, moves = frames && x3;
			bool fresh = !gPicOn || s_stream != (s_on_bt ? 2u : 1u) || rich != PIC_Rich() || frames != PIC_FramesOn()
			             || moves != PIC_MovesOn();
			if (!gPicOn || rich != PIC_Rich()) {
				if (rich)
					PIC_StartRich(fb);
				else
					PIC_Start();
				PIC_Frames(frames);
				PIC_Moves(moves);
				APP_MonRedraw();
			} else {
				PIC_Frames(frames);
				PIC_Moves(moves);
				if (fresh || *w1 == '1' || *w2 == '1')
					PIC_All();
			}
			if (fresh || *w1 == '1' || *w2 == '1') {
				/* a line already part sent (the sound's while Listen is on, or the picture's) goes out whole first,
				 * on the way it started on: cut off, it ran into this answer ("%...@stream 1") and the page lost
				 * both. The lines after it were made before every tile goes again: dropped, so none comes after
				 * the answer (the page forgets its colors there). When that way neither streams nor asks now (the
				 * 5 s timeout), all is dropped as before */
				uint8_t w = s_out_w;
				if (s_out_i < s_out_n && (w == way() || w == (s_on_bt ? 2u : 1u)))
					finish_part(w);
				s_out_n = s_out_i = 0;
				LIVE_Start();
			}
			s_stream = s_on_bt ? 2u : 1u;
			MON_Line(fresh ? (moves ? "@stream 1 x3" : frames ? "@stream 1 x2" : rich ? "@stream 1 x" : "@stream 1")
			               : (moves ? "@stream x3" : frames ? "@stream x2" : rich ? "@stream x" : "@stream"));
			return true;
		}
		s_stream = 0;
		if (!gPicOn || PIC_Rich()) {         /* polled: always the old picture */
			PIC_Start();
			APP_MonRedraw();             /* the screen draws everything again in this same tick */
			MON_Line("@more");
			return true;
		}
		if (all)
			PIC_All();
		b[0] = '@';
		PIC_PaletteLine(b + 1);
		MON_Line(b);
		for (n = s_on_bt ? 4u : 12u; n && tiles && PIC_TileLine(b + 1, sizeof b - 2u, &tiles, false); n--)
			MON_Line(b);
		if (PIC_Dirty())
			MON_Line("@more");
		return true;
	}
#endif
	if (is(s, "audio")) {                /* what the radio hears, to here (app/audiolink.h): !audio 1, !audio 0 */
		s = after(s);
		if (*s == '0') {
			AUDIO_Stop();
			s_audio = 0;
		} else if (*s == '1') {
			AUDIO_StartAt(!s_on_bt && is(after(s), "8"));   /* 8 kHz for one that asks, by cable: Bluetooth has no room */
			s_audio = s_on_bt ? 2u : 1u;
		}
		/* out: no wire is needed, and what of the sampling's priority this chip takes (driver/wire.h); at: the rate, in kHz.
		 * One that does not say it (before 1.14) sends 6, and the mean of four samples (app/audiolink.h) */
		o = put(b, AUDIO_On() ? "@audio 1" : "@audio 0");
		if (AUDIO_FromOut()) {
			o = put(o, " out ");
			*o++ = (char)('0' + WIRE_Masks());
		}
		if (AUDIO_On())
			o = put(o, AUDIO_Fast() ? " at 8" : " at 6");
		*o = 0;
		MON_Line(b);
		return true;
	}
	if (is(s, "events")) {
		s = after(s);
		s_events = *s != '0';
		return true;
	}
#if DEBUGGING
	if (is(s, "r") || is(s, "rb")) {
		bool bytes = s[1] == 'b';
		s = after(s);
		if (!hex(&s, &a))
			return false;
		if (!hex(&s, &n) || !n)
			n = bytes ? 16u : 1u;
		if (n > (bytes ? 256u : 64u))
			n = bytes ? 256u : 64u;
		for (uint32_t i = 0; i < n; ) {
			o = phex(put(b, "@"), bytes ? a + i : a + 4u * i, 8);
			*o++ = ':';
			for (unsigned k = 0; k < (bytes ? 16u : 4u) && i < n; k++, i++) {
				*o++ = ' ';
				if (bytes)
					o = phex(o, *(volatile uint8_t *)(uintptr_t)(a + i), 2);
				else
					o = phex(o, *(volatile uint32_t *)(uintptr_t)((a & ~3u) + 4u * i), 8);
			}
			MON_Line(b);
		}
		return true;
	}
	if (is(s, "w")) {
		s = after(s);
		if (!hex(&s, &a) || !hex(&s, &v))
			return false;
		*(volatile uint32_t *)(uintptr_t)(a & ~3u) = v;
		return true;
	}
#endif
	if (is(s, "bk")) {
		s = after(s);
		if (!hex(&s, &a) || a > 0x7Fu)
			return false;
#if DEBUGGING
		if (hex(&s, &v))
			BK4819_WriteRegister((uint8_t)a, (uint16_t)v);
#endif
		o = phex(put(b, "@bk "), a, 2);
		*o++ = '=';
		phex(o, BK4819_ReadRegister((uint8_t)a), 4);
		MON_Line(b);
		return true;
	}
	if (is(s, "bkdump")) {
		for (unsigned r = 0; r < 0x80u; r += 8u) {
			o = phex(put(b, "@"), r, 2);
			*o++ = ':';
			for (unsigned k = 0; k < 8u; k++) {
				*o++ = ' ';
				o = phex(o, BK4819_ReadRegister((uint8_t)(r + k)), 4);
			}
			MON_Line(b);
		}
		return true;
	}
	if (is(s, "key")) {
		s = after(s);
		for (unsigned i = 0; i < sizeof KEYS / sizeof KEYS[0]; i++)
			if (is(s, KEYS[i].name)) {
				const char *t = after(s);
				if (!dec(&t, &n) || !n)
					n = 120u;
				APP_MonKey(KEYS[i].k, (uint16_t)(n > 10000u ? 10000u : n));
				return true;
			}
		return false;
	}
	if (is(s, "app")) {
		return gMonApp && gMonApp(after(s));   /* no app listening: @err */
	}
	return false;
}

static void feed(Link_t *k, bool bt, const uint8_t *in, int got)
{
	for (int i = 0; i < got; i++) {
		char c = (char)in[i];
		if (c == '\r' || c == '\n') {
			k->line[k->n] = 0;
			if (k->n && k->line[0] == '!') {
				const char *l = skip(k->line + 1);
				bool ok;
				s_on_bt = bt;
				s_why = 0;
				{
					uint8_t at = gRdsAt;     /* for driver/crash.h: a command, by either way */

					gRdsAt = 'C';
					CRASH_Command(l);
					ok = run(l);
					gRdsAt = at;
				}
				if (!ok && s_why) {
					/* the reason is as long as its writer made it (remset.c's longest is 90 characters): copied
					 * up to the buffer's end and no further. tests/monitor_host.py checks that each one fits. */
					char b[MON_WHY_MAX + 6u];
					unsigned n = 5;
					put(b, "@err ");
					for (const char *p = s_why; *p && n < sizeof b - 1u; p++)
						b[n++] = *p;
					b[n] = 0;
					MON_Line(b);
				} else
					MON_Line(ok ? "@ok" : DEBUGGING ? "@err ? (ping caps crash state live scope go screen " PIC_WORD "r w rb bk bkdump key app events up set boot)"
				                                : "@err ? (ping caps crash state live scope go screen " PIC_WORD "bk bkdump key app events up set boot)");
				s_on_bt = false;
			}
			k->n = 0;
		} else if (c >= 32 && c < 127) {
			if (k->n < sizeof k->line - 1u)
				k->line[k->n++] = c;
		} else
			k->n = 0;                    /* binary (CHIRP): not a command line */
	}
}

void MON_ResetCableInput(void) { s_cable.n = 0; }

void MON_Feed(const uint8_t *in, int got)
{
	static uint32_t last;
	uint32_t away = gAppsUptimeMs - last;

	/* not called while the radio sends (app.c): the data does not end because nobody could keep it going meanwhile, and what the
	 * microphone read goes out then (app/mictrace.h) */
	if (s_live && away > 100u && away < 0x80000000u)
		s_live_ms += away;
	last = gAppsUptimeMs;
	feed(&s_cable, false, in, got);
	if (s_live && gAppsUptimeMs - s_live_ms > 5000u) {
		s_live = 0;
		if (RADIO_Level() < 15u)
			RADIO_SetLevel(15);          /* what the program set before the knob ("!go v") goes with it: nothing on the radio says so */
	}
	/* nobody watches any more; s_stream alone too (the rich picture lost its 16 KB, PIC_ScratchLost, and no keep-alive
	 * came): the rest of a picture line is for nobody now */
	if ((gPicOn || s_stream) && gAppsUptimeMs - s_pic_ms > 5000u) {
		PIC_Stop();
		if (s_stream && s_out_w == s_stream && !AUDIO_On())
			s_out_n = part_end();        /* a line part sent still ends (MON_Pump): cut, the next answer ran into it */
		s_stream = 0;
	}
}

/* the picture's next line, "~N" to CR LF, after what s_out has, on its way w; a rich one of max characters after "~N"
 * at most (it writes max + 1 with its 0); false: nothing to send */
static bool pic_line(uint8_t w, unsigned max)
{
	char *o = s_out + s_out_n;
	unsigned tiles = 256, n;

	o[0] = '~';
	o[1] = "0123456789ABCDEF"[s_seq & 15u];
	if (PIC_Rich()) {
		if (!PIC_RichLine(o + 2, max))
			return false;
	} else if (PIC_NewColors())
		PIC_PaletteLine(o + 2);
	else if (!PIC_TileLine(o + 2, OLD_LINE - 6u, &tiles, true))
		return false;
	s_seq++;
	for (n = 2; o[n]; n++)
		;
	o[n++] = '\r';
	o[n++] = '\n';
	s_out_n = (uint16_t)(s_out_n + n);
	s_out_w = w;
	return true;
}

/* the main screen's next line as data, "~L" to CR LF, into the empty s_out; false: nothing changed */
static bool live_line(void)
{
	unsigned n = 2;

	s_out[0] = '~';
	s_out[1] = 'L';
	if (!s_live || !LIVE_Line(s_out + 2, RICH_LINE))
		return false;
	while (s_out[n])
		n++;
	s_out[n++] = '\r';
	s_out[n++] = '\n';
	s_out_n = (uint16_t)n;
	s_out_w = s_live;
	return true;
}

/* The sound by cable: each time the UART is free one start, the sound's lines first and behind them, while there is room, whole
 * lines of the main screen's data or the picture. more: false, only the sound. Until 2026-12-24 the picture's line went into
 * s_out before the UART was free and waited there; while one waits the lines of the sound were not packed, so one line went out
 * a tick, the sound's and the picture's in turn, and on a main screen that moves a fifth of the sound was lost and the rest late
 * (a radio on the cable: it stuttered, but not in the menu, where nothing moves, nor with the picture off).
 *
 * A line that found no room behind the sound waits for the next start, and all others behind it. On a busy radio each start had
 * three lines of the sound, 120 bytes of room, and a full ~LH (live.h: five receptions, 135 bytes) waited for as long as the
 * station was heard, the meters and the frequencies with it (1.7 and before). So the start after takes only as many lines
 * of the sound as leave it room; the others go with the next one, and no more than SOUND_KEPT are left waiting: they are not lost. */
#define SOUND_KEPT 2u
static void sound_by_cable(bool more, bool pic)
{
	unsigned n = 0, most = PACK_LINES;
	bool asked = s_live != 1u;           /* the data's turn once a start, whatever of the picture waited before it */

	if (UART_Sending())
		return;
	if (more && s_out_i < s_out_n) {
		unsigned e = s_out_i, fits;

		while (e < s_out_n && s_out[e++] != '\n')
			;
		fits = (PACK_CABLE - (e - s_out_i)) / (AUDIO_LINE + 2u);
		if (fits && fits < most && AUDIO_Waits() <= fits + SOUND_KEPT)
			most = fits;
	}
	for (unsigned j = 0; j < most && AUDIO_Line(s_pack + n); j++) {
		n += AUDIO_LINE;
		s_pack[n++] = '\r';
		s_pack[n++] = '\n';
	}
	for (unsigned j = 0; more && j < 4u; j++) {
		if (s_out_i >= s_out_n) {
			s_out_n = s_out_i = 0;
			bool data = !asked && live_line();
			asked = true;
			if (!data && (!pic || !pic_line(1, SHORT_LINE)))
				break;
		}
		unsigned e = s_out_i;                /* one line of it: several may wait from before the sound was on */
		while (e < s_out_n && s_out[e++] != '\n')
			;
		if (e - s_out_i > PACK_CABLE - n)
			break;                           /* the next start takes it */
		while (s_out_i < e)
			s_pack[n++] = s_out[s_out_i++];
	}
	if (n)
		(void)UART_SendStart((const uint8_t *)s_pack, n);
}

static void pump(bool more);

/* The controller's own functions on top of a draw: they take about 1.1 KB of the main stack (added up from the image's code), and a draw
 * was never seen to leave less than 4.6 of its 6.4. Under the stack is the controller's memory, so with less than this left its turn is
 * left out. Nor is it called while a command that came over Bluetooth is carried out, which is in the controller's own turn */
#define PUMP_STACK 2560u
#ifdef __PI32V2__
#define STACK_LEFT() ((uint32_t)(uintptr_t)__builtin_frame_address(0) - 0xC000u)   /* app/tasksys.c STACK_LOW */
#else
#define STACK_LEFT() 0x1900u
#endif

void MON_PumpSound(void)
{
	if (!AUDIO_On() || UPD_Busy() || REMSET_Busy() || PROGRAM_Busy())
		return;
	if (way() == 1u) {
		if (part_end() == s_out_i)           /* not into a line sent in part */
			sound_by_cable(false, false);
	} else if (!s_on_bt && STACK_LEFT() >= PUMP_STACK) {
		uint8_t at = gRdsAt;

		gRdsAt = 'L';
		BTLE_Pump();
		pump(false);
		gRdsAt = at;
	}
}

void MON_Pump(void) { pump(true); }
bool MON_LiveOn(void) { return s_live != 0; }
bool MON_ScopeOn(void) { return s_live && s_scope; }

/* over Bluetooth the data and the picture begin a line only with this much of the controller's queue empty: the sound that comes
 * meanwhile has room */
#define BT_ROOM_MORE 14u

static void pump(bool more)                  /* more: false, the sound and what is under way only (in the middle of a draw) */
{
	bool pic = s_stream && gPicOn;

	if (!(pic || s_live || AUDIO_On() || s_out_i < s_out_n) || UPD_Busy() || REMSET_Busy())
		return;
	if (way() == 1u && AUDIO_On() && (s_out_i >= s_out_n || (s_out_w == 1u && part_end() == s_out_i))) {
		sound_by_cable(true, pic);
		return;
	}
	bool asked = false;
	bool air = way() == 2u && AUDIO_On();
	for (unsigned chunks = 0; chunks < (air ? 20u : 6u); chunks++) {
		int k;
		uint8_t w = s_out_i < s_out_n ? s_out_w : way();   /* a line part sent ends on its own way */

		if (s_out_i >= s_out_n && AUDIO_Line(s_out)) {   /* the sound first: it can't wait */
			unsigned n = AUDIO_LINE;
			s_out[n++] = '\r';
			s_out[n++] = '\n';
			/* by Bluetooth all that waits, one after the other: a notification then has 20 bytes, not the 8 at a line's end */
			while (w == 2u && n + AUDIO_LINE + 2u < PACK_OUT && AUDIO_Line(s_out + n)) {
				n += AUDIO_LINE;
				s_out[n++] = '\r';
				s_out[n++] = '\n';
			}
			s_out_n = (uint16_t)n;
			s_out_i = 0;
			s_out_w = w;
		}
		if (s_out_i >= s_out_n) {
			s_out_n = s_out_i = 0;
			if (!more || (air && BT_Room() < BT_ROOM_MORE))
				return;
			bool data = !asked && live_line();   /* one a tick, before the picture: it is short. Until 2026-12-24 only as the
			                                  * tick's first line, and by cable one of the picture's always waited there */
			asked = true;
			if (data)
				w = s_live;
			else if (!pic || !pic_line(w, w == 2u || AUDIO_On() ? SHORT_LINE : RICH_LINE))
				return;
		}
		/* the rich picture by cable, the sound off: whole lines after it, each as long as the room left (SHORT_LINE at
		 * least: the biggest tile and its colors fit), so the UART takes all in one start. Not after a line part sent
		 * (the sound's, just turned off) */
		while (pic && w == 1u && s_stream == 1u && !AUDIO_On() && PIC_Rich() && part_end() == s_out_i &&
		       s_out_n - s_out_i + SHORT_LINE + 4u <= PACK_OUT) {
			unsigned room;
			if (s_out_i) {
				for (unsigned j = s_out_i; j < s_out_n; j++)
					s_out[j - s_out_i] = s_out[j];
				s_out_n = (uint16_t)(s_out_n - s_out_i);
				s_out_i = 0;
			}
			room = PACK_OUT - s_out_n - 4u;  /* "~N" and CR LF */
			if (!pic_line(w, room < RICH_LINE ? room : RICH_LINE))
				break;
		}
		k = w == 2u ? BT_SendStart((const uint8_t *)s_out + s_out_i, (uint16_t)(s_out_n - s_out_i))
		            : (int)UART_SendStart((const uint8_t *)s_out + s_out_i, (uint32_t)(s_out_n - s_out_i));
		if (k < 0) {                         /* the phone is gone */
			s_out_i = s_out_n;               /* the sound stays on (the app keeps it): it waits for a phone */
			if (s_live == w) {
				s_live = 0;
				RADIO_SetLevel(15);
			}
			if (s_stream == w) {
				s_stream = 0;
				PIC_Stop();
			}
		}
		if (k <= 0)
			return;
		s_out_i = (uint16_t)(s_out_i + k);
	}
}
/* The remote's link carries programming too (app/program.c watches for the hello): the web page's CPS needs no app on
 * the radio for it. While a session runs its bytes are not command lines. */
void MON_BtReceive(const uint8_t *in, uint16_t got)
{
#if PROGRAM_BT
	PROGRAM_BtReceive(in, got);
	if (PROGRAM_Busy()) {
		s_bt.n = 0;
		return;
	}
#endif
	feed(&s_bt, true, in, (int)got);
}
#endif
