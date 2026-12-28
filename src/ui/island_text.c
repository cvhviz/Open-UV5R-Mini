/* Open-UV5R-Mini, Island edition: UI_PrintString in the ISLAND letters (ui/helper.c calls it). See ui/island.h. Apart
 * from the ISLAND screens (ui/island.c), as whatever prints text needs it. */
#include "ui/island.h"
#include "app/monitor.h"
#include "driver/st7735s.h"
#include "ui/island_gfx.h"
#include "ui/theme.h"

uint8_t gTextSmooth;
unsigned ISL_Edge(unsigned cov)
{
	static const uint8_t SHARP[16] = { 0, 0, 0, 0, 0, 2, 5, 7, 10, 12, 15, 15, 15, 15, 15, 15 };

	return gTextSmooth ? cov : SHARP[cov];
}

static const IslGlyph_t *cell_glyph(const IslFont_t *f, char c) { return &f->g[(uint8_t)c - f->first]; }   /* c: 32-95, as the fonts */

static unsigned light(uint16_t c) { return (c >> 11) * 6u + (c >> 5 & 63u) * 6u + (c & 31u) * 2u; }   /* 0..626 */

/* The coverage, 0-15, of pixel x, y of a letter; nothing outside its box */
static unsigned cov_at(const IslFont_t *f, const IslGlyph_t *g, int x, int y)
{
	unsigned at;

	if (x < 0 || y < 0 || x >= g->w || y >= g->h)
		return 0;
	at = (unsigned)y * g->w + (unsigned)x;
	return at & 1u ? f->bits[g->at + at / 2u] & 15u : f->bits[g->at + at / 2u] >> 4;
}

LcdBox_t gLcdBox;

/* Every screen that prints with it is laid out in cells of 6 x 8 pixels times scale, so a string keeps its place and
 * its length: the letters have their own widths and a word is one space from the next, closer together when the string
 * is wider than its cells. After two spaces or more the text goes on in its own cell, so columns stay in line. Digits
 * are all as wide as a cell. A string that ends at the right edge stays there, one in the middle of the screen is
 * centered, and any other starts at the left of its cells. A badge's (a box 9 high and 3 wider than the cells, or 11
 * and 5, filled just before) is centered in the box by the letters' pixels.
 * Cells over 12 x 16 are drawn from the letters for those, in between smooth. */
uint8_t ISL_PrintString(const char *str, uint8_t x, uint8_t y, uint16_t fg, uint16_t bg, uint8_t scale)
{
	const IslFont_t *f = scale > 1u ? &ISL_FONT_C2 : &ISL_FONT_C1;
	unsigned n = 0, last, den = scale > 1u ? 2u : 1u;   /* the letters are for a cell of 6 x 8 times den */
	int16_t  pos[LCD_WIDTH / 6u + 1u];   /* where each letter's pen is, in screen pixels from x */
	char     c[LCD_WIDTH / 6u + 1u];
	uint16_t ink[16];
	int      cells, end, off = 0;        /* off: a badge's text may use a column left of its cells too */

	if (!scale)
		return x;
	for (; str[n] && x + 6u * scale * (n + 1u) <= LCD_WIDTH; n++) {
		c[n] = str[n] >= 'a' && str[n] <= 'z' ? (char)(str[n] - 32) : str[n] < 32 || str[n] > 95 ? '?' : str[n];
#if MON_ENABLE
		MON_Char(c[n], (uint8_t)(x + 6u * scale * n), y, scale);   /* what the screen says, for the PC (!screen) */
#endif
	}
	if (!n)
		return x;
	end = cells = (int)(6u * scale * n);
	for (last = n; last && c[last - 1u] == ' '; last--)
		;
	unsigned pad = (unsigned)(x - gLcdBox.x);   /* 2 in a box 9 high, 3 in one of 11 */
	bool badge = scale == 1u && x && pad >= 2u && pad <= 3u && gLcdBox.y + pad == y + 1u && gLcdBox.h == 2u * pad + 5u
	             && gLcdBox.w == (unsigned)cells + 2u * pad - 1u;
	if (badge)
		off = 1, end++;
	for (unsigned i = 0; i < last; ) {
		unsigned k = i, w = 0;
		int room, at;
		if (c[i] == ' ') {
			i++;
			continue;
		}
		for (; k < last && !(c[k] == ' ' && c[k + 1u] == ' '); k++)
			w += c[k] == ' ' ? 3u * den : cell_glyph(f, c[k])->adv;
		w = w * scale / den;
		room = (int)(6u * scale * (k - i));
		at = w < (unsigned)room ? room - (int)w : 0;
		if (badge && !i && k == last) {
			const IslGlyph_t *a = cell_glyph(f, c[0]), *z = cell_glyph(f, c[k - 1u]);
			int left = a->x, right = (int)w - z->adv + z->x + z->w;   /* the pixels' edges */
			room++;
			at = (cells + 1 - (right - left)) / 2 - left;
			at = at < -left ? -left : at;
		} else if (!i && k == n && k > 2u && !(x > 12u && x + cells >= LCD_WIDTH - 3)) {   /* not at the right edge */
			int mid = 2 * x + cells - LCD_WIDTH;
			at = x > 2u && mid >= -1 && mid <= 1 ? at / 2 : at / 2 < scale ? at / 2 : scale;
		} else if (k - i <= 2u)
			at /= 2;
		else if (i || k != n)
			at = at / 2 < scale ? at / 2 : scale;
		for (unsigned first = i, run = 0; i < k; i++) {
			unsigned r = run * scale / den;
			if (w > (unsigned)room)
				r = r * (unsigned)room / w;
			pos[i] = (int16_t)((int)(6u * scale * first) + at + (int)r);
			run += c[i] == ' ' ? 3u * den : cell_glyph(f, c[i])->adv;
		}
	}
	/* the classic badges have dark letters on the accent color, which these thin ones are lost on: light, as ISLAND's */
	if (light(fg) < 90u && light(bg) >= 90u && light(bg) <= 300u)
		fg = RGB565(255, 255, 255);
	for (unsigned i = 0; i < 16u; i++) {
		unsigned v = ISL_Edge(i);
		ink[i] = v == 15u ? fg : v ? THEME_Mix(bg, fg, v, 15u) : bg;
	}
	ST7735S_SetWindow((uint8_t)(x - off), y, (uint8_t)end, (uint8_t)(8u * scale));
	for (int r = 0; r < 8 * scale; r++) {
		uint8_t l[LCD_WIDTH] = { 0 };
		for (unsigned i = 0; i < last; i++) {
			const IslGlyph_t *g = c[i] == ' ' ? 0 : cell_glyph(f, c[i]);
			if (!g || !g->w)
				continue;
			if (scale == den) {
				for (int k = 0; k < g->w; k++) {
					int px = pos[i] + g->x + k;
					unsigned v = cov_at(f, g, k, r - g->y);
					if (px >= 0 && px < end && v > l[px])
						l[px] = (uint8_t)v;
				}
				continue;
			}
			/* larger: between the four pixels around, in 1/16 */
			int sy = ((2 * r + 1) * (int)den * 16 / scale - 16) / 2 - g->y * 16, y0 = sy >> 4, fy = sy & 15;
			for (int k = 0; k < (g->w + 2) * scale / (int)den; k++) {
				int sx = ((2 * k + 1) * (int)den * 16 / scale - 16) / 2 - 16, x0 = sx >> 4, fx = sx & 15;
				int px = pos[i] + (g->x - 1) * scale / (int)den + k;
				unsigned v = (cov_at(f, g, x0, y0) * (unsigned)((16 - fx) * (16 - fy)) + cov_at(f, g, x0 + 1, y0) * (unsigned)(fx * (16 - fy))
				              + cov_at(f, g, x0, y0 + 1) * (unsigned)((16 - fx) * fy) + cov_at(f, g, x0 + 1, y0 + 1) * (unsigned)(fx * fy) + 128u) / 256u;
				if (px >= 0 && px < end && v > l[px])
					l[px] = (uint8_t)v;
			}
		}
		for (int i = 0; i < end; i++)
			ST7735S_PushPixel(ink[l[i]]);
	}
	ST7735S_End();
	return (uint8_t)(x + 6u * scale * n);
}
