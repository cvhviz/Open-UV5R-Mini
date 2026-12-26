/* PC preview of the screens: src/ui/screen_main.c and screen_menu.c drawn into a framebuffer through a stand-in LCD, for a few
 * made-up scenes. tests/ui_preview.py builds it, checks the drawing stays on screen, and writes PNGs. */
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <stdlib.h>
#include "driver/extflash.h"
#include "driver/st7735s.h"
#include "ui/screen_main.h"
#include "ui/screen_menu.h"
#include "ui/screen_apps.h"
#include "ui/screen_help.h"
#include "store/channels.h"
#include "ui/theme.h"
#include "ui/status.h"
#include "ui/helper.h"
#include "app/apps.h"
#include "app/app.h"
#include "app/keys.h"
#include "driver/system.h"
#include "module/feature.h"
#include "ui/island.h"

/* the one table WEATHER asks for: the badge (module/feature.c) */
const void *SYS_Feature(uint16_t id, uint16_t min_rev)
{
	static const ThemeFeature_t T = { .size = sizeof T, .rev = THEME_FEATURE_REV, .tag = UI_Tag, .tag_w = UI_TagWidth, .keys = UI_Keys };

	return id == SYS_FEATURE_THEME && min_rev <= T.rev ? &T : 0;
}

/* no font installed: the previews draw channel names with the built-in font */
void EXTFLASH_Read(uint32_t addr, uint8_t *b, uint32_t n) { (void)addr; memset(b, 0xFF, n); }
unsigned THEME_FontGet(void) { return 0; }
unsigned THEME_SysFontGet(void) { return 0; }

#ifdef PIC_HOOK
/* tests/monpicx_island.c: what the driver tells the remote's picture (driver/st7735s.c), and each picture saved */
void PIC_HOOK_Window(uint8_t x, uint8_t y, uint8_t w, uint8_t h);
void PIC_HOOK_Push(uint16_t c);
void PIC_HOOK_Fill(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint16_t c);
void PIC_HOOK_Shot(const char *path);
static bool s_hook_fill;                 /* the driver sends a fill's pixels without PIC_Push */
#endif

bool test_pins[128];
static uint16_t fb[LCD_HEIGHT][LCD_WIDTH];
static uint8_t wx, wy, ww, wh;
static unsigned wpos, bad, drawn;        /* drawn: pixels written since it was last set to 0 */

void ST7735S_SetWindow(uint8_t x, uint8_t y, uint8_t w, uint8_t h)
{
	if (!w || !h || x + w > LCD_WIDTH || y + h > LCD_HEIGHT) {
		bad++;
		printf("off screen: window %u,%u %ux%u\n", x, y, w, h);
	}
	wx = x; wy = y; ww = w; wh = h; wpos = 0;
#ifdef PIC_HOOK
	PIC_HOOK_Window(x, y, w, h);
#endif
}

void ST7735S_PushPixel(uint16_t c)
{
	unsigned x = wx + wpos % ww, y = wy + wpos / ww;
	if (wpos >= (unsigned)ww * wh || x >= LCD_WIDTH || y >= LCD_HEIGHT)
		bad++;
	else
		fb[y][x] = c;
#ifdef PIC_HOOK
	if (!s_hook_fill)
		PIC_HOOK_Push(c);
#endif
	drawn++;
	wpos++;
}
void ST7735S_PushRow(const uint16_t *c, unsigned n)
{
	while (n--)
		ST7735S_PushPixel(*c++);
}

void ST7735S_End(void)
{
	if (wpos != (unsigned)ww * wh) {
		bad++;
		printf("window %u,%u %ux%u ended after %u pixels\n", wx, wy, ww, wh, wpos);
	}
}

char gRadioName[16];                     /* ui/island.c's bar has it */

void ST7735S_FillRect(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint16_t c)
{
	if (w * h > 1)
		gLcdBox = (LcdBox_t){ x, y, w, h };
#ifdef PIC_HOOK
	PIC_HOOK_Fill(x, y, w, h, c);
	s_hook_fill = true;
#endif
	ST7735S_SetWindow(x, y, w, h);
	for (unsigned n = (unsigned)w * h; n; n--)
		ST7735S_PushPixel(c);
#ifdef PIC_HOOK
	s_hook_fill = false;
#endif
}

/* the WEATHER and HEARD apps (the real files) with a made-up receiver and list */
uint16_t gAppTickMs = 10;
uint32_t gAppsUptimeMs = 400000u, gAppsTune;

/* FM RADIO's BARS and WAVE (app.c in the radio): a wave and bars as the main screen's, SCOPE SHOWS as set here */
static bool s_pv_bars = true;
const uint8_t *APP_ScopeCols(bool bars)
{
	static uint8_t w[UI_SCOPE_N], b[UI_SCOPE_N];
	static const uint8_t P[] = { 0, 1, 1, 2, 3, 2, 4, 5, 3, 2, 1, 3, 4, 2, 1, 0, 1, 2 };
	for (unsigned i = 0; i < UI_SCOPE_N; i++) {
		int k = 2 * (int)i - (UI_SCOPE_N - 1);
		w[i] = P[i % sizeof P];
		b[i] = (uint8_t)(5 - k * k * 4 / ((UI_SCOPE_N - 1) * (UI_SCOPE_N - 1)) - (i * 7u % 3u));
	}
	return bars ? b : w;
}
bool APP_ScopeBars(void) { return s_pv_bars; }

/* FM RADIO (personal build): the screen as the changes alone drew it must be what drawing it whole gives, under the
 * bar (its F mark differs). 0 when it is */
static int fm_whole(const UiFm_t *f, const char *what)
{
	static uint16_t inc[LCD_HEIGHT][LCD_WIDTH];

	memcpy(inc, fb, sizeof fb);
	UI_FmDraw(f, true);
	for (int yy = UI_BAR_H; yy < LCD_HEIGHT; yy++)
		for (int xx = 0; xx < LCD_WIDTH; xx++)
			if (inc[yy][xx] != fb[yy][xx]) {
				printf("FAIL: FM RADIO %s: drawn whole differs first at x %d y %d\n", what, xx, yy);
				return 1;
			}
	return 0;
}
/* the RDS page the same way: as the changes drew it against drawn whole */
static int rds_whole(const UiRds_t *r, const char *what)
{
	static uint16_t inc[LCD_HEIGHT][LCD_WIDTH];

	memcpy(inc, fb, sizeof fb);
	UI_RdsDraw(r, true);
	for (int yy = UI_BAR_H; yy < LCD_HEIGHT; yy++)
		for (int xx = 0; xx < LCD_WIDTH; xx++)
			if (inc[yy][xx] != fb[yy][xx]) {
				printf("FAIL: RDS page %s: drawn whole differs first at x %d y %d\n", what, xx, yy);
				return 1;
			}
	return 0;
}
int      gAppsChannel;
static uint32_t listening;
void     RADIO_ProbeBegin(void) {}
void     RADIO_ProbeEnd(void) {}
void     RADIO_ProbeListen(uint32_t f) { listening = f; }
uint16_t RADIO_ProbeLevel(void) { return 150; }
static unsigned probe_n;
uint16_t RADIO_ProbeRssi(uint32_t f, uint16_t us)
{
	(void)us;
	if (f >= 14600000u && f < 14700000u) {   /* for the WATERFALL: noise, a steady carrier, two that come and go */
		unsigned t = probe_n++ / 64u, x = (f - 14600000u) / 1250u;
		unsigned n = 60u + (probe_n * 2654435761u >> 28) / 2u;
		if (x == 60u || (x >= 37u && x <= 39u && t % 24u > 13u) || (x >= 70u && x <= 71u && t % 17u < 6u))
			return (uint16_t)(n + (x == 38u ? 56u : x == 37u || x == 39u ? 24u : 44u));
		return (uint16_t)n;
	}
	return f == 16247500u ? 150 : 60;
}
void     RADIO_Beep(uint16_t hz, uint16_t ms) { (void)hz; (void)ms; }
uint16_t RADIO_StepAt(uint8_t i) { (void)i; return 1250; }
uint8_t  RADIO_StepN(void) { return 8; }
Vfo_t    gVfo;
void     SYSTEM_WatchdogClear(void) {}
char *APPS_PutInt(char *b, int v) { return b + sprintf(b, "%d", v); }
char *APPS_FormatMhz(char *b, uint32_t f) { return b + sprintf(b, "%u.%03u", (unsigned)(f / 100000u), (unsigned)(f / 100u % 1000u)); }
static int n_heard = 4;
void APP_TimerSet(uint8_t which, const AppTimer_t *t) { (void)which; (void)t; }
bool APP_Heard(int i, Reception_t *h)
{
	static const Reception_t H[4] = { { 46256250u, 395000u, 4000u, -1, 0, 1 }, { 14652000u, 370000u, 63000u, -1, 1, 1 },
	                                  { 46271250u, 200000u, 12000u, 21, 0, 1 }, { 14694000u, 20000u, 125000u, 998, 1, 1 } };
	if (i < 0 || i >= n_heard)
		return false;
	*h = H[i];
	return true;
}
void APP_HeardClear(void) { n_heard = 0; }
/* HEARD 1.1 names a channel: channel 22 has a name, 999 none */
bool CHANNEL_Load(uint16_t n, Channel_t *ch)
{
	memset(ch, 0, sizeof *ch);
	if (n == 21)
		strcpy(ch->name, "GMRS 15");
	return n < 999;
}

static void dump(const char *path)
{
#ifdef PIC_HOOK
	PIC_HOOK_Shot(path);
#endif
	FILE *f = fopen(path, "wb");
	fprintf(f, "P6\n%d %d\n255\n", LCD_WIDTH, LCD_HEIGHT);
	for (int y = 0; y < LCD_HEIGHT; y++)
		for (int x = 0; x < LCD_WIDTH; x++) {
			uint16_t c = fb[y][x];
			unsigned char px[3] = { (unsigned char)((c >> 11) << 3), (unsigned char)(((c >> 5) & 63) << 2),
			                        (unsigned char)((c & 31) << 3) };
			fwrite(px, 1, 3, f);
		}
	fclose(f);
}

static void side(UiSide_t *s, uint32_t f, const char *label, int tone_kind, const char *tone)
{
	memset(s, 0, sizeof *s);
	s->freq = f;
	strcpy(s->label, label);
	s->tone_kind = (uint8_t)tone_kind;
	strcpy(s->tone, tone);
	s->meter = -1;
	/* both sides' header as app.c fills it: "CH-003 PMR3" and "005 146.550" are a number and the rest, "" a VFO */
	const char *l = label;
	if (!strncmp(l, "CH-", 3))
		l += 3;
	if (isdigit((unsigned char)l[0]) && isdigit((unsigned char)l[1]) && isdigit((unsigned char)l[2]) && (!l[3] || l[3] == ' ')) {
		s->num = (uint16_t)atoi(l);
		strcpy(s->sub, l[3] ? l + 4 : "");
	} else if (!label[0] || !strcmp(label, "VFO"))
		s->num = 0;
	else {
		s->num = UI_NUM_NONE;
		strcpy(s->sub, label);
	}
}

/* WATCH MODE SINGLE VFO: one side on the whole screen. A named channel idle, receiving and transmitting, a VFO
 * frequency, a long name, and a receive-only frequency; each also drawn by changes and checked against a full redraw. */
static int single_scenes(const char *dir)
{
	static UiMain_t s;
	static uint16_t keep[LCD_HEIGHT][LCD_WIDTH];
	char path[512];

	memset(&s, 0, sizeof s);
	side(&s.side[0], 14655000u, "005 146.55", UI_TONE_CTCSS, "100.0");
	strcpy(s.side[0].big, "SIMPLEX");
	s.side[0].head[0] = 0;               /* app.c: the number tag only, the name is large */
	s.side[0].tx_freq = 14655000u;
	strcpy(s.side[0].rx_tone, "100.0");
	strcpy(s.side[0].tx_tone, "100.0");
	s.side[0].step = 1250;
	s.side[0].high_power = true;
	s.side[0].squelch = 3;
	s.side[0].meter = 0;
	s.side[0].noise = -121;
	side(&s.side[1], 44600625u, "CH-003 PMR3", UI_TONE_CTCSS, "88.5");
	s.single = true;
	s.battery = 4;
	strcpy(s.name, "BLUE FOX 42");   /* the radio's name in the top bar */
	strcpy(s.bottom, "      PMR3       -121");   /* app.c: the other side's badge and name, the noise floor where it fits */
	s.bottom_side = 2;
	s.bottom_num = 3;
	s.bottom_color = COLOR_DIM;
	UI_MainDraw(&s, true);
	snprintf(path, sizeof path, "%s/single_names.ppm", dir);
	dump(path);

	s.side[0].state = UI_STATE_RX;
	s.side[0].meter = 5;
	s.side[0].dbm = -79;
	UI_MainDraw(&s, false);
	snprintf(path, sizeof path, "%s/single_rx.ppm", dir);
	dump(path);

	/* SCOPE VIEW: the voice going by under a station heard, then the spectrum while nothing is */
	{
		UiMain_t w = s;
		static const uint8_t talk[UI_SCOPE_N] = { 0, 0, 1, 2, 3, 4, 3, 5, 2, 1, 0, 0, 1, 3, 4, 5, 3, 2, 4, 2, 1, 0, 0, 1, 2, 3, 2, 4, 5, 3, 1, 3, 2, 1, 0, 0, 0, 2, 3, 4, 2, 1 };
		static const uint8_t bars[UI_SCOPE_N] = { 1, 1, 1, 1, 1, 2, 2, 2, 3, 2, 3, 2, 3, 3, 3, 3, 3, 4, 3, 4, 4, 4, 3, 4, 3, 3, 4, 3, 3, 3, 3, 2, 3, 3, 2, 2, 2, 2, 1, 1, 1, 1 };
		static const uint8_t band[UI_SCOPE_N] = { 1, 2, 1, 1, 2, 2, 1, 1, 2, 1, 1, 2, 1, 2, 5, 8, 5, 2, 1, 1, 1, 2, 3, 2, 1, 1, 2, 1, 1, 1, 2, 1, 1, 2, 1, 1, 2, 1, 2, 1, 1, 2 };
		w.scope = UI_SCOPE_WAVE;
		memcpy(w.col, talk, sizeof talk);
		w.col_mark = UI_SCOPE_N;
		UI_MainDraw(&w, true);
		snprintf(path, sizeof path, "%s/scope_wave.ppm", dir);
		dump(path);
		memcpy(w.col, bars, sizeof bars);   /* BARS: the same level jumping in place */
		UI_MainDraw(&w, false);
		snprintf(path, sizeof path, "%s/scope_bars.ppm", dir);
		dump(path);
		w.side[0].state = UI_STATE_IDLE;
		w.side[0].dbm = 0;
		w.side[0].meter = 0;
		w.scope = UI_SCOPE_SPEC;
		memcpy(w.col, band, sizeof band);
		w.col_mark = 15;
		w.pk[8] = 6;                     /* the peak hold: a station there a moment ago, and above the strongest */
		w.pk[9] = 4;
		w.pk[15] = 10;
		w.pk[30] = 3;
		w.pk_freq = 14647500u;            /* the yellow column 15: 6 steps under 146.550 */
		w.pk_dbm = -97;
		UI_MainDraw(&w, false);
		snprintf(path, sizeof path, "%s/scope_spec.ppm", dir);
		dump(path);
		{                                /* scanning: the scan map, the scan at the right edge */
			UiMain_t m = w;
			m.pk_freq = 0;
			static const uint8_t map[UI_SCOPE_N] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 2, 1, 1, 2, 1, 3, 1, 1, 2, 1, 1, 2, 7, 3, 1, 1, 2, 1, 1, 2, 1, 1, 9, 4, 1, 2, 3 };
			m.scope = UI_SCOPE_MAP;
			memcpy(m.col, map, sizeof map);
			m.col_mark = UI_SCOPE_N - 1u;
			m.scan = true;
			UI_MainDraw(&m, true);
			snprintf(path, sizeof path, "%s/scope_scan.ppm", dir);
			dump(path);
			UI_MainDraw(&w, true);
		}
		/* the spectrum with a station marked (the PK row) gives way to the wave, then to the scan map, drawn by
		 * changes: nothing of the PK frequency may stay in the STEP row (a digit stayed between STEP and its value) */
		for (int k = 0; k < 2; k++) {
			UiMain_t t = w;
			t.pk_freq = 0;
			t.scope = k ? UI_SCOPE_MAP : UI_SCOPE_WAVE;
			memcpy(t.col, talk, sizeof talk);
			t.col_mark = k ? UI_SCOPE_N - 1u : UI_SCOPE_N;
			UI_MainDraw(&t, false);
			memcpy(keep, fb, sizeof fb);
			memset(fb, 0xAA, sizeof fb);
			UI_MainDraw(&t, true);
			if (memcmp(keep, fb, sizeof fb)) {
				printf("FAIL: SCOPE VIEW from the spectrum's PK row to the %s drawn by changes differs from a full redraw\n",
				       k ? "scan map" : "wave");
				return 1;
			}
			UI_MainDraw(&w, true);
		}
		w.side[0].big[0] = 0;            /* a repeater, by frequency */
		strcpy(w.side[0].head, "VFO");
		w.side[0].freq = 14667000u;
		w.pk_freq = 0;                   /* no station stands out: the STEP row, with the offset */
		w.side[0].tx_freq = 14607000u;
		UI_MainDraw(&w, true);
		snprintf(path, sizeof path, "%s/scope_spec_rpt.ppm", dir);
		dump(path);
		strcpy(w.side[0].since, "12M");  /* heard 12 minutes ago: the TX frequency still whole */
		w.side[0].tx_freq = 46256250u;
		UI_MainDraw(&w, true);
		snprintf(path, sizeof path, "%s/scope_tx_ago.ppm", dir);
		dump(path);
		w.scan = true;                   /* scanning: the SCAN tag, the trailing zero gone */
		w.side[0].tx_freq = 14607000u;
		UI_MainDraw(&w, true);
		snprintf(path, sizeof path, "%s/scope_tx_scan.ppm", dir);
		dump(path);
		w.scan = false;
		w.side[0].since[0] = 0;
		UI_MainDraw(&s, true);
	}

	s.side[0].state = UI_STATE_TX;
	s.side[0].meter = UI_METER_BARS;
	s.side[0].mic = 1 + 30;
	strcpy(s.bottom, "TX 0:12");
	s.bottom_side = 0;
	s.bottom_color = COLOR_TX;
	UI_MainDraw(&s, false);
	snprintf(path, sizeof path, "%s/single_tx.ppm", dir);
	dump(path);

	side(&s.side[0], 14652000u, "", UI_TONE_NONE, "");
	s.side[0].tx_freq = 14652000u;
	s.side[0].step = 1250;
	s.side[0].squelch = 3;
	s.side[0].meter = 0;
	s.side[0].narrow = true;
	s.side[0].mic = 0;
	s.side[0].noise = -124;
	strcpy(s.bottom, "      PMR3       -124");
	s.bottom_side = 2;
	s.bottom_color = COLOR_DIM;
	UI_MainDraw(&s, false);
	snprintf(path, sizeof path, "%s/single_vfo.ppm", dir);
	dump(path);

	/* a tone heard on a VFO with none set: green, where the receive tone goes */
	{
		UiMain_t h = s;
		h.side[0].state = UI_STATE_RX;
		h.side[0].dbm = h.side[0].dbm_now = -85;
		h.side[0].pk = 70;               /* personal build: the peak hold, -74 dBm (a white segment) */
		h.side[0].rx_tone[0] = h.side[0].tx_tone[0] = h.side[0].tone[0] = 0;
		h.side[0].tone_kind = UI_TONE_NONE;
		strcpy(h.side[0].heard, "100.0");
		UI_MainDraw(&h, true);
		snprintf(path, sizeof path, "%s/single_heard.ppm", dir);
		dump(path);
		h.single = false;
		UI_MainDraw(&h, true);
		snprintf(path, sizeof path, "%s/dual_heard.ppm", dir);
		dump(path);
		UI_MainDraw(&s, true);
	}

	/* 8.33 kHz airband: the channel's name, 118.010 (tuned to 118.00833) */
	{
		UiMain_t a = s;
		side(&a.side[0], 11801000u, "", UI_TONE_NONE, "");
		a.side[0].air833 = true;
		a.side[0].tx_freq = 11801000u;
		a.side[0].am = 1;
		a.side[0].narrow = false;        /* AM: the channel's filter, wide unless set narrow (app.c side_view) */
		a.side[0].rx_only = true;
		a.side[0].step = 833;
		UI_MainDraw(&a, true);
		snprintf(path, sizeof path, "%s/single_air833.ppm", dir);
		dump(path);
		a.single = false;
		UI_MainDraw(&a, true);
		snprintf(path, sizeof path, "%s/dual_air833.ppm", dir);
		dump(path);
		UI_MainDraw(&s, true);
	}

	side(&s.side[0], 44200000u, "012 442.00", UI_TONE_DCS, "D023N");
	strcpy(s.side[0].big, "CITY RPTR 70");
	strcpy(s.side[0].head, "REPEATER");  /* the zone, after the number tag */
	s.side[0].tx_freq = 44700000u;
	strcpy(s.side[0].rx_tone, "D023N");
	strcpy(s.side[0].tx_tone, "D023N");
	s.side[0].step = 625;
	s.side[0].shift = 1;
	s.side[0].high_power = true;
	s.side[0].scan_skip = true;
	s.side[0].ptt_id = true;
	s.side[0].noise = -118;
	s.side[0].squelch = 5;
	s.side[0].meter = 0;
	strcpy(s.side[0].since, "5M");
	s.dual_watch = false;
	UI_MainDraw(&s, false);
	snprintf(path, sizeof path, "%s/single_long.ppm", dir);
	dump(path);

	side(&s.side[0], 16255000u, "", UI_TONE_NONE, "");
	s.side[0].tx_freq = 16255000u;
	s.side[0].step = 2500;
	s.side[0].rx_only = true;
	s.side[0].narrow = true;
	s.side[0].squelch = 2;
	s.side[0].meter = 0;
	UI_MainDraw(&s, false);
	snprintf(path, sizeof path, "%s/single_rxonly.ppm", dir);
	dump(path);

	side(&s.side[0], 44600625u, "", UI_TONE_CTCSS, "88.5/D023N");
	s.side[0].tx_freq = 44600625u;
	strcpy(s.side[0].rx_tone, "88.5");
	strcpy(s.side[0].tx_tone, "D023N");
	s.side[0].step = 625;
	s.side[0].narrow = true;
	s.side[0].squelch = 4;
	s.side[0].state = UI_STATE_RX;
	s.side[0].meter = 7;
	s.side[0].dbm = -64;   /* S9+20: green, yellow and red segments */
	strcpy(s.bottom, "RX 0:42  S9+20 -64DBM");
	s.bottom_side = 0;  /* app.c bottom_signal: the time, the signal apart in its color */
	s.bottom_color = COLOR_RX;
	s.bottom_split = 9; s.bottom_color2 = COLOR_TX;
	UI_MainDraw(&s, false);
	snprintf(path, sizeof path, "%s/single_vfo_rx.ppm", dir);
	dump(path);
	s.bottom_split = 0;
	strcpy(s.bottom, "      PMR3");
	s.bottom_side = 2;
	s.bottom_color = COLOR_DIM;

	strcpy(s.entry, "145.5--  ");
	s.side[0].state = UI_STATE_IDLE;
	s.side[0].dbm = 0;
	s.side[0].meter = 0;
	UI_MainDraw(&s, false);
	snprintf(path, sizeof path, "%s/single_entry.ppm", dir);
	dump(path);
	s.entry[0] = 0;
	UI_MainDraw(&s, false);

	memcpy(keep, fb, sizeof fb);
	memset(fb, 0xAA, sizeof fb);
	UI_MainDraw(&s, true);
	if (memcmp(keep, fb, sizeof fb)) {
		printf("FAIL: single VFO drawn by changes differs from a full redraw\n");
		return 1;
	}
	return 0;
}

/* Personal build: SINGLE VFO's large view (UiMain_t.simple). Each scene is drawn by changes from the one before, saved,
 * and checked against a full redraw. */
static int simple_shot(const UiMain_t *s, const char *dir, const char *name)
{
	static uint16_t keep[LCD_HEIGHT][LCD_WIDTH];
	char path[512];

	UI_MainDraw(s, false);
	snprintf(path, sizeof path, "%s/%s.ppm", dir, name);
	dump(path);
	memcpy(keep, fb, sizeof fb);
	memset(fb, 0xAA, sizeof fb);
	UI_MainDraw(s, true);
	if (memcmp(keep, fb, sizeof fb)) {
		int x0 = LCD_WIDTH, x1 = -1, y0 = LCD_HEIGHT, y1 = -1;
		for (int y = 0; y < LCD_HEIGHT; y++)
			for (int x = 0; x < LCD_WIDTH; x++)
				if (keep[y][x] != fb[y][x]) {
					x0 = x < x0 ? x : x0; x1 = x > x1 ? x : x1; y0 = y < y0 ? y : y0; y1 = y > y1 ? y : y1;
				}
		printf("FAIL: large SINGLE VFO %s drawn by changes differs from a full redraw (x %d-%d, y %d-%d)\n", name, x0, x1,
		       y0, y1);
		return 1;
	}
	return 0;
}

static int simple_scenes(const char *dir)
{
	static UiMain_t s;
	int bad = 0;

	memset(&s, 0, sizeof s);
	side(&s.side[0], 14655000u, "005 146.55", UI_TONE_CTCSS, "100.0");
	strcpy(s.side[0].big, "SIMPLEX");
	s.side[0].tx_freq = 14655000u;
	strcpy(s.side[0].rx_tone, "100.0");
	strcpy(s.side[0].tx_tone, "100.0");
	s.side[0].step = 1250;
	s.side[0].squelch = 3;
	s.side[0].high_power = true;
	s.side[0].noise = -121;
	s.side[0].meter = 0;
	side(&s.side[1], 44600625u, "CH-003 PMR3", UI_TONE_CTCSS, "88.5");
	s.single = s.simple = true;
	s.battery = 4;
	strcpy(s.name, "BLUE FOX 42");
	strcpy(s.bottom, "      PMR3       -121");   /* app.c: the other side, the noise floor */
	s.bottom_side = 2;
	s.bottom_num = 3;
	s.bottom_color = COLOR_DIM;
	UI_MainDraw(&s, true);
	bad |= simple_shot(&s, dir, "big_idle");

	s.side[0].state = UI_STATE_RX;
	s.side[0].meter = 5;
	s.side[0].dbm = s.side[0].dbm_now = -79;
	s.side[0].pk = 70;
	strcpy(s.bottom, "RX 0:42  S9+10 -79DBM");
	s.bottom_side = 0;
	s.bottom_color = COLOR_RX;
	s.bottom_split = 9;
	s.bottom_color2 = COLOR_WARN;
	bad |= simple_shot(&s, dir, "big_rx");
	s.bottom_split = 0;
	strcpy(s.bottom, "TX 0:12");
	s.bottom_color = COLOR_TX;

	s.side[0].state = UI_STATE_TX;
	s.side[0].dbm = s.side[0].dbm_now = 0;
	s.side[0].pk = 0;
	s.side[0].mic = 1 + 30;
	bad |= simple_shot(&s, dir, "big_tx");

	s.side[0].state = UI_STATE_IDLE;
	s.side[0].mic = 0;
	s.side[0].meter = 0;
	strcpy(s.bottom, "RX RELOCKED");   /* 11 characters: the small font */
	s.bottom_color = COLOR_WARN;
	bad |= simple_shot(&s, dir, "big_note_long");
	strcpy(s.bottom, "VOX ON");
	bad |= simple_shot(&s, dir, "big_note");
	s.bottom[0] = 0;

	side(&s.side[0], 44200000u, "012 442.00", UI_TONE_DCS, "D023N");
	strcpy(s.side[0].big, "CITY RPTR 70");
	strcpy(s.side[0].head, "REPEATER");
	s.side[0].tx_freq = 44700000u;
	strcpy(s.side[0].rx_tone, "D023N");
	strcpy(s.side[0].tx_tone, "D023N");
	s.side[0].shift = 1;
	s.side[0].step = 625;
	s.side[0].squelch = 5;
	strcpy(s.bottom, "      PMR3       -118");
	s.bottom_side = 2;
	s.bottom_color = COLOR_DIM;
	s.side[0].noise = -118;
	s.side[0].meter = 0;
	bad |= simple_shot(&s, dir, "big_long");

	side(&s.side[0], 14652000u, "", UI_TONE_NONE, "");
	s.side[0].tx_freq = 14652000u;
	s.side[0].step = 1250;
	s.side[0].squelch = 3;
	s.side[0].narrow = true;
	s.side[0].noise = -124;
	s.side[0].meter = 0;
	bad |= simple_shot(&s, dir, "big_vfo");

	side(&s.side[0], 44600625u, "", UI_TONE_NONE, "");
	s.side[0].tx_freq = 44600625u;
	s.side[0].step = 625;
	s.side[0].squelch = 4;
	s.side[0].state = UI_STATE_RX;
	s.side[0].meter = 7;
	s.side[0].dbm = s.side[0].dbm_now = -64;
	bad |= simple_shot(&s, dir, "big_vfo_rx");

	s.side[0].state = UI_STATE_IDLE;
	s.side[0].dbm = s.side[0].dbm_now = 0;
	s.side[0].meter = 0;
	strcpy(s.entry, "145.5--  ");
	bad |= simple_shot(&s, dir, "big_entry");
	s.entry[0] = 0;

	s.scan = true;
	bad |= simple_shot(&s, dir, "big_scan");
	s.scan = false;

	s.simple = false;                    /* to the other one-side view and back */
	UI_MainDraw(&s, false);
	s.simple = true;
	bad |= simple_shot(&s, dir, "big_back");
	return bad;
}

/* Personal build (2026-12-20): the one-side signal bar's label, and the bar empty while nothing is received. Each
 * view (SINGLE VFO's rows, its large view, SCOPE VIEW, and DUAL WATCH, which has no label) idle, receiving, with
 * MONITOR held on an empty channel, sending with the microphone's meter and without it, and on broadcast FM; each
 * drawn by changes from the one before and checked against a full redraw. label_<view>_<state>. */
static int label_scenes(const char *dir)
{
	static const char *const VIEW[] = { "single", "big", "scope", "dual" };
	static const uint8_t band[UI_SCOPE_N] = { 1, 2, 1, 1, 2, 2, 1, 1, 2, 1, 1, 2, 1, 2, 5, 8, 5, 2, 1, 1, 1, 2, 3, 2, 1, 1, 2, 1, 1, 1, 2, 1, 1, 2, 1, 1, 2, 1, 2, 1, 1, 2 };
	static const uint8_t talk[UI_SCOPE_N] = { 0, 0, 1, 2, 3, 4, 3, 5, 2, 1, 0, 0, 1, 3, 4, 5, 3, 2, 4, 2, 1, 0, 0, 1, 2, 3, 2, 4, 5, 3, 1, 3, 2, 1, 0, 0, 0, 2, 3, 4, 2, 1 };
	static uint16_t keep[LCD_HEIGHT][LCD_WIDTH];
	char path[512];

	for (int view = 0; view < 4; view++) {
		UiMain_t s;
		UiSide_t *u = &s.side[0];

		memset(&s, 0, sizeof s);
		side(u, 14655000u, "005 146.55", UI_TONE_CTCSS, "100.0");
		strcpy(u->big, "SIMPLEX");
		u->num = 5;
		u->head[0] = 0;
		u->tx_freq = 14655000u;
		strcpy(u->rx_tone, "100.0");
		strcpy(u->tx_tone, "100.0");
		u->step = 1250;
		u->high_power = true;
		u->squelch = 3;
		side(&s.side[1], 44600625u, "CH-003 PMR3", UI_TONE_CTCSS, "88.5");
		s.side[1].num = 3;
		s.single = view < 3;
		s.simple = view == 1;
		s.battery = 4;
		strcpy(s.name, "BLUE FOX 42");
		UI_MainDraw(&s, true);
		for (int st = 0; st < 6; st++) {
			static const char *const ST[] = { "idle", "rx", "monitor", "tx_mic", "tx", "fm" };
			u->state = UI_STATE_IDLE;
			u->meter = 0;
			u->dbm = u->dbm_now = 0;
			u->pk = u->mic = u->fm_level = 0;
			u->fm_on = u->wfm = false;
			u->noise = -121;
			u->freq = 14655000u;
			strcpy(u->big, "SIMPLEX");
			s.bottom_split = 0;
			s.bottom_side = s.single ? 2 : 0;
			s.bottom_num = 3;
			s.bottom_color = COLOR_DIM;
			strcpy(s.bottom, s.single ? "      PMR3       -121" : "");
			s.scope = view == 2 ? UI_SCOPE_SPEC : UI_SCOPE_NONE;
			memcpy(s.col, band, sizeof band);
			s.col_mark = 15;
			switch (st) {
			case 1:                      /* a station, S9+10 */
				u->state = UI_STATE_RX;
				u->meter = 5;
				u->dbm = u->dbm_now = -79;
				u->pk = 70;
				strcpy(s.bottom, s.single ? "RX 0:42  S9+10 -79DBM" : "A 0:42   S9+10 -79DBM");
				s.bottom_side = 0;
				s.bottom_color = COLOR_RX;
				s.bottom_split = 9;
				s.bottom_color2 = COLOR_WARN;
				break;
			case 2:                      /* MONITOR held, nothing there: the noise */
				u->state = UI_STATE_RX;
				u->meter = 1;
				u->dbm = u->dbm_now = -121;
				u->pk = 13;
				strcpy(s.bottom, "MONITOR  S4 -121DBM");
				s.bottom_side = 0;
				s.bottom_color = COLOR_RX;
				break;
			case 3:
			case 4:                      /* sending: MIC METER on, then off */
				u->state = UI_STATE_TX;
				u->meter = UI_METER_BARS;
				u->mic = st == 3 ? 1 + 30 : 0;
				strcpy(s.bottom, "TX 0:12");
				s.bottom_side = 0;
				s.bottom_color = COLOR_TX;
				break;
			case 5:                      /* broadcast FM playing */
				u->state = UI_STATE_RX;
				u->wfm = u->fm_on = true;
				u->freq = 10110000u;
				strcpy(u->big, "WOPN-FM");
				u->meter = 5;
				u->fm_level = 44;
				u->pk = 85;
				strcpy(s.bottom, "               FM -41");
				s.bottom_side = 0;
				s.bottom_color = COLOR_INFO;
				break;
			default:
				break;
			}
			if (view == 2 && st && st < 5) {   /* SCOPE VIEW: the voice while a signal is heard or sent */
				s.scope = UI_SCOPE_WAVE;
				memcpy(s.col, talk, sizeof talk);
				s.col_mark = UI_SCOPE_N;
			}
			UI_MainDraw(&s, false);
			snprintf(path, sizeof path, "%s/label_%s_%s.ppm", dir, VIEW[view], ST[st]);
			dump(path);
			memcpy(keep, fb, sizeof fb);
			memset(fb, 0xAA, sizeof fb);
			UI_MainDraw(&s, true);
			if (memcmp(keep, fb, sizeof fb)) {
				printf("FAIL: the bar's label, %s %s: drawn by changes differs from a full redraw\n", VIEW[view], ST[st]);
				return 1;
			}
			if (s.single) {
				/* the label's letters are in x 2-25, the bar starts at x 29: the columns between are the background;
				 * idle, no segment of the bar is lit (only the unlit track's color and the background in its rows) */
				int y0 = s.simple ? 79 : 58, h = s.simple ? 9 : 7;
				for (int y = y0; y < y0 + h; y++) {
					for (int x = 26; x < 29; x++)
						if (fb[y][x] != COLOR_BG) {
							printf("FAIL: %s %s: the gap between the label and the bar is not clear at x %d y %d\n", VIEW[view], ST[st], x, y);
							return 1;
						}
					for (int x = 29; st == 0 && x < LCD_WIDTH; x++)
						if (fb[y][x] != COLOR_BG && fb[y][x] != COLOR_FAINT) {
							printf("FAIL: %s idle: the bar has a lit segment at x %d y %d\n", VIEW[view], x, y);
							return 1;
						}
				}
			}
		}
	}
	return 0;
}

/* Both sides: B heard while A is selected (its bar and S reading, the signal on the bottom line), A sending (a red bar),
 * ID and SKIP tags, a 10-character name large, the selected side's tint moved by A/B; the 10-character name then a frequency, drawn by changes and checked
 * against a full redraw. */
static int dual_scenes(const char *dir)
{
	static UiMain_t s;
	static uint16_t keep[LCD_HEIGHT][LCD_WIDTH];
	char path[512];

	memset(&s, 0, sizeof s);
	side(&s.side[0], 14652000u, "", UI_TONE_NONE, "");
	s.side[0].high_power = true;
	s.side[0].squelch = 3;
	s.side[0].meter = 0;
	side(&s.side[1], 44200000u, "012 RPT", UI_TONE_DCS, "D023N");
	strcpy(s.side[1].big, "REPEATER70");
	s.side[1].shift = 1;
	s.side[1].ptt_id = true;
	s.side[1].scan_skip = true;
	s.side[1].squelch = 5;
	s.side[1].meter = 0;
	s.battery = 4;
	strcpy(s.name, "BLUE FOX 42");   /* the radio's name in the top bar */
	UI_MainDraw(&s, true);
	snprintf(path, sizeof path, "%s/dual_tags.ppm", dir);
	dump(path);

	s.side[1].state = UI_STATE_RX;
	s.side[1].meter = 6;               /* -79 dBm: 3 green bars, 2 yellow and a red one */
	s.side[1].dbm = -79;
	strcpy(s.bottom, "  0:42   S9+10 -79DBM");  /* app.c bottom_signal: the side's badge and time, the signal apart in its color */
	s.bottom_side = 2;
	s.bottom_num = UI_NUM_NONE;
	s.bottom_color = COLOR_RX;
	s.bottom_split = 9; s.bottom_color2 = COLOR_WARN;
	UI_MainDraw(&s, false);
	snprintf(path, sizeof path, "%s/dual_rx_b.ppm", dir);
	dump(path);
	/* DTMF heard beside the time (app.c): the time in green, the digits in yellow at the right */
	strcpy(s.bottom, "  0:42   DTMF 123*#");
	s.bottom_split = 9; s.bottom_color2 = COLOR_WARN;
	UI_MainDraw(&s, false);
	{
		uint16_t want[LCD_HEIGHT][LCD_WIDTH];
		memcpy(want, fb, sizeof fb);
		UI_MainDraw(&s, true);
		if (memcmp(want, fb, sizeof fb)) {
			printf("FAIL: the bottom line in two colors drawn by changes differs from a full redraw\n");
			return 1;
		}
	}
	snprintf(path, sizeof path, "%s/dual_dtmf_rx.ppm", dir);
	dump(path);
	s.bottom_split = 0;

	s.side[1].state = UI_STATE_IDLE;
	s.side[1].meter = 0;
	s.side[1].dbm = 0;
	s.side[0].state = UI_STATE_TX;
	s.side[0].meter = UI_METER_BARS;
	s.side[0].ptt_id = true;
	strcpy(s.bottom, "TX 0:04");
	s.bottom_side = 0;
	s.bottom_color = COLOR_TX;
	UI_MainDraw(&s, false);
	snprintf(path, sizeof path, "%s/dual_tx_a.ppm", dir);
	dump(path);

	/* back to idle, B's name to a frequency and back: what the wider name leaves must go */
	s.side[0].state = UI_STATE_IDLE;
	s.side[0].meter = 0;
	s.bottom[0] = 0;
	s.side[1].big[0] = 0;
	UI_MainDraw(&s, false);
	strcpy(s.side[1].big, "REPEATER70");
	UI_MainDraw(&s, false);
	s.side[1].big[0] = 0;
	UI_MainDraw(&s, false);
	/* channels stepped through on the selected side: each kind of big line after a 10-character name (which reaches
	 * further left and right than the others) must leave nothing of it, checked against a full redraw each time */
	{
		static const char *const STEP[] = { "REPEATER70", "FAMILY CH 1", "REPEATER70", "", "REPEATER70", "SIMPLEX",
		                                    "REPEATER70", "LONG NAME 12", "REPEATER70" };
		static uint16_t mine[LCD_HEIGHT][LCD_WIDTH];
		s.active = 1;
		UI_MainDraw(&s, true);
		for (unsigned k = 0; k < sizeof STEP / sizeof STEP[0]; k++) {
			strcpy(s.side[1].big, STEP[k]);
			s.side[1].num = (uint16_t)(20 + k);
			UI_MainDraw(&s, false);
			memcpy(mine, fb, sizeof fb);
			UI_MainDraw(&s, true);
			if (memcmp(mine, fb, sizeof fb)) {
				printf("FAIL: stepping to \"%s\" after \"%s\" leaves pixels a full redraw does not have\n", STEP[k],
				       k ? STEP[k - 1] : "");
				return 1;
			}
		}
		/* typing a frequency after a 10-character name */
		strcpy(s.side[1].big, "REPEATER70");
		UI_MainDraw(&s, false);
		strcpy(s.entry, "145.5--  ");
		UI_MainDraw(&s, false);
		memcpy(mine, fb, sizeof fb);
		UI_MainDraw(&s, true);
		if (memcmp(mine, fb, sizeof fb)) {
			printf("FAIL: typing after a 10-character name leaves pixels a full redraw does not have\n");
			return 1;
		}
		s.entry[0] = 0;
		s.side[1].big[0] = 0;
		s.side[1].num = 12;
		s.active = 0;
		UI_MainDraw(&s, true);
	}
	s.active = 1;                        /* A/B: the tint moves to B, and A is plain again */
	UI_MainDraw(&s, false);
	snprintf(path, sizeof path, "%s/dual_b_selected.ppm", dir);
	dump(path);
	memcpy(keep, fb, sizeof fb);
	memset(fb, 0xAA, sizeof fb);
	UI_MainDraw(&s, true);
	if (memcmp(keep, fb, sizeof fb)) {
		printf("FAIL: both sides drawn by changes differ from a full redraw (bar, tags or a 10-character name)\n");
		return 1;
	}
	/* what the main screen sends to the panel, in pixels (16 bits each over SPI): nothing changed, A/B, the next
	 * channel, and the same on one side */
	{
		unsigned idle, ab, step, ab1, step1;
		UI_MainDraw(&s, true);
		drawn = 0; UI_MainDraw(&s, false); idle = drawn;
		s.active ^= 1u; drawn = 0; UI_MainDraw(&s, false); ab = drawn;
		s.active ^= 1u; UI_MainDraw(&s, false);
		strcpy(s.side[s.active].big, "SIMPLEX"); s.side[s.active].num = 5;
		drawn = 0; UI_MainDraw(&s, false); step = drawn;
		s.single = true; UI_MainDraw(&s, false);
		s.active ^= 1u; drawn = 0; UI_MainDraw(&s, false); ab1 = drawn;
		strcpy(s.side[s.active].big, "REPEATER70"); s.side[s.active].num = 6;
		drawn = 0; UI_MainDraw(&s, false); step1 = drawn;
		printf("main redraw in pixels: nothing %u; two sides: A/B %u, next channel %u; one side: A/B %u, next channel %u\n",
		       idle, ab, step, ab1, step1);
		s.single = false;
		s.side[0].big[0] = s.side[1].big[0] = 0;
		UI_MainDraw(&s, true);
	}
	return 0;
}

/* The signal bar paints only the segments whose color changed, and the big line of a typed entry only when the entry
 * changes (2026-12-20). So a walk of made-up levels, states and typed digits through each layout (two sides, one
 * side's rows, SCOPE VIEW, the large SINGLE VFO), each step drawn by changes and checked against a full redraw. */
static int bar_walk(void)
{
	static const char *const LAY[] = { "two sides", "one side", "SCOPE VIEW", "large SINGLE VFO" };
	static uint16_t keep[LCD_HEIGHT][LCD_WIDTH];
	uint32_t rng = 20261220u;

	for (int lay = 0; lay < 4; lay++) {
		UiMain_t v;
		memset(&v, 0, sizeof v);
		side(&v.side[0], 14652000u, "", UI_TONE_NONE, "");
		side(&v.side[1], 44600625u, "CH-003 PMR3", UI_TONE_CTCSS, "88.5");
		v.side[0].squelch = 3;
		v.battery = 3;
		v.bottom_color = COLOR_DIM;
		v.single = lay > 0;
		v.scope = lay == 2 ? UI_SCOPE_WAVE : UI_SCOPE_NONE;
		v.simple = lay == 3;
		UI_MainDraw(&v, true);
		for (int step = 0; step < 3000; step++) {
#define RND(n) (((rng = rng * 1103515245u + 12345u) >> 16) % (unsigned)(n))
			UiSide_t *u = &v.side[RND(8) ? v.active : v.active ^ 1u];
			switch (RND(12)) {
			case 0: u->state = (uint8_t)RND(3); break;
			case 1: u->dbm = RND(4) ? (int16_t)(-135 + (int)(RND(95))) : 0; break;
			case 2: case 3: case 4: u->dbm_now = RND(6) ? (int16_t)(-135 + (int)(RND(95))) : 0; break;
			case 5: u->pk = (uint8_t)RND(101); break;
			case 6: u->mic = RND(3) ? (uint8_t)RND(UI_MIC_FULL + 2) : 0; break;
			case 7: u->meter = (int8_t)((int)(RND(UI_METER_BARS + 2)) - 1); break;
			case 8: u->fm_level = RND(3) ? 0 : (uint8_t)RND(61); break;
			case 9: u->fm_on = !RND(3); break;   /* the bar's label: FM */
			case 10:
				if (RND(3)) {
					unsigned d = RND(100);
					snprintf(v.entry, sizeof v.entry, "14%u.%u--  ", d / 10u, d % 10u);
				} else
					v.entry[0] = 0;
				break;
			default:
				if (!RND(6))
					v.active ^= 1u;
				else if (RND(2))
					strcpy(u->big, RND(2) ? "REPEATER 7" : "");
				else
					u->freq = 14400000u + 1250u * (RND(300));
				break;
			}
#undef RND
			UI_MainDraw(&v, false);
			if (step % 7 == 3)
				UI_MainDraw(&v, false);      /* and the same again: nothing more to paint */
			memcpy(keep, fb, sizeof fb);
			memset(fb, 0xAA, sizeof fb);
			UI_MainDraw(&v, true);
			if (memcmp(keep, fb, sizeof fb)) {
				for (int y = 0; y < LCD_HEIGHT; y++)
					for (int x = 0; x < LCD_WIDTH; x++)
						if (keep[y][x] != fb[y][x]) {
							printf("FAIL: %s, step %d of the bar walk: drawn by changes differs from a full redraw first at x %d y %d\n",
							       LAY[lay], step, x, y);
							return 1;
						}
			}
		}
	}
	return 0;
}

int main(int argc, char **argv)
{
	gUiStatus.battery = 3;                   /* the apps' bars: battery icon, F on in the FM radio */
	const char *dir = argc > 1 ? argv[1] : ".";
	char path[512];
	UiMain_t v;

	memset(&v, 0, sizeof v);
	side(&v.side[0], 14652000u, "", UI_TONE_NONE, "");
	side(&v.side[1], 44600625u, "CH-003 PMR3", UI_TONE_CTCSS, "88.5");
	v.side[0].high_power = true;
	v.side[1].narrow = true;
	v.side[0].meter = 1;
	v.side[0].squelch = 3; v.side[1].squelch = 5; v.battery = 3;
	strcpy(v.name, "BLUE FOX 42");
	v.bottom[0] = 0;
	v.bottom_color = COLOR_DIM;
	UI_MainDraw(&v, true);
	snprintf(path, sizeof path, "%s/main_idle.ppm", dir);
	dump(path);
	{
		/* channel mode with names (DISPLAY: NAME), as app.c side_view fills it: the name large, number and frequency small */
		UiMain_t n;

		memset(&n, 0, sizeof n);
		strcpy(n.name, "BLUE FOX 42");
		side(&n.side[0], 14655000u, "005 146.550", UI_TONE_NONE, "");
		strcpy(n.side[0].big, "SIMPLEX");
		n.side[0].high_power = true;
		n.side[0].meter = 1;
		side(&n.side[1], 44200000u, "012 442.000", UI_TONE_CTCSS, "100.0");
		strcpy(n.side[1].big, "RPT 70CM");
		n.side[1].shift = 1;
		n.side[1].high_power = true;
		n.side[0].squelch = 3; n.side[1].squelch = 9; n.battery = 4;
		n.bottom_color = COLOR_DIM;
		UI_MainDraw(&n, true);
		snprintf(path, sizeof path, "%s/main_names.ppm", dir);
		dump(path);
		/* receiving on a named channel, the other side a long name cut to 10 characters */
		n.side[0].state = UI_STATE_RX;
		n.side[0].meter = 5;
		side(&n.side[1], 46256250u, "001 462.5625", UI_TONE_NONE, "");
		strcpy(n.side[1].big, "FAMILY CH 1");
		n.side[1].narrow = true;
		n.dual_watch = true;
		n.side[0].rx_only = true;            /* a red TX in the tags, for the power letter */
		n.side[1].tone_kind = UI_TONE_CTCSS;
		n.side[1].shift = -1;
		strcpy(n.side[1].tone, "254.1/D023N");   /* a long pair: the squelch is only its digit */
		n.side[1].squelch = 4;
		UI_MainDraw(&n, true);
		snprintf(path, sizeof path, "%s/main_names_rx.ppm", dir);
		dump(path);
		/* receive only on a frequency: the big line as any other, a red TX in the tags */
		side(&n.side[0], 44600625u, "VFO", UI_TONE_NONE, "");
		n.side[0].rx_only = true;
		UI_MainDraw(&n, false);
		snprintf(path, sizeof path, "%s/main_rxonly.ppm", dir);
		dump(path);
	}
	for (v.fkey = UI_F_NEWS; v.fkey <= UI_F_BT_WAITS; v.fkey++) {   /* the place on the left of the bar */
		UI_MainDraw(&v, false);
		snprintf(path, sizeof path, "%s/bar_%d.ppm", dir, v.fkey);
		dump(path);
	}
	v.fkey = UI_F_NONE;

	/* receiving on A, dual watch and lamp on, then B in channel mode with DCS and a shift */
	v.side[0].state = UI_STATE_RX;
	v.side[0].meter = 6;
	v.dual_watch = v.lamp = v.locked = v.scan = v.warning = true;
	v.fkey = UI_F_KEY;
	strcpy(v.battery_text, "100%");               /* MENU -> BATTERY: PERCENT; every status icon on */
	side(&v.side[1], 43950000u, "012 439.500", UI_TONE_DCS, "D023N");
	v.side[1].shift = -1;
	strcpy(v.side[1].big, "CITY RPTR 70");   /* too long for large: two small lines */
	strcpy(v.bottom, "DTMF 123*#");
	v.bottom_color = COLOR_WARN;
	UI_MainDraw(&v, false);
	snprintf(path, sizeof path, "%s/main_rx.ppm", dir);
	dump(path);

	/* transmitting: the microphone's level in the side's signal bar, empty, two thirds (into yellow) and full */
	{
		UiMain_t t = v;
		static const uint8_t lit[3] = { 0, 32, UI_MIC_FULL };

		t.side[0].state = UI_STATE_TX;
		t.side[0].meter = 4;
		strcpy(t.bottom, "TX 0:42");
		t.bottom_color = COLOR_TX;
		for (int i = 0; i < 3; i++) {
			t.side[0].mic = (uint8_t)(1 + lit[i]);
			UI_MainDraw(&t, i == 0);
			snprintf(path, sizeof path, "%s/main_tx_mic%d.ppm", dir, i);
			dump(path);
		}
		t.side[0].mic = 0;
		t.side[0].state = UI_STATE_IDLE;
		UI_MainDraw(&t, false);   /* the meter goes when the transmission ends */
		snprintf(path, sizeof path, "%s/main_tx_mic_off.ppm", dir);
		dump(path);
		UI_MainDraw(&v, true);
	}

	/* B active, typing a frequency, scanning, low battery, airband AM on A */
	side(&v.side[0], 11850000u, "", UI_TONE_NONE, "");
	v.side[0].am = true;                 /* wide: AM takes the channel's filter (app.c side_view) */
	v.side[0].narrow = false;
	v.active = 1;
	strcpy(v.entry, "145.5--  ");
	v.scan = true;
	v.battery = 1;
	v.battery_low = true;
	v.warning = true;
	strcpy(v.bottom, "CHANNEL SAVED");
	v.bottom_color = COLOR_ACCENT;
	UI_MainDraw(&v, false);
	snprintf(path, sizeof path, "%s/main_entry.ppm", dir);
	dump(path);
	/* the scan stopped on a signal: its icon green (lavender while it scans) */
	{
		UiMain_t w = v;
		w.entry[0] = 0;
		w.scan_hold = true;
		w.warning = w.battery_low = false;
		w.battery = 3;
		w.side[1].state = UI_STATE_RX;
		w.side[1].meter = 5;
		w.side[1].dbm = -85;
		strcpy(w.bottom, "B 0:03 S9 -85");
		w.bottom_color = COLOR_RX;
		UI_MainDraw(&w, false);
		snprintf(path, sizeof path, "%s/main_scan_found.ppm", dir);
		dump(path);
		UI_MainDraw(&v, true);
	}

	/* broadcast FM in the VFO (release 1.0.0): A on WFM at 101.1 MHz with its RDS name (a made-up station), playing */
	{
		UiMain_t w = v;
		side(&w.side[0], 10110000u, "WOPN-FM", UI_TONE_NONE, "");
		w.side[0].wfm = true;
		w.side[0].state = UI_STATE_RX;
		w.side[0].meter = 5;
		w.side[0].fm_level = 44;         /* app.c: the FM receiver's level, 0-60 */
		w.side[0].pk = 85;               /* personal build: the peak hold */
		w.active = 0;
		w.entry[0] = 0;
		w.scan = w.battery_low = w.warning = false;
		w.battery = 3;
		w.bottom[0] = 0;
		UI_MainDraw(&w, true);
		snprintf(path, sizeof path, "%s/main_wfm.ppm", dir);
		dump(path);
		/* the same on one side: the wide bar in one color (no S scale) */
		w.single = true;
		UI_MainDraw(&w, true);
		snprintf(path, sizeof path, "%s/single_wfm.ppm", dir);
		dump(path);
		w.single = false;
		/* the time since the last reception on both sides, a countdown in the battery's place; by changes as whole */
		w = v;
		side(&w.side[0], 14652000u, "", UI_TONE_NONE, "");
		side(&w.side[1], 46256250u, "CH-003 OPEN", UI_TONE_CTCSS, "100.0");
		w.side[0].high_power = w.side[1].high_power = true;
		w.side[0].meter = 0;
		w.side[1].shift = 1;
		w.active = 0;
		w.entry[0] = 0;
		w.battery_low = false;
		UI_MainDraw(&w, false);
		strcpy(w.side[0].since, "42S");
		w.side[0].since_new = true;
		strcpy(w.side[1].since, "5M");
		strcpy(w.battery_text, "09:58");
		w.timer = COLOR_WARN;
		w.bottom[0] = 0;
		UI_MainDraw(&w, false);
		snprintf(path, sizeof path, "%s/main_since.ppm", dir);
		dump(path);
		{
			static uint16_t keep[LCD_HEIGHT][LCD_WIDTH];
			UiMain_t x = w;
			x.side[0].state = UI_STATE_RX;   /* heard again, then quiet with the time again */
			x.side[0].meter = 5;
			x.side[0].since[0] = 0;
			UI_MainDraw(&x, false);
			UI_MainDraw(&w, false);
			memcpy(keep, fb, sizeof fb);
			UI_MainDraw(&w, true);
			if (memcmp(keep, fb, sizeof fb)) {
				printf("FAIL: the time since a reception left something behind\n");
				return 1;
			}
		}
		UI_MainDraw(&v, true);           /* back to the scene the next checks expect */
	}

	/* the same scene drawn from scratch must look the same as the one drawn by changes */
	{
		static uint16_t keep[LCD_HEIGHT][LCD_WIDTH];
		memcpy(keep, fb, sizeof fb);
		memset(fb, 0xAA, sizeof fb);
		UI_MainDraw(&v, true);
		if (memcmp(keep, fb, sizeof fb)) {
			printf("FAIL: drawing only the changes left a different screen than a full redraw\n");
			return 1;
		}
	}
	/* the menu (src/ui/screen_menu.c): the first page (sections with their number ranges, ABOUT last), a section,
	 * a channel name being edited, and SYSTEM with the hidden items after a start with = held. Names and numbers
	 * as the app has them (ENABLE_KEYTEST on). */
	{
		static const char *const PAGE[] = { "CHANNEL", "SCAN", "TRANSMIT", "APPS", "BLUETOOTH", "SYSTEM", "ABOUT" };
		static const char *const PAGE_R[] = { "1-14", "15-21", "22-32", "33-40", "41-45", "46-59", "1.0.18" };
		static const char *const CH[] = { "TX TONE", "SHIFT", "OFFSET", "TX POWER", "BANDWIDTH", "MODULATION", "STEP",
		                                  "SQUELCH", "BUSY LOCK" };
		static const char *const SYS[] = { "AUTO LOCK", "LOCK PTT", "MENU EXIT", "BUTTON MAP", "TASK MANAGER", "SLEEP NOW",
		                                   "KEY TEST", "REGION", "TX LOCK" };
		UiMenuSys_t m;
		memset(&m, 0, sizeof m);
		m.title = "MENU";
		m.list = true;
		m.count = 7;
		m.sel = 0;
		m.cursor = -1;
		for (int r = 0; r < 7; r++) {
			m.name[r] = PAGE[r];
			m.right[r] = PAGE_R[r];
		}
		m.value = "14 ITEMS";
		UI_MenuDrawSys(&m, true);
		snprintf(path, sizeof path, "%s/menu.ppm", dir);
		dump(path);
		{                                           /* What a key costs the panel, in pixels. This is what drawing by
		                                             * changes saves, and the last case must write nothing at all. */
			static uint16_t keep[LCD_HEIGHT][LCD_WIDTH];
			unsigned page, row, corner;
			UiMenuSys_t w = m;                         /* the first page, as it is on screen now */

			drawn = 0;
			UI_MenuDrawSys(&w, true);
			page = drawn;
			w.sel = 1;                              /* UP or DOWN: two rows move, and the value with them */
			w.value = "21 ITEMS";
			drawn = 0;
			UI_MenuDrawSys(&w, false);
			row = drawn;
			strcpy(w.corner, "02/07");              /* a number typed in the corner: the corner alone */
			drawn = 0;
			UI_MenuDrawSys(&w, false);
			corner = drawn;
			memcpy(keep, fb, sizeof fb);
			drawn = 0;
			UI_MenuDrawSys(&w, false);                 /* nothing changed */
			if (drawn || memcmp(keep, fb, sizeof fb)) {
				printf("FAIL: a menu drawn again with nothing changed wrote %u pixels\n", drawn);
				return 1;
			}
			printf("menu redraw in pixels: the page %u, a row %u, the corner %u, nothing %u\n", page, row, corner, drawn);
			UI_MenuDrawSys(&m, true);                  /* back to the scene the next checks expect */
		}
		{                                           /* a page is drawn over the page before it: the result must be the same as
		                                             * drawing that page into a blank panel */
			static uint16_t keep[LCD_HEIGHT][LCD_WIDTH];
			UiMenuSys_t u = m;
			u.title = "SYSTEM";
			u.list = false;
			u.count = 9;
			u.sel = 1;
			u.value = "ON";
			for (int r = 0; r < UI_MENU_LIST_ROWS; r++) {
				u.name[r] = SYS[r];
				u.num[r] = (uint8_t)(46 + r);
				u.right[r] = 0;
			}
			UI_MenuDrawSys(&u, true);
			memcpy(keep, fb, sizeof fb);
			memset(fb, 0xAA, sizeof fb);
			UI_MenuDrawSys(&u, true);
			if (memcmp(keep, fb, sizeof fb)) {
				printf("FAIL: a menu page leaves something of the page before it\n");
				return 1;
			}
			/* One row scrolled off the top. The rows move up one and nothing is cleared first, so each row paints over
			 * the one it replaces. Drawn by changes, the panel must match that page drawn whole. */
			u.top = 1;
			u.sel = 4;
			for (int r = 0; r < UI_MENU_LIST_ROWS; r++)
				u.num[r] = (uint8_t)(47 + r);
			UI_MenuDrawSys(&u, true);                  /* the page the radio shows */
			u.top = 2;                              /* DOWN: one row on, and the selection with it */
			u.sel = 5;
			for (int r = 0; r < UI_MENU_LIST_ROWS; r++)
				u.num[r] = (uint8_t)(48 + r);
			UI_MenuDrawSys(&u, false);                 /* only what changed */
			memcpy(keep, fb, sizeof fb);
			memset(fb, 0xAA, sizeof fb);
			UI_MenuDrawSys(&u, true);
			if (memcmp(keep, fb, sizeof fb)) {
				printf("FAIL: a menu scrolled a row is not that page drawn whole\n");
				return 1;
			}

			/* A page with fewer rows than the page before it, as APPS with three apps after a page of seven. The rows
			 * it hasn't got get their background, or the rows of the page before show through. */
			UI_MenuDrawSys(&m, true);                  /* the page of seven, as the next page finds it */
			u = m;
			u.count = 3;
			u.sel = 1;
			u.top = 0;
			u.value = "3 ITEMS";
			for (int r = 0; r < UI_MENU_LIST_ROWS; r++) {
				u.name[r] = r < 3 ? PAGE[r] : 0;
				u.right[r] = r < 3 ? PAGE_R[r] : 0;
			}
			UI_MenuDrawSys(&u, true);                  /* a page change is drawn whole (app.c sets s_redraw) */
			memcpy(keep, fb, sizeof fb);
			memset(fb, 0xAA, sizeof fb);
			UI_MenuDrawSys(&u, true);
			if (memcmp(keep, fb, sizeof fb)) {
				printf("FAIL: a shorter menu page keeps rows of the page before it\n");
				return 1;
			}
			UI_MenuDrawSys(&m, true);
		}

		memset(&m, 0, sizeof m);                    /* an app's row: its version, then asked whether to delete it */
		m.title = "APPS";
		m.list = true;                              /* a list: each app's version at the right, no value */
		m.count = 9;
		m.sel = 2;
		m.cursor = -1;
		{
			static const char *const APPS[] = { "FM RADIO", "WEATHER", "SPECTRUM", "SNAKE", "SIGNAL METER",
			                                    "ENH SPECTRUM", "SEA BATTLE", "FREQ COPY", "TIMER" };
			static const char *const VER[] = { "1.0.18", "1.0.18", "V1.0", "V1.3", "V2.0", "V1.10", "V1.1", "V1.2",
			                                   "V1.0" };
			for (int r = 0; r < 9; r++) {
				m.name[r] = APPS[r];
				m.right[r] = VER[r];
				m.num[r] = (uint8_t)(33 + r);
			}
		}
		strcpy(m.corner, "35/61");
		m.value = "OPEN";
		UI_MenuDrawSys(&m, true);
		snprintf(path, sizeof path, "%s/menu_apps.ppm", dir);
		dump(path);
		{                                           /* DOWN moves to the next app: two rows change, and drawn by changes
		                                             * the panel must match that page drawn whole */
			static uint16_t keep[LCD_HEIGHT][LCD_WIDTH];
			UiMenuSys_t a = m;
			a.sel = 3;                              /* SNAKE */
			strcpy(a.corner, "36/61");
			UI_MenuDrawSys(&a, false);
			memcpy(keep, fb, sizeof fb);
			memset(fb, 0xAA, sizeof fb);
			UI_MenuDrawSys(&a, true);
			if (memcmp(keep, fb, sizeof fb)) {
				printf("FAIL: the APPS list drawn by changes is not the page drawn whole\n");
				return 1;
			}
			UI_MenuDrawSys(&m, true);                  /* back to the scene the next checks expect */
		}
		m.list = false;                             /* asked whether to delete it: the value comes back */
		m.top = UI_MenuTopSys(m.sel, false);
		m.value = "DELETE?";
		m.note = "MENU YES|EXIT NO";
		m.warn = true;
		UI_MenuDrawSys(&m, false);
		snprintf(path, sizeof path, "%s/menu_delete.ppm", dir);
		dump(path);

		memset(&m, 0, sizeof m);
		m.title = "CHANNEL";
		m.count = 14;
		m.sel = 10;                                 /* SQUELCH, item 11 */
		m.top = UI_MenuTopSys(m.sel, false);
		m.cursor = -1;
		for (int r = 0; r < UI_MENU_LIST_ROWS; r++) {
			m.name[r] = CH[r];
			m.num[r] = (uint8_t)(m.top + r + 1);
		}
		strcpy(m.corner, "11/51");
		m.value = "3";
		{                                           /* each setting's value at the right of its row, as app.c's
		                                             * row_value gives them (made-up values) */
			static const char *const VAL[] = { "OFF", "+", "0.600", "HIGH", "WIDE", "FM", "12.5K", "3", "OFF" };

			for (int r = 0; r < UI_MENU_LIST_ROWS; r++)
				m.right[r] = VAL[r];
		}
		UI_MenuDrawSys(&m, true);
		snprintf(path, sizeof path, "%s/menu_channel.ppm", dir);
		dump(path);
		memset(m.right, 0, sizeof m.right);         /* the scenes after this one are as they were */

		m.sel = 1;                                  /* CH NAME, item 2, being edited */
		m.top = 0;
		{
			static const char *const TOP[] = { "FREQUENCY", "CH NAME", "RX TONE", "TX TONE", "SHIFT", "OFFSET",
			                                   "TX POWER", "BANDWIDTH", "MODULATION" };
			for (int r = 0; r < UI_MENU_LIST_ROWS; r++) {
				m.name[r] = TOP[r];
				m.num[r] = (uint8_t)(r + 1);
			}
		}
		strcpy(m.corner, "ABC");             /* typing: letters (F: 123) */
		m.corner_warn = true;
		m.value = "CITY RPT";
		m.edit = true;
		m.cursor = 8;                                /* after the text: the next letter */
		UI_MenuDrawSys(&m, true);
		snprintf(path, sizeof path, "%s/menu_name.ppm", dir);
		dump(path);

		{                                           /* the RADIO page on CALL BREAK-IN (app.c SEC_RADIO, row 40), one picture
		                                             * for each choice: the longest name of any setting whole in its row,
		                                             * the choice large under the list, and no choice at the row's right
		                                             * (13 letters leave room for 3) */
			static const char *const RAD[] = { "A/B", "MEMORY", "WATCH MODE", "BANK", "PRIORITY", "REPLY SIDE",
			                                   "TONE SEEN", "CALL BREAK-IN" };
			static const char *const VAL[] = { "A", "003", "SCOPE VIEW", "ALL", "OFF", "OFF", "ON", 0 };
			static const char *const PICK[] = { "ALL APPS", "NOT FM APP", "NEVER" };

			for (int k = 0; k < 3; k++) {
				memset(&m, 0, sizeof m);
				m.title = "RADIO";
				m.count = 8;
				m.sel = 7;
				m.top = UI_MenuTopSys(m.sel, false);
				m.cursor = -1;
				for (int r = 0; r < UI_MENU_SET_ROWS; r++) {
					m.name[r] = RAD[r];
					m.num[r] = (uint8_t)(r + 1);
					m.right[r] = r == 7 ? PICK[k] : VAL[r];
				}
				strcpy(m.corner, "08/53");
				m.value = PICK[k];
				UI_MenuDrawSys(&m, true);
				snprintf(path, sizeof path, "%s/menu_breakin_%d.ppm", dir, k);
				dump(path);
			}
		}

		{                                           /* DISPLAY/SOUND on RX LIGHT (app.c SEC_DISP, row 41; personal build),
		                                             * one picture for each choice: STAY DARK (9 letters) at the row's
		                                             * right and large under the list */
			static const char *const DSP[] = { "BACKLIGHT", "BRIGHTNESS", "RX LIGHT", "SHOW A", "SHOW B", "BATTERY",
			                                   "SCOPE SHOWS", "AWAKE LED" };
			static const char *const VAL[] = { "15S", "100%", 0, "NAME", "NAME", "ICON", "WAVE", "OFF" };
			static const char *const PICK[] = { "ON", "STAY DARK" };

			for (int k = 0; k < 2; k++) {
				memset(&m, 0, sizeof m);
				m.title = "DISP/SOUND";
				m.count = 10;
				m.sel = 2;
				m.top = UI_MenuTopSys(m.sel, false);
				m.cursor = -1;
				for (int r = 0; r < UI_MENU_SET_ROWS; r++) {
					m.name[r] = DSP[r];
					m.num[r] = (uint8_t)(r + 37);
					m.right[r] = r == 2 ? PICK[k] : VAL[r];
				}
				strcpy(m.corner, "39/54");
				m.value = PICK[k];
				UI_MenuDrawSys(&m, true);
				snprintf(path, sizeof path, "%s/menu_rxlight_%d.ppm", dir, k);
				dump(path);
			}
		}

		memset(&m, 0, sizeof m);
		m.title = "SYSTEM";
		m.count = 16;
		m.sel = 14;                                 /* REGION, item 52 */
		m.top = UI_MenuTopSys(m.sel, false);
		m.cursor = -1;
		for (int r = 0; r < UI_MENU_LIST_ROWS; r++) {
			m.name[r] = SYS[m.top + r - 7];
			m.num[r] = (uint8_t)(38 + m.top + r);
			m.hidden[r] = m.top + r >= 14;
		}
		strcpy(m.corner, "52/53");
		m.corner_warn = true;
		m.value = "US";
		m.edit = true;
		UI_MenuDrawSys(&m, true);
		snprintf(path, sizeof path, "%s/menu_hidden.ppm", dir);
		dump(path);
		{                                           /* a key draws only what changed, and that is the same screen */
			static uint16_t keep[LCD_HEIGHT][LCD_WIDTH];
			UiMenuSys_t n = m;
			UI_MenuDrawSys(&n, true);                  /* the page as it is, whole */
			n.sel = 12;                             /* the selection moved, its value with it */
			n.value = "OFF";
			UI_MenuDrawSys(&n, false);
			memcpy(keep, fb, sizeof fb);
			memset(fb, 0xAA, sizeof fb);
			UI_MenuDrawSys(&n, true);
			if (memcmp(keep, fb, sizeof fb)) {
				printf("FAIL: the menu's changes are not the same screen as the whole page\n");
				return 1;
			}
			UI_MenuDrawSys(&m, true);
		}
		{                                           /* an app's menu (UI_MenuDraw: CHANNELS, FREQ LIST): the layout apps
		                                             * have always had, 7 rows and the value under them */
			UiMenu_t a;
			memset(&a, 0, sizeof a);
			a.title = "CHANNEL";
			a.count = 14;
			a.sel = 10;
			a.top = UI_MenuTop(a.sel);
			a.cursor = -1;
			for (int r = 0; r < UI_MENU_ROWS; r++) {
				a.name[r] = CH[r + 1];
				a.num[r] = (uint8_t)(a.top + r + 1);
			}
			strcpy(a.corner, "11/51");
			a.value = "3";
			UI_MenuDraw(&a, true);
			snprintf(path, sizeof path, "%s/menu_app.ppm", dir);
			dump(path);
		}
	}

	/* the apps (src/ui/screen_apps.c), with made-up readings */
	{
		/* spectrum: noise, a strong carrier left of centre, a weaker one right */
		UI_SpectrumFrame("12.5K 3.2MS", "-400K", "145.520", "+400K");
		for (int i = 0; i < UI_SPECTRUM_N; i++) {
			int h = 6 + (i * 7919) % 9;
			if (i >= 20 && i <= 22)
				h = i == 21 ? 70 : 38;
			if (i == 44)
				h = 30;
			UI_SpectrumBar((uint8_t)i, (uint8_t)h, i == 21);
		}
		UI_SpectrumPeak("PK 145.395 -76dBm", false);
		snprintf(path, sizeof path, "%s/app_spectrum.ppm", dir);
		dump(path);

		/* signal meter: a fox getting closer */
		static UiMeter_t m;
		memset(&m, 0, sizeof m);
		strcpy(m.left, "MR 012");
		strcpy(m.right, "FOX HUNT");
		m.dbm = -87;
		m.peak_dbm = -79;
		strcpy(m.sunits, "S9");
		m.hist_n = 90;
		for (int i = 0; i < m.hist_n; i++)
			m.hist[i] = (uint8_t)(8 + i * 30 / 90 + (i * 31) % 6);
		m.tick_sound = true;
		m.open = true;
		UI_MeterDraw(&m, true);
		snprintf(path, sizeof path, "%s/app_meter.ppm", dir);
		dump(path);

		/* system info */
		UiInfo_t p;
		memset(&p, 0, sizeof p);
		p.title = "SYSTEM INFO";
		p.label[0] = "BATTERY";  p.value[0] = "7.42V 63%";
		p.label[1] = "CALIB";    p.value[1] = "OK";
		p.label[2] = "FLASH";    p.value[2] = "OK";
		p.label[3] = "CHANNELS"; p.value[3] = "37 USED";
		p.label[4] = "TX LOCK";  p.value[4] = "HAM US";
		p.label[5] = "UPTIME";   p.value[5] = "1:23:45";
		p.label[6] = "VERSION";  p.value[6] = "1.0.18";
		p.label[7] = "BUILD";    p.value[7] = "81689c1";
		p.label[8] = "START";    p.value[8] = "NORMAL";
		p.hint = "|EXIT BACK";              /* SYSINFO's (personal build: a key badge, UI_InfoDraw) */
		UI_InfoDraw(&p, true);
		snprintf(path, sizeof path, "%s/app_sysinfo.ppm", dir);
		dump(path);

		/* FM radio as a release build shows it: no diagnostics (those are for a debug build, or after a crash) */
		static UiFm_t fm;
		memset(&fm, 0, sizeof fm);
		s_pv_bars = false;               /* SCOPE SHOWS WAVE */
		strcpy(fm.freq, "101.5");
		fm.stereo = true;
		fm.level = 72;
		fm.vol = 10;
		strcpy(fm.bottom, "=SEEK|MENU|A/B RDS");
		gUiStatus.fkey = UI_F_KEY;
		UI_FmDraw(&fm, true);
		gUiStatus.fkey = UI_F_NONE;
		snprintf(path, sizeof path, "%s/app_fm.ppm", dir);
		dump(path);
		/* personal build: a station with RDS, then a weak one without, drawn over the one before (only changes) */
		memset(fm.diag, 0, sizeof fm.diag);
		strcpy(fm.ps, "WOPN");
		strcpy(fm.rt, "NOW: OPEN-UV5R-MINI ");
		strcpy(fm.call, "WOPN");
		strcpy(fm.pty, "COUNTRY");
		strcpy(fm.clock, "14:05");
		fm.level = 93;
		UI_FmDraw(&fm, false);
		snprintf(path, sizeof path, "%s/app_fm_change.ppm", dir);
		dump(path);
		/* personal build: a station whose name keeps changing: the radio text large, the name under it */
		strcpy(fm.title, "NOW PLAYIN");
		strcpy(fm.rt, "PLAYING ");
		UI_FmDraw(&fm, false);
		strcpy(fm.title, "OW PLAYING");
		UI_FmDraw(&fm, false);
		snprintf(path, sizeof path, "%s/app_fm_title.ppm", dir);
		dump(path);
		if (gUiStyle == UI_STYLE_ISLAND) {   /* FM RADIO 2.13: the whole text scrolls, large, then small under the name */
			fm.roll_mark = UI_FM_ROLL;
			fm.roll = "Now playing: some song by a band with a long name   ";
			for (int big = 1; big >= 0; big--) {
				static uint16_t last[LCD_HEIGHT][LCD_WIDTH];
				unsigned moves = 0, jumps = 0, other = 0, y0 = big ? 41 : 104, y1 = y0 + (big ? 16 : 8);
				strcpy(fm.title, big ? "NOW PLAYIN" : "");
				UI_FmDraw(&fm, false);
				for (unsigned k = 0; moves < 60u && k < 4000u; k++) {
					memcpy(last, fb, sizeof last);
					gAppsUptimeMs += k % 100u ? 2u : 50u;
					UI_FmDraw(&fm, false);
					bool same = true;
					for (unsigned y = 0; y < LCD_HEIGHT; y++)
						if (memcmp(last[y], fb[y], sizeof fb[y])) {
							if (y < y0 || y >= y1)
								other++;
							else
								same = false;
						}
					if (same)
						continue;
					moves++;
					for (unsigned y = y0; y < y1; y++)
						jumps += memcmp(&last[y][3], &fb[y][2], 123u * sizeof fb[0][0]) != 0;
				}
				printf("%s  FM RADIO: the %s radio text goes a pixel at a time (%u steps, %u jumps, %u other rows)\n",
				       moves == 60u && !jumps && !other ? "ok  " : "FAIL", big ? "large" : "small", moves, jumps, other);
				bad += moves != 60u || jumps || other;
				snprintf(path, sizeof path, "%s/app_fm_roll%d.ppm", dir, big);
				dump(path);
			}
			fm.roll = 0;
		}
		fm.title[0] = 0;
		strcpy(fm.rt, "NOW: OPEN-UV5R-MINI ");
		UI_FmDraw(&fm, false);
		strcpy(fm.freq, "88.3");
		fm.ps[0] = fm.rt[0] = fm.call[0] = fm.pty[0] = fm.clock[0] = 0;
		fm.stereo = false;
		fm.level = 24;
		fm.vol = 6;
		UI_FmDraw(&fm, false);
		snprintf(path, sizeof path, "%s/app_fm_weak.ppm", dir);
		dump(path);
		{                                /* drawn whole, it must be what the changes alone drew */
			static uint16_t inc[LCD_HEIGHT][LCD_WIDTH];
			memcpy(inc, fb, sizeof fb);
			UI_FmDraw(&fm, true);
			if (memcmp(inc[UI_BAR_H], fb[UI_BAR_H], sizeof fb - sizeof fb[0] * UI_BAR_H)) {   /* under the bar (its F mark differs) */
				for (int yy = UI_BAR_H; yy < LCD_HEIGHT; yy++)
					for (int xx = 0; xx < LCD_WIDTH; xx++)
						if (inc[yy][xx] != fb[yy][xx]) {
							printf("FAIL: FM RADIO drawn whole differs first at x %d y %d\n", xx, yy);
							return 1;
						}
				return 1;
			}
		}

		/* a call over an app's bar, answering it, and the app's own bar after it, changed meanwhile */
		{
			static uint16_t keep[LCD_HEIGHT][LCD_WIDTH];
			UI_StatusRefresh();
			strcpy(gUiStatus.call, "B: CITY RPTR 70");
			gUiStatus.call_bars = 5;
			UI_StatusRefresh();
			snprintf(path, sizeof path, "%s/app_call.ppm", dir);
			dump(path);
			UI_TitleRight("MONO", COLOR_WARN);
			strcpy(gUiStatus.call, "A: 462.5625");
			gUiStatus.call_tx = true;
			gUiStatus.call_bars = 7;
			UI_StatusRefresh();
			snprintf(path, sizeof path, "%s/app_call_tx.ppm", dir);
			dump(path);
			gUiStatus.call[0] = 0;
			gUiStatus.call_tx = false;
			UI_StatusRefresh();
			memcpy(keep, fb, sizeof fb);
			UI_TitleBar("FM RADIO", "");
			UI_TitleRight("MONO", COLOR_WARN);
			if (memcmp(keep, fb, sizeof fb)) {
				printf("FAIL: the bar after a call\n");
				return 1;
			}
			strcpy(gUiStatus.battery_text, "1:05");
			gUiStatus.timer = COLOR_INFO;
			UI_StatusRefresh();
			snprintf(path, sizeof path, "%s/app_timerbar.ppm", dir);
			dump(path);
			gUiStatus.battery_text[0] = 0;
			gUiStatus.timer = 0;
			UI_StatusRefresh();
		}

		/* FM radio in a normal build: no diagnostics, RDS station name and radio text instead */
		memset(fm.diag, 0, sizeof fm.diag);
		strcpy(fm.freq, "101.1");
		strcpy(fm.ps, "WOPN    ");
		strcpy(fm.rt, "NOW PLAYING: SOME SON");
		strcpy(fm.call, "KQAV");
		strcpy(fm.pty, "SOFT RCK");
		strcpy(fm.clock, "14:05");
		UI_FmDraw(&fm, true);
		snprintf(path, sizeof path, "%s/app_fm_rds.ppm", dir);
		dump(path);
		/* personal build: A/B to BARS, then WAVE, the sound moving under them */
		s_pv_bars = true;                /* SCOPE SHOWS BARS */
		gAppsUptimeMs += 60u;
		UI_FmDraw(&fm, true);
		snprintf(path, sizeof path, "%s/app_fm_bars.ppm", dir);
		dump(path);
		s_pv_bars = false;               /* and WAVE */
		gAppsUptimeMs += 60u;
		UI_FmDraw(&fm, false);
		snprintf(path, sizeof path, "%s/app_fm_wave.ppm", dir);
		dump(path);

		/* FM RADIO 2.8 (personal build): the signal bar 4 rows high, and A/B's DIAL view: the bars' panel as an old
		 * radio's scale with a needle. Every step is drawn as a change and compared with the screen drawn whole. */
		s_pv_bars = true;
		strcpy(fm.bottom, "=SEEK|MENU|A/B DIAL");
		fm.level = 100;                  /* the bar full, its peak at the end */
		fm.level_pk = 100;
		UI_FmDraw(&fm, false);
		if (fm_whole(&fm, "the bar full"))
			return 1;
		fm.level = 62;
		fm.level_pk = 80;
		UI_FmDraw(&fm, false);
		if (fm_whole(&fm, "the bar falling"))
			return 1;
		snprintf(path, sizeof path, "%s/app_fm_bar.ppm", dir);
		dump(path);
		{
			/* the frequency in 100 kHz, RDS or not: the band's ends, both halves of it, a needle on a number, small
			 * moves (one pixel or none), and across 87.0 where the scale changes */
			static const struct { uint16_t t; const char *f, *ps; const char *shot; } D[] = {
				{ 1011, "101.1", "WOPN    ", 0 },             /* from the bars: A/B */
				{ 1015, "101.5", "WOPN    ", "app_fm_dial_1015" },
				{ 1016, "101.6", "", 0 },
				{ 1017, "101.7", "", 0 },
				{ 909, "90.9", "", "app_fm_dial_909" },
				{ 920, "92.0", "KQAV    ", 0 },
				{ 1000, "100.0", "", 0 },
				{ 1079, "107.9", "WOPN    ", "app_fm_dial_1079" },
				{ 1080, "108.0", "", "app_fm_dial_1080" },
				{ 875, "87.5", "", "app_fm_dial_875" },
				{ 870, "87.0", "", 0 },
				{ 869, "86.9", "", "app_fm_dial_869" },
				{ 640, "64.0", "", "app_fm_dial_640" },
				{ 760, "76.0", "RADIO 1 ", "app_fm_dial_760" },
				{ 880, "88.0", "", 0 },
				{ 1080, "108.0", "", 0 },
				{ 640, "64.0", "", 0 },              /* the band's end to its start, as UP does */
				{ 1041, "104.1", "", 0 },
			};
			strcpy(fm.bottom, "=SEEK|MENU|A/B RDS");
			for (unsigned i = 0; i < sizeof D / sizeof *D; i++) {
				bool rds = D[i].ps[0] != 0;
				char what[40];

				fm.dial = D[i].t;
				strcpy(fm.freq, D[i].f);
				strcpy(fm.ps, D[i].ps);
				strcpy(fm.rt, rds ? "NOW PLAYING: SOME SON" : "");
				strcpy(fm.call, rds ? "KQAV" : "");
				strcpy(fm.pty, rds ? "SOFT RCK" : "");
				strcpy(fm.clock, rds ? "14:05" : "");
				gAppsUptimeMs += 60u;
				UI_FmDraw(&fm, false);
				if (D[i].shot) {
					snprintf(path, sizeof path, "%s/%s.ppm", dir, D[i].shot);
					dump(path);
				}
				snprintf(what, sizeof what, "DIAL at %s", D[i].f);
				if (fm_whole(&fm, what))
					return 1;
			}
			{
				/* the dial as a slide rule (2026-12-20): the scale under a needle that stands still, at the band's
				 * ends and inside it, each with no station (a low level, mono: the eye off) and with one (stereo,
				 * the eye lit), steps of 100 kHz, a jump as SEEK ends with, and the eye alone through its strengths */
				static const struct { uint16_t t; const char *f; } E[] = {
					{ 640, "64.0" }, { 760, "76.0" }, { 875, "87.5" }, { 881, "88.1" }, { 909, "90.9" },
					{ 981, "98.1" }, { 1015, "101.5" }, { 1043, "104.3" }, { 1079, "107.9" }, { 1080, "108.0" },
					{ 1011, "101.1" }, { 1012, "101.2" }, { 1013, "101.3" }, { 1071, "107.1" }, { 947, "94.7" } };
				static const struct { uint8_t level; bool stereo; const char *shot; } EYE[] = {
					{ 0, false, 0 }, { 30, false, "dial2_eye_1" }, { 60, false, "dial2_eye_2" },
					{ 90, false, "dial2_eye_3" }, { 10, true, "dial2_eye_st1" }, { 60, true, "dial2_eye_st2" },
					{ 100, true, "dial2_eye_st3" }, { 24, false, 0 }, { 25, false, 0 }, { 74, true, 0 } };

				for (unsigned i = 0; i < 2u * (sizeof E / sizeof *E); i++) {
					unsigned k = i / 2u;
					bool on = i & 1u;
					char what[48];

					fm.dial = E[k].t;
					strcpy(fm.freq, E[k].f);
					fm.stereo = on;
					fm.level = on ? 84 : 12;
					fm.level_pk = (uint8_t)(fm.level + 6);
					strcpy(fm.ps, on ? "WOPN FM " : "");
					strcpy(fm.rt, on ? "NOW PLAYING: SOME SON" : "");
					strcpy(fm.call, on ? "WOPN" : "");
					strcpy(fm.pty, on ? "COUNTRY" : "");
					strcpy(fm.clock, on ? "14:05" : "");
					gAppsUptimeMs += 60u;
					UI_FmDraw(&fm, false);
					snprintf(path, sizeof path, "%s/dial2_%u%s.ppm", dir, E[k].t, on ? "_on" : "");
					dump(path);
					snprintf(what, sizeof what, "the dial at %s%s", E[k].f, on ? " with a station" : "");
					if (fm_whole(&fm, what))
						return 1;
				}
				for (unsigned i = 0; i < sizeof EYE / sizeof *EYE; i++) {
					fm.level = EYE[i].level;
					fm.level_pk = EYE[i].level;
					fm.stereo = EYE[i].stereo;
					gAppsUptimeMs += 60u;
					UI_FmDraw(&fm, false);
					if (EYE[i].shot) {
						snprintf(path, sizeof path, "%s/%s.ppm", dir, EYE[i].shot);
						dump(path);
					}
					if (fm_whole(&fm, "the dial's eye"))
						return 1;
				}
				{
					/* the eye alone must not touch the glass outside its 21 columns (x 53-73) */
					static uint16_t was[LCD_HEIGHT][LCD_WIDTH];

					memcpy(was, fb, sizeof fb);
					for (int yy = 71; yy <= 88; yy++)
						for (int xx = 1; xx <= 126; xx++)
							if (xx < 53 || xx > 73)
								fb[yy][xx] = 0x1234;
					fm.level = 100;
					fm.stereo = false;
					UI_FmDraw(&fm, false);
					for (int yy = 71; yy <= 88; yy++)
						for (int xx = 1; xx <= 126; xx++)
							if ((xx < 53 || xx > 73) && fb[yy][xx] != 0x1234) {
								printf("FAIL: the dial's eye drew x %d y %d\n", xx, yy);
								return 1;
							} else if (xx < 53 || xx > 73)
								fb[yy][xx] = was[yy][xx];
					if (fm_whole(&fm, "the dial's eye alone"))
						return 1;
				}
				fm.stereo = true;
				fm.level = 62;
				fm.level_pk = 80;
			}
			fm.dial = 0;                 /* EXIT: the bars again, only the panel and the bottom line */
			strcpy(fm.bottom, "=SEEK|MENU|A/B DIAL");
			UI_FmDraw(&fm, false);
			if (fm_whole(&fm, "DIAL to BARS"))
				return 1;
			{
				/* a module from before 2.8 has no dial: whatever lies there (not a frequency of the band) is the bars */
				static uint16_t bars[LCD_HEIGHT][LCD_WIDTH];
				static const uint16_t BAD[] = { 35164, 639, 1081, 65535 };
				memcpy(bars, fb, sizeof fb);
				for (unsigned i = 0; i < sizeof BAD / sizeof *BAD; i++) {
					fm.dial = BAD[i];
					UI_FmDraw(&fm, false);
					if (memcmp(bars, fb, sizeof fb)) {
						printf("FAIL: dial %u is not the bars\n", BAD[i]);
						return 1;
					}
				}
				fm.dial = 0;
				UI_FmDraw(&fm, false);
			}
		}

		/* the RDS page (A/B), as the FM app fills it */
		static UiRds_t rp;
		static const char *const RL[UI_RDS_LINES] = {
			"WOPN    ", "WOPN|COUNTRY|TP|MUSIC", "NOW PLAYING: SOME SON", "G BY SOMEONE ON WOPN ",
			"101.1                ", "PI|7B33 ECC A0", "PTYN|COUNTRY!", "TIME|02:45 11-27 -5H", "AF|101.1 103.3",
			"G108D S3 D420", "11", "" };
		memset(&rp, 0, sizeof rp);
		strcpy(rp.right, "101.1");
		for (int i = 0; i < UI_RDS_LINES; i++)
			strcpy(rp.line[i], RL[i]);
		UI_RdsDraw(&rp, true);
		snprintf(path, sizeof path, "%s/app_rds.ppm", dir);
		dump(path);
		{                                /* a station that sends no type name and no AF, its clock not heard yet:
			                              * the rows as the app fills them from RdsInfo_t's states (FM RADIO 2.9) */
			static UiRds_t rn;
			rn = rp;
			strcpy(rn.line[6], "PTYN|NOT SENT");
			strcpy(rn.line[7], "TIME|RECEIVING");
			strcpy(rn.line[8], "AF|NOT SENT");
			UI_RdsDraw(&rn, false);      /* as a change from the page before, then whole: the same picture */
			snprintf(path, sizeof path, "%s/app_rds_notsent.ppm", dir);
			dump(path);
			{
				static uint16_t keep[LCD_HEIGHT][LCD_WIDTH];
				memcpy(keep, fb, sizeof fb);
				UI_RdsDraw(&rn, true);
				if (memcmp(keep, fb, sizeof fb)) {
					printf("FAIL: the RDS page's NOT SENT rows drawn as a change\n");
					return 1;
				}
			}
			UI_RdsDraw(&rp, false);
			UI_RdsDraw(&rn, false);
			UI_RdsDraw(&rp, false);      /* and back: nothing of the longer words stays */
			{
				static uint16_t keep[LCD_HEIGHT][LCD_WIDTH];
				memcpy(keep, fb, sizeof fb);
				UI_RdsDraw(&rp, true);
				if (memcmp(keep, fb, sizeof fb)) {
					printf("FAIL: the RDS page after the NOT SENT rows\n");
					return 1;
				}
			}
		}
		fm.dial = 1041;                  /* from the RDS page to the dial (the app draws whole; a change must do) */
		strcpy(fm.bottom, "=SEEK|MENU|A/B RDS");
		UI_FmDraw(&fm, false);
		if (fm_whole(&fm, "RDS page to DIAL"))
			return 1;
		UI_RdsDraw(&rp, true);           /* and the dial to the RDS page: nothing of the FM screen stays */
		{
			static uint16_t keep[LCD_HEIGHT][LCD_WIDTH];
			memcpy(keep, fb, sizeof fb);
			memset(fb, 0x55, sizeof fb);
			UI_RdsDraw(&rp, true);
			if (memcmp(keep[UI_BAR_H], fb[UI_BAR_H], sizeof fb - sizeof fb[0] * UI_BAR_H)) {
				printf("FAIL: the RDS page after DIAL\n");
				return 1;
			}
		}
		fm.dial = 0;

		/* FM RADIO in the main screen's look (2026-12-20): the frequency and the name in a display window. Each view
		 * at the band's ends and inside it, with RDS and without, every step drawn as a change and compared with
		 * the screen drawn whole. WAVE is SCOPE SHOWS WAVE, which FM RADIO does not follow now: its picture is the
		 * bars'. */
		{
			static const struct { uint16_t t; const char *f; } F[] = {
				{ 640, "64.0" }, { 881, "88.1" }, { 1015, "101.5" }, { 1079, "107.9" }, { 1080, "108.0" } };
			static const char *const VIEW[] = { "bars", "wave", "dial" };

			for (unsigned v = 0; v < 3u; v++)
				for (unsigned i = 0; i < 2u * (sizeof F / sizeof *F); i++) {
					unsigned k = i / 2u;
					bool rds = i & 1u;
					char what[48];

					s_pv_bars = v != 1u;
					fm.dial = v == 2u ? F[k].t : 0;
					strcpy(fm.bottom, v == 0 ? "=SEEK|MENU|A/B DIAL" : "=SEEK|MENU|A/B RDS");
					strcpy(fm.freq, F[k].f);
					fm.stereo = rds;
					fm.level = (uint8_t)(rds ? 84 : 30 + 10 * k);
					fm.level_pk = (uint8_t)(fm.level + 9);
					strcpy(fm.ps, rds ? "WOPN FM " : "");
					strcpy(fm.rt, rds ? "NOW PLAYING: SOME SON" : "");
					strcpy(fm.call, rds ? "WOPN" : "");
					strcpy(fm.pty, rds ? (k & 1u ? "SOFT RCK" : "COUNTRY") : "");
					strcpy(fm.clock, rds ? "14:05" : "");
					gAppsUptimeMs += 60u;
					UI_FmDraw(&fm, false);
					snprintf(path, sizeof path, "%s/fm_%s_%u%s.ppm", dir, VIEW[v], F[k].t, rds ? "_rds" : "");
					dump(path);
					snprintf(what, sizeof what, "%s at %s%s", VIEW[v], F[k].f, rds ? " with RDS" : "");
					if (fm_whole(&fm, what))
						return 1;
				}
			s_pv_bars = true;
			fm.dial = 0;
			strcpy(fm.freq, "101.5");
			strcpy(fm.bottom, "=SEEK|MENU|A/B DIAL");
			UI_FmDraw(&fm, false);
			/* the bottom line: typed digits and a message over the keys, and the keys again */
			strcpy(fm.bottom, "TUNE 10_");
			fm.bottom_warn = true;
			UI_FmDraw(&fm, false);
			snprintf(path, sizeof path, "%s/fm_typed.ppm", dir);
			dump(path);
			if (fm_whole(&fm, "typed digits over the keys"))
				return 1;
			strcpy(fm.bottom, "64-108 MHZ ONLY");
			UI_FmDraw(&fm, false);
			if (fm_whole(&fm, "a message"))
				return 1;
			strcpy(fm.bottom, "=SEEK|MENU|A/B DIAL");
			fm.bottom_warn = false;
			UI_FmDraw(&fm, false);
			if (fm_whole(&fm, "the keys after a message"))
				return 1;
			/* radio text before any name, the name, the text large in its place, and the name again */
			fm.ps[0] = fm.rt[0] = fm.call[0] = fm.pty[0] = 0;
			UI_FmDraw(&fm, false);
			if (fm_whole(&fm, "NO RDS"))
				return 1;
			strcpy(fm.rt, "TEXT WITH NO NAME YET");
			UI_FmDraw(&fm, false);
			if (fm_whole(&fm, "radio text with no name"))
				return 1;
			strcpy(fm.ps, "LONGNAME");
			strcpy(fm.call, "7B33");
			UI_FmDraw(&fm, false);
			snprintf(path, sizeof path, "%s/fm_longname.ppm", dir);
			dump(path);
			if (fm_whole(&fm, "a name of 8"))
				return 1;
			strcpy(fm.title, "NOW PLAYIN");
			strcpy(fm.rt, "LONGNAME");
			UI_FmDraw(&fm, false);
			if (fm_whole(&fm, "the text large"))
				return 1;
			fm.title[0] = 0;
			strcpy(fm.rt, "NOW PLAYING: SOME SON");
			UI_FmDraw(&fm, false);
			if (fm_whole(&fm, "the name after the text"))
				return 1;
			/* the start's diagnostics in the panel's and the tags' place, on the bars and on the dial, and gone */
			for (unsigned v = 0; v < 2u; v++) {
				fm.dial = v ? 1015 : 0;
				UI_FmDraw(&fm, false);
				strcpy(fm.diag[0], "S9 CK 0001 0002");
				strcpy(fm.diag[1], "H 12000 A 0");
				strcpy(fm.diag[2], "IRQ 1302 OUT 48000 XY");
				fm.ps[0] = fm.rt[0] = 0;
				UI_FmDraw(&fm, false);
				snprintf(path, sizeof path, "%s/fm_diag.ppm", dir);
				dump(path);
				if (fm_whole(&fm, "diagnostics"))
					return 1;
				strcpy(fm.diag[1], "H 11000 A 1");
				UI_FmDraw(&fm, false);
				if (fm_whole(&fm, "diagnostics changed"))
					return 1;
				memset(fm.diag, 0, sizeof fm.diag);
				strcpy(fm.ps, "WOPN");
				UI_FmDraw(&fm, false);
				if (fm_whole(&fm, "after the diagnostics"))
					return 1;
			}
			strcpy(fm.freq, "TX");       /* not a frequency: centered as it is, and a frequency after it */
			UI_FmDraw(&fm, false);
			if (fm_whole(&fm, "a frequency that is none"))
				return 1;
			strcpy(fm.freq, "98.7");
			UI_FmDraw(&fm, false);
			if (fm_whole(&fm, "a frequency again"))
				return 1;
			fm.dial = 0;
		}

		/* The RDS page of FM RADIO 2.10, each drawn as a change from the one before and compared with the page drawn
		 * whole: all there, nothing yet, what the station does not send, a long radio text, one of 63 characters
		 * with spaces (cut every 21 from 2.12 on, tests/rt_wrap_host.py), many AF, an announcement on a speech
		 * station, and the lines of a module before 2.10. */
		{
			static const struct { const char *shot, *right; const char *l[UI_RDS_LINES]; } P[] = {
				{ "rds_full", "101.5", { "WOPN FM ", "WOPN|COUNTRY|TP|M", "NOW PLAYING: SOME ", "SONG BY SOMEONE ON ",
				  "WOPN 101.5", "PI|7B33 ECC A0", "PTYN|COUNTRY!", "TIME|21:45 11-26 -5H", "AF|101.5 103.3",
				  "G108D S3 D420", "11", "BAD 3%" } },
				{ "rds_empty", "88.1", { "", "NO PI", "", "", "", "PI|", "PTYN|", "TIME|", "AF|", "G0 S0 D0", "00", "" } },
				{ "rds_pilot", "88.1", { "", "NO PI", "", "", "", "PI|", "PTYN|", "TIME|", "AF|", "G12 S0 D0", "01",
				  "BAD 100%" } },
				{ "rds_coming", "88.1", { "", "54A8|S", "", "", "", "PI|54A8", "PTYN|RECEIVING", "TIME|",
				  "AF|RECEIVING", "G12 S0 D0", "11", "BAD 12%" } },
				{ "rds_notsent", "88.1", { "KQAV FM ", "KQAV|SOFT RCK|M", "KQAV 88.1 THE VALLEY", "", "",
				  "PI|54A8", "PTYN|NOT SENT", "TIME|NOT SENT", "AF|NOT SENT", "G9 S0 D0", "11", "BAD 0%" } },
				{ "rds_long", "107.9", { "CLASSIC ", "WXYZ|CLS ROCK|TP|M", "ABCDEFGHIJKLMNOPQRSTU", "VWXYZ0123456789ABCDEF",
				  "GHIJKLMNOPQRSTUVWXYZ0", "PI|9F21 ECC A0", "PTYN|CLASSICS", "TIME|00:05 01-01 +5.5",
				  "AF|NO OTHER", "G999D S99 D9999", "11", "B100%" } },
				{ "rds_text63", "101.5", { "RIVER   ", "KRVR|ROCK|M", "NOW PLAYING: FLEETWOO", "D MAC - GO YOUR OWN W",
				  "AY ON 101.5 THE RIVER", "PI|4F2A", "PTYN|NOT SENT", "TIME|RECEIVING", "AF|NOT SENT",
				  "G57 S0 D0", "11", "BAD 1%" } },
				{ "rds_af", "64.0", { "RADIO 1 ", "C201|NEWS|TP|TA|S", "TRAFFIC: THE A1 IS ", "CLOSED NORTH OF THE ",
				  "RIVER UNTIL 18:00", "PI|C201 ECC E1", "PTYN|TRAFFIC", "TIME|17:42 12-20 +1H",
				  "AF|88.1 90.3 +22", "G40T S1 D12", "11", "BAD 7%" } },
				{ "rds_old", "101.1", { "WOPN    ", "WOPN|COUNTRY|TP|MUSIC", "NOW PLAYING: SOME SON", "G BY SOMEONE ON WOPN ",
				  "101.1                ", "PI|7B33 ECC A0", "PTYN|COUNTRY!", "TIME|02:45 11-27 -5H", "AF|101.1 103.3",
				  "G108D S3 D420", "11", "" } },
				{ "rds_call", "108.0", { "WOPN    ", "WOPN", "", "", "", "PI|7B33 ECC A0", "PTYN|", "TIME|RECEIVING",
				  "AF|", "G0 S0 D0", "10", "BAD 1%" } },
			};
			static UiRds_t q;

			for (unsigned i = 0; i < sizeof P / sizeof *P; i++) {
				memset(&q, 0, sizeof q);
				strcpy(q.right, P[i].right);
				for (int l = 0; l < UI_RDS_LINES; l++)
					if (strlen(P[i].l[l]) > 21u) {
						printf("FAIL: %s line %d is too long\n", P[i].shot, l);
						return 1;
					} else
						strcpy(q.line[l], P[i].l[l]);
				UI_RdsDraw(&q, false);
				snprintf(path, sizeof path, "%s/%s.ppm", dir, P[i].shot);
				dump(path);
				if (rds_whole(&q, P[i].shot))
					return 1;
			}
			for (unsigned i = sizeof P / sizeof *P; i-- > 0;) {   /* and back down the list */
				memset(&q, 0, sizeof q);
				strcpy(q.right, P[i].right);
				for (int l = 0; l < UI_RDS_LINES; l++)
					strcpy(q.line[l], P[i].l[l]);
				UI_RdsDraw(&q, false);
				if (rds_whole(&q, P[i].shot))
					return 1;
			}
		}

		/* the key help (ui/screen_help.c): the main screen's, its first page and further down, and an app's */
		static const char MAIN_HELP[] =
			"YOUR BUTTONS:\n=  SCAN\nX2 =  FREQ COPY\nHOLD =  MONITOR\nLAMP  LAMP\nHOLD A/B  WATCH MODE\n"
			"HOLD, OR F THEN KEY:\n1  STEP\n2  A/B\n3  VFO/MR\n4  FCOPY\n5  SPECTRUM\nF UP/DN  SQUELCH\nSHORT PRESS:\n"
			"#  F\n*  W/N\nWHILE SCANNING:\nUP/DN  GO ON THAT WAY\n0  SKIP\nAFTER F:\nA/B  REVERSE\nHOLD *  KEY LOCK";
		UI_HelpBegin("MAIN", 0);
		UI_HelpAdd(MAIN_HELP);
		(void)UI_HelpEnd();
		snprintf(path, sizeof path, "%s/help_main.ppm", dir);
		dump(path);
		UI_HelpBegin("MAIN", 6);
		UI_HelpAdd(MAIN_HELP);
		(void)UI_HelpEnd();
		snprintf(path, sizeof path, "%s/help_main_down.ppm", dir);
		dump(path);
		UI_HelpBegin("MAIN", 17);
		UI_HelpAdd(MAIN_HELP);
		(void)UI_HelpEnd();
		snprintf(path, sizeof path, "%s/help_main_end.ppm", dir);
		dump(path);
		UI_HelpBegin("THEME", 0);
		UI_HelpAdd("UP/DN   CHOOSE A ROLE\nMENU    PICK ITS COLOR\n1       PRESETS\n2       APPLY\n3       DEFAULTS\n"
		           "4       FONTS: NAME, MENUS\nEXIT    LEAVE");
		(void)UI_HelpEnd();
		snprintf(path, sizeof path, "%s/help_app.ppm", dir);
		dump(path);

		/* channel book, drawn with the menu screen */
		static const char *const CH[] = { "001 CALLING", "002 145.500", "005 CITY RPTR", "012 W1AW",
		                                  "013 GMRS 20", "020 MARINE 16", "021 NOAA 1" };
		UiMenu_t c;
		memset(&c, 0, sizeof c);
		c.title = "CHANNELS";
		c.count = 7;
		c.sel = 2;
		c.cursor = -1;
		for (int r = 0; r < 7; r++)
			c.name[r] = CH[r];
		strcpy(c.corner, "CH 5");
		c.value = "146.94000";
		UI_MenuDraw(&c, true);
		snprintf(path, sizeof path, "%s/app_channels.ppm", dir);
		dump(path);

		/* snake */
		UI_GameFrame("SNAKE");
		UI_GameScore("SCORE 7");
		for (int i = 0; i < 9; i++)
			UI_GameCell((uint8_t)(6 + i), 9, i == 8 ? COLOR_ACCENT : COLOR_RX);
		for (int i = 0; i < 3; i++)
			UI_GameCell(5, (uint8_t)(9 - i), COLOR_RX);
		UI_GameCell(16, 4, COLOR_TX);
		snprintf(path, sizeof path, "%s/app_snake.ppm", dir);
		dump(path);

		/* WATERFALL, FREQ LIST, MARINE, TIMER and HAM REF are apps of UV-5R-Mini-Apps since 1.0.18 (commit 67eae4d took
		 * their sources out of this repo), so this preview has no scenes for them. */

		/* FREQ COPY, as app/fcopy.c lays it out, a radio caught */
		ST7735S_FillRect(0, 0, LCD_WIDTH, LCD_HEIGHT, COLOR_BG);
		UI_TitleBar("FREQ COPY", "");
		UI_PrintString("FREQ", 2, 14, COLOR_DIM, COLOR_BG, 1);
		UI_PrintString("TONE", 2, 46, COLOR_DIM, COLOR_BG, 1);
		UI_PrintString("146.52000 ", 2, 24, COLOR_ACCENT, COLOR_BG, 2);
		UI_PrintString("100.0HZ   ", 2, 56, COLOR_ACCENT, COLOR_BG, 2);
		UI_PrintString("SCAN CMP. ", 2, 80, COLOR_TEXT, COLOR_BG, 2);
		UI_PrintPadded("MENU SAVE  * AGAIN", 2, 118, COLOR_DIM, COLOR_BG, 21);
		snprintf(path, sizeof path, "%s/app_fcopy.ppm", dir);
		dump(path);

		/* MORSE, as app/morseapp.c lays it out: reading a CQ, then typing */
		for (int typing = 0; typing < 2; typing++) {
			static const char *const R[2][10] = {
				{ "HEARD  18 WPM", "", "CQ CQ CQ DE W1AW W1AW", "W1AW K", "SEND ON A 146.52000",
				  "CQ CQ DE N0CALL K", "SPEED 15 WPM (UP/DN)", "MENU TYPE A MESSAGE", "1 TRANSMIT IT",
				  "2 PLAY   3 PRACTICE" },
				{ "HEARD  18 WPM", "", "CQ CQ CQ DE W1AW W1AW", "W1AW K", "TYPE THE MESSAGE",
				  "CQ CQ DE N0C_     ABC", "2-9 LETTERS  0 SPACE", "SAME KEY: NEXT LETTER",
				  "* DELETE  # ABC/123", "MENU DONE" } };
			static const uint8_t Y[10] = { 13, 23, 33, 43, 66, 76, 86, 96, 106, 118 };
			ST7735S_FillRect(0, 0, LCD_WIDTH, LCD_HEIGHT, COLOR_BG);
			UI_TitleBar("MORSE", "");
			UI_TitleRight("RX", COLOR_RX);
			for (int r = 0; r < 10; r++)
				UI_PrintPadded(R[typing][r], 2, Y[r], r == 4 ? (typing ? COLOR_WARN : COLOR_ACCENT)
				               : (r >= 1 && r <= 3) || r == 5 ? COLOR_TEXT : typing && r == 9 ? COLOR_ACCENT
				               : COLOR_DIM, COLOR_BG, 21);
			UI_PrintPadded("CARRIER 172       KEY", 2, 53, COLOR_RX, COLOR_BG, 21);
			snprintf(path, sizeof path, "%s/app_morse%s.ppm", dir, typing ? "_type" : "");
			dump(path);
		}

		APP_WEATHER.enter();
		APP_WEATHER.tick(true);
		if (listening != 16247500u) {
			printf("WEATHER did not choose the strongest\n");
			bad++;
		}
		snprintf(path, sizeof path, "%s/app_weather.ppm", dir);
		dump(path);
		APP_WEATHER.key(KEY_ACT_DOWN);       /* WX2, then past the ends */
		if (listening != 16240000u || (APP_WEATHER.key(KEY_7), listening != 16252500u)
		    || (APP_WEATHER.key(KEY_ACT_UP), listening != 16255000u)) {
			printf("WEATHER keys\n");
			bad++;
		}
		APP_HEARD.enter();
		APP_HEARD.tick(true);
		APP_HEARD.key(KEY_ACT_DOWN);
		APP_HEARD.key(KEY_ACT_DOWN);
		snprintf(path, sizeof path, "%s/app_heard.ppm", dir);
		dump(path);
		if (APP_HEARD.key(KEY_ACT_MENU) != APPS_CHANNEL || gAppsChannel != 21 || (APP_HEARD.key(KEY_ACT_UP), APP_HEARD.key(KEY_ACT_MENU)) != APPS_TUNE
		    || gAppsTune != 14652000u || (APP_HEARD.key(KEY_0), APP_HEARD.key(KEY_ACT_MENU)) != APPS_STAY) {
			printf("HEARD keys\n");
			bad++;
		}

		/* the main screen reading Morse on the bottom line */
		{
			static UiMain_t m;
			memset(&m, 0, sizeof m);
			side(&m.side[0], 14405000u, "", UI_TONE_NONE, "");
			side(&m.side[1], 44600625u, "CH-003 PMR3", UI_TONE_CTCSS, "88.5");
			m.side[0].state = UI_STATE_RX;
			m.side[0].meter = 5;
			m.side[0].squelch = 3; m.side[1].squelch = 3; m.battery = 3;
			strcpy(m.bottom, "CW CQ DE W1AW K");
			m.bottom_color = COLOR_ACCENT;
			UI_MainDraw(&m, true);
			snprintf(path, sizeof path, "%s/main_cw.ppm", dir);
			dump(path);
		}
	}

	if (dual_scenes(dir))
		return 1;
	if (simple_scenes(dir))
		return 1;
	if (single_scenes(dir))
		return 1;
	if (label_scenes(dir))
		return 1;
	if (bar_walk())
		return 1;

	if (bad) {
		printf("FAIL: %u pixels or windows off the screen\n", bad);
		return 1;
	}
	printf("ui_preview: all passed\n");
	return 0;
}
