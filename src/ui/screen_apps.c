/* Open-UV5R-Mini: the apps' screens. See ui/screen_apps.h. */
#include "ui/screen_apps.h"
#include "app/apps.h"
#include "ui/screen_main.h"
#include "driver/st7735s.h"
#include "ui/helper.h"
#include "ui/font.h"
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

/* The RDS page (FM RADIO 2.10, personal build), in the FM screen's look:
 *   y 12-33   a display window: the station's name, large (its 14 rows at y 16-29)
 *   y 36-44   the call sign and the program type as tags, the PI code at the right
 *   y 47-75   a panel: the radio text, 3 lines (y 49-55, 58-64, 67-73: 2 rows of the panel above and below)
 *   y 78-106  a panel: PTYN, TIME, AF, the label dim and its value after it (y 80-86, 89-95, 98-104)
 *   y 109-117 tags: SYNC and PILOT at the left (the reception), TP or TA and MUSIC or SPEECH at the right
 *   y 120-127 the decoder's numbers, dim */
#define RDS_WIN_Y  12u
#define RDS_WIN_H  22u
#define RDS_ID_Y   36u
#define RDS_RT_Y   47u
#define RDS_ROWS_Y 78u
#define RDS_BOX_H  29u                   /* both panels: 3 lines 9 apart */
#define RDS_FLAG_Y 109u
#define RDS_STAT_Y 120u

/* The display window of the main screen's big line (ui/screen_main.c display_frame, display_fill), across the screen
 * from y: the fill a sixteenth of the way to the accent, the rim a third, its corners left to the background. */
static uint16_t fm_win_fill(void) { return fm_mix(COLOR_BG, COLOR_ACCENT, 1, 16); }

static void fm_window(uint8_t y, uint8_t h)
{
	uint16_t rim = fm_mix(COLOR_BG, COLOR_ACCENT, 1, 3);

	ST7735S_FillRect(1, (uint8_t)(y + 1u), 126, (uint8_t)(h - 2u), fm_win_fill());
	ST7735S_FillRect(1, y, 126, 1, rim);
	ST7735S_FillRect(1, (uint8_t)(y + h - 1u), 126, 1, rim);
	ST7735S_FillRect(0, (uint8_t)(y + 1u), 1, (uint8_t)(h - 2u), rim);
	ST7735S_FillRect(127, (uint8_t)(y + 1u), 1, (uint8_t)(h - 2u), rim);
}

/* Personal build: the station's name in the channel name's font (THEME's NAME), centred in a window's 124 x 18 from
 * y, as the main screen's names; the built-in font twice as large when there is none or the name does not fit: its
 * letters are 14 rows of the cell's 16, so from y + 2 they have 2 rows above and below. */
static void fm_name(const char *s, unsigned n, uint8_t y, uint16_t fg, uint16_t bg)
{
	if (UFONT_Ready() && n * UFONT_Width() <= 124u && UFONT_Height() <= 18u)
		(void)UFONT_Print(s, (uint8_t)((LCD_WIDTH - n * UFONT_Width()) / 2u), (uint8_t)(y + (18u - UFONT_Height()) / 2u),
		                  fg, bg, (uint8_t)n);
	else
		UI_PrintString(s, (uint8_t)(n * 12u < LCD_WIDTH ? (LCD_WIDTH - n * 12u) / 2u : 0u), (uint8_t)(y + 2u), fg, bg, 2);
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

/* the call sign and the type as tags from the left, "PI 7B33 ECC A0" at the right (as far as its first space when
 * the tags leave less room); under the panels SYNC and PILOT at the left, the station's flags at the right. The
 * flags are TP, TA and M or S (music, speech) among line 1's tags. All of it is drawn over what was there. */
static void rds_tags(const UiRds_t *r)
{
	const char *p = r->line[1], *v = r->line[5];
	const char *ms = 0;
	bool tp = false, ta = false;
	uint8_t x = 2, rx;
	unsigned i = 0, n;

	while (*p) {
		char t[10];

		n = 0;
		while (*p && *p != '|' && n < sizeof t - 1u)
			t[n++] = *p++;
		t[n] = 0;
		while (*p && *p != '|')
			p++;
		if (*p == '|')
			p++;
		if (i && !differ(t, "TP"))
			tp = true;
		else if (i && !differ(t, "TA"))
			ta = true;
		else if (i && (!differ(t, "M") || !differ(t, "MUSIC")))   /* the words: a module before 2.10 */
			ms = "MUSIC";
		else if (i && (!differ(t, "S") || !differ(t, "SPEECH")))
			ms = "SPEECH";
		else if (n && i < 2u && x + 6u * n + 6u <= LCD_WIDTH)
			x = fm_tag(x, RDS_ID_Y, t, i ? COLOR_INFO : differ(t, "NO PI") ? COLOR_ACCENT : COLOR_FAINT,
			           i || differ(t, "NO PI") ? COLOR_BG : COLOR_DIM);   /* no station yet: not a value */
		i++;
	}
	while (*v && *v != '|')
		v++;
	if (*v)
		v++;
	/* the PI at the right, ending at x 124: "PI 7B33 ECC A0", "PI 7B33" or "7B33", the longest the tags leave room for */
	unsigned lab = 3;
	n = text_len(v);
	if (x + 6u * (n + lab) + 2u > LCD_WIDTH)
		for (n = 0; v[n] && v[n] != ' '; n++)
			;
	if (x + 6u * (n + lab) + 2u > LCD_WIDTH)
		lab = 0;
	if (!n || n > 15u || x + 6u * n + 2u > LCD_WIDTH)
		fm_row_end(x, RDS_ID_Y);
	else {
		char t[16];

		for (i = 0; i < n; i++)
			t[i] = v[i];
		t[i] = 0;
		rx = (uint8_t)(LCD_WIDTH - 2u - 6u * (n + lab));
		if (rx > x)
			ST7735S_FillRect(x, RDS_ID_Y, (uint8_t)(rx - x), 9, COLOR_BG);
		ST7735S_FillRect(rx, RDS_ID_Y, (uint8_t)(LCD_WIDTH - rx), 1, COLOR_BG);
		if (lab)
			UI_PrintString("PI ", rx, (uint8_t)(RDS_ID_Y + 1u), COLOR_DIM, COLOR_BG, 1);
		UI_PrintString(t, (uint8_t)(rx + 6u * lab), (uint8_t)(RDS_ID_Y + 1u), COLOR_TEXT, COLOR_BG, 1);
		ST7735S_FillRect(LCD_WIDTH - 2u, (uint8_t)(RDS_ID_Y + 1u), 2, 8, COLOR_BG);
	}

	bool sync = r->line[10][0] == '1', pilot = r->line[10][0] && r->line[10][1] == '1';
	x = fm_tag(2, RDS_FLAG_Y, "SYNC", sync ? COLOR_RX : COLOR_FAINT, sync ? COLOR_BG : COLOR_DIM);
	x = fm_tag(x, RDS_FLAG_Y, "PILOT", pilot ? COLOR_RX : COLOR_FAINT, pilot ? COLOR_BG : COLOR_DIM);
	tp = tp || ta;                       /* the last tag ends at x 124, as the FM screen's signal bar */
	rx = (uint8_t)(LCD_WIDTH - (tp ? 18u : 0u) - (ms ? 6u * text_len(ms) + 6u : 0u));
	if (rx > x)
		ST7735S_FillRect(x, RDS_FLAG_Y, (uint8_t)(rx - x), 9, COLOR_BG);
	if (tp)                              /* an announcement now: TA, in the warning color */
		rx = fm_tag(rx, RDS_FLAG_Y, ta ? "TA" : "TP", ta ? COLOR_WARN : COLOR_FAINT, ta ? COLOR_BG : COLOR_TEXT);
	if (ms)
		(void)fm_tag(rx, RDS_FLAG_Y, ms, COLOR_FAINT, COLOR_TEXT);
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
		fm_window(RDS_WIN_Y, RDS_WIN_H);
		fm_box(0, RDS_RT_Y, LCD_WIDTH, RDS_BOX_H, tint);
		fm_box(0, RDS_ROWS_Y, LCD_WIDTH, RDS_BOX_H, tint);
	}
	if (full || differ(r->right, o->right))
		title_bar("RDS", r->right);
	if (full || differ(r->line[0], o->line[0])) {   /* the name, large, centred on its letters */
		unsigned n = text_len(r->line[0]);
		while (n && r->line[0][n - 1u] == ' ')
			n--;
		ST7735S_FillRect(2, (uint8_t)(RDS_WIN_Y + 2u), 124, 18, fm_win_fill());
		if (n)
			fm_name(r->line[0], n, (uint8_t)(RDS_WIN_Y + 2u), COLOR_TEXT, fm_win_fill());
		else
			UI_PrintString("NO NAME", 22, (uint8_t)(RDS_WIN_Y + 4u), COLOR_DIM, fm_win_fill(), 2);
	}
	if (full || differ(r->line[1], o->line[1]) || differ(r->line[5], o->line[5]) || differ(r->line[10], o->line[10]))
		rds_tags(r);
	for (int i = 0; i < 3; i++)                      /* the radio text */
		if (full || differ(r->line[2 + i], o->line[2 + i]))
			fm_text(i || r->line[2][0] ? r->line[2 + i] : "...", 2, (uint8_t)(RDS_RT_Y + 2u + 9u * (unsigned)i),
			        i || r->line[2][0] ? COLOR_INFO : COLOR_DIM, tint);   /* none yet: the waiting mark */
	for (int i = 0; i < 3; i++)                      /* PTYN, TIME, AF: the label dim, its value after it */
		if (full || differ(r->line[6 + i], o->line[6 + i])) {
			const char *v = r->line[6 + i];
			char l[5];
			unsigned n = 0;
			uint8_t y = (uint8_t)(RDS_ROWS_Y + 2u + 9u * (unsigned)i);
			while (*v && *v != '|' && n < sizeof l - 1u)
				l[n++] = *v++;
			l[n] = 0;
			while (*v && *v != '|')
				v++;
			if (*v == '|')
				v++;
			/* nothing yet: a waiting mark; that and the words for "the station does not send it" dim, so that
			 * an empty row never reads as a value or a fault */
			bool dim = !*v || !differ(v, "NOT SENT") || !differ(v, "RECEIVING") || !differ(v, "NO OTHER");
			UI_PrintPadded(l, 2, y, COLOR_DIM, tint, 5);
			UI_PrintPadded(*v ? v : "...", 32, y, dim ? COLOR_DIM : COLOR_TEXT, tint, 16);
		}
	if (full || differ(r->line[9], o->line[9]) || differ(r->line[11], o->line[11])) {   /* "BAD 3% G108D S3 D420" */
		char t[22];
		unsigned n = 0;

		for (const char *q = r->line[11]; *q && n < 21u; q++)
			t[n++] = *q;
		if (n && r->line[9][0] && n < 21u)
			t[n++] = ' ';
		for (const char *q = r->line[9]; *q && n < 21u; q++)
			t[n++] = *q;
		t[n] = 0;
		UI_PrintPadded(t, 2, RDS_STAT_Y, COLOR_DIM, COLOR_BG, 21);
	}
	s_rds_shown = *r;
}

/* FM RADIO in the main screen's look (personal build, 2026-12-20): the frequency and the station's name in a display
 * window as the one-side view's, the level under it in segments, the sound or the dial on a panel in the accent's
 * faint tint, tags for stereo, the call sign and the type, and the radio text on a strip; the start's diagnostics in
 * the panel's and the tags' place while they last. Only what changed is drawn again. */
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

#define FM_WIN_Y   12u                   /* the display window: the frequency and the station's name, rim y 12 and 61 */
#define FM_WIN_H   50u
#define FM_FREQ_Y  16u                   /* the frequency, 24 rows */
#define FM_NAME_Y  42u                   /* the name, 18 rows */
#define FM_LVL_Y   64u                   /* the signal bar: 31 segments 3 wide from x 2 */
#define FM_LVL_H   4u
#define FM_LVL_N   31u
#define FM_VIS_Y   70u                   /* the bars or the wave, or the dial */
#define FM_VIS_H   20u
#define FM_DIAG_H  31u                   /* the diagnostics, in the panel's and the tags' place: y 70-100 */
#define FM_TAGS_Y  92u
#define FM_RT_Y    103u                  /* the radio text's strip */
#define FM_RT_H    10u
#define FM_KEYS_Y  116u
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
		                                                     * 2 * FM_HALF + 1 rows a column can take (mid +-9: 71-89) */
			ST7735S_FillRect(x, (uint8_t)(mid - FM_HALF), 2, 2u * FM_HALF + 1u, tint);
		ST7735S_FillRect(x, (uint8_t)(mid - px), 2, (uint8_t)(2u * px + 1u), px ? c : off);
		s_fm_drawn[i] = (uint8_t)px;
	}
}

/* DIAL (FM RADIO 2.8, personal build; as a slide-rule dial since 2026-12-20): the panel as an old radio's scale
 * behind glass. The needle stands still in the middle (x 63) and the scale moves under it, 1 pixel for 100 kHz, so
 * the glass shows 6.2 MHz to each side of the station. On the panel's 18 rows from y 71:
 *   row 0      the glass's highlight, and the needle's pointer (5 wide, 3 wide on row 1)
 *   rows 1-7   the ticks: each even MHz 7 rows (the brightest), each odd MHz 4, each half MHz 2 (the dimmest)
 *   rows 0-8   the needle's shaft in the transmit color with a faint column to each side; it ends over the numbers
 *   rows 9-16  a number under each even MHz, the brightest near the needle
 *   row 17     the needle's lower mark, 3 wide
 * The glass is the accent's tint, a fifth at the most, darker toward both ends in 8 steps of 3 columns, and scale
 * and numbers fade with it. The scale ends at 64 and at 108 MHz and the glass 1 MHz past each, with no ticks on
 * that part, so the last tick, its number and the eye are whole on glass at the band's ends; beyond it is the
 * dial's dark end. Behind the needle a lamp glows 10 columns to each side as a tuning eye: green with the stereo
 * pilot, else the warning color, in 3 strengths by the level, off under a quarter of it.
 * Every pixel of the 126 x 18 is sent once, in one window, so nothing flashes: 4536 bytes, 3 ms at SPI1's 12 MHz
 * (a step of SEEK each tick too); the eye alone is its 21 columns, 0.5 ms. t is the frequency in 100 kHz. */
#define FM_DIAL_X   1u                   /* the glass: x 1-126, y 71-88 */
#define FM_DIAL_N   126u
#define FM_DIAL_ROWS 18u
#define FM_DIAL_MID 62u                  /* the needle's column of the glass */
#define FM_DIAL_EYE 10u                  /* the lamp's columns to each side */
#define FM_DIAL_END 10u                  /* the glass past the scale's ends: the eye's width, and an end number's */
#define FM_DIAL_SHAFT 8u                 /* the needle's last row */
#define FM_DIAL_NUM 9u                   /* the numbers' first row */

/* a column of the glass: bits 0-7 the number's pixels on rows 9-16, 8-9 the tick (0 none, 1 half a MHz, 2 odd,
 * 3 even), 10-11 the number's brightness (0 the brightest), 12-14 the fade (0-7, 7 full), 15 on the glass (the
 * band and 1 MHz past each end) */
static uint16_t s_dial_col[FM_DIAL_N];

static void dial_build(unsigned t)
{
	for (unsigned c = 0; c < FM_DIAL_N; c++) {
		unsigned f = t + c - FM_DIAL_MID;
		unsigned e = c < FM_DIAL_N - 1u - c ? c : FM_DIAL_N - 1u - c;
		uint16_t v = (uint16_t)((e >= 21u ? 7u : e / 3u) << 12);

		if (f + FM_DIAL_END >= 640u && f <= 1080u + FM_DIAL_END)
			v |= 0x8000u;
		if (f >= 640u && f <= 1080u)
			v |= (uint16_t)((f % 10u == 0 ? (f / 10u % 2u ? 2u : 3u) : f % 5u == 0 ? 1u : 0u) << 8);
		s_dial_col[c] = v;
	}
	for (unsigned m = 64u; m <= 108u; m += 2u) {
		int at = (int)(FM_DIAL_MID + m * 10u) - (int)t;   /* its tick's column */
		unsigned n = m >= 100u ? 3u : 2u, d = (unsigned)(at < (int)FM_DIAL_MID ? (int)FM_DIAL_MID - at : at - (int)FM_DIAL_MID);
		uint16_t cls = (uint16_t)((d < 15u ? 0u : d < 35u ? 1u : 2u) << 10);
		char txt[3];

		if (at < -9 || at > (int)FM_DIAL_N + 8)   /* its columns are at-8 to at+9 with a font 6 wide */
			continue;
		txt[0] = (char)('0' + m / 100u);
		txt[n - 2u] = (char)('0' + m / 10u % 10u);
		txt[n - 1u] = (char)('0' + m % 10u);
		for (unsigned i = 0; i < n; i++) {
			uint8_t sw = 5, sh = 7;
			const uint8_t *g = UFONT_SysGlyph((unsigned char)txt[i], &sw, &sh);   /* the system font, if one is set */

			if (!g)
				g = gFont5x7[txt[i] - FONT_FIRST];
			for (unsigned k = 0; k < sw && k < 6u; k++) {
				int c = at - (n == 3u ? 8 : 5) + (int)(6u * i + k);   /* centered under its tick, as a 6 x 8 cell */

				if (c >= 0 && c < (int)FM_DIAL_N)
					s_dial_col[c] = (uint16_t)((s_dial_col[c] & 0xF300u) | cls | (uint8_t)(g[k] & ((1u << sh) - 1u)));
			}
		}
	}
}

/* the tuning eye from what is received: 0 off, else the strength 1-3, and 4 with the stereo pilot */
static unsigned dial_eye(const UiFm_t *f)
{
	unsigned s = f->level >= 75u ? 3u : f->level >= 50u ? 2u : f->level >= 25u ? 1u : 0u;

	return f->stereo ? 4u | (s ? s : 1u) : s;
}

/* the glass's columns c0..c1 (of s_dial_col, built for the frequency) with the needle and the eye */
static void dial_paint(unsigned c0, unsigned c1, unsigned eye)
{
	static const uint8_t TICK_ROWS[4] = { 0, 2, 4, 7 };
	uint16_t bg[8], hl[8], tk[3][8], nm[3][8], lamp[FM_DIAL_EYE + 1u];
	uint16_t dark = fm_mix(COLOR_BG, COLOR_ACCENT, 1, 30), tx = COLOR_TX, side;
	uint16_t mid = fm_mix(COLOR_DIM, COLOR_TEXT, 1, 2);

	for (int k = 0; k < 8; k++) {
		bg[k] = fm_mix(COLOR_BG, COLOR_ACCENT, k + 5, 60);
		hl[k] = fm_mix(bg[k], COLOR_TEXT, 1, 10);
		tk[0][k] = fm_mix(bg[k], COLOR_DIM, k + 1, 16);
		tk[1][k] = fm_mix(bg[k], mid, k + 1, 8);
		tk[2][k] = fm_mix(bg[k], COLOR_TEXT, k + 1, 8);
		nm[0][k] = tk[2][k];
		nm[1][k] = tk[1][k];
		nm[2][k] = fm_mix(bg[k], COLOR_DIM, k + 1, 8);
	}
	for (int d = 0; d <= (int)FM_DIAL_EYE; d++)
		lamp[d] = eye ? fm_mix(bg[7], eye & 4u ? COLOR_RX : COLOR_WARN, ((int)FM_DIAL_EYE + 1 - d) * (int)(eye & 3u), 80)
		              : bg[7];
	side = fm_mix(lamp[1], tx, 1, 3);
	ST7735S_SetWindow((uint8_t)(FM_DIAL_X + c0), (uint8_t)(FM_VIS_Y + 1u), (uint8_t)(c1 - c0 + 1u), FM_DIAL_ROWS);
	for (unsigned r = 0; r < FM_DIAL_ROWS; r++)
		for (unsigned c = c0; c <= c1; c++) {
			unsigned v = s_dial_col[c], k = (v >> 12) & 7u, tick = (v >> 8) & 3u;
			unsigned d = c < FM_DIAL_MID ? FM_DIAL_MID - c : c - FM_DIAL_MID;
			bool in = v & 0x8000u;
			uint16_t px = !in ? dark : eye && d <= FM_DIAL_EYE ? lamp[d] : r == 0 ? hl[k] : bg[k];

			if (d == 1u && r >= 2u && r <= FM_DIAL_SHAFT)
				px = side;
			if (tick && r >= 1u && r <= TICK_ROWS[tick])
				px = tk[tick - 1u][k];
			else if (r >= FM_DIAL_NUM && r < FM_DIAL_NUM + 8u && (v >> (r - FM_DIAL_NUM)) & 1u)
				px = nm[(v >> 10) & 3u][k];
			if (d <= 2u && (r == 0 || (d <= 1u && (r == 1u || r == FM_DIAL_ROWS - 1u)) || (d == 0 && r <= FM_DIAL_SHAFT)))
				px = tx;
			ST7735S_PushPixel(px);
		}
	ST7735S_End();
}

/* fresh: the panel was just drawn empty. Else the glass is drawn again when the frequency changed (the scale moves),
 * and the eye's columns alone when only what is received did */
static void fm_dial(const UiFm_t *f, unsigned t, const UiFm_t *o, bool fresh)
{
	unsigned eye = dial_eye(f);

	if (!fresh && o->dial == t && dial_eye(o) == eye)
		return;
	dial_build(t);
	if (fresh || o->dial != t)
		dial_paint(0, FM_DIAL_N - 1u, eye);
	else
		dial_paint(FM_DIAL_MID - FM_DIAL_EYE, FM_DIAL_MID + FM_DIAL_EYE, eye);
}

/* the bottom line: keys in tags with their words ("= SEEK|A/B RDS|* VOL"), the last at the right edge, or a line of
 * text. wipe: keys stood there, whose tags are a row higher than a line of text */
static void fm_bottom(const UiFm_t *f, bool wipe)
{
	const char *p = f->bottom;
	bool keys = false;

	for (const char *q = p; *q; q++)
		keys = keys || *q == '|';
	if (!keys) {
		if (wipe)
			ST7735S_FillRect(1, (uint8_t)(FM_KEYS_Y - 1u), 126, 11, COLOR_BG);
		UI_PrintPadded(p, 2, (uint8_t)(FM_KEYS_Y + 1u), f->bottom_warn ? COLOR_WARN : COLOR_DIM, COLOR_BG, 21);
		return;
	}
	UI_KeyLineIn(p, FM_KEYS_Y, COLOR_BG, 2, LCD_WIDTH - 1u);   /* from x 2, as the rows above */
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

/* The frequency as the main screen's ("101.50" three times the font, "000" small on its baseline, a space for the
 * hundreds below 100 MHz: ui/screen_main.c draw_band), from the app's "101.5". Every pixel of its 24 rows is drawn,
 * so nothing is cleared first. Anything else the app may send is centered as it is. */
static void fm_freq(const char *t, uint16_t bg)
{
	unsigned n = 0, len = text_len(t);

	while (t[n] >= '0' && t[n] <= '9')
		n++;
	if (n >= 1u && n <= 3u && t[n] == '.' && len == n + 2u) {
		char big[7] = { ' ', ' ', ' ', '.', t[n + 1u], '0', 0 };

		for (unsigned i = 0; i < n; i++)
			big[3u - n + i] = t[i];
		UI_PrintString(big, 1, FM_FREQ_Y, COLOR_TEXT, bg, 3);
		ST7735S_FillRect(109, FM_FREQ_Y, 18, 14, bg);
		UI_PrintString("000", 109, (uint8_t)(FM_FREQ_Y + 14u), COLOR_TEXT, bg, 1);
		ST7735S_FillRect(109, (uint8_t)(FM_FREQ_Y + 22u), 18, 2, bg);
		return;
	}
	ST7735S_FillRect(1, FM_FREQ_Y, 126, 24, bg);
	if (len > 7u)
		len = 7u;
	UI_PrintString(t, (uint8_t)((LCD_WIDTH - len * 18u) / 2u), FM_FREQ_Y, COLOR_TEXT, bg, 3);
}

static bool fm_keys(const char *p)
{
	for (; *p; p++)
		if (*p == '|')
			return true;
	return false;
}

static void fm_draw(const UiFm_t *f, bool full)
{
	const UiFm_t *o = &s_fm_shown;
	uint16_t tint = fm_mix(COLOR_BG, COLOR_ACCENT, 1, 6), win = fm_win_fill();

	if (s_shown_rds) {                   /* the copy was the RDS page's */
		s_shown_rds = false;
		full = true;
	}
	bool diag = f->diag[0][0] || f->diag[1][0] || f->diag[2][0];
	bool was_diag = o->diag[0][0] || o->diag[1][0] || o->diag[2][0];
	bool rds = f->ps[0] != 0, was_rds = o->ps[0] != 0;
	bool lower = full || diag != was_diag;   /* y 70-100 from nothing: the panel and the tags, or the diagnostics */
	bool panel = lower;                  /* the panel under the signal bar from nothing: also BARS to DIAL or back */
	/* an FM RADIO module from before 2.8 (2.7, or one the Apps page built) has no dial: these 2 bytes are then
	 * whatever lies after its UiFm_t. Outside the band it is the bars; nothing else may reach dial_build */
	unsigned dial = f->dial >= 640u && f->dial <= 1080u ? f->dial : 0u;
	if (full) {
		ST7735S_FillRect(0, 0, LCD_WIDTH, LCD_HEIGHT, COLOR_BG);
		title_bar("FM RADIO", f->clock[0] ? f->clock : 0);
		fm_window(FM_WIN_Y, FM_WIN_H);
		fm_box(0, FM_RT_Y, LCD_WIDTH, FM_RT_H, tint);
	} else if (lower)
		ST7735S_FillRect(0, FM_VIS_Y, LCD_WIDTH, FM_DIAG_H, COLOR_BG);
	if (lower || (!diag && (dial != 0) != (o->dial != 0))) {
		fm_box(0, FM_VIS_Y, LCD_WIDTH, diag ? FM_DIAG_H : FM_VIS_H, tint);
		panel = true;
	}
	if (full || differ(f->freq, o->freq))
		fm_freq(f->freq, win);
	/* the window's second line: the station's name, large, as the main screen's big view has the name or STEP there */
	if (f->title[0]) {                   /* personal build: the radio text scrolls large in the name's place */
		if (full || !o->title[0])
			ST7735S_FillRect(2, FM_NAME_Y, 124, 18, win);
		if (full || differ(f->title, o->title)) {
			if (UFONT_Ready() && 10u * UFONT_Width() <= 124u && UFONT_Height() <= 18u)
				(void)UFONT_Print(f->title, (uint8_t)(2u + (124u - 10u * UFONT_Width()) / 2u),
				                  (uint8_t)(FM_NAME_Y + (18u - UFONT_Height()) / 2u), COLOR_TEXT, win, 10);
			else
				UI_PrintString(f->title, 4, (uint8_t)(FM_NAME_Y + 2u), COLOR_TEXT, win, 2);
		}
	} else if (full || o->title[0] || differ(f->ps, o->ps) || diag != was_diag || !f->rt[0] != !o->rt[0]) {
		unsigned n = text_len(f->ps);
		while (n && f->ps[n - 1u] == ' ')   /* centred on the name, not its padding */
			n--;
		ST7735S_FillRect(2, FM_NAME_Y, 124, 18, win);
		if (n)
			fm_name(f->ps, n, FM_NAME_Y, COLOR_TEXT, win);
		else if (!f->rt[0] && !diag)     /* not while radio text comes in, nor at the start or on air */
			UI_PrintString("NO RDS", 28, (uint8_t)(FM_NAME_Y + 2u), COLOR_DIM, win, 2);
	}
	if (full || f->level != o->level || f->level_pk != o->level_pk) {   /* the signal, between the window and the panel */
		unsigned lit = f->level >= 100u ? FM_LVL_N : f->level * FM_LVL_N / 100u;
		unsigned pk = f->level_pk >= 100u ? FM_LVL_N : f->level_pk * FM_LVL_N / 100u;   /* the peak hold, white */
		for (unsigned i = 0; i < FM_LVL_N; i++)
			ST7735S_FillRect((uint8_t)(2u + 4u * i), FM_LVL_Y, 3, FM_LVL_H,
			                 i < lit ? fm_step_color(i, FM_LVL_N) : pk > lit && i + 1u == pk ? COLOR_TEXT : COLOR_FAINT);
	}
	if (!full && differ(f->clock, o->clock))
		UI_TitleRight(f->clock, COLOR_DIM);   /* the station's time, when RDS sends it */
	if (diag) {
		for (int i = 0; i < 3; i++)
			if (lower || differ(f->diag[i], o->diag[i]))
				UI_PrintPadded(f->diag[i], 2, (uint8_t)(FM_VIS_Y + 2u + 10u * (unsigned)i), COLOR_DIM, tint, 21);
	} else {
		if (dial)
			fm_dial(f, dial, o, panel);
		else
			fm_vis(f, panel, tint);
		if (lower || f->stereo != o->stereo || rds != was_rds || differ(f->call, o->call) || differ(f->pty, o->pty)) {
			/* STEREO or MONO, the call sign (RDS for a name with none yet), the program type, on one baseline */
			uint8_t x = 2;
			x = fm_tag(x, FM_TAGS_Y, f->stereo ? "STEREO" : "MONO", f->stereo ? COLOR_RX : COLOR_FAINT,
			           f->stereo ? COLOR_BG : COLOR_TEXT);
			if (f->call[0])
				x = fm_tag(x, FM_TAGS_Y, f->call, COLOR_ACCENT, COLOR_BG);
			else if (rds)
				x = fm_tag(x, FM_TAGS_Y, "RDS", COLOR_ACCENT, COLOR_BG);
			if (f->pty[0] && x + 6u * text_len(f->pty) + 6u <= LCD_WIDTH)
				x = fm_tag(x, FM_TAGS_Y, f->pty, COLOR_INFO, COLOR_BG);
			fm_row_end(x, FM_TAGS_Y);
		}
	}
	if (full || differ(f->rt, o->rt))
		fm_text(f->rt, 2, (uint8_t)(FM_RT_Y + 1u), COLOR_INFO, tint);
	if (full || differ(f->bottom, o->bottom) || f->bottom_warn != o->bottom_warn)
		fm_bottom(f, !full && fm_keys(o->bottom));
	s_fm_shown = *f;
	s_fm_shown.dial = (uint16_t)dial;
}
