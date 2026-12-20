/* Open-UV5R-Mini: the apps' screens. See ui/screen_apps.h. */
#include "ui/screen_apps.h"
#include "app/apps.h"
#include "ui/screen_main.h"
#include "driver/st7735s.h"
#include "ui/helper.h"
#include "ui/theme.h"
#include "ui/userfont.h"
#include "ui/keyline.h"
#include "radio/rds.h"

RDS_AT_DEFINE;                           /* personal build: where the main loop is, for RDS (radio/rds.h) */
#include "ui/status.h"

static unsigned text_len(const char *s)
{
	unsigned n = 0;
	while (s && s[n])
		n++;
	return n;
}

/* F, the title, the app's own text and the battery, as on every screen (ui/status.h) */
static void title_bar(const char *title, const char *right)
{
	UI_TitleBar(title, right);
}

/* ------------------------------------------------------------------------------------------- spectrum */
void UI_SpectrumFrame(const char *step, const char *left, const char *centre, const char *right)
{
	ST7735S_FillRect(0, 0, LCD_WIDTH, LCD_HEIGHT, COLOR_BG);
	title_bar("SPECTRUM", step);
	ST7735S_FillRect(0, (uint8_t)(UI_SPECTRUM_TOP + UI_SPECTRUM_H), LCD_WIDTH, 1, COLOR_DIM);
	UI_PrintString(left, 0, 99, COLOR_DIM, COLOR_BG, 1);
	UI_PrintString(centre, (uint8_t)(64 - 3 * text_len(centre)), 99, COLOR_TEXT, COLOR_BG, 1);
	UI_PrintString(right, (uint8_t)(128 - 6 * text_len(right)), 99, COLOR_DIM, COLOR_BG, 1);
	for (uint8_t i = 0; i < UI_SPECTRUM_N; i++)
		UI_SpectrumBar(i, 0, false);
}

void UI_SpectrumPeak(const char *text, bool warn)
{
	UI_PrintPadded(text, 0, 113, warn ? COLOR_WARN : COLOR_INFO, COLOR_BG, 21);
}

void UI_SpectrumBar(uint8_t i, uint8_t h, bool peak)
{
	uint8_t x = (uint8_t)(i * (LCD_WIDTH / UI_SPECTRUM_N)), w = LCD_WIDTH / UI_SPECTRUM_N;

	if (i >= UI_SPECTRUM_N)
		return;
	if (h > UI_SPECTRUM_H)
		h = UI_SPECTRUM_H;
	if (h < UI_SPECTRUM_H)
		ST7735S_FillRect(x, UI_SPECTRUM_TOP, w, (uint8_t)(UI_SPECTRUM_H - h), COLOR_BG);
	if (i == UI_SPECTRUM_N / 2 && h < UI_SPECTRUM_H - 4)   /* the centre, where the VFO is: a tick at the top */
		ST7735S_FillRect(x, UI_SPECTRUM_TOP, w, 4, COLOR_DIM);
	if (h)
		ST7735S_FillRect(x, (uint8_t)(UI_SPECTRUM_TOP + UI_SPECTRUM_H - h), w, h, peak ? COLOR_WARN : COLOR_RX);
}

/* ------------------------------------------------------------------------------------------- signal meter */
static UiMeter_t s_meter_shown;

static int differ(const char *a, const char *b)
{
	while (*a && *a == *b)
		a++, b++;
	return *a != *b;
}

static uint8_t meter_x(int16_t dbm)                /* -130..-40 dBm across 4..124 */
{
	int v = dbm < -130 ? -130 : dbm > -40 ? -40 : dbm;
	return (uint8_t)(4 + (v + 130) * 120 / 90);
}

void UI_MeterDraw(const UiMeter_t *m, bool full)
{
	const UiMeter_t *o = &s_meter_shown;
	char b[8];

	if (full) {
		ST7735S_FillRect(0, 0, LCD_WIDTH, LCD_HEIGHT, COLOR_BG);
		UI_PrintString("DBM", 104, 20, COLOR_DIM, COLOR_BG, 1);
		ST7735S_FillRect(0, 59, LCD_WIDTH, 1, COLOR_BAR);
		ST7735S_FillRect(0, 112, LCD_WIDTH, 1, COLOR_BAR);
	}
	if (full || differ(m->left, o->left) || differ(m->right, o->right))
		title_bar(m->left, m->right);
	if (full || m->dbm != o->dbm || m->open != o->open || m->tx != o->tx) {
		/* the level, large: "-87" (scale 3, 18 px a character) */
		char *p = b;
		int v = m->dbm;
		if (v < 0) {
			*p++ = '-';
			v = -v;
		}
		if (v >= 100)
			*p++ = (char)('0' + v / 100);
		*p++ = (char)('0' + v / 10 % 10);
		*p++ = (char)('0' + v % 10);
		*p = 0;
		ST7735S_FillRect(4, 16, 96, 24, COLOR_BG);
		if (m->tx)
			UI_PrintString("TX", 4, 16, COLOR_TX, COLOR_BG, 3);
		else
			UI_PrintString(b, 4, 16, m->open ? COLOR_RX : COLOR_TEXT, COLOR_BG, 3);
	}
	if (full || m->sunits[0] != o->sunits[0] || m->sunits[1] != o->sunits[1] || m->sunits[3] != o->sunits[3]
	    || m->sunits[4] != o->sunits[4])
		UI_PrintPadded(m->sunits, 98, 32, COLOR_INFO, COLOR_BG, 5);
	if (full || m->dbm != o->dbm || m->peak_dbm != o->peak_dbm) {
		uint8_t x = meter_x(m->dbm), pk = meter_x(m->peak_dbm);
		ST7735S_FillRect(4, 48, 120, 8, COLOR_FAINT);
		ST7735S_FillRect(4, 48, (uint8_t)(x - 4), 8, m->dbm >= -93 ? COLOR_WARN : COLOR_RX);   /* S9 and up: yellow */
		ST7735S_FillRect(pk > 5 ? (uint8_t)(pk - 1) : 4, 46, 2, 12, COLOR_TX);
	}
	/* history: redrawn whole when it changes (124 columns of at most 50 rows) */
	if (full || m->hist_n != o->hist_n || m->hist[UI_METER_HIST - 1] != o->hist[UI_METER_HIST - 1]
	    || m->hist[0] != o->hist[0]) {
		for (int i = 0; i < UI_METER_HIST; i++) {
			uint8_t h = i < m->hist_n ? m->hist[i] : 0, x = (uint8_t)(2 + i);
			if (h > 50)
				h = 50;
			if (h < 50)
				ST7735S_FillRect(x, 61, 1, (uint8_t)(50 - h), COLOR_BG);
			if (h)
				ST7735S_FillRect(x, (uint8_t)(111 - h), 1, h, COLOR_ACCENT);
		}
	}
	if (m->bottom[0]) {
		if (full || differ(m->bottom, o->bottom))
			UI_PrintPadded(m->bottom, 2, 116, COLOR_WARN, COLOR_BG, 21);
	} else if (full || o->bottom[0] || m->peak_dbm != o->peak_dbm || m->tick_sound != o->tick_sound) {
		char t[22], *p = t;
		const char *q = "PEAK ";
		int v = m->peak_dbm < 0 ? -m->peak_dbm : m->peak_dbm;
		while (*q)
			*p++ = *q++;
		if (m->peak_dbm < 0)
			*p++ = '-';
		if (v >= 100)
			*p++ = (char)('0' + v / 100);
		*p++ = (char)('0' + v / 10 % 10);
		*p++ = (char)('0' + v % 10);
		q = m->tick_sound ? "  TICK ON" : "  TICK OFF";
		while (*q)
			*p++ = *q++;
		*p = 0;
		UI_PrintPadded(t, 2, 116, COLOR_DIM, COLOR_BG, 21);
	}
	s_meter_shown = *m;
}

/* ------------------------------------------------------------------------------------------- info page */
static uint16_t fm_mix(uint16_t b, uint16_t a, int num, int den);
static void fm_box(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint16_t fill);

void UI_InfoDraw(const UiInfo_t *p, bool full)
{
	/* personal build: the rows on a panel in the accent's faint tint, as the RDS page's (labels DIM, values TEXT) */
	uint16_t tint = fm_mix(COLOR_BG, COLOR_ACCENT, 1, 6);
	int      last = -1;

	for (int r = 0; r < UI_INFO_ROWS; r++)
		if (p->label[r])
			last = r;
	if (full) {
		ST7735S_FillRect(0, 0, LCD_WIDTH, LCD_HEIGHT, COLOR_BG);
		title_bar(p->title, 0);
		if (last >= 0)
			fm_box(0, 13, LCD_WIDTH, (uint8_t)(12 + 11 * last), tint);
	}
	for (int r = 0; r < UI_INFO_ROWS; r++) {
		uint8_t y = (uint8_t)(15 + 11 * r);
		if (!p->label[r])
			continue;
		if (full)
			UI_PrintString(p->label[r], 3, y, COLOR_DIM, tint, 1);
		UI_PrintPadded(p->value[r] ? p->value[r] : "", 56, y, COLOR_TEXT, tint, 12);
	}
	if (full && p->hint) {
		bool keys = false;                /* personal build: "KEY WORD|KEY WORD" as FM RADIO's key badges */

		for (const char *q = p->hint; *q; q++)
			keys = keys || *q == '|';
		if (keys)
			UI_KeyLine(p->hint, 116);
		else
			UI_PrintString(p->hint, 2, 118, COLOR_DIM, COLOR_BG, 1);
	}
}

/* ------------------------------------------------------------------------------------------- games */
void UI_GameFrame(const char *title)
{
	ST7735S_FillRect(0, 0, LCD_WIDTH, LCD_HEIGHT, COLOR_BG);
	title_bar(title, 0);
	/* the board: UI_GAME_W x UI_GAME_H cells from (1, 12), with a frame round it */
	ST7735S_FillRect(0, 11, LCD_WIDTH, 1, COLOR_DIM);
	ST7735S_FillRect(0, (uint8_t)(12 + UI_GAME_H * UI_GAME_CELL), LCD_WIDTH, 1, COLOR_DIM);
}

void UI_GameCell(uint8_t x, uint8_t y, uint16_t color)
{
	if (x >= UI_GAME_W || y >= UI_GAME_H)
		return;
	ST7735S_FillRect((uint8_t)(1 + x * UI_GAME_CELL), (uint8_t)(12 + y * UI_GAME_CELL), UI_GAME_CELL - 1,
	                 UI_GAME_CELL - 1, color);
}

void UI_GameScore(const char *text)
{
	UI_TitleRight(text, COLOR_WARN);
}

/* ------------------------------------------------------------------------------------------- FM radio */
/* What is on the screen now, to draw only what changed: the FM screen or the RDS page, never both, so they share it.
 * s_shown_rds says whose it is; the other's drawing starts again whole. */
static union {
	UiFm_t  fm;
	UiRds_t rds;
} s_shown;
static bool s_shown_rds;
#define s_fm_shown  s_shown.fm
#define s_rds_shown s_shown.rds

static uint16_t fm_mix(uint16_t b, uint16_t a, int num, int den);
static void fm_box(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint16_t fill);
static uint8_t fm_pill(uint8_t x, uint8_t y, const char *t, uint16_t fill, uint16_t fg);
static uint8_t fm_tag(uint8_t x, uint8_t y, const char *t, uint16_t fill, uint16_t fg);
static void fm_row_end(uint8_t x, uint8_t y);

#define RDS_PS_Y   13u                   /* the station's name */
#define RDS_TAGS_Y 37u
#define RDS_RT_Y   48u                   /* the radio text, 3 lines */
#define RDS_ROWS_Y 80u                   /* PI, PTYN, TIME, AF */

/* Personal build: the station's name in the channel name's font (THEME's NAME), centred in a panel's 124 x 18 from y,
 * as the main screen's names; the built-in font twice as large when there is none or the name does not fit. */
static void fm_name(const char *s, unsigned n, uint8_t y, uint16_t fg, uint16_t bg)
{
	if (UFONT_Ready() && n * UFONT_Width() <= 124u && UFONT_Height() <= 18u)
		(void)UFONT_Print(s, (uint8_t)((LCD_WIDTH - n * UFONT_Width()) / 2u), (uint8_t)(y + (18u - UFONT_Height()) / 2u),
		                  fg, bg, (uint8_t)n);
	else
		UI_PrintString(s, (uint8_t)(n * 12u < LCD_WIDTH ? (LCD_WIDTH - n * 12u) / 2u : 0u), (uint8_t)(y + 1u), fg, bg, 2);
}

/* a line of the radio text: in the NAME font too when 21 of its letters fit the line and 9 rows (a narrow font) */
static void fm_text(const char *s, uint8_t x, uint8_t y, uint16_t fg, uint16_t bg)
{
	if (UFONT_Ready() && 21u * UFONT_Width() <= 126u && UFONT_Height() <= 9u) {
		ST7735S_FillRect(x, y, (uint8_t)(LCD_WIDTH - 1u - x), UFONT_Height(), bg);
		(void)UFONT_Print(s, x, y, fg, bg, 21);
	} else
		UI_PrintPadded(s, x, y, fg, bg, 21);
}

static void rds_draw(const UiRds_t *r, bool full);

void UI_RdsDraw(const UiRds_t *r, bool full)   /* personal build: noted as drawing for RDS's lateness (gRdsAt) */
{
	uint8_t at = gRdsAt;

	gRdsAt = 'D';
	rds_draw(r, full);
	gRdsAt = at;
}

static void rds_draw(const UiRds_t *r, bool full)
{
	const UiRds_t *o = &s_rds_shown;
	uint16_t tint = fm_mix(COLOR_BG, COLOR_ACCENT, 1, 6);

	if (!s_shown_rds) {                  /* the copy was the FM screen's */
		s_shown_rds = true;
		full = true;
	}
	if (full) {
		ST7735S_FillRect(0, 0, LCD_WIDTH, LCD_HEIGHT, COLOR_BG);
		fm_box(0, RDS_PS_Y, LCD_WIDTH, 22, tint);
		fm_box(0, RDS_RT_Y, LCD_WIDTH, 30, tint);
		fm_box(0, RDS_ROWS_Y, LCD_WIDTH, 38, tint);
	}
	if (full || differ(r->right, o->right))
		title_bar("RDS", r->right);
	if (full || differ(r->line[0], o->line[0])) {   /* the name, large, centred on its letters */
		unsigned n = text_len(r->line[0]);
		while (n && r->line[0][n - 1u] == ' ')
			n--;
		ST7735S_FillRect(2, (uint8_t)(RDS_PS_Y + 2u), 124, 18, tint);
		if (n)
			fm_name(r->line[0], n, (uint8_t)(RDS_PS_Y + 2u), COLOR_TEXT, tint);
		else
			UI_PrintString("NO NAME YET", 31, (uint8_t)(RDS_PS_Y + 7u), COLOR_DIM, tint, 1);
	}
	if (full || differ(r->line[1], o->line[1])) {   /* tags: the call sign, the type, TP, TA, MUSIC */
		const char *p = r->line[1];
		uint8_t x = 1;
		unsigned i = 0;
		if (full)
			ST7735S_FillRect(0, RDS_TAGS_Y, 1, 9, COLOR_BG);
		while (*p) {
			char t[10];
			unsigned n = 0;
			while (*p && *p != '|' && n < sizeof t - 1u)
				t[n++] = *p++;
			t[n] = 0;
			if (*p == '|')
				p++;
			if (!n || x + 6u * n + 3u > LCD_WIDTH)
				break;
			x = fm_tag(x, RDS_TAGS_Y, t, i == 0 ? COLOR_ACCENT : i == 1 ? COLOR_INFO : COLOR_FAINT,
			           i < 2 ? COLOR_BG : COLOR_TEXT);
			i++;
		}
		fm_row_end(x, RDS_TAGS_Y);
	}
	for (int i = 0; i < 3; i++)                      /* the radio text */
		if (full || differ(r->line[2 + i], o->line[2 + i]))
			fm_text(r->line[2 + i], 1, (uint8_t)(RDS_RT_Y + 2u + 9u * (unsigned)i), COLOR_INFO, tint);
	for (int i = 0; i < 4; i++)                      /* rows: the label dim, its value after it */
		if (full || differ(r->line[5 + i], o->line[5 + i])) {
			const char *v = r->line[5 + i];
			char l[6];
			unsigned n = 0;
			uint8_t y = (uint8_t)(RDS_ROWS_Y + 2u + 9u * (unsigned)i);
			while (*v && *v != '|' && n < sizeof l - 1u)
				l[n++] = *v++;
			l[n] = 0;
			if (*v == '|')
				v++;
			UI_PrintPadded(l, 2, y, COLOR_DIM, tint, 5);
			UI_PrintPadded(*v ? v : "-", 32, y, COLOR_TEXT, tint, 15);
		}
	if (full || differ(r->line[10], o->line[10])) {   /* the decoder's tags, when they change */
		uint8_t x = 1;
		if (full)
			ST7735S_FillRect(0, 119, LCD_WIDTH, 9, COLOR_BG);
		x = fm_tag(x, 119, "SYNC", r->line[10][0] == '1' ? COLOR_RX : COLOR_FAINT,
		           r->line[10][0] == '1' ? COLOR_BG : COLOR_DIM);
		(void)fm_tag(x, 119, "PILOT", r->line[10][1] == '1' ? COLOR_RX : COLOR_FAINT,
		             r->line[10][1] == '1' ? COLOR_BG : COLOR_DIM);
	}
	if (full || differ(r->line[9], o->line[9]))       /* its count, written over itself */
		UI_PrintPadded(r->line[9], 67, 120, COLOR_DIM, COLOR_BG, 10);   /* after SYNC and PILOT */
	s_rds_shown = *r;
}

/* FM RADIO in the main screen's look (personal build, 2026-12-19): the frequency on a panel in the accent's faint
 * tint with the level under it in segments, tags for stereo, volume and RDS, and the station on a second panel (its
 * name large, the radio text under it), or the start's diagnostics there while they last. Corners rounded off as the
 * tags. Only what changed is drawn again. */
static uint16_t fm_mix(uint16_t b, uint16_t a, int num, int den)
{
	static const uint16_t MASK[3] = { 0xF800, 0x07E0, 0x001F };
	uint16_t out = 0;

	for (unsigned i = 0; i < 3; i++) {
		int cb = b & MASK[i], ca = a & MASK[i];
		out |= (uint16_t)((cb + (ca - cb) * num / den) & MASK[i]);
	}
	return out;
}

static void fm_box(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint16_t fill)
{
	ST7735S_FillRect(x, y, w, h, fill);
	ST7735S_FillRect(x, y, 1, 1, COLOR_BG);
	ST7735S_FillRect((uint8_t)(x + w - 1), y, 1, 1, COLOR_BG);
	ST7735S_FillRect(x, (uint8_t)(y + h - 1), 1, 1, COLOR_BG);
	ST7735S_FillRect((uint8_t)(x + w - 1), (uint8_t)(y + h - 1), 1, 1, COLOR_BG);
}

static uint8_t fm_pill(uint8_t x, uint8_t y, const char *t, uint16_t fill, uint16_t fg)
{
	uint8_t w = (uint8_t)(6u * text_len(t) + 3u);

	fm_box(x, y, w, 9, fill);
	UI_PrintString(t, (uint8_t)(x + 2), (uint8_t)(y + 1), fg, fill, 1);
	return (uint8_t)(x + w + 3u);
}

/* a tag in a row drawn over the one before, without clearing it first (no flash): the gap after it cleared, and at the
 * end of the row whatever is left of a longer row */
static uint8_t fm_tag(uint8_t x, uint8_t y, const char *t, uint16_t fill, uint16_t fg)
{
	x = fm_pill(x, y, t, fill, fg);
	ST7735S_FillRect((uint8_t)(x - 3u), y, 3, 9, COLOR_BG);
	return x;
}

static void fm_row_end(uint8_t x, uint8_t y)
{
	if (x < LCD_WIDTH)
		ST7735S_FillRect(x, y, (uint8_t)(LCD_WIDTH - x), 9, COLOR_BG);
}

static uint8_t  s_fm_drawn[UI_SCOPE_N]; /* BARS, WAVE: each column's height as drawn; 0xFF: not drawn */
static uint8_t  s_fm_next;               /* the column to look at next */
#define FM_COLS_A_CALL UI_SCOPE_N        /* columns looked at a call: all of them (personal build, 2026-12-19: 8 a call
                                          * drew a frame over 5 ticks while BARS and WAVE move every 60 ms, so a pass
                                          * showed half old, half new; only the changed ones are drawn, a few ms) */
static const bool s_fm_bars = true;     /* personal build (2026-12-19): FM RADIO shows BARS always, whatever SCOPE SHOWS
                                          * says for the main screen */

#define FM_TOP_Y   13u                   /* the frequency's panel */
#define FM_TOP_H   33u                   /* 2 more for the signal bar, 4 rows high (FM RADIO 2.8) */
#define FM_LVL_H   4u                    /* the signal bar's segments: 3 wide, this high */
#define FM_VIS_Y   48u                   /* the bars or the wave, or the dial */
#define FM_VIS_H   20u
#define FM_TAGS_Y  70u
#define FM_RDS_Y   82u                   /* the station's panel */
#define FM_RDS_H   32u
#define FM_HALF    9u                    /* the wave's half height on the panel */

static uint16_t fm_step_color(unsigned h, unsigned top)
{
	return h * 10u >= top * 9u ? COLOR_TX : h * 10u >= top * 7u ? COLOR_WARN : COLOR_RX;
}

/* the panel under the frequency: the signal in 30 segments (LEVEL), or the sound as bars or a wave */
static void fm_vis(const UiFm_t *f, bool full, uint16_t tint)
{
	const uint8_t mid = FM_VIS_Y + FM_VIS_H / 2u;
	uint16_t off = fm_mix(tint, COLOR_DIM, 1, 4);

	(void)f;
	/* the main screen's own wave or bars (app.c wave_tick), its colors, taller; drawn whole only after a full drawing,
	 * else a few columns a call and only those that changed: the RDS is decoded in the time between (gSystemIdle) */
	const uint8_t *col = APP_ScopeCols(s_fm_bars);
	unsigned n = full ? UI_SCOPE_N : FM_COLS_A_CALL;
	if (full)
		for (unsigned i = 0; i < UI_SCOPE_N; i++)
			s_fm_drawn[i] = 0xFF;
	for (unsigned k = 0; k < n; k++) {
		unsigned i = s_fm_next;
		unsigned h = col[i] > UI_WAVE_MAX ? UI_WAVE_MAX : col[i];
		unsigned px = (h * FM_HALF + UI_WAVE_MAX / 2u) / UI_WAVE_MAX;
		s_fm_next = (uint8_t)((s_fm_next + 1u) % UI_SCOPE_N);
		if (s_fm_drawn[i] == px)
			continue;
		uint16_t c = h * 6u >= UI_WAVE_MAX * 5u ? COLOR_TX : h * 3u >= UI_WAVE_MAX * 2u ? COLOR_WARN : COLOR_RX;
		uint8_t x = (uint8_t)(1u + 3u * i);
		if (s_fm_drawn[i] == 0xFF || px < s_fm_drawn[i])   /* lower than before: the rest of it cleared, all the
		                                                     * 2 * FM_HALF + 1 rows a column can take (mid +-9: 49-67) */
			ST7735S_FillRect(x, (uint8_t)(mid - FM_HALF), 2, 2u * FM_HALF + 1u, tint);
		ST7735S_FillRect(x, (uint8_t)(mid - px), 2, (uint8_t)(2u * px + 1u), px ? c : off);
		s_fm_drawn[i] = (uint8_t)px;
	}
}

/* DIAL (FM RADIO 2.8, personal build): the panel as an old radio's scale. The part of the band the station is in,
 * 88-108 MHz (from 87.0 up) or 64-88 below, on 110 pixels from x 8: a line with a tick each MHz under it (long at
 * the 4 MHz with a number, medium at the other even ones, short at the odd), the numbers under the ticks, and a
 * needle in the transmit color: a pointer 5 pixels wide at the top and a shaft that ends over the numbers, so that
 * it never covers a digit. t is the frequency in 100 kHz. */
#define FM_DIAL_NEEDLE 9u                /* the needle's rows from FM_VIS_Y + 1: y 49-57, as far as the long ticks; the
                                          * numbers are y 59-65 */
#define FM_DIAL_X0 8u
#define FM_DIAL_W  110u

static unsigned dial_lo(unsigned t) { return t < 870u ? 64u : 88u; }

static uint8_t dial_x(unsigned lo, unsigned t)
{
	unsigned span = lo == 64u ? 240u : 200u;   /* the scale's 110 pixels in 100 kHz; a tenth of it is 11 pixels */

	return (uint8_t)(((t + span / 10u - lo * 10u) * FM_DIAL_W + span / 2u) / span + FM_DIAL_X0 - FM_DIAL_W / 10u);
}

/* the scale's columns x0..x1 without the needle: the panel, the line and the ticks; with nums all the panel's rows
 * and the numbers, else only the rows the needle takes (the ticks end inside them) */
static void dial_scale(uint8_t x0, uint8_t x1, unsigned lo, uint16_t tint, bool nums)
{
	unsigned hi = lo == 64u ? 88u : 108u;

	ST7735S_FillRect(x0, (uint8_t)(FM_VIS_Y + 1u), (uint8_t)(x1 - x0 + 1u), nums ? 18 : FM_DIAL_NEEDLE, tint);
	ST7735S_FillRect(x0, (uint8_t)(FM_VIS_Y + 2u), (uint8_t)(x1 - x0 + 1u), 1, COLOR_DIM);
	for (unsigned m = lo; m <= hi; m++) {
		uint8_t x = dial_x(lo, m * 10u);
		bool num = (m - lo) % 4u == 0;

		if (x >= x0 && x <= x1)
			ST7735S_FillRect(x, (uint8_t)(FM_VIS_Y + 3u), 1, num ? 7 : m % 2u ? 3 : 5, num ? COLOR_TEXT : COLOR_DIM);
		if (num && nums) {
			char t[4];
			unsigned n = m >= 100u ? 3u : 2u;
			uint8_t lx = (uint8_t)(x - (n == 3u ? 8u : 5u));   /* centered under its tick */

			t[0] = (char)('0' + m / 100u);
			t[n - 2u] = (char)('0' + m / 10u % 10u);
			t[n - 1u] = (char)('0' + m % 10u);
			t[n] = 0;
			UI_PrintString(t, lx, (uint8_t)(FM_VIS_Y + 11u), COLOR_TEXT, tint, 1);
		}
	}
}

/* fresh: the panel was just drawn empty. Else only the needle moves: the five columns it stood on are drawn again,
 * down to its end (the numbers are never touched); the other half of the band draws the panel again */
static void fm_dial(unsigned t, unsigned was, bool fresh, uint16_t tint)
{
	unsigned lo = dial_lo(t);
	uint8_t x = dial_x(lo, t);

	if (!fresh && dial_lo(was) != lo) {
		fm_box(0, FM_VIS_Y, LCD_WIDTH, FM_VIS_H, tint);
		fresh = true;
	}
	if (fresh)
		dial_scale(1, 126, lo, tint, true);
	else if (dial_x(lo, was) == x)
		return;
	else
		dial_scale((uint8_t)(dial_x(lo, was) - 2u), (uint8_t)(dial_x(lo, was) + 2u), lo, tint, false);   /* x is 3..118 */
	ST7735S_FillRect(x, (uint8_t)(FM_VIS_Y + 1u), 1, FM_DIAL_NEEDLE, COLOR_TX);
	ST7735S_FillRect((uint8_t)(x - 2u), (uint8_t)(FM_VIS_Y + 1u), 5, 1, COLOR_TX);
	ST7735S_FillRect((uint8_t)(x - 1u), (uint8_t)(FM_VIS_Y + 2u), 3, 1, COLOR_TX);
}

/* the bottom line: keys in tags with their words ("= SEEK|A/B RDS|* VOL"), the last at the right edge, or a line of text */
static void fm_bottom(const UiFm_t *f)
{
	const char *p = f->bottom;
	bool keys = false;

	for (const char *q = p; *q; q++)
		keys = keys || *q == '|';
	if (!keys) {
		UI_PrintPadded(p, 1, 117, f->bottom_warn ? COLOR_WARN : COLOR_DIM, COLOR_BG, 21);
		return;
	}
	UI_KeyLine(p, 116);
}

/* ui/keyline.h: FM RADIO's bottom line, for every screen of the system (personal build) */
void UI_KeyLine(const char *p, uint8_t y) { UI_KeyLineIn(p, y, COLOR_BG, 1, LCD_WIDTH); }

/* the same between x0 and x1 on another background (a display window, ui/screen_menu.c) */
void UI_KeyLineIn(const char *p, uint8_t y, uint16_t bg, uint8_t x0, uint8_t x1)
{
	uint8_t x = x0;
	bool right = *p == '|';              /* "|EXIT BACK": one key, at the right */

	ST7735S_FillRect((uint8_t)(x0 - 1u), (uint8_t)(y - 1u), (uint8_t)(x1 - x0 + 1u), 11, bg);
	if (right)
		p++;
	while (*p && x < x1) {
		char k[10], w[12];
		unsigned n = 0, m = 0;
		if ((*p < 'A' || *p > 'Z') && p[1] >= 'A' && p[1] <= 'Z')
			k[n++] = *p++;               /* a key of one sign, its word straight after it: "=SEEK" */
		else
			while (*p && *p != ' ' && *p != '|' && n < sizeof k - 1u) {
				k[n++] = *p == '_' ? ' ' : *p;
				p++;
			}
		k[n] = 0;
		while (*p == ' ')
			p++;
		while (*p && *p != '|' && m < sizeof w - 1u)
			w[m++] = *p++;
		w[m] = 0;
		if (*p == '|')
			p++;
		if (!*p && (x > x0 || right))    /* the last of several: at the right, as the screen's other key lines */
			x = (uint8_t)(x1 - 6u * (n + m) - (m ? 5u : 3u));
		{
			uint8_t w0 = (uint8_t)(6u * n + 3u);   /* the key's badge, its corners cut to the background */

			ST7735S_FillRect(x, y, w0, 9, COLOR_ACCENT);
			ST7735S_FillRect(x, y, 1, 1, bg);
			ST7735S_FillRect((uint8_t)(x + w0 - 1u), y, 1, 1, bg);
			ST7735S_FillRect(x, (uint8_t)(y + 8u), 1, 1, bg);
			ST7735S_FillRect((uint8_t)(x + w0 - 1u), (uint8_t)(y + 8u), 1, 1, bg);
			UI_PrintString(k, (uint8_t)(x + 2u), (uint8_t)(y + 1u), COLOR_BG, COLOR_ACCENT, 1);
			x = (uint8_t)(x + w0 + 2u);
		}
		UI_PrintString(w, x, (uint8_t)(y + 1u), COLOR_DIM, bg, 1);
		x = (uint8_t)(x + 6u * m + 3u);
	}
}

static void fm_draw(const UiFm_t *f, bool full);

void UI_FmDraw(const UiFm_t *f, bool full)     /* personal build: noted as drawing for RDS's lateness (gRdsAt) */
{
	uint8_t at = gRdsAt;

	gRdsAt = 'D';
	fm_draw(f, full);
	gRdsAt = at;
}

static void fm_draw(const UiFm_t *f, bool full)
{
	const UiFm_t *o = &s_fm_shown;
	uint16_t tint = fm_mix(COLOR_BG, COLOR_ACCENT, 1, 6);

	if (s_shown_rds) {                   /* the copy was the RDS page's */
		s_shown_rds = false;
		full = true;
	}
	bool diag = f->diag[0][0] || f->diag[1][0] || f->diag[2][0];
	bool was_diag = o->diag[0][0] || o->diag[1][0] || o->diag[2][0];
	bool rds = f->ps[0] != 0, was_rds = o->ps[0] != 0;
	bool panel = full;                   /* the panel under the frequency from nothing: BARS to DIAL or back */
	/* an FM RADIO module from before 2.8 (2.7, or one the Apps page built) has no dial: these 2 bytes are then
	 * whatever lies after its UiFm_t. Outside the band it is the bars; nothing else may reach dial_x */
	unsigned dial = f->dial >= 640u && f->dial <= 1080u ? f->dial : 0u;
	if (!full && (dial != 0) != (o->dial != 0)) {
		fm_box(0, FM_VIS_Y, LCD_WIDTH, FM_VIS_H, tint);
		panel = true;
	}
	if (full) {
		ST7735S_FillRect(0, 0, LCD_WIDTH, LCD_HEIGHT, COLOR_BG);
		title_bar("FM RADIO", f->clock[0] ? f->clock : 0);
		fm_box(0, FM_TOP_Y, LCD_WIDTH, FM_TOP_H, tint);
		fm_box(0, FM_VIS_Y, LCD_WIDTH, FM_VIS_H, tint);
	}
	if (full || differ(f->freq, o->freq)) {
		unsigned n = text_len(f->freq);
		ST7735S_FillRect(2, (uint8_t)(FM_TOP_Y + 2u), 124, 25, tint);
		UI_PrintString(f->freq, (uint8_t)(n * 18u < 104u ? (104u - n * 18u) / 2u : 0u), (uint8_t)(FM_TOP_Y + 3u),
		               COLOR_TEXT, tint, 3);
		UI_PrintString("MHZ", 104, (uint8_t)(FM_TOP_Y + 17u), COLOR_DIM, tint, 1);
	}
	if (full || f->level != o->level || f->level_pk != o->level_pk) {   /* the signal, thin, under the frequency */
		unsigned lit = f->level >= 100u ? 30u : f->level * 30u / 100u;
		unsigned pk = f->level_pk >= 100u ? 30u : f->level_pk * 30u / 100u;   /* personal build: the peak hold, white */
		for (unsigned i = 0; i < 30u; i++)
			ST7735S_FillRect((uint8_t)(4u + 4u * i), (uint8_t)(FM_TOP_Y + FM_TOP_H - 1u - FM_LVL_H), 3, FM_LVL_H,
			                 i < lit ? fm_step_color(i, 30u) : pk > lit && i + 1u == pk ? COLOR_TEXT
			                 : fm_mix(tint, COLOR_DIM, 1, 4));
	}
	if (dial)
		fm_dial(dial, o->dial, panel, tint);
	else
		fm_vis(f, panel, tint);
	if (!full && differ(f->clock, o->clock))
		UI_TitleRight(f->clock, COLOR_DIM);   /* the station's time, when RDS sends it */
	if (full || f->stereo != o->stereo || rds != was_rds || differ(f->call, o->call) || differ(f->pty, o->pty)) {
		/* STEREO or MONO, the call sign (RDS for a name with none yet), the programme type; the volume is the knob's */
		uint8_t x = 2;
		if (full)
			ST7735S_FillRect(0, FM_TAGS_Y, 2, 9, COLOR_BG);
		x = fm_tag(x, FM_TAGS_Y, f->stereo ? "STEREO" : "MONO", f->stereo ? COLOR_RX : COLOR_FAINT,
		           f->stereo ? COLOR_BG : COLOR_TEXT);
		if (f->call[0])
			x = fm_tag(x, FM_TAGS_Y, f->call, COLOR_ACCENT, COLOR_BG);
		else if (rds)
			x = fm_tag(x, FM_TAGS_Y, "RDS", COLOR_ACCENT, COLOR_BG);
		if (f->pty[0] && x + 6u * text_len(f->pty) + 3u <= LCD_WIDTH)
			x = fm_tag(x, FM_TAGS_Y, f->pty, COLOR_INFO, COLOR_BG);
		fm_row_end(x, FM_TAGS_Y);
	}
	if (full || diag != was_diag) {
		fm_box(0, FM_RDS_Y, LCD_WIDTH, FM_RDS_H, tint);
		full = true;                     /* everything on the panel again */
	}
	if (diag) {
		for (int i = 0; i < 3; i++)
			if (full || differ(f->diag[i], o->diag[i]))
				UI_PrintPadded(f->diag[i], 1, (uint8_t)(FM_RDS_Y + 2u + 10u * (unsigned)i), COLOR_DIM, tint, 21);
	} else {
		if (f->title[0]) {               /* personal build: the radio text scrolls large in the name's place */
			if (full || !o->title[0])
				ST7735S_FillRect(2, (uint8_t)(FM_RDS_Y + 2u), 124, 18, tint);
			if (full || differ(f->title, o->title)) {
				if (UFONT_Ready() && 10u * UFONT_Width() <= 124u && UFONT_Height() <= 18u)
					(void)UFONT_Print(f->title, (uint8_t)(2u + (124u - 10u * UFONT_Width()) / 2u),
					                  (uint8_t)(FM_RDS_Y + 2u + (18u - UFONT_Height()) / 2u), COLOR_TEXT, tint, 10);
				else
					UI_PrintString(f->title, 4, (uint8_t)(FM_RDS_Y + 3u), COLOR_TEXT, tint, 2);
			}
		} else if (full || o->title[0] || differ(f->ps, o->ps)) {
			unsigned n = text_len(f->ps);
			while (n && f->ps[n - 1u] == ' ')   /* centred on the name, not its padding */
				n--;
			ST7735S_FillRect(2, (uint8_t)(FM_RDS_Y + 2u), 124, 18, tint);
			if (n)
				fm_name(f->ps, n, (uint8_t)(FM_RDS_Y + 2u), COLOR_TEXT, tint);
			else if (!f->rt[0])          /* personal build: not while radio text comes in */
				UI_PrintString("NO RDS YET", 34, (uint8_t)(FM_RDS_Y + 7u), COLOR_DIM, tint, 1);
		}
		if (full || differ(f->rt, o->rt))
			fm_text(f->rt, 1, (uint8_t)(FM_RDS_Y + 22u), COLOR_INFO, tint);
	}
	if (full || differ(f->bottom, o->bottom) || f->bottom_warn != o->bottom_warn)
		fm_bottom(f);
	s_fm_shown = *f;
	s_fm_shown.dial = (uint16_t)dial;
}
