/* Open-UV5R-Mini: the main screen (layout in ui/screen_main.h). */
#include "ui/screen_main.h"
#include "driver/st7735s.h"
#include "ui/helper.h"
#include "ui/icons.h"
#include "ui/status.h"
#include "ui/theme.h"
#include "ui/userfont.h"

#define BAR_H     11u
#define PANEL_Y0  13u
#define PANEL_H   48u
#define PANEL_GAP 3u
#define BOTTOM_Y  116u
#define DUAL_BAR_X 4u               /* both sides: the meter, 41 segments from x 4 to 125, rows 31-33 of the panel */
#define DUAL_BAR_Y 31u
#define DUAL_SEGS  41
#define HEAD_H    11u              /* both sides: the header row (the edge starts below it) */
#define EDGE_W    2u               /* both sides: a margin at the left (once a colored edge) */
/* one side only (WATCH MODE SINGLE VFO, layout in ui/screen_main.h): the header at SINGLE_Y as side A's, then the big
 * band, the tags, three rows of details and the signal bar */
#define SINGLE_Y      13u
#define BAND_Y        24u
#define BAND_H        32u
#define SINGLE_TAGS   56u              /* from SINGLE_Y: y 69 */
#define ROW_RX_Y      81u
#define ROW_TX_Y      90u
#define ROW_STEP_Y    99u
#define SIGNAL_Y      58u
#define SIGNAL_SEGS   42                 /* x 2 to 126, the whole row */
#define SCOPE_RX_Y    80u                /* SCOPE VIEW: the RX row as one side has it */
#define SCOPE_TEXT_Y  89u                /* the line over the panel */
#define SCOPE_Y       98u                /* the panel: y 98-108 (the line at y 111 is the bottom text's) */
#define SCOPE_ARROW_Y 110u               /* the arrow under the marked column: y 110-111, one row clear of the panel */
#define SCOPE_MID     (SCOPE_Y + UI_WAVE_MAX)

static UiMain_t s_shown;
/* The background of what draw_side draws: the screen's, or on two sides the selected side's faint tint (panel_tint) */
static uint16_t s_bg;
/* A/B redraws a side without clearing it first (UI_MainDraw): each part is painted over the one before, and the
 * empty rows between parts are cleared, so the screen never goes blank (it did for 20-40 ms) */
static bool     s_wipe;

/* the firmware has no C library: memcpy and memset only (driver/mem.c) */
static int differ(const char *a, const char *b)
{
	while (*a && *a == *b)
		a++, b++;
	return *a != *b;
}

char *UI_FormatFreq(char *b, uint32_t f)
{
	uint32_t mhz = f / 100000u, rest = f % 100000u;
	char *p = b;

	if (mhz >= 1000)                     /* "1296.5000": still 9 characters */
		*p++ = (char)('0' + mhz / 1000);
	*p++ = mhz >= 100 ? (char)('0' + mhz / 100 % 10) : ' ';
	*p++ = (char)('0' + mhz / 10 % 10);
	*p++ = (char)('0' + mhz % 10);
	*p++ = '.';
	for (uint32_t d = 10000u; d > (mhz >= 1000 ? 1u : 0u); d /= 10)
		*p++ = (char)('0' + rest / d % 10);
	*p = 0;
	return b;
}

/* A side's frequency: an 8.33 kHz airband channel by its name, three decimals ("118.010") */
static char *side_freq(char *b, const UiSide_t *s, uint32_t f)
{
	UI_FormatFreq(b, f);
	if (s->air833 && f < 100000000u)
		b[7] = 0;
	return b;
}

/* ------------------------------------------------------------------------------------------- status bar */
/* A tag: text in a filled pill, 9 pixels high, the corners rounded off; the value goes inside with its label
 * ("CT 88.5"), so a tag reads as one thing (Sean, 2026-11-24: values outside the bubbles looked odd). Returns the x
 * after it and a 3-pixel gap. */
static uint8_t pill_on(uint8_t x, uint8_t y, const char *text, uint16_t fill, uint16_t around)
{
	uint8_t n = 0, w;

	while (text[n])
		n++;
	w = (uint8_t)(6 * n + 3);
	if (x + w > LCD_WIDTH)
		return x;
	ST7735S_FillRect(x, y, w, 9, fill);
	UI_PrintString(text, (uint8_t)(x + 2), (uint8_t)(y + 1), COLOR_BG, fill, 1);
	ST7735S_FillRect(x, y, 1, 1, around);
	ST7735S_FillRect((uint8_t)(x + w - 1), y, 1, 1, around);
	ST7735S_FillRect(x, (uint8_t)(y + 8), 1, 1, around);
	ST7735S_FillRect((uint8_t)(x + w - 1), (uint8_t)(y + 8), 1, 1, around);
	return (uint8_t)(x + w + 3);
}

/* a number tag's text: "005", 0 "VFO" */
static char *num_text(char t[4], uint16_t num)
{
	if (num) {
		t[0] = (char)('0' + num / 100u % 10u);
		t[1] = (char)('0' + num / 10u % 10u);
		t[2] = (char)('0' + num % 10u);
	} else
		t[0] = 'V', t[1] = 'F', t[2] = 'O';
	t[3] = 0;
	return t;
}

static uint8_t pill(uint8_t x, uint8_t y, const char *text, uint16_t fill)
{
	return pill_on(x, y, text, fill, s_bg);
}

/* Two colors mixed, per channel of RGB565: num/den of the way from b to a (the selected panel's tint) */
static uint16_t mix(uint16_t b, uint16_t a, int num, int den)
{
	static const uint16_t MASK[3] = { 0xF800, 0x07E0, 0x001F };
	uint16_t out = 0;

	for (unsigned i = 0; i < 3; i++) {
		int cb = b & MASK[i], ca = a & MASK[i];
		out |= (uint16_t)((cb + (ca - cb) * num / den) & MASK[i]);
	}
	return out;
}

/* the scan icon while it scans: apart from the warnings and the selected side's accent. Personal build: made from the
 * theme (half way from the accent to TRANSMIT, a lavender on the default theme), so it follows THEME */
#define COLOR_SCAN THEME_Mix(COLOR_ACCENT, COLOR_TX, 1u, 2u)

/* The top bar: the theme's bar color as it is (THEME sets it; 2026-12-16, a blue one is picked there, not mixed here) */
static uint16_t bar_color(void) { return COLOR_BAR; }

static void draw_battery(const UiMain_t *v)
{
	UiStatus_t s = { .battery = v->battery, .battery_low = v->battery_low, .battery_hide = v->battery_hide,
	                 .timer = v->timer };

	for (unsigned i = 0; i < sizeof s.battery_text; i++)
		s.battery_text[i] = v->battery_text[i];
	UI_DrawBattery(&s);                  /* the same as on every other screen (ui/status.c) */
}

/* The top bar's indicators, packed to the right before the battery (x 101 on, with room for "100%"), in this order
 * from the right: lock, warning, lamp, scan, DW, F. x[i] is each one's place, 0 when it is off; returns where the
 * leftmost starts, the end of the room for the radio's name at the left. */
enum { ST_LOCK, ST_WARN, ST_LAMP, ST_DW, ST_F, ST_COUNT };   /* the scan: a SCAN tag on the side's header (2026-12-18) */

static uint8_t status_slots(const UiMain_t *v, uint8_t x[ST_COUNT])
{
	const bool on[ST_COUNT] = { v->locked, v->warning, v->lamp, v->dual_watch, v->fkey != UI_F_NONE };
	const uint8_t w[ST_COUNT] = { ICON_STATUS_LOCK.w, ICON_STATUS_WARNING.w, ICON_STATUS_LAMP.w, 15, 9 };
	uint8_t r = 101;

	for (unsigned i = 0; i < ST_COUNT; i++) {
		x[i] = 0;
		if (on[i]) {
			r = (uint8_t)(r - w[i] - 2);
			x[i] = r;
		}
	}
	return r;
}

static void status_item(const UiMain_t *v, unsigned i, uint8_t x, uint16_t bg)
{
	switch (i) {
	case ST_LOCK: UI_DrawIcon(&ICON_STATUS_LOCK, x, 1, COLOR_WARN, bg); break;
	case ST_WARN: UI_DrawIcon(&ICON_STATUS_WARNING, x, 1, COLOR_TX, bg); break;
	case ST_LAMP: UI_DrawIcon(&ICON_STATUS_LAMP, x, 1, v->strobe ? COLOR_TX : COLOR_WARN, bg); break;
	case ST_DW: pill_on(x, 1, "DW", COLOR_INFO, bg); break;
	default: UI_DrawFKeyAt(x, v->fkey); break;
	}
}

static void draw_status(const UiMain_t *v, bool full)
{
	const UiMain_t *o = &s_shown;
	uint16_t bg = bar_color();
	uint8_t x[ST_COUNT], xo[ST_COUNT], right = status_slots(v, x);
	bool moved = full || differ(v->name, o->name);

	status_slots(o, xo);
	for (unsigned i = 0; i < ST_COUNT; i++)
		moved |= x[i] != xo[i];
	UI_StatusMainBar(true, bg);
	if (full)
		ST7735S_FillRect(0, 0, LCD_WIDTH, BAR_H, bg);
	if (moved) {
		/* the radio's name first, at the left, cut to the room the indicators leave */
		char t[13];
		unsigned n = 0, most = (unsigned)(right - 4u) / 6u;

		if (!full)
			ST7735S_FillRect(0, 1, 101, 9, bg);
		for (; v->name[n] && n < most && n < sizeof t - 1; n++)
			t[n] = v->name[n];
		if (v->name[n]) {                /* cut: at the end of a whole word ("BLUE", not "BLUE F") where there is one */
			unsigned w = n;
			while (w && v->name[w] != ' ')
				w--;
			if (w)
				n = w;
		}
		t[n] = 0;
		if (n)
			UI_PrintString(t, 2, 2, COLOR_TEXT, bg, 1);
		for (unsigned i = 0; i < ST_COUNT; i++)
			if (x[i])
				status_item(v, i, x[i], bg);
	} else {                             /* nothing moved: only an indicator whose look changed */
		if (x[ST_LAMP] && v->strobe != o->strobe)
			status_item(v, ST_LAMP, x[ST_LAMP], bg);
		if (x[ST_F] && v->fkey != o->fkey)
			status_item(v, ST_F, x[ST_F], bg);
	}
	if (full || v->battery != o->battery || v->battery_low != o->battery_low || v->battery_hide != o->battery_hide
	    || v->timer != o->timer || differ(v->battery_text, o->battery_text))
		draw_battery(v);
	UI_StatusMainBar(false, 0);
}

/* ------------------------------------------------------------------------------------------- side panels */
/* The selected side's background on two sides: the theme's background an eighth of the way to its accent, per
 * channel of RGB565, so it follows a theme an app sets (a dark blue on the default black) */
static uint16_t panel_tint(void) { return mix(COLOR_BG, COLOR_ACCENT, 1, 8); }

/* Personal build: the big name or frequency in a display window, as an LCD set in the panel: darker than the selected
 * panel's tint, a rim in the accent's tint, its corners cut to the panel. The text is drawn on display_fill(); the
 * rim is drawn again after it, as the big line's clearing reaches the window's edges. */
static uint16_t display_fill(void) { return mix(COLOR_BG, COLOR_ACCENT, 1, 16); }

static void display_frame(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint16_t around, bool active)
{
	uint16_t rim = mix(around, COLOR_ACCENT, 1, active ? 3 : 5);

	ST7735S_FillRect((uint8_t)(x + 1u), y, (uint8_t)(w - 2u), 1, rim);
	ST7735S_FillRect((uint8_t)(x + 1u), (uint8_t)(y + h - 1u), (uint8_t)(w - 2u), 1, rim);
	ST7735S_FillRect(x, (uint8_t)(y + 1u), 1, (uint8_t)(h - 2u), rim);
	ST7735S_FillRect((uint8_t)(x + w - 1u), (uint8_t)(y + 1u), 1, (uint8_t)(h - 2u), rim);
	ST7735S_FillRect(x, y, 1, 1, around);
	ST7735S_FillRect((uint8_t)(x + w - 1u), y, 1, 1, around);
	ST7735S_FillRect(x, (uint8_t)(y + h - 1u), 1, 1, around);
	ST7735S_FillRect((uint8_t)(x + w - 1u), (uint8_t)(y + h - 1u), 1, 1, around);
}

static uint8_t panel_y(uint8_t side) { return (uint8_t)(PANEL_Y0 + side * (PANEL_H + PANEL_GAP)); }

/* A signal in color by strength, cut hard from one color to the next (2026-12-15), on the S-meter's own scale
 * (UI_FormatSignal: VHF/UHF, S9 = -93 dBm): green below S9, yellow from S9, red from S9+20 (-73 dBm). A bar of n
 * segments spans -130 to -50 dBm; segment i lights from -130 + (i + 1) * 80/n dBm and has the color of that level
 * (one side, 42 segments: 19 green, 10 yellow, 13 red). c other than COLOR_RX: all lit segments in c (sending, the
 * noise floor). */
static uint16_t seg_color(int i, int n, int lit, uint16_t c)
{
	int at = -130 * n + (i + 1) * 80;           /* where it lights, in dBm times n */

	if (i >= lit)
		return COLOR_FAINT;
	if (c != COLOR_RX)
		return c;
	return at >= -73 * n ? COLOR_TX : at >= -93 * n ? COLOR_WARN : COLOR_RX;
}

/* The microphone level in a signal bar while sending (mic = 1 + the level, UiSide_t): green, yellow from two thirds
 * of the bar, red from five sixths, as the bottom line's meter was before it moved here (2026-12-16) */
static void draw_mic_bar(uint8_t x, uint8_t y, uint8_t h, int n, uint8_t mic)
{
	int lit = (mic - 1) * n / UI_MIC_FULL;

	for (int i = 0; i < n; i++) {
		uint16_t c = i >= lit ? COLOR_FAINT : i * 6 >= n * 5 ? COLOR_TX : i * 3 >= n * 2 ? COLOR_WARN : COLOR_RX;
		ST7735S_FillRect((uint8_t)(x + 3 * i), y, 2, h, c);
	}
}

/* personal build (2026-12-19): the signal bar as FM RADIO's and the SDR app's meter: dBm in the S zones (seg_color),
 * broadcast FM in the bar's thirds as FM RADIO's (green, yellow from 7/10, red from 9/10), and the peak hold, a white
 * segment (pk: 0..100 of the bar) */
static void draw_level_bar(uint8_t x, uint8_t y, uint8_t h, int n, int lit, uint16_t c, bool fm, uint8_t pk)
{
	int p = pk * n / 100;

	for (int i = 0; i < n; i++) {
		uint16_t col = !fm ? seg_color(i, n, lit, c) : i >= lit ? COLOR_FAINT
		             : i * 10 >= n * 9 ? COLOR_TX : i * 10 >= n * 7 ? COLOR_WARN : COLOR_RX;
		if (p > lit && i + 1 == p)
			col = COLOR_TEXT;
		ST7735S_FillRect((uint8_t)(x + 3 * i), y, 2, h, col);
	}
}

static int bar_lit(int dbm, int n)
{
	int lit = (dbm + 130) * n / 80;

	return lit < 0 ? 0 : lit > n ? n : lit;
}




/* the time since the last reception goes where the icon and the meter are, while there is nothing to show there */
static bool ago(const UiSide_t *s) { return s->since[0] && s->state == UI_STATE_IDLE && s->meter <= 0; }

/* w: the field's width in characters, at the right edge (6 from x 91; 3 from x 109, the most it holds: "59S", "99M") */
static void draw_ago(const UiSide_t *s, uint8_t y, unsigned w)
{
	char b[7] = "      ";
	unsigned n = 0;

	while (s->since[n] && n < w)
		n++;
	for (unsigned i = 0; i < n; i++)
		b[w - n + i] = s->since[i];
	b[w] = 0;
	UI_PrintString(b, (uint8_t)(LCD_WIDTH - 1u - 6u * w), y, s->since_new ? COLOR_RX : COLOR_DIM, s_bg, 1);
}

static uint16_t freq_color(const UiSide_t *s, bool active)
{
	if (s->state == UI_STATE_TX)
		return COLOR_TX;
	if (s->state == UI_STATE_RX)
		return COLOR_RX;
	return active ? COLOR_TEXT : COLOR_DIM;
}

static unsigned length(const char *s)
{
	unsigned n = 0;

	while (s[n])
		n++;
	return n;
}

static void draw_tags(const UiSide_t *s, uint8_t y, bool active, bool with_tone)
{
	uint16_t c = active ? COLOR_INFO : COLOR_DIM;
	const char *mode = s->wfm ? "WFM" : s->mode[0] ? s->mode : s->am > 1 ? "USB" : s->am ? "AM" : "FM";
	char tone[18], sq[4] = "SQ0", *p = tone;
	uint8_t x = 2, gap = 3, sq_x = LCD_WIDTH - 21;
	unsigned w;

	/* "CT 88.5"; a DCS code already says what it is ("D023N"), and so does a split "88.5/D023N". No tone set but one
	 * heard: that one, in green (as a signal) */
	bool heard = with_tone && s->tone_kind == UI_TONE_NONE && s->heard[0];
	if (heard) {
		const char *q = s->heard;
		if (q[0] != 'D') {
			*p++ = 'C'; *p++ = 'T'; *p++ = ' ';
		}
		while (*q)
			*p++ = *q++;
	} else if (with_tone && s->tone_kind != UI_TONE_NONE) {
		const char *q = s->tone;
		bool split = false;
		for (const char *r = q; *r; r++)
			split |= *r == '/';
		if (s->tone_kind == UI_TONE_CTCSS && !split) {
			*p++ = 'C'; *p++ = 'T'; *p++ = ' ';
		}
		while (*q && p < tone + sizeof tone - 1)
			*p++ = *q++;
	}
	*p = 0;
	sq[2] = (char)('0' + s->squelch % 10u);
	/* the squelch stays at the right. A long pair of tones leaves less room: the tags move together, and the squelch
	 * is only its digit */
	w = 2u + 6u * length(mode) + 6u;
	if (!s->wfm)
		w += s->rx_only ? 30u : 24u;     /* receive only: a red TX for the power letter */
	if (s->shift)
		w += 12u;
	if (tone[0])
		w += 6u * length(tone) + 6u;
	if (s->ptt_id)                       /* ID may squeeze the tags as a long tone does: it says something is sent */
		w += 18u;
	if (!with_tone && s->scan_skip)      /* SKIP too on one side; on two it goes only where it fits */
		w += 30u;
	if (!s->wfm && w > sq_x) {
		gap = 1;
		sq_x = LCD_WIDTH - 9;
	}

	ST7735S_FillRect(with_tone ? EDGE_W : 0, y, with_tone ? LCD_WIDTH - EDGE_W : LCD_WIDTH, 9, s_bg);   /* one side: no edge */
	x = (uint8_t)(pill(x, y, mode, c) - 3 + gap);
	if (!s->wfm) {                       /* WFM is receive only: no power letter, and no squelch */
		x = (uint8_t)(pill(x, y, s->narrow ? "N" : "W", c) - 3 + gap);
		if (s->rx_only)                  /* a receive-only channel: TX in red where the power letter was */
			x = (uint8_t)(pill(x, y, "TX", active ? COLOR_TX : c) - 3 + gap);
		else
			x = (uint8_t)(pill(x, y, s->high_power ? "H" : "L", active && s->high_power ? COLOR_WARN : c) - 3 + gap);   /* power as a letter */
	}
	if (s->shift)
		x = (uint8_t)(pill(x, y, s->shift > 0 ? "+" : "-", c) - 3 + gap);
	if (tone[0])
		x = (uint8_t)(pill(x, y, tone, heard ? COLOR_RX : c) - 3 + gap);
	/* ID, then SKIP, where they fit left of the squelch (both views; on two sides a long tone leaves no room) */
	if (s->ptt_id && x + 15u + gap <= sq_x)    /* ID first: it sends something on the air */
		x = (uint8_t)(pill(x, y, "ID", active ? COLOR_WARN : c) - 3 + gap);
	if (s->scan_skip && x + 27u + gap <= sq_x)
		pill(x, y, "SKIP", COLOR_DIM);
	if (!s->wfm)
		pill(sq_x, y, sq_x == LCD_WIDTH - 9 ? sq + 2 : sq,     /* squelch 0, always open: yellow, as a warning */
		     !active ? COLOR_DIM : s->squelch ? COLOR_TEXT : COLOR_WARN);
}

/* ------------------------------------------------------------------------------------------- one side, whole screen */
/* The band's background around one rectangle of text, from column `left` (the text itself is drawn with its own
 * background, so nothing on it is cleared first and it does not flicker). */
static void clear_around(uint8_t y0, uint8_t h0, uint8_t left, uint8_t x, uint8_t ty, uint8_t w, uint8_t h)
{
	if (ty > y0)
		ST7735S_FillRect(left, y0, (uint8_t)(LCD_WIDTH - left), (uint8_t)(ty - y0), s_bg);
	if (ty + h < y0 + h0)
		ST7735S_FillRect(left, (uint8_t)(ty + h), (uint8_t)(LCD_WIDTH - left), (uint8_t)(y0 + h0 - ty - h), s_bg);
	if (x > left)
		ST7735S_FillRect(left, ty, (uint8_t)(x - left), h, s_bg);
	if (x + w < LCD_WIDTH)
		ST7735S_FillRect((uint8_t)(x + w), ty, (uint8_t)(LCD_WIDTH - x - w), h, s_bg);
}

/* n characters of t at `scale`, centred from `left` in the sub-band y0..y0+h0 */
static void band_line(const char *t, unsigned n, uint8_t scale, uint8_t y0, uint8_t h0, uint8_t left, uint16_t fg)
{
	char p[13];
	uint8_t w = (uint8_t)(6u * scale * n), h = (uint8_t)(8u * scale);
	uint8_t x = (uint8_t)(left + (LCD_WIDTH - left - w) / 2u), ty = (uint8_t)(y0 + (h0 - h) / 2u);

	for (unsigned i = 0; i < n; i++)
		p[i] = t[i];
	p[n] = 0;
	clear_around(y0, h0, left, x, ty, w, h);
	UI_PrintString(p, x, ty, fg, s_bg, scale);
}

/* The name or frequency on the band. As big as it fits: a frequency is "146.52" at three times the font and "000"
 * small after it, a name of up to 7 characters three times, up to 10 twice, longer on two lines twice. */
static void draw_band(const UiSide_t *s, const char *entry, bool active)
{
	char b[12];
	const char *t = entry[0] ? entry : s->big[0] ? s->big : side_freq(b, s, s->freq);
	uint16_t fg = entry[0] ? COLOR_WARN : freq_color(s, active);
	const uint8_t left = 0;              /* the band's first column */
	unsigned len = length(t);

	if (!entry[0] && s->big[0] && UFONT_Ready() && len * UFONT_Width() <= LCD_WIDTH - left - 2u) {
		uint8_t w = (uint8_t)(len * UFONT_Width()), h = UFONT_Height();
		uint8_t x = (uint8_t)(left + (LCD_WIDTH - left - w) / 2u), ty = (uint8_t)(BAND_Y + (BAND_H - h) / 2u);
		clear_around(BAND_Y, BAND_H, left, x, ty, w, h);
		UFONT_Print(t, x, ty, fg, s_bg, (uint8_t)len);
		return;
	}
	if (!entry[0] && !s->big[0] && len >= 7 && len <= 9 && t[3] == '.') {
		/* "146.52" large, "000" small on its baseline; an 8.33 kHz airband name "118.01" and "0" the same way */
		const uint8_t x = 1, ty = BAND_Y + 4, sx = x + 108, sy = ty + 14, sw = (uint8_t)(6u * (len - 6u));
		char small[4] = { t[6], len > 7 ? t[7] : 0, len > 8 ? t[8] : 0, 0 };
		clear_around(BAND_Y, BAND_H, 0, x, ty, 127, 24);
		ST7735S_FillRect(sx, ty, (uint8_t)(LCD_WIDTH - sx), 14, s_bg);
		ST7735S_FillRect(sx, (uint8_t)(sy + 8), (uint8_t)(LCD_WIDTH - sx), (uint8_t)(ty + 24 - sy - 8), s_bg);
		ST7735S_FillRect((uint8_t)(sx + sw), sy, (uint8_t)(LCD_WIDTH - sx - sw), 8, s_bg);
		char mhz[7] = { t[0], t[1], t[2], t[3], t[4], t[5], 0 };
		UI_PrintString(mhz, x, ty, fg, s_bg, 3);
		UI_PrintString(small, sx, sy, fg, s_bg, 1);
		return;
	}
	if (len * 18u <= LCD_WIDTH - left) {
		band_line(t, len, 3, BAND_Y, BAND_H, left, fg);
		return;
	}
	if (len * 12u <= LCD_WIDTH - left) {
		band_line(t, len, 2, BAND_Y, BAND_H, left, fg);
		return;
	}
	/* two lines: split at the space nearest the middle (dropped), or half way through a name with no space */
	unsigned cut = (len + 1) / 2, skip = 0;
	for (unsigned d = 0; d <= len / 2; d++) {
		if (cut >= d && cut - d > 0 && t[cut - d] == ' ') { cut -= d; skip = 1; break; }
		if (cut + d < len && t[cut + d] == ' ') { cut += d; skip = 1; break; }
	}
	unsigned n2 = len - cut - skip, most = (LCD_WIDTH - left) / 12u;
	band_line(t, cut < most ? cut : most, 2, BAND_Y, BAND_H / 2u, left, fg);
	band_line(t + cut + skip, n2 < most ? n2 : most, 2, BAND_Y + BAND_H / 2u, BAND_H / 2u, left, fg);
}

/* "12.5K", "6.25K", "100K" from 10 Hz units */
static char *fmt_step(char *p, uint16_t step)
{
	char d[6];
	unsigned n = 0, k = step / 100u, f = step % 100u;

	do
		d[n++] = (char)('0' + k % 10u);
	while ((k /= 10u) && n < 5);
	while (n)
		*p++ = d[--n];
	if (f) {
		*p++ = '.';
		*p++ = (char)('0' + f / 10u);
		if (f % 10u)
			*p++ = (char)('0' + f % 10u);
	}
	*p++ = 'K';
	*p = 0;
	return p;
}

/* "+0.600", "-5.000", "+10.00": the repeater offset in MHz, 6 characters */
static void fmt_offset(char *p, uint32_t rx, uint32_t tx)
{
	uint32_t d = tx > rx ? tx - rx : rx - tx, mhz = d / 100000u, frac = d % 100000u;
	unsigned dec = mhz >= 100u ? 1u : mhz >= 10u ? 2u : 3u;
	char m[6];
	unsigned n = 0;

	*p++ = tx > rx ? '+' : '-';
	do
		m[n++] = (char)('0' + mhz % 10u);
	while ((mhz /= 10u) && n < 5);
	while (n)
		*p++ = m[--n];
	*p++ = '.';
	for (unsigned i = 0, div = 10000u; i < dec; i++, div /= 10u)
		*p++ = (char)('0' + frac / div % 10u);
	*p = 0;
}

/* text right-aligned so that it ends at x_end, padded on the left to `width` characters */
static void print_right(const char *t, uint8_t x_end, uint8_t y, uint16_t fg, unsigned width)
{
	char p[12];
	unsigned n = length(t), i = 0;

	if (n > width)
		n = width;
	for (; i < width - n; i++)
		p[i] = ' ';
	for (unsigned k = 0; k < n; k++)
		p[i++] = t[k];
	p[i] = 0;
	UI_PrintString(p, (uint8_t)(x_end - 6u * width), y, fg, s_bg, 1);
}

static void draw_freq_row(const UiSide_t *s, uint8_t y, const char *name, uint32_t f, bool none, const char *tone)
{
	char b[12];

	/* no transmit here: the row's name in red and nothing after it */
	UI_PrintString(name, 2, y, none ? COLOR_TX : COLOR_DIM, s_bg, 1);
	if (none)
		UI_PrintPadded("", 20, y, COLOR_TEXT, s_bg, 9);
	else
		UI_PrintPadded(side_freq(b, s, f), 20, y, COLOR_TEXT, s_bg, 9);
	/* the receive row with no tone set: a tone heard on the signal, in green */
	bool heard = !tone[0] && name[0] == 'R' && s->heard[0];
	print_right(none ? "" : tone[0] ? tone : heard ? s->heard : "-", LCD_WIDTH - 2u, y,
	            tone[0] ? COLOR_INFO : heard ? COLOR_RX : COLOR_FAINT, 6);
}

/* "S9+10 -79" for a signal in dBm: S-units as IARU region 1 has them above 30 MHz (S9 = -93 dBm, 6 dB a unit, then
 * +10, +20). Returns the end of the text. */
char *UI_FormatSignal(char *p, int dbm)
{
	int su = (dbm + 147) / 6;
	unsigned m = (unsigned)(dbm < 0 ? -dbm : dbm);

	*p++ = 'S';
	*p++ = (char)('0' + (su < 0 ? 0 : su > 9 ? 9 : su));
	if (dbm > -93 + 9) {
		int over = (dbm + 93) / 10 * 10;
		*p++ = '+';
		if (over > 90)
			over = 90;
		*p++ = (char)('0' + over / 10);
		*p++ = '0';
	}
	*p++ = ' ';
	*p++ = '-';
	if (m >= 100u)
		*p++ = (char)('0' + m / 100u % 10u);
	*p++ = (char)('0' + m / 10u % 10u);
	*p++ = (char)('0' + m % 10u);
	*p = 0;
	return p;
}

static void draw_signal_at(const UiSide_t *s, uint8_t y, uint8_t h);

static void draw_signal(const UiSide_t *s) { draw_signal_at(s, SIGNAL_Y, 7); }

static void draw_signal_at(const UiSide_t *s, uint8_t y, uint8_t h)
{
	/* the whole row (2026-12-15): the value is on the bottom line (app.c), as on two sides. Receiving: the level as
	 * read now; sending: the microphone's level (all red with MIC METER off); nothing heard: the noise floor in gray */
	int lit = 0;
	uint16_t c = COLOR_RX;
	bool fm = false;

	if (s->state == UI_STATE_TX && s->mic) {
		draw_mic_bar(2, y, h, SIGNAL_SEGS, s->mic);
		return;
	}
	if (s->state == UI_STATE_TX) {
		lit = SIGNAL_SEGS;
		c = COLOR_TX;
	} else if (s->dbm)
		lit = bar_lit(s->dbm_now ? s->dbm_now : s->dbm, SIGNAL_SEGS);
	else if (s->fm_level) {                /* broadcast FM: its receiver's level, no S scale: the bar's thirds */
		lit = s->fm_level * SIGNAL_SEGS / 60;
		fm = true;
	} else if (s->noise) {
		lit = bar_lit(s->noise, SIGNAL_SEGS);
		c = COLOR_DIM;
	}
	draw_level_bar(2, y, h, SIGNAL_SEGS, lit, c, fm, s->state == UI_STATE_TX ? 0u : s->pk);
}

/* SCOPE VIEW's panel: one column. A wave column is mirrored about the middle line (0: a dot on it), green, yellow from
 * two thirds of the height, red from five sixths, as the microphone's bar; a spectrum column stands on the bottom row,
 * the frequency's own (the middle) in the accent color, dotted up to the top, the rest in their level's color as the wave,
 * the strongest with a white cap. */
static void scope_col(const UiMain_t *v, unsigned i)
{
	uint8_t x = (uint8_t)(2u + 3u * i), h = v->col[i];

	if (v->scope == UI_SCOPE_WAVE) {
		uint16_t c = h * 6u >= UI_WAVE_MAX * 5u ? COLOR_TX : h * 3u >= UI_WAVE_MAX * 2u ? COLOR_WARN : COLOR_RX;
		if (h > UI_WAVE_MAX)
			h = UI_WAVE_MAX;
		if (h < UI_WAVE_MAX) {
			ST7735S_FillRect(x, SCOPE_Y, 2, (uint8_t)(UI_WAVE_MAX - h), s_bg);
			ST7735S_FillRect(x, (uint8_t)(SCOPE_MID + h + 1u), 2, (uint8_t)(UI_WAVE_MAX - h), s_bg);
		}
		ST7735S_FillRect(x, (uint8_t)(SCOPE_MID - h), 2, (uint8_t)(2u * h + 1u), h ? c : COLOR_FAINT);
	} else {
		/* the spectrum: its own frequency in the middle; the scan map: where the scan is, in yellow down to the floor */
		bool mid = v->scope == UI_SCOPE_SPEC && i == UI_SCOPE_N / 2u, here = v->scope == UI_SCOPE_MAP && i == v->col_mark;
		/* personal build (2026-12-19): each column in its level's color, as the wave: green, yellow from two thirds,
		 * red from five sixths; the strongest (PK) has a white cap instead of being yellow */
		bool top = v->scope == UI_SCOPE_SPEC && i == v->col_mark;
		uint16_t c;
		uint16_t line = mix(s_bg, COLOR_ACCENT, 1, 2);   /* the marked column over its level: solid, half bright */
		if (h > UI_SPEC_MAX)
			h = UI_SPEC_MAX;
		if (h < 1u)
			h = 1u;                      /* the bottom row: the band's floor */
		c = mid ? COLOR_ACCENT : h * 6u >= UI_SPEC_MAX * 5u ? COLOR_TX : h * 3u >= UI_SPEC_MAX * 2u ? COLOR_WARN : COLOR_RX;
		if (here || mid) {
			/* where the scan is, or the frequency's own: as wide as the others, solid up to the top half bright,
			 * its level bright (yellow when the strongest is the frequency's own); the arrow under it marks it */
			ST7735S_FillRect(x, SCOPE_Y, 2, (uint8_t)(UI_SPEC_MAX - h), line);
			ST7735S_FillRect(x, (uint8_t)(SCOPE_Y + UI_SPEC_MAX - h), 2, h, here ? COLOR_ACCENT : c);
			if (mid && v->pk[i] > h && v->pk[i] <= UI_SPEC_MAX)
				ST7735S_FillRect(x, (uint8_t)(SCOPE_Y + UI_SPEC_MAX - v->pk[i]), 2, 1, COLOR_DIM);
			if (top && h > 1u)
				ST7735S_FillRect(x, (uint8_t)(SCOPE_Y + UI_SPEC_MAX - h), 2, 1, COLOR_TEXT);
			return;
		}
		if (h < UI_SPEC_MAX)
			ST7735S_FillRect(x, SCOPE_Y, 2, (uint8_t)(UI_SPEC_MAX - h), s_bg);
		ST7735S_FillRect(x, (uint8_t)(SCOPE_Y + UI_SPEC_MAX - h), 2, h, h > 1u ? c : COLOR_FAINT);
		if (top && h > 1u)
			ST7735S_FillRect(x, (uint8_t)(SCOPE_Y + UI_SPEC_MAX - h), 2, 1, COLOR_TEXT);
		if (v->scope == UI_SCOPE_SPEC && v->pk[i] > h && v->pk[i] <= UI_SPEC_MAX)   /* the peak hold: a gray dot where it was lately */
			ST7735S_FillRect(x, (uint8_t)(SCOPE_Y + UI_SPEC_MAX - v->pk[i]), 2, 1, COLOR_DIM);
	}
}

/* the step, and the repeater offset at the right ("OFS +600K") */
static void draw_step_row(const UiSide_t *s, const UiSide_t *o, uint8_t y, bool full)
{
	bool no_tx = s->rx_only || s->wfm;

	if (full || s->step != o->step || s->freq != o->freq || s->tx_freq != o->tx_freq || s->rx_only != o->rx_only
	    || s->wfm != o->wfm) {
		char b[8];
		if (full)
			UI_PrintString("STEP", 2, y, COLOR_DIM, s_bg, 1);
		if (s->step)
			fmt_step(b, s->step);
		else
			b[0] = '-', b[1] = 0;
		UI_PrintPadded(b, 32, y, COLOR_TEXT, s_bg, 6);
		bool shift = !no_tx && s->tx_freq != s->freq;
		UI_PrintString(shift ? "OFS" : "   ", 68, y, COLOR_DIM, s_bg, 1);
		if (shift)
			fmt_offset(b, s->freq, s->tx_freq);
		else
			b[0] = 0;
		print_right(b, LCD_WIDTH - 2u, y, COLOR_ACCENT, 6);
	}
}

/* the column drawn blue with an arrow under it: the frequency's own on the spectrum, where the scan is on the map */
static unsigned scope_marked(const UiMain_t *v)
{
	return v->scope == UI_SCOPE_SPEC ? UI_SCOPE_N / 2u : v->scope == UI_SCOPE_MAP ? v->col_mark : UI_SCOPE_N;
}

static void draw_scope(const UiMain_t *v, bool full)
{
	const UiMain_t *o = &s_shown;
	const UiSide_t *s = &v->side[v->active], *os = &o->side[o->active];

	full = full || v->scope != o->scope;
	if (full || s->freq != os->freq || s->air833 != os->air833 || differ(s->rx_tone, os->rx_tone) || differ(s->heard, os->heard))
		draw_freq_row(s, SCOPE_RX_Y, "RX", s->freq, false, s->wfm ? "" : s->rx_tone);
	if (v->pk_freq) {                    /* a station on the spectrum: where and how strong, in the STEP row's place */
		if (full || v->pk_freq != o->pk_freq || v->pk_dbm != o->pk_dbm || !o->pk_freq) {
			char b[12], t[12];
			if (full || !o->pk_freq) {     /* the STEP row goes */
				ST7735S_FillRect(0, SCOPE_TEXT_Y, LCD_WIDTH, 8, s_bg);
				UI_PrintString("PK", 2, SCOPE_TEXT_Y, COLOR_DIM, s_bg, 1);
			}
			UI_PrintPadded(side_freq(b, s, v->pk_freq), 20, SCOPE_TEXT_Y, COLOR_WARN, s_bg, 9);
			*UI_FormatSignal(t, v->pk_dbm) = 0;
			for (unsigned k = 0; t[k]; k++)
				if (t[k] == ' ')
					t[k] = 0;      /* "S7", not its dBm */
			print_right(t, LCD_WIDTH - 2u, SCOPE_TEXT_Y, COLOR_TEXT, 6);
		}
	} else {
		if (o->pk_freq && !full)         /* the PK row goes */
			ST7735S_FillRect(0, SCOPE_TEXT_Y, LCD_WIDTH, 8, s_bg);
		draw_step_row(s, os, SCOPE_TEXT_Y, full || o->pk_freq);
	}
	if (full)                            /* the gap at the right of the last column */
		ST7735S_FillRect(2u + 3u * UI_SCOPE_N - 1u, SCOPE_Y, (uint8_t)(LCD_WIDTH - 1u - 3u * UI_SCOPE_N), UI_SPEC_MAX, s_bg);
	/* the marked column (the frequency's own, or where the scan is) and an arrow under it, one row apart */
	unsigned m = scope_marked(v), om = scope_marked(o);   /* the old one's column is drawn again below */
	if (full || m != om) {
		ST7735S_FillRect(0, SCOPE_Y + UI_SPEC_MAX, LCD_WIDTH, 2, s_bg);
		ST7735S_FillRect(0, SCOPE_ARROW_Y + 1u, LCD_WIDTH, 1, COLOR_BAR);   /* the line under the panel, whole again */
		if (m < UI_SCOPE_N) {            /* white, its point at y 110, its base set into the line */
			uint8_t mx = (uint8_t)(2u + 3u * m);
			ST7735S_FillRect(mx, SCOPE_ARROW_Y, 2, 1, COLOR_TEXT);
			ST7735S_FillRect((uint8_t)(mx - 1u), SCOPE_ARROW_Y + 1u, 4, 1, COLOR_TEXT);
		}
	}
	for (unsigned i = 0; i < UI_SCOPE_N; i++)
		if (full || v->col[i] != o->col[i] || v->pk[i] != o->pk[i] || (v->col_mark != o->col_mark && (i == v->col_mark || i == o->col_mark))
		    || (m != om && (i == m || i == om)))
			scope_col(v, i);
}

static void draw_details(const UiSide_t *s, const UiSide_t *o, bool full)
{
	bool no_tx = s->rx_only || s->wfm;

	if (full || s->freq != o->freq || s->air833 != o->air833 || differ(s->rx_tone, o->rx_tone) || differ(s->heard, o->heard))
		draw_freq_row(s, ROW_RX_Y, "RX", s->freq, false, s->wfm ? "" : s->rx_tone);
	if (full || s->tx_freq != o->tx_freq || s->air833 != o->air833 || differ(s->tx_tone, o->tx_tone) || s->rx_only != o->rx_only
	    || s->wfm != o->wfm)
		draw_freq_row(s, ROW_TX_Y, "TX", s->tx_freq, no_tx, s->tx_tone);
	draw_step_row(s, o, ROW_STEP_Y, full);
	if (full || s->dbm != o->dbm || s->dbm_now != o->dbm_now || s->noise != o->noise || s->state != o->state
	    || s->fm_level != o->fm_level || s->mic != o->mic || s->pk != o->pk
	    || s->high_power != o->high_power)
		draw_signal(s);
}

static void draw_side(const UiMain_t *v, uint8_t n, bool full)
{
	const UiSide_t *s = &v->side[n], *o = &s_shown.side[n];
	bool active = v->active == n, was = s_shown.active == n;
	bool typing = active && v->entry[0], typed = was && s_shown.entry[0];
	uint8_t y = v->single ? SINGLE_Y : panel_y(n);
	uint8_t big = 14u, tags = v->single ? SINGLE_TAGS : 35u;
	char b[12];

	/* two sides: the selected one on a faint tint. A change of side paints its panel again, all of it, over what is
	 * there (s_wipe); a full redraw comes on a cleared screen, and paints the tint first */
	bool wipe = s_wipe;
	s_bg = !v->single && active ? panel_tint() : COLOR_BG;
	if (!v->single && (full || active != was)) {
		if (!full)
			wipe = true;
		else if (s_bg != COLOR_BG)
			ST7735S_FillRect(0, y, LCD_WIDTH, PANEL_H - 1u, s_bg);
		full = true;
	}
	if (wipe) {
		/* the rows no part paints, empty either way: cleared first, nothing shows */
		if (v->single) {
			ST7735S_FillRect(0, BAND_Y + BAND_H, LCD_WIDTH, SIGNAL_Y - BAND_Y - BAND_H, s_bg);
			ST7735S_FillRect(0, ROW_STEP_Y + 8u, LCD_WIDTH, PANEL_Y0 + 2 * PANEL_H + PANEL_GAP - 1 - ROW_STEP_Y - 8u, s_bg);
		} else {
			ST7735S_FillRect(EDGE_W, (uint8_t)(y + HEAD_H), LCD_WIDTH - EDGE_W, 14u - HEAD_H, s_bg);
			ST7735S_FillRect(EDGE_W, (uint8_t)(y + 30u), LCD_WIDTH - EDGE_W, 5, s_bg);
			ST7735S_FillRect(EDGE_W, (uint8_t)(y + 44u), LCD_WIDTH - EDGE_W, 2, s_bg);
			ST7735S_FillRect(0, (uint8_t)(y + PANEL_H - 2u), LCD_WIDTH, 1, s_bg);
		}
		ST7735S_FillRect(0, y, LCD_WIDTH, HEAD_H, s_bg);   /* the header row, drawn again just below */
	}
	/* both sides: the margin at the left, in the panel's background (a side that receives or sends shows it by its
	 * colored text, its S reading and its bar; the green or red edge there was one sign too many, 2026-12-15) */
	if (!v->single && full)
		ST7735S_FillRect(0, (uint8_t)(y + HEAD_H), EDGE_W, PANEL_H - 2u - HEAD_H, s_bg);
	if (full || active != was) {
		UI_DrawIcon(n ? &ICON_SIDE_B : &ICON_SIDE_A, 2, (uint8_t)(y + 1), active ? COLOR_ACCENT : COLOR_DIM, s_bg);
		if (!v->single)
			ST7735S_FillRect(0, (uint8_t)(y + PANEL_H - 1), LCD_WIDTH, 1, active ? COLOR_ACCENT : COLOR_BAR);
	}
	const char *after = v->single ? s->head : s->sub, *was_after = v->single ? o->head : o->sub;
	/* scanning: a SCAN tag at the right of the selected side's header, lavender, green while stopped on a signal (in
	 * the place of the time since heard, or of the S reading on two sides) */
	bool sc = active && v->scan, sc_was = was && s_shown.scan;
	bool a = ago(s) && !sc, changed = full || a != (ago(o) && !sc_was) || sc != sc_was
	                                  || (sc && v->scan_hold != s_shown.scan_hold);
	/* SCOPE VIEW: the transmit frequency after the number tag (its rows have RX and STEP only), up to the SCAN tag or
	 * the time since heard; trailing zeros go when it would reach them ("TX 146.550") */
	bool txh = v->single && v->scope;
	uint8_t txend = sc ? 97u : a ? 107u : LCD_WIDTH;
	if (txh && (full || active != was || s->num != o->num || changed || s->tx_freq != o->tx_freq || s->rx_only != o->rx_only
	            || s->wfm != o->wfm || s->air833 != o->air833)) {
		char t[4], b[12];
		uint8_t x = 13;
		ST7735S_FillRect(x, (uint8_t)(y + 1), (uint8_t)(txend - x), 9, s_bg);
		if (s->num != UI_NUM_NONE)
			x = pill_on(x, (uint8_t)(y + 1), num_text(t, s->num), COLOR_TEXT, s_bg);
		else
			x = 14;
		bool none = s->rx_only || s->wfm;   /* no transmit here: TX in red, nothing after it (as the TX row) */
		UI_PrintString("TX", x, (uint8_t)(y + 2), none ? COLOR_TX : COLOR_DIM, s_bg, 1);
		x = (uint8_t)(x + 15u);
		if (!none) {
			unsigned n = length(side_freq(b, s, s->tx_freq)), room = (unsigned)(txend - x) / 6u;
			while (n > room && n > 7u && b[n - 1u] == '0')
				b[--n] = 0;
			if (n > room)
				b[room] = 0;
			UI_PrintString(b, x, (uint8_t)(y + 2), COLOR_TEXT, s_bg, 1);
		}
	} else if (!txh && (full || active != was || s->num != o->num || differ(after, was_after))) {
		/* the channel number in a tag of its own ("005", "VFO"), then the zone, the frequency or the name; the same
		 * on one side and on two */
		uint16_t fg = active || v->single ? COLOR_TEXT : COLOR_DIM;
		uint8_t x = 13;
		char t[4], line[9];
		unsigned i = 0;
		ST7735S_FillRect(x, (uint8_t)(y + 1), (uint8_t)(91 - x), 9, s_bg);
		if (s->num != UI_NUM_NONE)
			x = pill_on(x, (uint8_t)(y + 1), num_text(t, s->num), fg, s_bg);
		else
			x = 14;
		for (; after[i] && i < (unsigned)(90 - x) / 6u && i < sizeof line - 1; i++)
			line[i] = after[i];
		line[i] = 0;
		UI_PrintString(line, x, (uint8_t)(y + 2), fg, s_bg, 1);
	}
	if (changed && (!txh || txend < LCD_WIDTH))   /* SCOPE VIEW: from where the TX frequency ends */
		ST7735S_FillRect(txh ? txend : 91u, (uint8_t)(y + 1), (uint8_t)(LCD_WIDTH - (txh ? txend : 91u)), 9, s_bg);
	if (sc && changed)
		pill_on(LCD_WIDTH - 2u - 27u, (uint8_t)(y + 1), "SCAN", v->scan_hold ? COLOR_RX : COLOR_SCAN, s_bg);
	if (a && (changed || differ(s->since, o->since) || s->since_new != o->since_new))
		draw_ago(s, (uint8_t)(y + 2), txh ? 3u : 6u);
	/* two sides: the side's own S reading at the right of its header, in the color of its strength ("S9+10"); "TX"
	 * while sending. One side: nothing there but the time since last heard (the bottom line has the signal; a speaker
	 * icon there went, 2026-12-17) */
	if (!v->single && !a && !sc && (changed || s->state != o->state || s->dbm != o->dbm)) {
		char t[12];
		uint16_t tc = COLOR_RX;
		t[0] = 0;
		if (s->state == UI_STATE_TX) {
			t[0] = 'T'; t[1] = 'X'; t[2] = 0;
			tc = COLOR_TX;
		} else if (s->state == UI_STATE_RX && s->dbm) {
			UI_FormatSignal(t, s->dbm);
			for (unsigned i = 0; t[i]; i++)
				if (t[i] == ' ')
					t[i] = 0;
			tc = s->dbm >= -73 ? COLOR_TX : s->dbm >= -93 ? COLOR_WARN : COLOR_RX;
		} else if (s->state == UI_STATE_RX) {
			t[0] = 'R'; t[1] = 'X'; t[2] = 0;
		}
		print_right(t, LCD_WIDTH - 2u, (uint8_t)(y + 2), tc, 6);
	}
	/* two sides: the meter across the panel, between the big line and the tags, only while the side receives or sends
	 * (an idle panel stays clean). Broadcast FM: its receiver's level, in one color (no S scale) */
	if (!v->single && (full || s->state != o->state || s->dbm_now != o->dbm_now || s->dbm != o->dbm || s->meter != o->meter
	                   || s->fm_level != o->fm_level || s->mic != o->mic || s->pk != o->pk)) {
		int lit = s->state == UI_STATE_TX ? DUAL_SEGS : s->dbm_now ? bar_lit(s->dbm_now, DUAL_SEGS)
		        : s->dbm ? bar_lit(s->dbm, DUAL_SEGS) : s->fm_level ? s->fm_level * DUAL_SEGS / 60
		        : s->meter > 0 ? s->meter * DUAL_SEGS / UI_METER_BARS : 0;
		bool bar = !(s->state == UI_STATE_IDLE && s->meter <= 0);
		if (!bar)
			ST7735S_FillRect(DUAL_BAR_X, (uint8_t)(y + DUAL_BAR_Y), 3 * DUAL_SEGS - 1, 3, s_bg);
		else if (s->state == UI_STATE_TX && s->mic)   /* sending: the microphone's level */
			draw_mic_bar(DUAL_BAR_X, (uint8_t)(y + DUAL_BAR_Y), 3, DUAL_SEGS, s->mic);
		else if (bar)
			draw_level_bar(DUAL_BAR_X, (uint8_t)(y + DUAL_BAR_Y), 3, DUAL_SEGS, lit,
			               s->state == UI_STATE_TX ? COLOR_TX : COLOR_RX, s->state != UI_STATE_TX && !s->dbm && s->fm_level,
			               s->state == UI_STATE_TX ? 0u : s->pk);
	}
	if (v->single) {
		if (full || typing || typed || active != was || s->freq != o->freq || s->air833 != o->air833 || differ(s->big, o->big)
		    || s->state != o->state) {
			uint16_t panel = s_bg;       /* personal build: in its display window (display_frame) */

			s_bg = display_fill();
			draw_band(s, typing ? v->entry : "", active);
			s_bg = panel;
			display_frame(0, BAND_Y - 1u, LCD_WIDTH, BAND_H + 2u, panel, active);
		}
	} else if (typing || full || typed || active != was || s->freq != o->freq || s->air833 != o->air833 || differ(s->big, o->big)
	           || s->state != o->state) {
		uint16_t panel = s_bg;               /* personal build: in its display window, rows 12-29 (display_frame) */

		s_bg = display_fill();
		if (full)
			ST7735S_FillRect(3, (uint8_t)(y + 13u), 122, 16, s_bg);
	if (typing) {
		if (wipe || (!full && !typed)) {     /* what a 10-character name left either side of the typed digits */
			ST7735S_FillRect(EDGE_W, (uint8_t)(y + big), 10u - EDGE_W, 16, s_bg);
			ST7735S_FillRect(118, (uint8_t)(y + big), LCD_WIDTH - 118u, 16, s_bg);
		}
		if (full || !typed || differ(v->entry, s_shown.entry))
			UI_PrintString(v->entry, 10, (uint8_t)(y + big), COLOR_WARN, s_bg, 2);
	} else {
		uint8_t bx = 10u;
		const char *t = s->big[0] ? s->big : side_freq(b, s, s->freq);
		unsigned len = length(t);
		if (!full && s->big[0] && UFONT_Ready() && len * UFONT_Width() > LCD_WIDTH - bx - 2u)
			ST7735S_FillRect(bx, (uint8_t)(y + big), (uint8_t)(LCD_WIDTH - bx), 16, s_bg);   /* a wide font name before */
		if (s->big[0] && UFONT_Ready() && len * UFONT_Width() <= LCD_WIDTH - bx - 2u) {
			/* a channel's name in its installed font: the whole 14-pixel line from the edge, so a longer name
			 * from before (a 10-character one reaches x 4 to 124) leaves nothing of itself */
			ST7735S_FillRect(EDGE_W, (uint8_t)(y + big), LCD_WIDTH - EDGE_W, 16, s_bg);
			UFONT_Print(t, bx, (uint8_t)(y + big + (14u - UFONT_Height()) / 2u), freq_color(s, active), s_bg,
			            (uint8_t)len);
		} else if (!s->big[0] && len >= 7 && len <= 9 && t[3] == '.') {
			/* a frequency as on the one-side view: "146.52" large, "000" small on its baseline (an 8.33 kHz
			 * airband name "118.01" and "0") */
			const uint8_t ty = (uint8_t)(y + big), sx = (uint8_t)(bx + 72u), sw = (uint8_t)(6u * (len - 6u));
			char mhz[7] = { t[0], t[1], t[2], t[3], t[4], t[5], 0 };
			char small[4] = { t[6], len > 7 ? t[7] : 0, len > 8 ? t[8] : 0, 0 };
			ST7735S_FillRect(EDGE_W, ty, (uint8_t)(bx - EDGE_W), 16, s_bg);
			ST7735S_FillRect(sx, ty, (uint8_t)(LCD_WIDTH - sx), 7, s_bg);
			ST7735S_FillRect(sx, (uint8_t)(ty + 15u), (uint8_t)(LCD_WIDTH - sx), 1, s_bg);
			ST7735S_FillRect((uint8_t)(sx + sw), (uint8_t)(ty + 7u), (uint8_t)(LCD_WIDTH - sx - sw), 8, s_bg);
			UI_PrintString(mhz, bx, ty, freq_color(s, active), s_bg, 2);
			UI_PrintString(small, sx, (uint8_t)(ty + 7u), freq_color(s, active), s_bg, 1);
		} else if (len <= 9) {                  /* large, 9 characters */
			char p[10];
			unsigned i = 0;
			for (; i < 9 && t[i]; i++)
				p[i] = t[i];
			for (; i < 9; i++)
				p[i] = ' ';
			p[9] = 0;
			/* what a 10-character name left either side */
			ST7735S_FillRect(EDGE_W, (uint8_t)(y + big), (uint8_t)(bx - EDGE_W), 16, s_bg);
			ST7735S_FillRect((uint8_t)(bx + 108u), (uint8_t)(y + big), (uint8_t)(LCD_WIDTH - bx - 108u), 16, s_bg);
			UI_PrintString(p, bx, (uint8_t)(y + big), freq_color(s, active), s_bg, 2);
		} else {
			/* 10 characters or more: large too, from x 4 (the edge and 4 pixels at the right left over), so every
			 * channel has the same size. A longer name loses its spaces from the left until it fits ("FAMILY CH 1"
			 * is "FAMILYCH 1": the end, often what tells channels apart, stays), then is cut; the whole name is on
			 * one side */
			char p[13];
			unsigned i = 0, n = len, k;
			for (k = 0; k < len && k < sizeof p - 1; k++)
				p[k] = t[k];
			p[k] = 0;
			n = k;
			for (k = 0; n > 10 && k < n; ) {
				if (p[k] == ' ') {
					for (i = k; i < n; i++)
						p[i] = p[i + 1];
					n--;
				} else
					k++;
			}
			p[n > 10 ? 10 : n] = 0;
			ST7735S_FillRect(EDGE_W, (uint8_t)(y + big), 4u - EDGE_W, 16, s_bg);
			ST7735S_FillRect(124, (uint8_t)(y + big), LCD_WIDTH - 124u, 16, s_bg);
			UI_PrintString(p, 4, (uint8_t)(y + big), freq_color(s, active), s_bg, 2);
		}
	}
		s_bg = panel;
		ST7735S_FillRect(126, (uint8_t)(y + 12u), LCD_WIDTH - 126u, 18, panel);   /* the big line's clearing reaches x 127 */
		display_frame(2, (uint8_t)(y + 12u), 124, 18, panel, active);
	}
	if (full || active != was || s->am != o->am || s->narrow != o->narrow || s->wfm != o->wfm || s->high_power != o->high_power
	    || s->squelch != o->squelch
	    || differ(s->mode, o->mode)
	    || s->shift != o->shift || s->tone_kind != o->tone_kind || differ(s->tone, o->tone) || differ(s->heard, o->heard)
	    || s->scan_skip != o->scan_skip || s->ptt_id != o->ptt_id || s->rx_only != o->rx_only)
		draw_tags(s, (uint8_t)(y + tags), active, !v->single);
	if (v->single) {
		if (wipe) {                      /* the signal bar's gaps and the rows' gaps: just before they are drawn */
			ST7735S_FillRect(0, SIGNAL_Y, LCD_WIDTH, SINGLE_Y + SINGLE_TAGS - SIGNAL_Y, s_bg);
			ST7735S_FillRect(0, SINGLE_Y + SINGLE_TAGS + 9u, LCD_WIDTH, ROW_STEP_Y + 8u - SINGLE_Y - SINGLE_TAGS - 9u, s_bg);
		}
		if (v->scope) {
			if (full || s->dbm != o->dbm || s->dbm_now != o->dbm_now || s->noise != o->noise || s->state != o->state
			    || s->fm_level != o->fm_level || s->mic != o->mic || s->pk != o->pk)
				draw_signal(s);
			draw_scope(v, full);
		} else
			draw_details(s, o, full);
	}
}

/* ------------------------------------------------------------------------------------------- SINGLE VFO, large
 * Personal build (2026-12-19): WATCH MODE SINGLE VFO for eyes that cannot read the small font. Only what is needed to
 * use the radio, all of it at least twice the font: the channel, its name or frequency, the signal and what the radio
 * is doing. Each row paints its whole width when it changes, so nothing is cleared first. Layout in ui/screen_main.h. */
#define SIMPLE_HEAD_Y  14u
#define SIMPLE_BIG_Y   33u
#define SIMPLE_BIG_H   24u
#define SIMPLE_FREQ_Y  60u
#define SIMPLE_BAR_Y   79u
#define SIMPLE_BAR_H   12u
#define SIMPLE_SIG_Y   94u
#define SIMPLE_BOT_Y   112u

/* a frequency without the zeros at its end past the kHz, and without the leading space: "146.520", "446.00625" */
static const char *simple_freq(char *b, const UiSide_t *s, uint32_t f)
{
	unsigned n = length(side_freq(b, s, f));

	while (n > 7u && b[n - 1u] == '0')
		b[--n] = 0;
	return b[0] == ' ' ? b + 1 : b;
}

/* a row of 16 pixels (24 for the big one) with t centred, at `scale`; empty: the row cleared */
static void simple_row(const char *t, unsigned n, uint8_t scale, uint8_t y, uint8_t h, uint16_t fg)
{
	if (!n)
		ST7735S_FillRect(0, y, LCD_WIDTH, h, s_bg);
	else
		band_line(t, n, scale, y, h, 0, fg);
}

/* the header's two parts: "CH 5" (the zone and the name are elsewhere or left out), "VFO", or a broadcast station's
 * name; at the right what the radio is doing */
static unsigned simple_left(const UiSide_t *s, char *t)
{
	unsigned n = 0;

	if (s->num == UI_NUM_NONE) {
		while (s->label[n] && n < 9u) {
			t[n] = s->label[n];
			n++;
		}
	} else if (!s->num) {
		t[0] = 'V', t[1] = 'F', t[2] = 'O';
		n = 3;
	} else {
		char d[4];
		unsigned k = 0, v = s->num;
		t[n++] = 'C', t[n++] = 'H', t[n++] = ' ';
		do
			d[k++] = (char)('0' + v % 10u);
		while ((v /= 10u) && k < 3u);
		while (k)
			t[n++] = d[--k];
	}
	t[n] = 0;
	return n;
}

static const char *simple_right(const UiMain_t *v, const UiSide_t *s, uint16_t *c)
{
	if (s->state == UI_STATE_TX) {
		*c = COLOR_TX;
		return "TX";
	}
	if (v->scan) {
		*c = v->scan_hold ? COLOR_RX : COLOR_SCAN;
		return "SCAN";
	}
	*c = COLOR_RX;
	return s->state == UI_STATE_RX ? "RX" : "";
}

/* the big line's text and its length: what is typed, the name, or the frequency */
static unsigned simple_big(const UiMain_t *v, const UiSide_t *s, char *p, uint16_t *fg)
{
	char b[12];
	const char *t = v->entry[0] ? v->entry : s->big[0] ? s->big : simple_freq(b, s, s->freq);
	unsigned n = 0, k;

	*fg = v->entry[0] ? COLOR_WARN : freq_color(s, true);
	for (; t[n] && n < 12u; n++)
		p[n] = t[n];
	while (n && p[n - 1u] == ' ')       /* typed digits come padded */
		n--;
	p[n] = 0;
	if (n * 18u <= LCD_WIDTH)
		return n;
	/* twice the font: up to 10 characters; a longer name loses its spaces from the left, then its end (as on two sides) */
	for (k = 0; n > 10u && k < n; ) {
		if (p[k] == ' ') {
			for (unsigned i = k; i < n; i++)
				p[i] = p[i + 1u];
			n--;
		} else
			k++;
	}
	if (n > 10u)
		n = 10u;
	p[n] = 0;
	return n;
}

static void draw_simple(const UiMain_t *v, bool full)
{
	const UiSide_t *s = &v->side[v->active], *o = &s_shown.side[s_shown.active];
	char t[13], u[13];
	uint16_t c, oc;
	unsigned n, m;

	s_bg = COLOR_BG;
	if (full) {                          /* the gaps between the rows */
		ST7735S_FillRect(0, SIMPLE_HEAD_Y - 3u, LCD_WIDTH, 3, s_bg);
		ST7735S_FillRect(0, SIMPLE_HEAD_Y + 16u, LCD_WIDTH, SIMPLE_BIG_Y - SIMPLE_HEAD_Y - 16u, s_bg);
		ST7735S_FillRect(0, SIMPLE_BIG_Y + SIMPLE_BIG_H, LCD_WIDTH, SIMPLE_FREQ_Y - SIMPLE_BIG_Y - SIMPLE_BIG_H, s_bg);
		ST7735S_FillRect(0, SIMPLE_FREQ_Y + 16u, LCD_WIDTH, SIMPLE_BAR_Y - SIMPLE_FREQ_Y - 16u, s_bg);
		ST7735S_FillRect(0, SIMPLE_BAR_Y, 2, SIMPLE_BAR_H, s_bg);
		ST7735S_FillRect(LCD_WIDTH - 2u, SIMPLE_BAR_Y, 2, SIMPLE_BAR_H, s_bg);
		ST7735S_FillRect(0, SIMPLE_BAR_Y + SIMPLE_BAR_H, LCD_WIDTH, SIMPLE_SIG_Y - SIMPLE_BAR_Y - SIMPLE_BAR_H, s_bg);
		ST7735S_FillRect(0, SIMPLE_SIG_Y + 16u, LCD_WIDTH, SIMPLE_BOT_Y - SIMPLE_SIG_Y - 16u, s_bg);
		ST7735S_FillRect(0, SIMPLE_HEAD_Y, 4, 16, s_bg);
		ST7735S_FillRect(LCD_WIDTH - 4u, SIMPLE_HEAD_Y, 4, 16, s_bg);
	}

	/* the header: the left part padded to where the right part starts, in two prints of the whole 10 characters */
	n = simple_left(s, t);
	simple_left(o, u);
	const char *r = simple_right(v, s, &c), *ro = simple_right(&s_shown, o, &oc);
	m = length(r);
	if (full || differ(t, u) || differ(r, ro) || c != oc) {
		unsigned room = 10u - m;
		for (unsigned i = n; i < room; i++)
			t[i] = ' ';
		t[room] = 0;
		UI_PrintString(t, 4, SIMPLE_HEAD_Y, COLOR_TEXT, s_bg, 2);
		if (m)
			UI_PrintString(r, (uint8_t)(4u + 12u * room), SIMPLE_HEAD_Y, c, s_bg, 2);
	}

	/* the name or the frequency */
	{
		uint16_t fg, ofg;
		n = simple_big(v, s, t, &fg);
		m = simple_big(&s_shown, o, u, &ofg);
		if (full || n != m || differ(t, u) || fg != ofg)
			simple_row(t, n, n * 18u <= LCD_WIDTH ? 3u : 2u, SIMPLE_BIG_Y, SIMPLE_BIG_H, fg);
	}

	/* a channel's frequency under its name */
	{
		char b[12], bo[12];
		const char *f = s->big[0] && !v->entry[0] ? simple_freq(b, s, s->freq) : "";
		const char *fo = o->big[0] && !s_shown.entry[0] ? simple_freq(bo, o, o->freq) : "";
		if (full || differ(f, fo))
			simple_row(f, length(f), 2, SIMPLE_FREQ_Y, 16, COLOR_TEXT);
	}

	/* the signal bar, as one side's but 12 pixels high */
	if (full || s->dbm != o->dbm || s->dbm_now != o->dbm_now || s->noise != o->noise || s->state != o->state
	    || s->fm_level != o->fm_level || s->mic != o->mic || s->pk != o->pk)
		draw_signal_at(s, SIMPLE_BAR_Y, SIMPLE_BAR_H);

	/* receiving: the S reading in its color; sending: the power */
	{
		char a[12], b[12];
		uint16_t ac = COLOR_RX, bc = COLOR_RX;
		const UiSide_t *x[2] = { s, o };
		char *w[2] = { a, b };
		uint16_t *wc[2] = { &ac, &bc };
		for (unsigned i = 0; i < 2u; i++) {
			const UiSide_t *e = x[i];
			w[i][0] = 0;
			if (e->state == UI_STATE_TX) {
				const char *q = e->high_power ? "HIGH" : "LOW";
				unsigned k = 0;
				while ((w[i][k] = q[k]) != 0)
					k++;
				*wc[i] = COLOR_TX;
			} else if (e->state == UI_STATE_RX && e->dbm) {
				UI_FormatSignal(w[i], e->dbm);
				for (unsigned k = 0; w[i][k]; k++)
					if (w[i][k] == ' ')
						w[i][k] = 0;
				*wc[i] = e->dbm >= -73 ? COLOR_TX : e->dbm >= -93 ? COLOR_WARN : COLOR_RX;
			}
		}
		if (full || differ(a, b) || ac != bc)
			simple_row(a, length(a), 2, SIMPLE_SIG_Y, 16, ac);
	}
}

/* the bottom line: twice the font when it fits (10 characters, one color), else as on the other views */
static void simple_bottom(const UiMain_t *v, bool full)
{
	const UiMain_t *o = &s_shown;
	unsigned n = length(v->bottom);
	bool big = n <= 10u && !v->bottom_split;

	if (!full && !differ(v->bottom, o->bottom) && v->bottom_color == o->bottom_color && v->bottom_split == o->bottom_split
	    && v->bottom_color2 == o->bottom_color2)
		return;
	s_bg = COLOR_BG;
	if (big) {
		simple_row(v->bottom, n, 2, SIMPLE_BOT_Y, 16, v->bottom_color);
		return;
	}
	ST7735S_FillRect(0, SIMPLE_BOT_Y, LCD_WIDTH, 4, COLOR_BG);
	ST7735S_FillRect(0, SIMPLE_BOT_Y + 12u, LCD_WIDTH, 4, COLOR_BG);
	ST7735S_FillRect(126, SIMPLE_BOT_Y + 4u, 2, 8, COLOR_BG);
	if (v->bottom_split && v->bottom_split < 21u) {
		char left[22];
		unsigned k = 0;
		for (; k < v->bottom_split && v->bottom[k]; k++)
			left[k] = v->bottom[k];
		left[k] = 0;
		UI_PrintPadded(left, 0, SIMPLE_BOT_Y + 4u, v->bottom_color, COLOR_BG, v->bottom_split);
		UI_PrintPadded(v->bottom + k, (uint8_t)(6u * k), SIMPLE_BOT_Y + 4u, v->bottom_color2, COLOR_BG, (uint8_t)(21u - k));
	} else
		UI_PrintPadded(v->bottom, 0, SIMPLE_BOT_Y + 4u, v->bottom_color, COLOR_BG, 21);
}

/* ------------------------------------------------------------------------------------------- whole screen */
void UI_MainDraw(const UiMain_t *v, bool full)
{
	/* the layout has changed: everything again, on a cleared screen. The one side shown has changed (A/B, a PTT of
	 * the other side): that side whole, painted over the other (s_wipe), the top bar and the bottom line as they are */
	bool swap = v->single && s_shown.single && v->active != s_shown.active && !full;
	bool simple = v->single && v->simple;
	if (v->single != s_shown.single || !v->scope != !s_shown.scope || simple != (s_shown.single && s_shown.simple))
		full = true;
	if (full)
		ST7735S_FillRect(0, 0, LCD_WIDTH, LCD_HEIGHT, COLOR_BG);
	draw_status(v, full);
	if (simple) {
		draw_simple(v, full || swap);
		simple_bottom(v, full);
		s_shown = *v;
		return;
	}
	if (v->single) {
		if (full)                            /* the line over the bottom text, where side B's panel ends */
			ST7735S_FillRect(0, PANEL_Y0 + 2 * PANEL_H + PANEL_GAP - 1, LCD_WIDTH, 1, COLOR_BAR);
		s_wipe = swap;
		draw_side(v, v->active, full || swap);
		s_wipe = false;
	} else {
		draw_side(v, 0, full);
		draw_side(v, 1, full);
	}
	bool text = full || differ(v->bottom, s_shown.bottom) || v->bottom_color != s_shown.bottom_color
	            || v->bottom_split != s_shown.bottom_split || v->bottom_color2 != s_shown.bottom_color2
	            || v->bottom_side != s_shown.bottom_side || v->bottom_num != s_shown.bottom_num;
	/* personal build (2026-12-19): with a side's badge the text starts after the spaces left for it, so a change in the
	 * text (the noise floor at the right, a few times a second) does not paint over the badge and its number, which
	 * are drawn again only when they change: they flickered */
	uint8_t skip = 0;
	bool badge = v->bottom_side && (full || v->bottom_side != s_shown.bottom_side || v->bottom_num != s_shown.bottom_num
	                                || v->bottom_color != s_shown.bottom_color);
	if (v->bottom_side)
		while (skip < 6u && v->bottom[skip] == ' ')
			skip++;
	if (text && v->bottom_split && v->bottom_split < 21u) {
		/* two colors: the RX time, then the DTMF heard */
		char left[22];
		uint8_t k = skip;
		for (; k < v->bottom_split && v->bottom[k]; k++)
			left[k - skip] = v->bottom[k];
		left[k - skip] = 0;
		if (v->bottom_split > skip)
			UI_PrintPadded(left, (uint8_t)(6u * skip), BOTTOM_Y + 2, v->bottom_color, COLOR_BG,
			               (uint8_t)(v->bottom_split - skip));
		UI_PrintPadded(v->bottom + k, (uint8_t)(6u * k), BOTTOM_Y + 2, v->bottom_color2, COLOR_BG,
		               (uint8_t)(21u - k));
	} else if (text)
		UI_PrintPadded(v->bottom + skip, (uint8_t)(6u * skip), BOTTOM_Y + 2, v->bottom_color, COLOR_BG, (uint8_t)(21u - skip));
	if (badge) {                         /* the side's badge and number tag, as on its panel ("(B) [003] PMR3") */
		ST7735S_FillRect(0, BOTTOM_Y + 1, (uint8_t)(6u * skip), 10, COLOR_BG);
		UI_DrawIcon(v->bottom_side == 2u ? &ICON_SIDE_B : &ICON_SIDE_A, 0, BOTTOM_Y + 1, v->bottom_color, COLOR_BG);
		if (v->bottom_num != UI_NUM_NONE) {
			char t[4];
			pill_on(12, BOTTOM_Y + 1, num_text(t, v->bottom_num), v->bottom_color, COLOR_BG);
		}
	}
	s_shown = *v;
}
