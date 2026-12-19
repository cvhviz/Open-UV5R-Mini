/* Open-UV5R-Mini: the apps' screens. See ui/screen_apps.h. */
#include "ui/screen_apps.h"
#include "app/apps.h"
#if (defined(APP_FM_ENABLE) && APP_FM_ENABLE) || defined(UI_FM_PEAK)
uint16_t FMRX_AudioPeak(void);     /* platform/jl_sdk/fmrx.h; tests/ui_preview.c has its own (UI_FM_PEAK) */
#define FM_PEAK 1
#endif
#include "driver/st7735s.h"
#include "ui/helper.h"
#include "ui/theme.h"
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
void UI_InfoDraw(const UiInfo_t *p, bool full)
{
	if (full) {
		ST7735S_FillRect(0, 0, LCD_WIDTH, LCD_HEIGHT, COLOR_BG);
		title_bar(p->title, 0);
	}
	for (int r = 0; r < UI_INFO_ROWS; r++) {
		uint8_t y = (uint8_t)(15 + 11 * r);
		if (!p->label[r])
			continue;
		if (full)
			UI_PrintString(p->label[r], 2, y, COLOR_DIM, COLOR_BG, 1);
		UI_PrintPadded(p->value[r] ? p->value[r] : "", 56, y, COLOR_TEXT, COLOR_BG, 12);
	}
	if (full && p->hint)
		UI_PrintString(p->hint, 2, 118, COLOR_DIM, COLOR_BG, 1);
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
static UiFm_t s_fm_shown;

static UiRds_t s_rds_shown;

static uint16_t fm_mix(uint16_t b, uint16_t a, int num, int den);
static void fm_box(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint16_t fill);
static uint8_t fm_pill(uint8_t x, uint8_t y, const char *t, uint16_t fill, uint16_t fg);

#define RDS_PS_Y   13u                   /* the station's name */
#define RDS_TAGS_Y 37u
#define RDS_RT_Y   48u                   /* the radio text, 3 lines */
#define RDS_ROWS_Y 80u                   /* PI, PTYN, TIME, AF */

void UI_RdsDraw(const UiRds_t *r, bool full)
{
	const UiRds_t *o = &s_rds_shown;
	uint16_t tint = fm_mix(COLOR_BG, COLOR_ACCENT, 1, 6);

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
			UI_PrintString(r->line[0], (uint8_t)(n * 12u < LCD_WIDTH ? (LCD_WIDTH - n * 12u) / 2u : 0u),
			               (uint8_t)(RDS_PS_Y + 3u), COLOR_TEXT, tint, 2);
		else
			UI_PrintString("NO NAME YET", 31, (uint8_t)(RDS_PS_Y + 7u), COLOR_DIM, tint, 1);
	}
	if (full || differ(r->line[1], o->line[1])) {   /* tags: the call sign, the type, TP, TA, MUSIC */
		const char *p = r->line[1];
		uint8_t x = 1;
		unsigned i = 0;
		ST7735S_FillRect(0, RDS_TAGS_Y, LCD_WIDTH, 9, COLOR_BG);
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
			x = fm_pill(x, RDS_TAGS_Y, t, i == 0 ? COLOR_ACCENT : i == 1 ? COLOR_INFO : COLOR_FAINT,
			            i < 2 ? COLOR_BG : COLOR_TEXT);
			i++;
		}
	}
	for (int i = 0; i < 3; i++)                      /* the radio text */
		if (full || differ(r->line[2 + i], o->line[2 + i]))
			UI_PrintPadded(r->line[2 + i], 1, (uint8_t)(RDS_RT_Y + 2u + 9u * (unsigned)i), COLOR_INFO, tint, 21);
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
	if (full || differ(r->line[9], o->line[9]) || differ(r->line[10], o->line[10])) {   /* the decoder */
		uint8_t x = 1;
		ST7735S_FillRect(0, 119, LCD_WIDTH, 9, COLOR_BG);
		x = fm_pill(x, 119, "SYNC", r->line[10][0] == '1' ? COLOR_RX : COLOR_FAINT,
		            r->line[10][0] == '1' ? COLOR_BG : COLOR_DIM);
		x = fm_pill(x, 119, "PILOT", r->line[10][1] == '1' ? COLOR_RX : COLOR_FAINT,
		            r->line[10][1] == '1' ? COLOR_BG : COLOR_DIM);
		UI_PrintPadded(r->line[9], x, 120, COLOR_DIM, COLOR_BG, (uint8_t)((LCD_WIDTH - x) / 6u));
	}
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

static uint32_t s_fm_vis_ms;           /* gAppsUptimeMs when the panel last moved */

static uint16_t fm_peak(void)
{
#ifdef FM_PEAK
	return FMRX_AudioPeak();
#else
	return 0;
#endif
}

#define FM_TOP_Y   13u                   /* the frequency's panel */
#define FM_TOP_H   31u
#define FM_VIS_Y   47u                   /* the level, the bars or the wave */
#define FM_VIS_H   20u
#define FM_TAGS_Y  70u
#define FM_RDS_Y   82u                   /* the station's panel */
#define FM_RDS_H   32u
#define FM_COLS    41u                   /* columns of 3 pixels across the panel */

static uint8_t s_fm_hist[FM_COLS];      /* WAVE: the sound's level a column, newest at the right (0..9) */
static uint8_t s_fm_seed = 1;

/* the sound's peak as 0..9: 6 dB a step from 64 up (a sample's peak is 0..32767) */
static unsigned fm_steps(uint16_t pk)
{
	unsigned n = 0;

	if (pk < 64u)
		return 0;
	while (pk >= 64u) {
		pk >>= 1;
		n++;
	}
	return n > 9u ? 9u : n;
}

static uint16_t fm_step_color(unsigned h, unsigned top)
{
	return h * 10u >= top * 9u ? COLOR_TX : h * 10u >= top * 7u ? COLOR_WARN : COLOR_RX;
}

/* the panel under the frequency: the signal in 30 segments (LEVEL), or the sound as bars or a wave */
static void fm_vis(const UiFm_t *f, bool full, uint16_t tint)
{
	const uint8_t mid = FM_VIS_Y + FM_VIS_H / 2u;
	uint16_t off = fm_mix(tint, COLOR_DIM, 1, 4);

	if (f->view == UI_FM_LEVEL) {
		if (!full && f->level == s_fm_shown.level)
			return;
		unsigned lit = f->level >= 100u ? 30u : f->level * 30u / 100u;
		for (unsigned i = 0; i < 30u; i++)
			ST7735S_FillRect((uint8_t)(4u + 4u * i), (uint8_t)(mid - 4u), 3, 8,
			                 i >= lit ? off : fm_step_color(i, 30u));
		return;
	}
	if (!full && gAppsUptimeMs - s_fm_vis_ms < 50u)
		return;
	s_fm_vis_ms = gAppsUptimeMs;
	unsigned lv = fm_steps(fm_peak());
	if (f->view == UI_FM_WAVE) {      /* the newest at the right, mirrored about the middle */
		for (unsigned i = 0; i + 1u < FM_COLS; i++)
			s_fm_hist[i] = s_fm_hist[i + 1u];
		s_fm_hist[FM_COLS - 1u] = (uint8_t)lv;
	}
	for (unsigned i = 0; i < FM_COLS; i++) {
		unsigned h;
		uint8_t x = (uint8_t)(2u + 3u * i);
		if (f->view == UI_FM_WAVE)
			h = s_fm_hist[i];
		else {                           /* BARS: jumping in place, tallest in the middle */
			unsigned d = i > FM_COLS / 2u ? i - FM_COLS / 2u : FM_COLS / 2u - i;
			s_fm_seed = (uint8_t)(s_fm_seed * 109u + 89u);
			h = lv * (30u - d) / 30u;
			h = h > (s_fm_seed & 3u) ? h - (s_fm_seed & 3u) : 0u;
		}
		h = h > 9u ? 9u : h;
		ST7735S_FillRect(x, (uint8_t)(FM_VIS_Y + 1u), 2, FM_VIS_H - 2u, tint);
		if (h)
			ST7735S_FillRect(x, (uint8_t)(mid - h), 2, (uint8_t)(2u * h), fm_step_color(h, 9u));
		else
			ST7735S_FillRect(x, mid, 2, 1, off);
	}
}

/* the bottom line: keys in tags with their words ("= SEEK|A/B RDS|* VOL"), or a line of text */
static void fm_bottom(const UiFm_t *f)
{
	const char *p = f->bottom;
	uint8_t x = 1;
	bool keys = false;

	for (const char *q = p; *q; q++)
		keys = keys || *q == '|';
	if (!keys) {
		UI_PrintPadded(p, 1, 117, f->bottom_warn ? COLOR_WARN : COLOR_DIM, COLOR_BG, 21);
		return;
	}
	ST7735S_FillRect(0, 116, LCD_WIDTH, 11, COLOR_BG);
	while (*p && x < LCD_WIDTH) {
		char k[6], w[10];
		unsigned n = 0, m = 0;
		if ((*p < 'A' || *p > 'Z') && p[1] >= 'A' && p[1] <= 'Z')
			k[n++] = *p++;               /* a key of one sign, its word straight after it: "=SEEK" */
		else
			while (*p && *p != ' ' && *p != '|' && n < sizeof k - 1u)
				k[n++] = *p++;
		k[n] = 0;
		while (*p == ' ')
			p++;
		while (*p && *p != '|' && m < sizeof w - 1u)
			w[m++] = *p++;
		w[m] = 0;
		if (*p == '|')
			p++;
		x = (uint8_t)(fm_pill(x, 116, k, COLOR_ACCENT, COLOR_BG) - 1u);
		UI_PrintString(w, x, 117, COLOR_DIM, COLOR_BG, 1);
		x = (uint8_t)(x + 6u * m + 3u);
	}
}

void UI_FmDraw(const UiFm_t *f, bool full)
{
	const UiFm_t *o = &s_fm_shown;
	uint16_t tint = fm_mix(COLOR_BG, COLOR_ACCENT, 1, 6);
	bool diag = f->diag[0][0] || f->diag[1][0] || f->diag[2][0];
	bool was_diag = o->diag[0][0] || o->diag[1][0] || o->diag[2][0];
	bool rds = f->ps[0] != 0, was_rds = o->ps[0] != 0;
	if (f->view != o->view)              /* another view: all again */
		full = true;
	if (full) {
		ST7735S_FillRect(0, 0, LCD_WIDTH, LCD_HEIGHT, COLOR_BG);
		title_bar("FM RADIO", 0);
		fm_box(0, FM_TOP_Y, LCD_WIDTH, FM_TOP_H, tint);
		fm_box(0, FM_VIS_Y, LCD_WIDTH, FM_VIS_H, tint);
		for (unsigned i = 0; i < FM_COLS; i++)
			s_fm_hist[i] = 0;
	}
	if (full || differ(f->freq, o->freq)) {
		unsigned n = text_len(f->freq);
		ST7735S_FillRect(2, (uint8_t)(FM_TOP_Y + 2u), 124, 25, tint);
		UI_PrintString(f->freq, (uint8_t)(n * 18u < 104u ? (104u - n * 18u) / 2u : 0u), (uint8_t)(FM_TOP_Y + 3u),
		               COLOR_TEXT, tint, 3);
		UI_PrintString("MHZ", 104, (uint8_t)(FM_TOP_Y + 17u), COLOR_DIM, tint, 1);
	}
	if (f->view != UI_FM_LEVEL && (full || f->level != o->level)) {   /* the signal, thin, under the frequency */
		unsigned lit = f->level >= 100u ? 30u : f->level * 30u / 100u;
		for (unsigned i = 0; i < 30u; i++)
			ST7735S_FillRect((uint8_t)(4u + 4u * i), (uint8_t)(FM_TOP_Y + FM_TOP_H - 3u), 3, 2,
			                 i >= lit ? fm_mix(tint, COLOR_DIM, 1, 4) : fm_step_color(i, 30u));
	}
	fm_vis(f, full, tint);
	if (full || f->stereo != o->stereo || f->vol != o->vol || rds != was_rds) {
		char v[7] = "VOL ";
		uint8_t x = 2;
		v[4] = (char)('0' + f->vol / 10u);
		v[5] = (char)('0' + f->vol % 10u);
		v[6] = 0;
		ST7735S_FillRect(0, FM_TAGS_Y, LCD_WIDTH, 9, COLOR_BG);
		x = fm_pill(x, FM_TAGS_Y, f->stereo ? "STEREO" : "MONO", f->stereo ? COLOR_RX : COLOR_FAINT,
		            f->stereo ? COLOR_BG : COLOR_TEXT);
		x = fm_pill(x, FM_TAGS_Y, v, COLOR_INFO, COLOR_BG);
		if (rds)
			(void)fm_pill(x, FM_TAGS_Y, "RDS", COLOR_ACCENT, COLOR_BG);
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
		if (full || differ(f->ps, o->ps)) {
			unsigned n = text_len(f->ps);
			while (n && f->ps[n - 1u] == ' ')   /* centred on the name, not its padding */
				n--;
			ST7735S_FillRect(2, (uint8_t)(FM_RDS_Y + 2u), 124, 18, tint);
			if (n)
				UI_PrintString(f->ps, (uint8_t)(n * 12u < LCD_WIDTH ? (LCD_WIDTH - n * 12u) / 2u : 0u),
				               (uint8_t)(FM_RDS_Y + 3u), COLOR_TEXT, tint, 2);
			else
				UI_PrintString("NO RDS YET", 34, (uint8_t)(FM_RDS_Y + 7u), COLOR_DIM, tint, 1);
		}
		if (full || differ(f->rt, o->rt))
			UI_PrintPadded(f->rt, 1, (uint8_t)(FM_RDS_Y + 22u), COLOR_INFO, tint, 21);
	}
	if (full || differ(f->bottom, o->bottom) || f->bottom_warn != o->bottom_warn)
		fm_bottom(f);
	s_fm_shown = *f;
}
