/* Open-UV5R-Mini, Island edition: the ISLAND screen style. See ui/island.h. */
#include "ui/island.h"
#include "app/monitor.h"
#include "driver/st7735s.h"
#include "store/name.h"
#include "ui/helper.h"
#include "ui/island_gfx.h"
#include "ui/keyline.h"
#include "ui/status.h"
#include "ui/level.h"
#include "ui/theme.h"

/* ------------------------------------------------------------------------------------------- bands */
/* The parts of the band being made. A box: x, y, w, h with corners of radius r. A text: its pen x and the top of its
 * capitals y, in at most w pixels (0 = to the edge). An icon: 16 x 16 at x, y. */
enum { P_BOX, P_TEXT, P_ICON, P_RING, P_BAR, P_TILE };   /* a ring: its middle x, y, outer radius w, thickness h, r percent of it */
typedef struct {
	uint8_t     kind, w, h, r;
	int16_t     x, y;
	uint16_t    c;
	const void *p;
	const IslFont_t *f;
} Part_t;
#define PARTS 32u
static Part_t  s_part[PARTS];
static uint8_t s_n;

enum { B_BAR, B_1, B_2, B_3, B_4, B_5, B_6, B_7, B_COUNT };
static uint32_t s_sum[B_COUNT];   /* what each band had when last sent */
/* A name of the parts went on by a pixel (roll): its rectangle, columns x to x + w - 1 and rows y0 to y1 - 1, for the
 * remote's picture (app/monpic.h PIC_Scroll, "!pic s x3"); band() gives it the band's rows. n 2: two in one band */
static struct { uint8_t x, w, y0, y1, n; } s_shift;

static unsigned len(const char *s)
{
	unsigned n = 0;
	while (s && s[n])
		n++;
	return n;
}

static bool same(const char *a, const char *b)
{
	while (*a && *a == *b)
		a++, b++;
	return *a == *b;
}

static char *put(char *d, const char *s, const char *end)   /* s after d, d's end kept 0; the new end */
{
	while (*s && d < end)
		*d++ = *s++;
	*d = 0;
	return d;
}

static uint16_t mix(uint16_t b, uint16_t a, unsigned num, unsigned den) { return THEME_Mix(b, a, num, den); }

static Part_t *part(uint8_t kind, int x, int y, unsigned w, unsigned h, uint16_t c)
{
	static Part_t none;
	Part_t *p = s_n < PARTS ? &s_part[s_n++] : &none;

	p->kind = kind;
	p->x = (int16_t)x;
	p->y = (int16_t)y;
	p->w = (uint8_t)w;
	p->h = (uint8_t)h;
	p->r = 0;
	p->c = c;
	p->p = 0;
	p->f = 0;
	return p;
}

static void box(int x, int y, unsigned w, unsigned h, unsigned r, uint16_t c)
{
	part(P_BOX, x, y, w, h, c)->r = (uint8_t)r;
}

static void rimmed(int x, int y, unsigned w, unsigned h, unsigned r, uint16_t rim, uint16_t fill)
{
	box(x, y, w, h, r, rim);
	box(x + 1, y + 1, w - 2u, h - 2u, r - 1u, fill);
}

static void icon(unsigned i, int x, int y, uint16_t c)
{
	part(P_ICON, x, y, ISL_ICON, ISL_ICON, c)->p = ISL_ICONS[i < ISL_ICON_COUNT ? i : ISL_I_ABOUT];
}

static void small_icon(unsigned i, int x, int y, uint16_t c)
{
	part(P_ICON, x, y, ISL_SMALL, ISL_SMALL, c)->p = ISL_SMALLS[i < ISL_SMALL_COUNT ? i : 0];
}

static const IslGlyph_t *glyph(const IslFont_t *f, char c)
{
	uint8_t u = (uint8_t)c;

	if (u < f->first || u > f->last)
		u = f->first;                    /* a space */
	return &f->g[u - f->first];
}

/* c's step; *dx: how far to the right it is in it (a digit of a font for times, in the middle) */
static unsigned step_of(const IslFont_t *f, char c, int *dx)
{
	unsigned adv = glyph(f, c)->adv;

	*dx = 0;
	if (c == ' ' && f == &ISL_FONT_C1)   /* its words were too close to tell apart */
		return adv + 1u;
	if (!f->tab || c < '0' || c > '9')
		return adv;
	*dx = f->tab >= adv ? (int)(f->tab - adv) / 2 : -1;
	return f->tab;
}

static unsigned width(const IslFont_t *f, const char *s)
{
	unsigned w = 0;
	int dx;
	for (; s && *s; s++)
		w += step_of(f, *s, &dx);
	return w;
}

/* s must stay as it is until the band is sent. The x after it. */
static int text(const IslFont_t *f, const char *s, int x, int y, unsigned max, uint16_t c)
{
	Part_t *p = part(P_TEXT, x, y, max ? max : (unsigned)(LCD_WIDTH - x), f->cap, c);
	unsigned w = width(f, s);

	p->p = s;
	p->f = f;
	return x + (int)(w < p->w ? w : p->w);
}

static void text_right(const IslFont_t *f, const char *s, int x_end, int y, uint16_t c)
{
	text(f, s, x_end - (int)width(f, s), y, 0, c);
}

static void text_mid(const IslFont_t *f, const char *s, int mid, int y, unsigned max, uint16_t c)
{
	unsigned w = width(f, s);

	int x;

	w = w > max ? max : w;
	x = mid - (int)w / 2;
	x = x + (int)w > LCD_WIDTH ? LCD_WIDTH - (int)w : x < 0 ? 0 : x;
	text(f, s, x, y, max, c);
}

/* the first of the fonts, largest first, that has every letter of s and room for it; else the last one */
static const IslFont_t *fitting(const IslFont_t *const *f, unsigned n, const char *s, unsigned room)
{
	for (;; f++) {
		bool has = true;
		for (const char *q = s; *q; q++)
			has = has && (uint8_t)*q >= (*f)->first && (uint8_t)*q <= (*f)->last;
		if (--n == 0 || (has && width(*f, s) <= room))
			return *f;
	}
}

static uint16_t on_color(uint16_t c)     /* text on a fill: dark on a light one, else light */
{
	unsigned l = (c >> 11) * 2u * 3u + (c >> 5 & 63u) * 6u + (c & 31u) * 2u;   /* 0..626 */

	return l > 300u ? RGB565(0, 0, 0) : RGB565(255, 255, 255);
}

#define ROUND 3u                         /* the corners of a badge */
static int badge(const char *s, int x, int y, uint16_t fill, uint16_t c)   /* 14 high; the x after it */
{
	/* in the middle by the letters' pixels: their steps have a gap at the right that moved them */
	const IslGlyph_t *a = glyph(&ISL_FONT_S, s[0]), *z = glyph(&ISL_FONT_S, s[len(s) - 1u]);
	unsigned ink = width(&ISL_FONT_S, s) - z->adv + (unsigned)(z->x + z->w - a->x), w = ink + 8u;

	w = w < 14u ? 14u + (ink & 1u) : w;
	box(x, y, w, 14, ROUND, fill);       /* capitals are 8 high: 3 over them and 3 under */
	text(&ISL_FONT_S, s, x + (int)(w - ink) / 2 - a->x, y + 3, 0, c);
	return x + (int)w;
}

/* the same 9 high, in the small capitals: the other side in the footer */
static int badge_small(const char *s, int x, int y, uint16_t fill, uint16_t c)
{
	const IslGlyph_t *a = glyph(&ISL_FONT_C1, s[0]), *z = glyph(&ISL_FONT_C1, s[len(s) - 1u]);
	unsigned ink = width(&ISL_FONT_C1, s) - z->adv + (unsigned)(z->x + z->w - a->x), w = ink + 4u;

	w = w < 9u ? 9u + (ink & 1u ? 0u : 1u) : w;
	box(x, y, w, 9, ROUND, fill);
	text(&ISL_FONT_C1, s, x + (int)(w - ink) / 2 - a->x, y + 1, 0, c);
	return x + (int)w;
}
static int pill(const char *s, int x, int y, uint16_t fill) { return badge(s, x, y, fill, on_color(fill)) + 2; }

static uint16_t blend(uint16_t b, uint16_t a, unsigned cov, unsigned full)
{
	return cov >= full ? a : cov ? mix(b, a, cov, full) : b;
}

static unsigned root(unsigned v)
{
	unsigned r = 0;

	for (unsigned b = 128u; b; b >>= 1)
		if ((r + b) * (r + b) <= v)
			r += b;
	return r;
}

/* how much of the pixel dx, dy inward from the box's corner is in the round corner of radius r, 0-16 */
static unsigned corner(unsigned r, unsigned dx, unsigned dy)
{
	unsigned a = 2u * (r - dx) - 1u, b = 2u * (r - dy) - 1u;
	int c = (int)(16u * r + 8u) - (int)root(64u * (a * a + b * b));

	return c < 0 ? 0u : c > 16 ? 16u : (unsigned)c;
}

static void row_box(const Part_t *p, int y, uint16_t *l)
{
	unsigned dy = (unsigned)(y - p->y), r = p->r;
	int x0 = p->x < 0 ? 0 : p->x, x1 = p->x + p->w > LCD_WIDTH ? LCD_WIDTH : p->x + p->w;

	if (dy >= p->h)
		return;
	if (p->h - 1u - dy < dy)
		dy = p->h - 1u - dy;
	/* the round corners pixel by pixel, all between them as it is: most of a box is that */
	int in0 = dy < r ? p->x + (int)r : x0, in1 = dy < r ? p->x + (int)p->w - (int)r : x1;

	for (int x = x0; x < x1; x++) {
		if (x >= in0 && x < in1) {
			for (int end = in1 < x1 ? in1 : x1; x < end; x++)
				l[x] = p->c;
			if (x >= x1)
				break;
		}
		unsigned dx = (unsigned)(x - p->x), e = p->w - 1u - dx;
		dx = e < dx ? e : dx;
		l[x] = dx < r ? blend(l[x], p->c, corner(r, dx, dy), 16u) : p->c;
	}
}

static void row_bits(const uint8_t *bits, unsigned w, unsigned row, int x, int from, int end, uint16_t c, uint16_t *l, bool letter)
{
	unsigned at = row * w;

	for (unsigned i = 0; i < w; i++, at++, x++) {
		unsigned v = at & 1u ? bits[at / 2u] & 15u : bits[at / 2u] >> 4;
		if (letter)
			v = ISL_Edge(v);
		if (v && x >= from && x < end)
			l[x] = blend(l[x], c, v, 15u);
	}
}

static void row_text(const Part_t *p, int y, uint16_t *l)
{
	int from = p->r, x = p->x, end = (from ? from : x) + p->w, dy = y - p->y;   /* from: a name that scrolls */

	end = end > LCD_WIDTH ? LCD_WIDTH : end;

	for (const char *s = p->p; *s && x < end; s++) {
		const IslGlyph_t *g = glyph(p->f, *s);
		int r = dy - g->y, dx;
		unsigned adv = step_of(p->f, *s, &dx);
		dx += g->x;
		if (!from && x + dx + g->w > end)   /* no part of a letter */
			return;
		if (r >= 0 && r < g->h)
			row_bits(p->f->bits + g->at, g->w, (unsigned)r, x + dx, from, end, p->c, l, true);
		x += (int)adv;
	}
}

/* A part of a ring, clockwise from the top. In 1/8 pixels from the middle; its end is a line at p->r * 3.6 degrees. */
static void row_ring(const Part_t *p, int y, uint16_t *l)
{
	static const uint8_t SIN[26] = { 0, 16, 32, 48, 64, 79, 94, 109, 123, 137, 150, 163, 175, 186, 197, 207, 216, 224, 231, 237,
	                                 243, 248, 251, 253, 255, 255 };   /* of a quarter turn in 25 steps, times 255 */
	int  dy = y - p->y, R = p->w, q = p->r / 25, k = p->r % 25;
	int  s = SIN[k], c = SIN[25 - k];
	int  ex = q == 0 ? s : q == 1 ? c : q == 2 ? -s : -c, ey = q == 0 ? -c : q == 1 ? s : q == 2 ? c : -s;

	if (dy < -R || dy > R)
		return;
	for (int dx = -R; dx <= R; dx++) {
		int d = (int)root((unsigned)(64 * (dx * dx + dy * dy)));
		int out = R * 8 + 4 - d, in = d - ((R - p->h) * 8 + 4);   /* inside the outer and the inner edge */
		int v = out < in ? out : in, x = p->x + dx;
		bool on = p->r >= 100u;
		if (v <= 0 || x < 0 || x >= LCD_WIDTH)
			continue;
		if (!on) {                       /* between straight up and the end */
			bool right = dx >= 0, before = ex * dy - ey * dx <= 0;   /* before the end, within half a turn of it */
			on = p->r && (p->r <= 50u ? right && before : right || before);
		}
		if (on)
			l[x] = blend(l[x], p->c, v > 8 ? 8u : (unsigned)v, 8u);
	}
}

static void row_bar(const Part_t *p, int y, uint16_t *l);   /* with the meter, below */

/* an icon's square: a box lighter at the top and a little darker at the foot */
static void row_tile(const Part_t *p, int y, uint16_t *l)
{
	Part_t b = *p;
	int k = y - p->y, h = p->h;

	if (k < 0 || k >= h)
		return;
	b.c = 2 * k < h ? blend(p->c, RGB565(255, 255, 255), (unsigned)(h - 2 * k), (unsigned)(4 * h))
	                : blend(p->c, 0, (unsigned)(2 * k - h), (unsigned)(6 * h));
	row_box(&b, y, l);
}

static uint32_t sum_band(uint16_t bg)
{
	uint32_t h = bg + 7u;

	for (unsigned i = 0; i < s_n; i++) {
		const Part_t *p = &s_part[i];
		h = h * 31u + ((uint32_t)p->kind << 24 | (uint32_t)p->w << 16 | (uint32_t)p->h << 8 | p->r);
		h = h * 31u + ((uint32_t)(uint16_t)p->x << 16 | (uint16_t)p->y);
		h = h * 31u + p->c;
		if (p->kind == P_TEXT)
			for (const char *s = p->p; *s; s++)
				h = h * 31u + (uint8_t)*s;
		else
			h = h * 31u + (uint32_t)(uintptr_t)p->p;
	}
	return h;
}

/* The parts put in since the last call, on rows y to y + h - 1 of the screen, on bg. */
static void band(unsigned id, unsigned y, unsigned h, uint16_t bg, bool full)
{
	uint32_t sum = sum_band(bg);
	uint16_t l[LCD_WIDTH];

#if MON_ENABLE || defined(PIC_HOOK)
	if (s_shift.n == 1u && gPicOn) {     /* in the remote's picture the name moves first; every pixel is drawn below */
		unsigned y0 = s_shift.y0 > y ? s_shift.y0 : y, y1 = s_shift.y1 < y + h ? s_shift.y1 : y + h;
		if (y0 < y1 && PIC_Scroll(s_shift.x, (uint8_t)y0, s_shift.w, (uint8_t)(y1 - y0), 1))
			full = true;
	}
#endif
	s_shift.n = 0;
	if (full || s_sum[id] != sum) {
		s_sum[id] = sum;
		ST7735S_SetWindow(0, (uint8_t)y, LCD_WIDTH, (uint8_t)h);
		for (int r = (int)y; r < (int)(y + h); r++) {
			for (unsigned x = 0; x < LCD_WIDTH; x++)
				l[x] = bg;
			for (unsigned i = 0; i < s_n; i++) {
				const Part_t *p = &s_part[i];
				if (p->kind == P_BOX)
					row_box(p, r, l);
				else if (p->kind == P_TEXT)
					row_text(p, r, l);
				else if (p->kind == P_TILE)
					row_tile(p, r, l);
				else if (p->kind == P_BAR)
					row_bar(p, r, l);
				else if (p->kind == P_RING)
					row_ring(p, r, l);
				else if (r >= p->y && r < p->y + p->h)
					row_bits(p->p, p->w, (unsigned)(r - p->y), p->x, 0, LCD_WIDTH, p->c, l, false);
			}
			ST7735S_PushRow(l, LCD_WIDTH);
		}
		ST7735S_End();
#if MON_ENABLE
		/* what the screen says, for the PC (!screen): the letters on its grid from where the text starts */
		MON_Clear(0, (uint8_t)y, LCD_WIDTH, (uint8_t)h);
		for (unsigned i = 0; i < s_n; i++) {
			const Part_t *p = &s_part[i];
			int x = p->r ? p->r : p->x < 0 ? 0 : p->x;
			if (p->kind == P_TEXT && !(p->r && p->x > p->r))   /* not a scrolling name's second copy */
				for (const char *s = p->p; *s && x < LCD_WIDTH; s++, x += 6)
					MON_Char(*s, (uint8_t)x, (uint8_t)p->y, 1);
		}
#endif
	}
	s_n = 0;
}

/* ------------------------------------------------------------------------------------------- colors */
/* A card has no color of its own: a tint over so much of this LCD washes out what is on it (seen on a radio) */
static uint16_t card_fill(void) { return COLOR_BG; }
static uint16_t raised(void)    { return mix(mix(COLOR_BG, COLOR_ACCENT, 1, 8), COLOR_TEXT, 1, 4); }   /* a chosen row, a quiet pill */

/* the icons' colors: their own, whatever the theme, so that each is known by it */
enum { K_BLUE, K_GREEN, K_ORANGE, K_PURPLE, K_TEAL, K_RED, K_GRAY, K_PINK, K_INDIGO, K_YELLOW, K_COUNT };
static uint16_t tile_color(unsigned i)
{
	static const uint16_t C[K_COUNT] = { RGB565(0, 122, 255), RGB565(40, 190, 80), RGB565(255, 140, 0), RGB565(165, 80, 225),
		RGB565(40, 170, 230), RGB565(255, 60, 50), RGB565(125, 125, 135), RGB565(255, 45, 95), RGB565(85, 80, 215), RGB565(235, 175, 0) };

	return C[i % K_COUNT];
}

/* ------------------------------------------------------------------------------------------- the top bar */
typedef struct {
	bool lamp, warning;
} Bar_t;

static void bar_draw(const Bar_t *b, bool full)
{
	const UiStatus_t *u = &gUiStatus;
	bool text_batt = u->battery_text[0] != 0, charging = u->battery >= UI_CHARGING;
	int  right = 107, sx, x = 2;         /* the battery's left edge, that of F or Bluetooth, the name's */

	if (u->call[0]) {                    /* a call heard over the menu, or answered: the whole bar */
		uint16_t c = u->call_tx ? COLOR_TX : COLOR_RX;
		box(0, 0, 128, 14, ROUND, c);
		text(&ISL_FONT_S, u->call, 4, 3, 98, on_color(c));
		for (int i = 0; i < UI_CALL_BARS; i++)
			box(103 + 3 * i, 8 - i, 2, (unsigned)(3 + i), 0, i < u->call_bars ? on_color(c) : mix(c, COLOR_BG, 2, 5));
		band(B_BAR, 0, 15, COLOR_BG, full);
		return;
	}

	if (text_batt)
		right = 126 - (int)width(&ISL_FONT_S, u->battery_text);
	sx = u->fkey ? right - 13 : right;
	if (u->locked)
		icon(ISL_I_LOCK, x - 5, -1, COLOR_WARN), x += 9;
	if (b->warning)
		icon(ISL_I_WARN, x - 4, -1, COLOR_TX), x += 13;
	if (b->lamp)
		icon(ISL_I_LAMP, x - 4, -1, COLOR_WARN), x += 11;
	text(&ISL_FONT_S, gRadioName, x, 3, (unsigned)(sx - 3 - x), COLOR_TEXT);

	/* F, a message or Bluetooth */
	if (u->fkey == UI_F_KEY) {
		box(sx - 1, 1, 11, 12, ROUND, COLOR_WARN);
		text_mid(&ISL_FONT_S, "F", sx + 5, 3, 10, on_color(COLOR_WARN));
	} else if (u->fkey == UI_F_NEWS)
		icon(ISL_I_NEWS, sx - 4, -1, COLOR_WARN);
	else if (u->fkey)
		icon(ISL_I_BT, sx - 4, -1, u->fkey == UI_F_BT ? COLOR_INFO : COLOR_DIM);
	if (text_batt)
		text(&ISL_FONT_S, u->battery_text, right, 3, 0,
		     u->timer ? u->timer : u->battery_low ? COLOR_TX : charging ? COLOR_RX : COLOR_TEXT);
	else if (!u->battery_hide) {
		int      lv = charging ? u->battery - UI_CHARGING : u->battery;
		uint16_t c = u->battery_low ? COLOR_TX : charging ? COLOR_RX : COLOR_TEXT;
		rimmed(right, 2, 18, 10, 2, mix(COLOR_BG, c, 3, 5), COLOR_BG);
		box(right + 18, 5, 2, 4, 1, mix(COLOR_BG, c, 3, 5));
		if (lv > 0)
			box(right + 2, 4, (unsigned)(lv > 4 ? 14 : 14 * lv / 4), 6, 1, c);
	}
	band(B_BAR, 0, 15, COLOR_BG, full);
}

/* a list's */
static void bar_menu(bool full)
{
	Bar_t b = { 0 };

	bar_draw(&b, full);
}

/* A line of the footer: a message (its color as rim and letters), or filled. y: its top, 13 high */
static void notice(const char *t, int y, uint16_t c, bool filled)
{
	if (filled)
		box(0, y, 128, 13, ROUND, c);
	else
		rimmed(0, y, 128, 13, ROUND, mix(COLOR_BG, c, 1, 2), COLOR_BG);
	text_mid(&ISL_FONT_ST, t, 64, y + 3, 120, filled ? on_color(c) : c);
}

void ISL_BarRefresh(void)
{
	if (gIslBar)
		bar_menu(false);
}

void ISL_BarHide(void) { gIslBar = false; }

/* ------------------------------------------------------------------------------------------- the main screen */
/* Edge to edge: the card's rim, two pixels, then what is on it */
#define CARD_X 0
#define L 3                              /* the first column of text */
#define R 125                            /* the one after the last */
#define ROOM ((unsigned)(R - L))
#define CARD_Y 15
#define CARD_W 128u
#define CARD_H 98u

static uint16_t s_fill;                  /* the card's, for its bands */
static uint16_t s_rim;

static uint8_t s_card_y = CARD_Y, s_card_h = CARD_H;   /* two sides: each has its own */

static void card(void) { rimmed(CARD_X, s_card_y, CARD_W, s_card_h, 4, s_rim, s_fill); }

/* "146.520" and "00" from 10 Hz units */
static void split_freq(uint32_t f, char big[8], char small[3])
{
	char b[12], *p = b;

	(void)UI_FormatFreq(b, f);
	while (*p == ' ')
		p++;
	unsigned n = len(p);
	(void)put(small, n > 2u ? p + n - 2u : "", small + 2);
	if (n > 2u)
		p[n - 2u] = 0;
	(void)put(big, p, big + 7);
}

static char *mhz(char *t, char *end, uint32_t f)   /* as short as it goes, 3 decimals at least: "446.006", "446.00625" */
{
	char big[8], small[3];

	split_freq(f, big, small);
	t = put(t, big, end);
	return small[0] != '0' || small[1] != '0' ? put(t, small[1] == '0' ? (small[1] = 0, small) : small, end) : t;
}

/* one part of the bottom line, from its character a to before b, with its runs of spaces made one */
static void squeeze(char *d, unsigned room, const char *s, unsigned a, unsigned b)
{
	unsigned n = 0;

	for (unsigned i = 0; i < b && s[i]; i++)
		if (i >= a && (s[i] != ' ' || (n && d[n - 1u] != ' ')) && n + 1u < room)
			d[n++] = s[i];
	while (n && d[n - 1u] == ' ')
		n--;
	d[n] = 0;
}

static const char *mode_text(const UiSide_t *s)
{
	return s->wfm ? "WFM" : s->mode[0] ? s->mode : s->am == 2u ? "USB" : s->am ? (s->narrow ? "AM N" : "AM") : s->narrow ? "NFM" : "FM";
}

/* The signal bar is the classic screen's (ui/screen_main.c, seg_color and bar_seg): thin segments from -130 to -50 dBm,
 * each in the color of the level it stands for, red to green (ui/level.h), and the peak hold as a white segment. Broadcast FM has
 * that range over its bar, the microphone thirds of it. The number and the S-level beside it have the color of the level. */
#define SEGS 40
static uint16_t level_color(int dbm) { return LEVEL_Color(dbm, COLOR_TX, COLOR_WARN, COLOR_RX); }
enum { M_SIGNAL, M_MIC, M_POWER, M_FM, M_NOISE };
static uint16_t seg_color(unsigned what, int i, int n, int lit, int pk)
{
	if (pk > lit && i + 1 == pk)
		return COLOR_TEXT;
	if (i >= lit)
		return mix(s_fill, COLOR_DIM, 1, 4);
	if (what == M_NOISE)
		return COLOR_DIM;
	if (what == M_MIC || what == M_POWER)
		return what == M_POWER || i * 6 >= n * 5 ? COLOR_TX : i * 3 >= n * 2 ? COLOR_WARN : COLOR_RX;
	if (what == M_FM)
		return LEVEL_Range(i * 10, n * 6, COLOR_TX, COLOR_WARN, COLOR_RX);
	return level_color(-130 + (i + 1) * 80 / n);
}

/* n segments from x; lit of them, and the peak's pk */
static void meter(unsigned what, int x, int y, unsigned h, int n, int lit, int pk)
{
	lit = lit < 0 ? 0 : lit > n ? n : lit;
	part(P_BAR, x, y, (unsigned)n, h, (uint16_t)(what << 8 | (unsigned)(pk > n ? n : pk)))->r = (uint8_t)lit;
}

static void row_bar(const Part_t *p, int y, uint16_t *l)
{
	static uint16_t c[SEGS];             /* the segments' colors: the same in every row, and worked out in the first */
	static const Part_t *of;

	if (y < p->y || y >= p->y + p->h)
		return;
	if (y == p->y || of != p) {
		of = p;
		for (int i = 0; i < p->w && i < SEGS; i++)
			c[i] = seg_color(p->c >> 8, i, p->w, p->r, p->c & 255);
	}
	for (int i = 0; i < p->w && i < SEGS; i++)
		l[p->x + 3 * i] = l[p->x + 3 * i + 1] = c[i];
}

#define PANEL_Y 97                       /* the last band of the card: the signal bars or the scope, and the rim's foot */
#define PANEL_H 16
static void main_meter(const UiSide_t *s, bool full)
{
	card();
	if (s->state == UI_STATE_TX)
		meter(s->mic ? M_MIC : M_POWER, L + 1, 98, 12, SEGS, s->mic ? (s->mic - 1) * SEGS / UI_MIC_FULL : SEGS, 0);
	else if (s->fm_on)
		meter(M_FM, L + 1, 98, 12, SEGS, s->fm_level * SEGS / 60, s->pk * SEGS / 100);
	else {                               /* a signal: its level as read now, with the peak. Nothing heard: the noise, in gray */
		const int n = 32, x = L + 27;
		int now = s->dbm_now ? s->dbm_now : s->dbm, db = now ? now : s->noise;
		text(&ISL_FONT_S, now ? "RSSI" : "dBm", L, 100, 0, COLOR_SOFT);
		meter(now ? M_SIGNAL : M_NOISE, x, 98, 12, n, db ? (db + 130) * n / 80 : 0, now ? s->pk * n / 100 : 0);
	}
	band(B_5, PANEL_Y, PANEL_H, COLOR_BG, full);
}

/* SCOPE VIEW's panel in the meter's place: in the card, under a gray line, so the card's green or red frame goes around both, with 41 of
 * the 42 columns: the frequency's own (21) is in the middle, the newest at the right. A row of dots stays when nothing
 * is received. */
#define SCOPE_C 41
#define SCOPE_H 96u                      /* the card's height with the panel: to y 110 */
static void main_scope(const UiMain_t *v, bool full)
{
	bool wave = v->scope == UI_SCOPE_WAVE;
	unsigned skip = UI_SCOPE_N - SCOPE_C;
	uint16_t in = COLOR_BG, dots = mix(in, COLOR_DIM, 1, 2);
	Part_t edge = { .x = CARD_X, .y = CARD_Y, .w = CARD_W, .h = s_card_h, .r = 4, .c = s_rim };   /* as card() */
	Part_t body = { .x = CARD_X + 1, .y = CARD_Y + 1, .w = CARD_W - 2u, .h = s_card_h - 2u, .r = 3, .c = s_fill };
	Part_t line = { .x = 3, .y = 98, .w = 122, .h = 1, .c = mix(COLOR_BG, COLOR_DIM, 1, 2) };

	/* more columns than a band has parts for: they are drawn by hand, on a band's rule of only what changed */
	uint32_t h = 17u + v->scope + v->col_tx * 5u + v->col_mark * 256u + s_fill * 65536u + s_rim;
	for (unsigned i = 0; i < UI_SCOPE_N; i++)
		h = h * 31u + (v->col[i] | (unsigned)v->pk[i] << 8);
	if (!full && h == s_sum[B_5])
		return;
	ST7735S_SetWindow(0, PANEL_Y, LCD_WIDTH, PANEL_H);
	for (int y = PANEL_Y; y < PANEL_Y + PANEL_H; y++) {
		uint16_t l[LCD_WIDTH];
		for (unsigned x = 0; x < LCD_WIDTH; x++)
			l[x] = COLOR_BG;
		row_box(&edge, y, l);
		row_box(&body, y, l);
		row_box(&line, y, l);
		for (unsigned i = 0; i < SCOPE_C; i++) {
			unsigned k = i + skip, x = 3u + 3u * i, a = v->col[k];
			unsigned most = wave ? UI_WAVE_MAX : UI_SPEC_MAX;
			bool spec = v->scope == UI_SCOPE_SPEC, top = k == v->col_mark;
			bool own = spec ? k == UI_SCOPE_N / 2u : !wave && top;   /* the frequency's own; where the scan is */
			/* a column in its level's color, as the classic panel's: yellow from two thirds, red from five sixths */
			uint16_t c = own ? COLOR_ACCENT : a * 6u >= most * 5u ? COLOR_TX : a * 3u >= most * 2u ? COLOR_WARN : COLOR_RX;
			bool on;
			if (wave) {                  /* about the middle, y 104 */
				int half = (int)a * 4 / UI_WAVE_MAX, d = y > 104 ? y - 104 : 104 - y;
				on = d <= half;
				if (!a)
					c = dots;
			} else {
				int top_y = 109 - (int)a * 9 / UI_SPEC_MAX, pk = 109 - (int)v->pk[k] * 9 / UI_SPEC_MAX;
				on = y >= top_y && y <= 108;
				if (on && y == top_y && spec && top)
					c = COLOR_TEXT;      /* the strongest: a white cap */
				else if (!on && v->pk[k] && y == pk)
					on = true, c = COLOR_DIM;
				else if (!on && own && y >= 100 && y <= 108)
					on = true, c = mix(COLOR_BG, COLOR_ACCENT, 1, 2);
				else if (!on && y == 108)
					on = true, c = dots;
			}
			if (on)
				l[x] = l[x + 1u] = c;
		}
		ST7735S_PushRow(l, LCD_WIDTH);
	}
	ST7735S_End();
#if MON_ENABLE
	MON_Clear(0, PANEL_Y, LCD_WIDTH, PANEL_H);
#endif
	s_sum[B_5] = h;
}

/* "12.5k"; d has 8 */
static const char *step_text(char *d, unsigned step)
{
	unsigned k = step / 100u, f = step % 100u;
	char n[4], *p = put(d, UI_FormatDec(n, k, k > 99u ? 3 : k > 9u ? 2 : 1), d + 7);

	if (f)
		p = put(put(p, ".", d + 7), UI_FormatDec(n, f % 10u ? f : f / 10u, f % 10u ? 2 : 1), d + 7);
	(void)put(p, "k", d + 7);
	return d;
}

/* "Heard 5m": how long ago something was heard on s; d has 12 */
static const char *heard_ago(char *d, const UiSide_t *s)
{
	char *p = put(put(d, "Heard ", d + 11), s->since, d + 11);

	if (p[-1] >= 'A' && p[-1] <= 'Z')
		p[-1] = (char)(p[-1] + 32);
	return d;
}

/* A name on side n's card. One too long for its room keeps its size and scrolls: still for ROLL_WAIT ms, then a pixel
 * every ROLL_STEP ms until it is at its start again, a second copy ROLL_GAP behind the first. A late step is one pixel
 * too, never two. In SCOPE VIEW it scrolls through once and then stands still: the spectrum takes the CPU and the receiver
 * for 50 ms at a time, which is seen in a line that moves, so it waits for the name (app.c spec_tick). It scrolls again when
 * the name or its place changes and when the light comes on. */
#define ROLL_WAIT 1500u
#define ROLL_STEP   40u
#define ROLL_GAP    20u
typedef struct {
	uint32_t from, was;                  /* when it stood at its start, and which name in which place */
	uint16_t at;                         /* pixels on */
	bool     done;                       /* it has been through */
} Roll_t;
static bool s_roll_step, s_roll_on;      /* this drawing's names go on; one is on its way (ISL_Rolling) */

/* Is a pixel due? *next: when the next one is */
static bool roll_due(uint32_t *next, uint32_t ms)
{
	uint32_t late = ms - *next;

	if (late >= 0u - ROLL_STEP)          /* not yet */
		return false;
	*next = late < ROLL_STEP ? *next + ROLL_STEP : ms + ROLL_STEP;
	return true;
}

/* The next place of a line w wide; was: what it is; once: through it once, no more. True: it moved */
static bool roll_on(Roll_t *r, uint32_t was, unsigned w, uint32_t ms, bool step, bool still, bool once)
{
	uint16_t at = r->at;

	if (still || was != r->was) {
		r->was = was;
		r->from = ms;
		r->at = 0;
		r->done = false;
	} else if (once && r->done && !r->at)
		r->from = ms;
	else if (step && (r->at || ms - r->from >= ROLL_WAIT) && ++r->at >= w + ROLL_GAP) {
		r->at = 0;
		r->from = ms;
		r->done = true;
	}
	return r->at != at;
}

bool ISL_Rolling(void) { return s_roll_on; }

static void roll(const UiMain_t *v, unsigned n, const IslFont_t *f, const char *s, int x, int y, uint16_t c)
{
	static Roll_t r[2];
	unsigned w = width(f, s), room = (unsigned)(R - x);
	uint32_t h = (uint32_t)y * 128u + (uint32_t)x;

	if (w <= room) {
		text(f, s, x, y, 0, c);
		return;
	}
	for (const char *q = s; *q; q++)
		h = h * 31u + (uint8_t)*q;
	uint16_t at = r[n].at;
	bool same = r[n].was == h;
	(void)roll_on(&r[n], h, w, v->ms, s_roll_step, v->still, v->scope);
	s_roll_on = s_roll_on || r[n].at;
	if (same && (r[n].at == at + 1u || (!r[n].at && at + 1u == w + ROLL_GAP))) {   /* a pixel on (the last: copy 2 at the start) */
		int top = LCD_HEIGHT, foot = 0;
		for (const char *q = s; *q; q++) {   /* the rows its letters have */
			const IslGlyph_t *g = glyph(f, *q);
			if (g->h && y + g->y < top)
				top = y + g->y;
			if (g->h && y + g->y + g->h > foot)
				foot = y + g->y + g->h;
		}
		top = top < 0 ? 0 : top;
		foot = foot > LCD_HEIGHT ? LCD_HEIGHT : foot;
		if (top < foot && x >= 0) {
			s_shift.x = (uint8_t)x;
			s_shift.w = (uint8_t)room;
			s_shift.y0 = (uint8_t)top;
			s_shift.y1 = (uint8_t)foot;
			s_shift.n++;
		}
	}
	for (unsigned i = 0; i < 2u; i++) {
		int px = x - (int)r[n].at + (int)(i * (w + ROLL_GAP));
		if (px < R)
			(void)text(f, s, px, y, room, c), s_part[s_n - 1u].r = (uint8_t)x;
	}
}

void ISL_Roll(const char *s, uint8_t x, uint8_t y, uint8_t w, uint16_t fg, uint16_t bg, uint8_t scale, uint32_t ms, bool full)
{
	static Roll_t r;
	static uint32_t next;
	char t[65];
	unsigned n = 0, wide;
	uint32_t h = (uint32_t)y * 128u + x;
	uint16_t l[LCD_WIDTH];
	Part_t p = { .kind = P_TEXT, .w = w, .h = (uint8_t)(8u * scale), .r = x, .y = y, .c = fg, .p = t,
	             .f = scale > 1u ? &ISL_FONT_C2 : &ISL_FONT_C1 };
	bool moved;

	for (; s[n] && n < sizeof t - 1u; n++) {   /* a copy: the text may change while it is drawn (RDS) */
		t[n] = s[n] >= 'a' && s[n] <= 'z' ? (char)(s[n] - 32) : s[n];
		h = h * 31u + (uint8_t)t[n];
	}
	while (n && t[n - 1u] == ' ')
		n--;
	t[n] = 0;
	wide = width(p.f, t);
	moved = h != r.was;                  /* another text: drawn, be the last one at its start or not */
#if MON_ENABLE || defined(PIC_HOOK)
	uint16_t at = r.at;
	bool same = !moved;
#endif
	moved = roll_on(&r, h, wide, ms, roll_due(&next, ms), wide <= w, false) || moved;
	if (!moved && !full)
		return;
#if MON_ENABLE || defined(PIC_HOOK)
	/* a pixel on: in the remote's picture the text moves first (app/monpic.h PIC_Scroll); the window is drawn whole */
	if (gPicOn && same && (r.at == at + 1u || (!r.at && at && at + 1u == wide + ROLL_GAP)) && (unsigned)x + w <= LCD_WIDTH
	    && (unsigned)y + p.h <= LCD_HEIGHT)
		(void)PIC_Scroll(x, y, w, p.h, 1);
#endif
	ST7735S_SetWindow(x, y, w, p.h);
	for (int row = y; row < y + p.h; row++) {
		for (unsigned i = 0; i < LCD_WIDTH; i++)
			l[i] = bg;
		for (unsigned i = 0; i < 2u && (!i || wide > w); i++) {
			p.x = (int16_t)(x - (int)r.at + (int)(i * (wide + ROLL_GAP)));
			row_text(&p, row, l);
		}
		ST7735S_PushRow(l + x, w);
	}
	ST7735S_End();
}

/* The two top rows of a side's card: its badges with the small text, then the large one. SHOW A and SHOW B say
 * which is large, the name, the frequency or the number (UiSide_t.big). */
static void side_top(const UiMain_t *v, unsigned n, unsigned id, bool full)
{
	const UiSide_t *s = &v->side[n];
	const char *chan = v->chan[n];
	bool two = !v->single, on = !two || n == (v->active ? 1u : 0u);   /* on: the side the keys act on */
	bool tx = s->state == UI_STATE_TX, rx = s->state == UI_STATE_RX;
	bool typing = on && v->entry[0], typing_ch = v->entry[0] == 'C';
	char num[4], big[12], small[3], ago[12], t1[24];   /* until their band is sent */
	uint32_t freq = tx && s->tx_freq ? s->tx_freq : s->freq;   /* sending: the one sent on, in red */
	int x, y = s_card_y + (two ? 2 : 3);

	/* the side and the channel's number as two badges side by side, then what is not large under them: the frequency,
	 * or the name. Black letters; the side not in use has both in grays */
	card();
	x = badge(n ? "B" : "A", L, y, tx ? COLOR_TX : on ? COLOR_ACCENT : COLOR_DIM, RGB565(0, 0, 0));
	if (!typing && s->num != UI_NUM_NONE)
		x = badge(s->num ? UI_FormatDec(num, s->num, 3) : "VFO", x + 2, y, on ? RGB565(255, 255, 255) : mix(COLOR_BG, COLOR_DIM, 3, 4), RGB565(0, 0, 0));
	x += 2;
	if (typing)
		text(&ISL_FONT_M, typing_ch ? "Channel" : "Frequency", x + 2, y + 2, 0, COLOR_WARN);
	else {
		static const IslFont_t *const HEAD[] = { &ISL_FONT_M, &ISL_FONT_C1, &ISL_FONT_S };
		const char *head = t1;
		uint16_t c = on ? COLOR_TEXT : COLOR_SOFT;
		unsigned unit = s->big[0] ? width(&ISL_FONT_S, "MHz") + 2u : 0u, room;
		x += 2;
		room = (unsigned)(R - x) - unit;
		t1[0] = 0;
		if (s->big[0])
			(void)mhz(t1, t1 + sizeof t1 - 1u, freq), c = tx ? COLOR_TX : rx ? COLOR_RX : c;
		else if (s->num)                 /* a channel's name, or a station's */
			head = s->num == UI_NUM_NONE ? s->head : chan;
		else if (two && s->step) {       /* the VFO: its step; one side has it in a row of its own */
			(void)step_text(t1, s->step);
			c = COLOR_SOFT;
		}
		if (head != t1)
			roll(v, n, &ISL_FONT_L, head, x, y + 1, c);
		const IslFont_t *f = fitting(HEAD, 3, t1, room);
		if (unit && width(f, t1) > room) {   /* every digit goes before the unit */
			room += unit;
			unit = 0;
			f = fitting(HEAD, 3, t1, room);
		}
		x = text(f, t1, x, y + 11 - f->cap, room, c);   /* on the badges' line */
		if (unit)
			text(&ISL_FONT_S, "MHz", x + 2, y + 3, 0, tx ? COLOR_TX : rx ? COLOR_RX : COLOR_SOFT);
		if (!two && !s->big[0] && !s->num && !tx && !rx && s->since[0] && x + 5 + (int)width(&ISL_FONT_ST, heard_ago(ago, s)) <= R)
			text_right(&ISL_FONT_ST, ago, R, y + 3, COLOR_SOFT);
	}
	band(id, s_card_y, two ? 17 : 18, COLOR_BG, full);

	/* the frequency, or what is typed */
	uint16_t c = tx ? COLOR_TX : rx ? COLOR_RX : on ? COLOR_TEXT : COLOR_SOFT;
	card();
	if (typing) {
		unsigned n = 0;
		for (const char *q = v->entry + (typing_ch ? 3 : 0); *q && *q != ' ' && n + 1u < sizeof big; q++)
			big[n++] = *q == '-' ? '_' : *q;
		big[n] = 0;
		text(&ISL_FONT_XL, big, L - 2, y + (two ? 15 : 16), 0, COLOR_TEXT);
	} else if (s->big[0]) {              /* SHOW A: the name, or "CH-022" */
		static const IslFont_t *const NAME[] = { &ISL_FONT_C2, &ISL_FONT_L };   /* the first has capitals only */
		const IslFont_t *f = fitting(NAME, 2, s->big, 999);
		roll(v, n, f, s->big, L, y + (two ? 24 : 25) - f->cap / 2, c);
	} else {
		split_freq(freq, big, small);
		x = text(&ISL_FONT_XL, big, L - 2, y + (two ? 15 : 16), 0, c) + 2;
		text(&ISL_FONT_S, "MHz", x, y + 15, 0, tx ? COLOR_TX : rx ? COLOR_RX : COLOR_SOFT);
		if (!s->air833)
			text(&ISL_FONT_M, small, x, y + 25, 0, c);
	}
	band(id + 1u, s_card_y + (two ? 17u : 18u), two ? 19 : 20, COLOR_BG, full);
}

/* DUAL WATCH: a card for each side, 49 high. Its third row has the mode, the power and the squelch as words, and the
 * tone; the level is a line along its foot. Under both: a note or a scan, the signal heard, or when one last was. */
static void two_sides(const UiMain_t *v, const char *note, uint16_t note_c, const char *when, const char *fm, bool full)
{
	const UiSide_t *h = 0;
	char sq[4] = "SQ0", t1[24], t2[16], *p, *end = t1 + sizeof t1 - 1u;

	for (unsigned n = 0; n < 2u; n++) {
		const UiSide_t *s = &v->side[n];
		bool on = n == (v->active ? 1u : 0u), tx = s->state == UI_STATE_TX, rx = s->state == UI_STATE_RX;
		const char *r = s->heard[0] ? s->heard : s->scan_skip ? "SKIP" : s->tone;
		uint16_t c = on ? COLOR_TEXT : COLOR_SOFT;
		int x, y = 15 + 49 * (int)n;

		s_card_y = (uint8_t)y;
		s_card_h = 48;
		s_fill = card_fill();
		s_rim = tx ? COLOR_TX : rx ? COLOR_RX : on ? mix(s_fill, COLOR_ACCENT, 2, 3) : s_fill;
		side_top(v, n, n ? B_4 : B_1, full);
		card();
		sq[2] = (char)('0' + s->squelch % 10u);
		x = text(&ISL_FONT_S, mode_text(s), L, y + 37, 0, on ? COLOR_RX : c) + 7;
		x = text(&ISL_FONT_S, s->rx_only || s->wfm ? "NO TX" : s->high_power ? "HIGH" : "LOW", x, y + 37, 0,
		         on && s->rx_only ? COLOR_TX : on && s->high_power && !s->wfm ? COLOR_WARN : c) + 7;
		x = text(&ISL_FONT_S, sq, x, y + 37, 0, on ? COLOR_WARN : c) + 5;
		if (x + (int)width(&ISL_FONT_S, r) <= R)
			text_right(&ISL_FONT_S, r, R, y + 37, s->heard[0] ? COLOR_RX : c);
		if (tx || (rx && s->meter > 0))
			box(L, y + 46, tx ? ROOM : ROOM * (unsigned)s->meter / UI_METER_BARS, 1, 0, tx ? COLOR_TX : s->dbm && !s->fm_on ? level_color(s->dbm) : COLOR_RX);
		band(n ? B_6 : B_3, (unsigned)y + 36u, 13, COLOR_BG, full);
		if (tx || rx || (!h && s->fm_on))
			h = s;
	}
	s_card_y = CARD_Y;
	s_card_h = CARD_H;
	if (note[0])
		notice(note, 114, note_c, false);
	else if (h) {
		bool tx = h->state == UI_STATE_TX;
		uint16_t c = tx ? COLOR_TX : COLOR_RX, lc = !tx && !h->fm_on && h->dbm ? level_color(h->dbm) : c;   /* the level's */
		t1[0] = t2[0] = 0;
		if (h->fm_on)
			(void)put(t1, fm[0] ? fm : "Playing", end);
		else if (tx) {                   /* and for how long; the frequency is on its card */
			(void)put(t1, "On air", end);
			(void)put(t2, when, t2 + sizeof t2 - 1u);
		} else if (h->dbm) {             /* "S9+10 -79" */
			unsigned m = (unsigned)(h->dbm < 0 ? -h->dbm : h->dbm);
			char d[4];
			(void)UI_FormatSignal(t1, h->dbm);
			for (p = t1; *p && *p != ' '; p++)
				;
			*p = 0;
			p = put(put(t2, "-", t2 + sizeof t2 - 1u), UI_FormatDec(d, m, m > 99u ? 3 : 2), t2 + sizeof t2 - 1u);
			(void)put(p, " dBm", t2 + sizeof t2 - 1u);
		}
		text(&ISL_FONT_S, t1, L, 117, 0, lc);
		if (!tx)
			text_mid(&ISL_FONT_ST, when, 61, 117, 30, c);
		text_right(&ISL_FONT_ST, t2, R, 117, lc);
	} else if (v->scan)
		notice(v->scan_hold ? "SCAN HELD" : "SCANNING", 114, v->scan_hold ? COLOR_RX : COLOR_ACCENT, false);
	else {
		p = put(t1, v->side[0].since[0] || v->side[1].since[0] ? "Heard" : v->dual_watch ? "Dual watch"
		            : v->active ? "Listening on B" : "Listening on A", end);
		for (unsigned n = 0; n < 2u; n++)
			if (v->side[n].since[0]) {
				p = put(put(p, n ? "   B " : "   A ", end), v->side[n].since, end);
				if (p[-1] >= 'A' && p[-1] <= 'Z')
					p[-1] = (char)(p[-1] + 32);
			}
		if (v->dual_watch && t1[0] == 'H') {   /* on, beside when each side was heard */
			int x = badge_small("DW", L, 116, COLOR_ACCENT, 0) + 4;
			text(&ISL_FONT_ST, t1, x, 117, (unsigned)(R - x), COLOR_TEXT);
		} else
			text_mid(&ISL_FONT_ST, t1, 64, 117, ROOM, COLOR_TEXT);
	}
	band(B_7, 113, 15, COLOR_BG, full);
}

void ISL_MainDraw(const UiMain_t *v, bool full)
{
	static bool s_two;                   /* the two cards were drawn last */
	static uint32_t roll_next;
	const UiSide_t *s = &v->side[v->active ? 1 : 0], *o = &v->side[v->active ? 0 : 1];
	bool tx = s->state == UI_STATE_TX, rx = s->state == UI_STATE_RX;
	const char *chan = v->chan[v->active ? 1 : 0], *other = v->chan[v->active ? 0 : 1];   /* the channels' names */
	char first[22], second[22], note[22], num[4], t1[24], t2[16], sq[5] = "SQ0";   /* until their band is sent */
	char *p, *end;
	const char *when = "";
	uint16_t note_c = COLOR_TEXT;
	Bar_t b = { 0 };
	int x;

	gIslBar = false;
	s_roll_step = roll_due(&roll_next, v->ms);
	s_roll_on = false;
	s_fill = card_fill();
	s_rim = tx ? COLOR_TX : rx ? COLOR_RX : s_fill;

	/* the bottom line of the classic screen: its time goes on the card, a note or DTMF in the footer */
	{
		unsigned split = v->bottom_split ? v->bottom_split : 99u;
		squeeze(first, sizeof first, v->bottom, 0, split);
		squeeze(second, sizeof second, v->bottom, split, 99u);
	}
	note[0] = 0;
	{
		const char *c = first;
		while (*c && *c != ':')
			c++;
		bool time = *c == ':' && c > first && c[-1] >= '0' && c[-1] <= '9' && c[1] >= '0' && c[1] <= '9';
		if (time) {
			while (c > first && c[-1] != ' ')
				c--;
			when = c;
		}
		if (second[0] == 'D' || (time && second[0] >= '0' && second[0] <= '9')) {   /* DTMF beside the time */
			(void)put(note, second, note + sizeof note - 1u);
			note_c = v->bottom_color2;
		} else if (first[0] && !time && !v->bottom_side && !(v->bottom_split && !second[0])) {
			(void)put(note, first, note + sizeof note - 1u);
			note_c = v->bottom_color;
		}
	}
	b.lamp = v->lamp;
	b.warning = v->warning;
	full = full || s_two != !v->single;
	s_two = !v->single;
	bar_draw(&b, full);
	if (s_two) {
		two_sides(v, note, note_c, when, second, full);
		return;
	}

	s_card_h = v->scope ? SCOPE_H : CARD_H;
	side_top(v, v->active ? 1u : 0u, B_1, full);

	/* the badges: the mode, the power, the squelch; at the right end the time of a call heard, else SKIP and ID, else the name
	 * or the zone. What has no room there goes to the line over the panel, but for the zone, which is left out. */
	const char *pw = s->rx_only || s->wfm ? "NO TX" : s->high_power ? "HIGH" : "LOW", *side = 0;
	uint16_t side_c = COLOR_SOFT;
	bool zone = false;
	card();
	sq[2] = (char)('0' + s->squelch % 10u);
	x = pill(mode_text(s), L, 54, COLOR_RX);
	if (x + (int)width(&ISL_FONT_S, pw) + (int)width(&ISL_FONT_S, sq) + 21 <= R)
		x = pill(pw, x, 54, s->rx_only ? COLOR_TX : s->high_power && !s->wfm ? COLOR_WARN : raised());
	else
		side = pw;                       /* a long name of an app's mode */
	x = pill(sq, x, 54, COLOR_WARN);
	if (rx && when[0])
		side = when, side_c = COLOR_RX;
	else if (s->scan_skip)
		side = s->ptt_id ? "SKIP ID" : "SKIP", side_c = s->scan_skip == 2u ? COLOR_WARN : COLOR_SOFT;
	else if (s->ptt_id)
		side = "ID";
	else if (!side && s->num && s->num != UI_NUM_NONE) {
		if (s->big[0] && !same(s->big, chan) && chan[0])
			side = chan;                 /* SHOW A NUMBER: the name is nowhere else */
		else if (s->head[0] && !same(s->head, chan))
			side = s->head, zone = true;
	}
	/* how long ago a channel was heard, where the time of a call was; a VFO has it in the top row */
	t2[0] = 0;
	if (!tx && !rx && (s->big[0] || s->num) && s->since[0] && !s->scan_skip && !s->ptt_id)
		(void)heard_ago(t2, s);
	if (t2[0] && x + 1 + (int)width(&ISL_FONT_ST, t2 + 6) <= R) {
		text_right(&ISL_FONT_ST, t2 + 6, R, 57, COLOR_SOFT);
		if (zone)
			side = 0;
	} else if (side && x + 1 + (int)width(side == when ? &ISL_FONT_ST : &ISL_FONT_S, side) <= R) {
		text_right(side == when ? &ISL_FONT_ST : &ISL_FONT_S, side, R, 57, side_c);
		side = 0;
	} else if (zone)
		side = 0;
	band(B_3, 53, 17, COLOR_BG, full);

	/* the step, and the receive tone: the one set, or in green the one heard */
	card();
	if (s->step) {
		x = text(&ISL_FONT_M, "Step ", L, 71, 0, COLOR_SOFT);
		text(&ISL_FONT_M, step_text(t2, s->step), x, 71, 0, COLOR_TEXT);
	}
	if (!s->wfm && !s->fm_on) {
		const char *tone = s->heard[0] ? s->heard : s->rx_tone;
		if (tone[0]) {
			text_right(&ISL_FONT_M, tone, R, 71, s->heard[0] ? COLOR_RX : COLOR_TEXT);
			text_right(&ISL_FONT_M, "RX", R - 4 - (int)width(&ISL_FONT_M, tone), 71, s->heard[0] ? COLOR_RX : COLOR_SOFT);
		} else
			text_right(&ISL_FONT_M, "No tone", R, 71, COLOR_DIM);
	}
	band(B_4, 70, 13, COLOR_BG, full);

	if (v->scope && v->single)
		main_scope(v, full);
	else
		main_meter(s, full);

	/* under it. Nothing heard: the shift and the transmit tone, or Simplex, and the noise; a signal: its S-level
	 * and its dBm; transmitting: for how long */
	card();
	{
		int dbm = s->dbm ? s->dbm : v->single ? s->noise : 0;   /* two sides: it would come and go with each look */
		uint16_t c = COLOR_TEXT, c2 = COLOR_TEXT;
		end = t1 + sizeof t1 - 1u;
		p = t1;
		t1[0] = t2[0] = 0;
		if (s->fm_on)
			(void)put(p, second[0] ? second : "Playing", end);
		else if (tx) {
			(void)put(p, "On air", end);
			(void)put(t2, when, t2 + sizeof t2 - 1u);
			c = c2 = COLOR_TX;
		} else if (s->dbm) {             /* "S9+10 -79" */
			(void)UI_FormatSignal(t1, s->dbm);
			while (*p && *p != ' ')
				p++;
			*p = 0;
			c = c2 = level_color(s->dbm);
		} else {
			if (s->shift && s->tx_freq) {   /* "+0.6", "-5" */
				uint32_t d = s->shift > 0 ? s->tx_freq - s->freq : s->freq - s->tx_freq, k = d / 100u;
				char n[8];
				unsigned mh = (unsigned)(k / 1000u), f = (unsigned)(k % 1000u), dg = 3;
				p = put(p, s->shift > 0 ? "+" : "-", end);
				p = put(p, UI_FormatDec(n, mh, mh > 99u ? 3 : mh > 9u ? 2 : 1), end);
				while (f && f % 10u == 0)
					f /= 10u, dg--;
				if (f)
					p = put(put(p, ".", end), UI_FormatDec(n, f, (uint8_t)dg), end);
				p = put(p, "  ", end);
			}
			if (s->tx_tone[0])
				p = put(put(p, "TX ", end), s->tx_tone, end);
			if (p == t1)
				(void)put(p, "Simplex", end), c = COLOR_SOFT;
		}
		if (!tx && dbm && !s->fm_on) {
			unsigned m = (unsigned)(dbm < 0 ? -dbm : dbm);
			char d[4];
			p = put(put(t2, "-", t2 + sizeof t2 - 1u), UI_FormatDec(d, m, m > 99u ? 3 : 2), t2 + sizeof t2 - 1u);
			(void)put(p, " dBm", t2 + sizeof t2 - 1u);
		}
		const char *mid = "", *right = t2;
		uint16_t mid_c = side_c;
		if (side && (tx || s->dbm || s->fm_on))   /* no room beside the badges */
			mid = side;
		else if (side)
			right = side, c2 = side_c;
		unsigned gaps = mid[0] ? 10u : 6u;
		const IslFont_t *f = width(&ISL_FONT_M, t1) + width(&ISL_FONT_M, mid) + width(&ISL_FONT_M, right) + gaps <= ROOM
		                     ? &ISL_FONT_M : &ISL_FONT_S;
		int y = f == &ISL_FONT_M ? 85 : 86;
		/* what counts or keeps changing (the time, the level) with digits of one width, where that fits */
		const IslFont_t *ft = f == &ISL_FONT_M ? &ISL_FONT_MT : &ISL_FONT_ST, *fr = f, *fm = mid[0] && mid == when ? ft : f;
		if (right == t2 && width(f, t1) + width(fm, mid) + width(ft, right) + gaps <= ROOM)
			fr = ft;
		x = text(f, t1, L, y, ROOM - (right[0] ? width(fr, right) + 4u : 0u), c) + 5;
		text_right(fr, right, R, y, c2);
		if (mid[0] && x + (int)width(fm, mid) + 5 + (int)width(fr, right) <= R)
			text(fm, mid, x, y, 0, mid_c);
	}
	band(B_6, 83, 14, COLOR_BG, full);

	/* the footer: the other side when it is heard, else a note, a scan, or the other side as it waits */
	if (o->state == UI_STATE_IDLE && note[0])
		notice(note, 114, note_c, false);
	else if (o->state == UI_STATE_IDLE && v->scan)
		notice(v->scan_hold ? "SCAN HELD" : "SCANNING", 114, v->scan_hold ? COLOR_RX : COLOR_ACCENT, false);
	else {
		bool on = o->state != UI_STATE_IDLE;
		uint16_t fill = o->state == UI_STATE_TX ? COLOR_TX : on ? COLOR_RX : COLOR_BG;
		uint16_t c = on ? on_color(fill) : COLOR_TEXT;
		if (on)
			box(0, 114, 128, 13, ROUND, fill);
		else
			rimmed(0, 114, 128, 13, ROUND, v->dual_watch ? COLOR_ACCENT : mix(COLOR_BG, COLOR_DIM, 1, 2), COLOR_BG);
		/* what SHOW A or SHOW B says of it: the name, the frequency or the number; at the right the level while it is
		 * heard, else how long ago that was */
		bool number = o->big[0] && other[0] && !same(o->big, other);
		int end_x = R;
		/* the side and the number as badges, as the other one's over them: blue and white; heard, in the frame's colors */
		x = badge_small(v->active ? "A" : "B", L, 116, on ? c : COLOR_ACCENT, on ? fill : 0) + 2;
		if (!number)
			x = badge_small(o->num == UI_NUM_NONE ? "FM" : o->num ? UI_FormatDec(num, o->num, 3) : "VFO", x, 116, on ? c : COLOR_TEXT,
			                on ? fill : 0) + 2;
		x += 2;
		if (!o->big[0])
			(void)mhz(t1, t1 + sizeof t1 - 1u, o->freq);
		const char *what = o->big[0] ? o->big : t1;
		int after = x + (int)width(&ISL_FONT_S, what);
		t2[0] = 0;
		if (o->state == UI_STATE_RX && o->dbm) {
			(void)UI_FormatSignal(t2, o->dbm);
			for (p = t2; *p && *p != ' '; p++)
				;
			*p = 0;
		} else if (!on && o->since[0])
			(void)heard_ago(t2, o);
		const char *right = t2;
		if (!on && t2[0] && after + 6 + (int)width(&ISL_FONT_ST, t2) > end_x)
			right = t2 + 6;              /* "5m" alone */
		if (right[0] && after + 6 + (int)width(&ISL_FONT_ST, right) <= end_x) {
			text_right(&ISL_FONT_ST, right, end_x, 117, on ? c : COLOR_SOFT);
			end_x -= (int)width(&ISL_FONT_ST, right) + 6;
		}
		text(&ISL_FONT_S, what, x, 117, (unsigned)(end_x - x), c);
		if (!o->big[0] && after + 3 + (int)width(&ISL_FONT_S, "MHz") <= end_x)
			text(&ISL_FONT_S, "MHz", after + 3, 117, 0, on ? c : COLOR_SOFT);
	}
	band(B_7, 113, 15, COLOR_BG, full);
}

#undef L
#undef R
#undef ROOM

static const IslFont_t *tag_font(uint8_t h, const char *s)
{
	for (const char *q = s; *q; q++)
		if ((uint8_t)*q > ISL_FONT_C1.last)
			return &ISL_FONT_S;
	return h >= 13u ? &ISL_FONT_S : &ISL_FONT_C1;
}

/* the letters' pixels, without the gaps before the first and after the last */
static unsigned ink_of(const IslFont_t *f, const char *s)
{
	const IslGlyph_t *a = glyph(f, s[0]), *z = glyph(f, s[len(s) - 1u]);

	return width(f, s) - z->adv + (unsigned)(z->x + z->w - a->x);
}

uint8_t ISL_TagWidth(uint8_t h, const char *s)
{
	bool tight = h & ISL_TIGHT;

	h &= (uint8_t)~ISL_TIGHT;
	unsigned ink = s[0] ? ink_of(tag_font(h, s), s) : 0u, w = ink + (h >= 13u ? 8u : h >= 11u && !tight ? 6u : 4u);

	return (uint8_t)(w < h ? h + ((ink ^ h) & 1u) : w);
}

/* edge: a row of it under the badge, rounded as the badge, so that it stands up: a key (ISL_Key) */
static uint8_t tag_put(uint8_t x, uint8_t y, uint8_t h, const char *s, uint16_t fill, uint16_t fg, uint16_t bg, bool key)
{
	uint8_t w = ISL_TagWidth(h, s);

	h &= (uint8_t)~ISL_TIGHT;
	const IslFont_t *f = tag_font(h, s);
	Part_t b = { .x = x, .y = y, .w = w, .h = h, .r = ROUND, .c = fill };
	Part_t t = { .y = (int16_t)(y + (h - f->cap) / 2), .w = LCD_WIDTH, .h = f->cap, .c = fg, .p = s, .f = f };
	Part_t e = b;
	uint16_t l[LCD_WIDTH];

	if (!s[0] || x + w > LCD_WIDTH)
		return x;
	e.y++;
	e.c = mix(0, fill, 1, 2);
	h += key;
	t.x = (int16_t)(x + (w - (int)ink_of(f, s)) / 2 - glyph(f, s[0])->x);
	ST7735S_SetWindow(x, y, w, h);
	for (int r = y; r < y + h; r++) {
		for (unsigned i = x; i < (unsigned)x + w; i++)
			l[i] = bg;
		if (key)
			row_box(&e, r, l);
		row_box(&b, r, l);
		row_text(&t, r, l);
		ST7735S_PushRow(l + x, w);
	}
	ST7735S_End();
#if MON_ENABLE
	MON_Clear(x, y, w, h);
	for (unsigned i = 0; s[i] && t.x + 6 * (int)i < LCD_WIDTH; i++)
		MON_Char(s[i], (uint8_t)(t.x + 6 * (int)i), (uint8_t)t.y, 1);
#endif
	return (uint8_t)(x + w);
}
uint8_t ISL_Tag(uint8_t x, uint8_t y, uint8_t h, const char *s, uint16_t fill, uint16_t fg, uint16_t bg)
{
	return tag_put(x, y, h, s, fill, fg, bg, false);
}

uint8_t ISL_Key(uint8_t x, uint8_t y, const char *s, uint16_t fill, uint16_t bg)
{
	return tag_put(x, y, 11, s, fill, 0, bg, true);
}

/* s in capitals, the only letters of the small font */
static const char *capitals(char *t, unsigned size, const char *s)
{
	unsigned n = 0;

	for (; s[n] && n + 1u < size; n++)
		t[n] = s[n] >= 'a' && s[n] <= 'z' ? (char)(s[n] - 32) : s[n];
	t[n] = 0;
	return t;
}

unsigned ISL_TextWidth(const char *s)
{
	char t[32];

	return s[0] ? ink_of(&ISL_FONT_C1, capitals(t, sizeof t, s)) : 0u;
}

void ISL_Text(uint8_t x, uint8_t y, uint8_t w, const char *s, uint16_t fg, uint16_t bg, bool right)
{
	char     caps[32];
	Part_t   t = { .y = y, .w = LCD_WIDTH, .h = 8, .c = fg, .p = capitals(caps, sizeof caps, s), .f = &ISL_FONT_C1 };
	uint16_t l[LCD_WIDTH];
	unsigned ink = ISL_TextWidth(s);

	s = caps;
	t.x = (int16_t)(x + (right && ink < w ? w - ink : 0u) - (s[0] ? glyph(t.f, s[0])->x : 0));
	ST7735S_SetWindow(x, y, w, 8);
	for (int r = y; r < y + 8; r++) {
		for (unsigned i = 0; i < LCD_WIDTH; i++)
			l[i] = bg;
		row_text(&t, r, l);
		ST7735S_PushRow(l + x, w);
	}
	ST7735S_End();
#if MON_ENABLE
	MON_Clear(x, y, w, 8);
	for (unsigned i = 0, n = len(s), at = right && 6u * n < w ? x + w - 6u * n : x; i < n && at + 6u * i < LCD_WIDTH; i++)
		MON_Char(s[i], (uint8_t)(at + 6u * i), y, 1);
#endif
}

/* The next key of a row and its word: "MENU USE|"; a key of one sign may have its word straight after it ("=SEEK"), and
 * '_' in a key is a space */
static const char *next_key(const char *p, char k[10], char w[16])
{
	unsigned n = 0, m = 0;

	if ((*p < 'A' || *p > 'Z') && p[1] >= 'A' && p[1] <= 'Z')
		k[n++] = *p++;
	else
		for (; *p && *p != ' ' && *p != '|' && *p != '\n' && n < 9u; p++)
			k[n++] = *p == '_' ? ' ' : *p;
	while (*p == ' ')
		p++;
	while (*p && *p != '|' && *p != '\n' && m < 15u)
		w[m++] = *p++;
	k[n] = w[m] = 0;
	return p + (*p == '|');
}

/* One row of keys as buttons from y (12 high) between x0 and x1, each with its word; up to the end of p or a '\n', which
 * is returned. Too wide: closer together, then the last without its word */
static const char *keys_row(const char *p, unsigned x0, unsigned x1, uint8_t y, uint16_t fg, uint16_t bg)
{
	unsigned x = x0, all = 0, n = 0, words = 0, last = 0;
	bool right = *p == '|', close, bare;
	char k[10], w[16];

	p += right;
	for (const char *q = p; *q && *q != '\n'; n++) {
		q = next_key(q, k, w);
		last = ISL_TextWidth(w);
		words += last != 0;
		all += ISL_TagWidth(11, k) + last;
	}
	if (!n)
		return p;
	close = all + 3u * words + 5u * (n - 1u) > x1 - x0;
	bare = all + 2u * words + 3u * (n - 1u) > x1 - x0;
	for (unsigned i = 0; i < n; i++) {
		unsigned ww;
		p = next_key(p, k, w);
		if (bare && i + 1u == n)
			w[0] = 0;
		ww = ISL_TextWidth(w);
		if (i + 1u == n && (i || right)) {   /* the last of several: at the right */
			unsigned own = ISL_TagWidth(11, k) + (ww ? ww + (close ? 2u : 3u) : 0u);
			x = own + x < x1 ? x1 - own : x;
		}
		x = ISL_Key((uint8_t)x, y, k, COLOR_ACCENT, bg);
		if (ww) {
			x += close ? 2u : 3u;
			ISL_Text((uint8_t)x, (uint8_t)(y + 2u), (uint8_t)ww, w, fg, bg, false);
			x += ww;
		}
		x += close ? 3u : 5u;
	}
	return p;
}

/* The keys of a page that is read, apart from what it says: in a frame as the main screen's footer, at the bottom */
uint8_t ISL_KeyBar(const char *p)
{
	unsigned rows = 1;
	uint8_t  y;

	for (const char *q = p; *q; q++)
		rows += *q == '\n';
	y = (uint8_t)(LCD_HEIGHT - 2u - 14u * rows);
	rimmed(0, y, LCD_WIDTH, 14u * rows + 2u, ROUND, mix(COLOR_BG, COLOR_DIM, 1, 2), COLOR_BG);
	band(B_7, y, 14u * rows + 2u, COLOR_BG, true);
	for (uint8_t ky = (uint8_t)(y + 2u); *p; ky = (uint8_t)(ky + 14u)) {
		p = keys_row(p, 3, LCD_WIDTH - 4u, ky, COLOR_TEXT, COLOR_BG);
		p += *p == '\n';
	}
	return y;
}

void ISL_KeyRow(const char *p, uint8_t y, uint16_t bg, uint8_t x0, uint8_t x1)
{
	y = y > LCD_HEIGHT - 12u ? LCD_HEIGHT - 12u : y;
	ST7735S_FillRect(x0, y, (uint8_t)(x1 - x0), 12, bg);
#if MON_ENABLE
	MON_Clear(x0, y, (uint8_t)(x1 - x0), 12);
#endif
	(void)keys_row(p, x0, x1, y, COLOR_TEXT, bg);
}

/* the same as the bottom line of a list, drawn when it was not there yet */
static void menu_keys(const char *p, bool full)
{
	uint32_t sum = 2166136261u;

	for (const char *q = p; *q; q++)
		sum = (sum ^ (uint8_t)*q) * 16777619u;
	if (!full && s_sum[B_7] == sum)
		return;
	band(B_7, 113, 15, COLOR_BG, true);
	ISL_KeyRow(p, 115, COLOR_BG, 1, LCD_WIDTH - 1u);
	s_sum[B_7] = sum;
}

void UI_Keys(const char *p)
{
	UI_KeyLine(p, 116);
}

void ISL_Unit(uint8_t x, uint8_t y, uint16_t bg)
{
	(void)ISL_Tag((uint8_t)(x - 2u), y, 11u | ISL_TIGHT, "MHz", bg, COLOR_SOFT, bg);
}

uint8_t UI_TagWidth(const char *s)
{
	return gUiStyle == UI_STYLE_ISLAND ? ISL_TagWidth(11, s) : (uint8_t)(6u * len(s) + 3u);
}

uint8_t UI_Tag(uint8_t x, uint8_t y, const char *s, uint16_t fill, uint16_t fg, uint16_t bg)
{
	uint8_t w = UI_TagWidth(s);

	if (gUiStyle == UI_STYLE_ISLAND)
		return ISL_Tag(x, (uint8_t)(y - 1u), 11, s, fill, fg, bg);
	ST7735S_FillRect(x, y, w, 9, fill);
	for (unsigned i = 0; i < 4u; i++)
		ST7735S_FillRect((uint8_t)(x + (i & 1u ? w - 1u : 0u)), (uint8_t)(y + (i & 2u ? 8u : 0u)), 1, 1, bg);
	UI_PrintString(s, (uint8_t)(x + 2u), (uint8_t)(y + 1u), fg, fill, 1);
	return (uint8_t)(x + w);
}

/* The menu's texts are all capitals. "TX TIMEOUT" as "TX Timeout": a word of up to three letters stays unless it is
 * one of these, and so does one with anything but letters in it ("CH-012", "15S"). */
static void soften(char *d, unsigned room, const char *s)
{
	/* two names with no room for their value beside them */
	s = same(s, "SCOPE SHOWS") ? "SCOPE" : s;
	static const char SHORT[] = " OFF ON IN TO ADD AND DEL KEY NOW END ITS MAP LOW NOT ALL ";
	unsigned n = 0;

	while (*s && n + 1u < room) {
		unsigned w = 0;
		bool letters = true, low;
		while (s[w] && s[w] != ' ' && s[w] != '/' && s[w] != ',' && s[w] != '-') {
			letters = letters && s[w] >= 'A' && s[w] <= 'Z';
			w++;
		}
		low = letters && w > 3u;
		if (letters && w && w <= 3u)
			for (const char *q = SHORT; *q && !low; q++) {
				unsigned k = 0;
				while (k < w && q[1u + k] == s[k])
					k++;
				low = *q == ' ' && k == w && q[1u + k] == ' ';
			}
		for (unsigned i = 0; i < w && n + 1u < room; i++)
			d[n++] = (char)(low && i ? s[i] + 32 : s[i]);
		s += w;
		if (*s && n + 1u < room)
			d[n++] = *s++;
	}
	d[n] = 0;
}

/* ------------------------------------------------------------------------------------------- a list */
#define ROW_Y(r) (33 + 16 * (r))

/* a page's title in the middle, with a line under it from the accent to red, fading at the ends. t: kept by the caller
 * until it is drawn */
static void page_title(const char *t, const char *corner, bool full)
{
	UI_StatusHide(), gIslBar = true;
	bar_menu(full);
	text_mid(&ISL_FONT_L, t, 64, 17, 120, COLOR_TEXT);
	if (corner)                          /* an item number, or the kind of letters, being typed */
		text_right(&ISL_FONT_S, corner, 125, 20, COLOR_WARN);
	for (int i = 0; i < 16; i++) {
		unsigned e = (unsigned)(i < 8 ? i : 15 - i);
		box(32 + 4 * i, 30, 4, 1, 0, blend(COLOR_BG, mix(COLOR_ACCENT, COLOR_TX, (unsigned)i, 15), e > 2u ? 4u : e + 1u, 4u));
	}
	band(B_1, 15, 18, COLOR_BG, full);
}

void ISL_BatteryDraw(int percent, unsigned mv, const char *state, uint16_t c, bool full)
{
	uint16_t fill = card_fill();
	char n[5], v[8], *p, d[4];
	int x = 69;

	page_title("Battery", 0, full);
	box(1, 33, 126, 80, 6, fill);
	part(P_RING, 34, 73, 27, 6, mix(fill, c, 1, 4))->r = 100;
	if (percent > 0) {
		part(P_RING, 34, 73, 27, 6, c)->r = (uint8_t)(percent > 100 ? 100 : percent);
		box(31, 46, 6, 6, 3, c);         /* a round start */
	}
	small_icon(ISL_S_BATTERY, 28, 67, COLOR_TEXT);
	(void)put(n, percent < 0 ? "--" : UI_FormatDec(d, (uint32_t)percent, percent > 99 ? 3 : percent > 9 ? 2 : 1), n + sizeof n - 1u);
	x = text(&ISL_FONT_XL, n, x, 46, 0, COLOR_TEXT);
	if (percent >= 0)
		text(&ISL_FONT_S, "%", x + 1, 55, 0, COLOR_SOFT);
	p = put(v, UI_FormatDec(d, mv / 1000u % 10u, 1), v + sizeof v - 1u);
	p = put(p, ".", v + sizeof v - 1u);
	p = put(p, UI_FormatDec(d, mv % 1000u / 10u, 2), v + sizeof v - 1u);
	(void)put(p, " V", v + sizeof v - 1u);
	if (mv)
		text(&ISL_FONT_M, v, 70, 71, 0, COLOR_TEXT);
	text(&ISL_FONT_M, state, 70, 88, 0, c);
	band(B_2, 33, 80, COLOR_BG, full);
	menu_keys("|EXIT BACK", full);
}

void ISL_LogoDraw(void)
{
	int x = (LCD_WIDTH - ISL_LOGO_W) / 2, y = (LCD_HEIGHT - ISL_LOGO_H - 6 - ISL_LOGO_BASE_H) / 2;

	s_n = 0;
	part(P_ICON, x, y + ISL_LOGO_H + 6, ISL_LOGO_W, ISL_LOGO_BASE_H, RGB565(152, 161, 176))->p = ISL_LOGO_BASE;   /* OPEN UV-5R MINI */
	part(P_ICON, x + ISL_LOGO_BAND_X, y, ISL_LOGO_BAND_W, ISL_LOGO_H, RGB565(41, 130, 255))->p = ISL_LOGO_BAND;
	part(P_ICON, x + ISL_LOGO_IT_X, y, ISL_LOGO_IT_W, ISL_LOGO_H, RGB565(255, 255, 255))->p = ISL_LOGO_IT;
	band(B_2, 0, LCD_HEIGHT, 0, true);
}

/* a switch, 20 x 11 */
static void onoff(int x, int y, bool on, uint16_t bg)
{
	box(x, y, 20, 11, 5, on ? COLOR_RX : mix(bg, COLOR_TEXT, 1, 3));
	box(on ? x + 10 : x + 1, y + 1, 9, 9, 4, RGB565(255, 255, 255));
}

void ISL_MenuDraw(const UiMenuSys_t *m, bool full)
{
	char name[24], right[32], num[4], help[24];
	const char *title = m->title ? m->title : "MENU", *value = m->value ? m->value : "";
	bool ask = m->warn, first = !m->num[0];
	uint16_t fill = card_fill();

	soften(name, sizeof name, title);
	page_title(name, m->corner_warn ? m->corner : 0, full);

	for (int r = 0; r < ISL_LIST_ROWS; r++) {
		int  y = ROW_Y(r), x = 7, end = 122;
		bool sel = m->top + r == m->sel, here = m->top + r < m->count;
		uint16_t bg = sel ? raised() : fill;

		box(1, ROW_Y(0), 126, 16 * ISL_LIST_ROWS, 5, fill);
		if (here && sel)
			box(2, y, 121, 16, 4, bg);
		else if (here && r && m->top + r != m->sel + 1)
			box(22, y, 98, 1, 0, mix(fill, COLOR_TEXT, 1, 8));
		if (m->count > ISL_LIST_ROWS) {
			unsigned h = 72u * ISL_LIST_ROWS / m->count;
			h = h < 6u ? 6u : h;
			box(124, ROW_Y(0) + 4 + (int)((72u - h) * m->top / (m->count - ISL_LIST_ROWS)), 2, h, 1, COLOR_DIM);
		}
		if (here) {
			const char *v = m->right[r] ? m->right[r] : "";
			bool edit = sel && m->edit, chevron = (first || m->list) && !m->app;
			const IslFont_t *f = &ISL_FONT_M;
			unsigned nw, vw;
			if (m->num[r]) {             /* the item's number on a tile as the icons' */
				uint16_t c = m->hidden[r] ? COLOR_WARN : tile_color((unsigned)(m->num[r] / 8u));
				bool three = m->num[r] > 99u;
				part(P_TILE, 3, y + 1, 15, 14, c)->r = 4;
				text_mid(three ? &ISL_FONT_XS : &ISL_FONT_C1, UI_FormatDec(num, m->num[r], three ? 3 : 2), 11, y + (three ? 5 : 4), 15,
				         m->hidden[r] ? on_color(c) : RGB565(255, 255, 255));
				x = 21;
			} else if (m->icon[r]) {
				part(P_TILE, 3, y + 1, 15, 14, tile_color(m->color[r]))->r = 4;
				small_icon(m->icon[r] - 1u, 4 + (ISL_SMALL < 13), y + 2, RGB565(255, 255, 255));
				x = 21;
			}
			if (m->raw[r])
				(void)put(right, v, right + sizeof right - 1u);
			else
				soften(right, sizeof right, v);
			if (m->raw_name)
				(void)put(name, m->name[r] ? m->name[r] : "", name + sizeof name - 1u);
			else
				soften(name, sizeof name, m->name[r] ? m->name[r] : "");
			if (chevron) {
				text(&ISL_FONT_M, ">", end - 6, y + 4, 0, COLOR_SOFT);
				end -= 9;
			}
			if (m->onoff[r] && !edit) {
				onoff(end - 19, y + 3, v[0] == 'O' && v[1] == 'N', bg);
				end -= 24;
				right[0] = 0;
			}
			const char *shown = name;
			if (m->app) {
				char *q = name;
				while (*q == MENU_BADGE) {   /* the side in blue, a number in white, as on the main screen */
					char *w = ++q;
					while (*q && *q != ' ' && *q != MENU_BADGE)
						q++;
					bool side = q == w + 1 && (*w == 'A' || *w == 'B');
					if (*q == ' ')
						*q++ = 0;
					x = badge(w, x - (w == name + 1 ? 4 : 0), y + 1, side ? COLOR_ACCENT : RGB565(255, 255, 255), RGB565(0, 0, 0)) + 1;
				}
				x += q == name ? 0 : 3;
				shown = q;
				if (right[0] == MENU_COLOR) {   /* color chips */
					unsigned k = 0, cw;
					uint16_t c[4];
					while (k < 4u && UI_MenuColor(right + 5u * k, &c[k]))
						k++;
					cw = k > 1u ? 11u : 26u;
					end -= (int)(cw * k) + 2;
					box(end, y + 2, cw * k + 2u, 12, 2, mix(COLOR_BG, COLOR_TEXT, 1, 3));
					for (unsigned i = 0; i < k; i++)
						box(end + 1 + (int)(cw * i), y + 3, cw, 10, k > 1u ? 0 : 1, c[i]);
					end -= 3;
					right[0] = 0;
				}
				if (x + (int)width(f, shown) + 3 + (int)width(&ISL_FONT_S, right) > end)
					f = &ISL_FONT_S;
			}
			nw = width(f, shown);
			vw = width(&ISL_FONT_S, right);
			/* a setting's value with no room beside its name: its first words ("Dual" of "Dual Watch"), the whole of it is
			 * under the rows when it is chosen */
			for (unsigned k = m->app || m->raw[r] ? 0u : len(right); k && x + (int)nw + 1 + (int)vw > end;) {
				while (k && right[k] != ' ' && right[k] != '-')
					k--;
				right[k] = 0;
				vw = width(&ISL_FONT_S, right);
			}
			if (vw && !edit && x + (int)nw + 1 + (int)vw <= end) {   /* being changed, it is under the rows */
				text_right(&ISL_FONT_S, right, end, y + 4, sel ? COLOR_TEXT : COLOR_SOFT);
				end -= (int)vw + 1;
			}
			text(f, shown, x, y + 4, (unsigned)(end - x) + 1u, m->app && m->hidden[r] ? COLOR_DIM : COLOR_TEXT);
		}
		band(B_2 + (unsigned)r, (unsigned)y, 16, COLOR_BG, full);
	}

	bool on = m->sel - m->top < ISL_LIST_ROWS && m->onoff[m->sel - m->top];   /* the chosen one is a switch */

	/* under it: a question, the value being changed between arrows, or the chosen item's value; else the keys */
	{
		unsigned sr = (unsigned)(m->sel - m->top);
		bool raw = sr < ISL_LIST_ROWS && m->raw[sr];
		if (raw || (m->edit && m->cursor >= 0))
			(void)put(help, value, help + sizeof help - 1u);
		else
			soften(help, sizeof help, value);
	}
	const char *keys = 0;         /* the keys as buttons, with nothing else to say */
	if (m->app && !m->edit && !help[0]) {
		for (const char *n = m->note ? m->note : ""; *n; n++)
			keys = *n == '|' ? m->note : keys;
	} else if (!m->app && !ask && !m->edit && (!help[0] || help[0] == '-' || on || m->list))
		keys = m->list || first ? "MENU OPEN|EXIT BACK" : on ? "MENU ON/OFF|EXIT BACK" : "MENU EDIT|EXIT BACK";
	if (keys) {
		menu_keys(keys, full);
		return;
	}
	if (m->app && !m->edit) {     /* the value and the note, or the one there is; a warning as a message */
		char *q = right;
		for (const char *n = m->note ? m->note : ""; *n && q < right + sizeof right - 2; n++)
			if (*n == '|')
				*q++ = ' ', *q++ = ' ';
			else
				*q++ = *n;
		*q = 0;
		(void)put(help, value, help + sizeof help - 1u);
		if (ask && help[0])
			notice(help, 114, COLOR_TX, false);
		else if (help[0] && right[0] && width(&ISL_FONT_M, help) + width(&ISL_FONT_S, right) + 6u <= 122u) {
			text(&ISL_FONT_M, help, 3, 116, 0, COLOR_TEXT);
			text_right(&ISL_FONT_S, right, 125, 117, COLOR_SOFT);
		} else
			text_mid(&ISL_FONT_S, help[0] ? help : right, 64, 117, 124, help[0] ? COLOR_TEXT : COLOR_SOFT);
	} else if (ask) {             /* "DELETE?" */
		(void)put(put(help, value, help + sizeof help - 1u), "  MENU: yes", help + sizeof help - 1u);
		notice(help, 114, COLOR_TX, true);
	} else if (m->edit) {
		static const IslFont_t *const VALUE[] = { &ISL_FONT_M, &ISL_FONT_S };
		bool typed = m->cursor >= 0;
		const IslFont_t *f = fitting(VALUE, 2, help, typed ? 120 : 98);
		uint16_t c = on_color(COLOR_ACCENT);
		int x = 64 - (int)width(f, help) / 2;
		x = x < 4 ? 4 : x;
		box(1, 114, 126, 14, ROUND, COLOR_ACCENT);
		text(f, help, x, 116, 120, c);
		if (typed) {
			int k = x;
			for (int i = 0; i < m->cursor && help[i]; i++)
				k += glyph(f, help[i])->adv;
			box(k, 126, 6, 1, 0, c);
		} else {                         /* UP and DOWN change it */
			text(&ISL_FONT_M, "<", 6, 116, 0, c);
			text_right(&ISL_FONT_M, ">", 122, 116, c);
		}
	} else {                      /* a page's contents small, a setting's value as large as its name */
		static const IslFont_t *const HELP[] = { &ISL_FONT_M, &ISL_FONT_S };
		const IslFont_t *f = first ? &ISL_FONT_S : fitting(HELP, 2, help, 122);
		text_mid(f, help, 64, f == &ISL_FONT_S ? 117 : 116, 124, first ? COLOR_SOFT : COLOR_TEXT);
	}
	band(B_7, 113, 15, COLOR_BG, full);
}
