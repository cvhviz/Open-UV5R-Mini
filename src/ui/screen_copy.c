/* Open-UV5R-Mini: the COPY screen (FREQ COPY and TONE SCAN). It looks like the main screen: tags as its pills, the
 * panels in its selected side's tint, the frequency as its big one, the bar as its signal bars. Each part is drawn
 * only when what it shows changed (a 16-bit sum of it is kept: a slow screen makes the keys slow). */
#include "ui/screen_copy.h"
#include "ui/island.h"
#include "driver/st7735s.h"
#include "ui/helper.h"
#include "ui/status.h"
#include "ui/level.h"
#include "ui/theme.h"

#define STEP_Y  15u
#define FP_Y    27u                      /* frequency panel */
#define FP_H    48u
#define FREQ_Y  (FP_Y + 15u)
#define BAR_Y   (FP_Y + 40u)
#define BAR_H   9u
#define TP_Y    78u                      /* the lower panel */
#define TP_H    28u
#define STAT_Y 107u
#define KEYS_Y 119u
#define SWEEP_W 2                        /* the sweep's bright head, in segments */
#define SWEEP_T 6                        /* its tail, fading behind it */

enum { P_STEPS, P_FREQ, P_BAR, P_LOWER, P_STATUS, P_KEYS, P_N };
static uint16_t s_sum[P_N];

static unsigned len(const char *t)
{
	unsigned n = 0;
	while (t && t[n])
		n++;
	return n;
}

static uint16_t add(uint16_t h, const char *t)
{
	while (t && *t)
		h = (uint16_t)(h * 31u + (uint8_t)*t++);
	return (uint16_t)(h * 31u + 1u);
}

static uint16_t add_n(uint16_t h, unsigned v) { return (uint16_t)(h * 31u + v + 7u); }

/* true when part p shows something else now (and from now on it is drawn as h) */
static bool changed(unsigned p, uint16_t h, bool full)
{
	if (!h)
		h = 1;
	if (!full && s_sum[p] == h)
		return false;
	s_sum[p] = h;
	return true;
}

/* RGB565 num/den of the way from b to a, per channel (the main screen's panel tint) */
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

static uint16_t tint(void) { return gUiStyle == UI_STYLE_ISLAND ? COLOR_BG : mix(COLOR_BG, COLOR_ACCENT, 1, 8); }

static void draw_steps(const UiCopy_t *v, bool full)
{
	uint16_t h = 0;
	uint8_t x = 2;

	for (unsigned i = 0; i < 3; i++)
		h = add_n(add(h, v->step[i]), v->step_st[i]);
	if (!changed(P_STEPS, h, full))
		return;
	bool isl = gUiStyle == UI_STYLE_ISLAND;   /* as large as the main screen's badges */
	ST7735S_FillRect(0, STEP_Y - (isl ? 2u : 0u), LCD_WIDTH, isl ? 14 : 9, COLOR_BG);
	for (unsigned i = 0; i < 3; i++) {
		uint8_t st = v->step_st[i];
		uint16_t fill = st == COPY_NOW ? COLOR_ACCENT : st == COPY_DONE ? COLOR_RX : COLOR_FAINT;
		uint16_t fg = st == COPY_WAIT ? COLOR_SOFT : COLOR_BG;
		x = (uint8_t)((isl ? ISL_Tag(x, STEP_Y - 2u, 14, v->step[i], fill, fg, COLOR_BG) : UI_Tag(x, STEP_Y, v->step[i], fill, fg, COLOR_BG)) + 3u);
	}
}

/* "146.52" three times the font and "000" small on its baseline, as the main screen; SEEKING while there is none */
static void draw_freq(const UiCopy_t *v, bool full)
{
	uint16_t bg = tint();
	unsigned n = len(v->freq);

	if (!changed(P_FREQ, add(add(0, v->freq), v->band), full))
		return;
	ST7735S_FillRect(0, FP_Y, LCD_WIDTH, FREQ_Y + 24u - FP_Y, bg);
	UI_PrintString("FREQUENCY", 4, FP_Y + 4u, COLOR_SOFT, bg, 1);
	if (v->band) {
		uint8_t w = UI_TagWidth(v->band);
		UI_PrintString("#", (uint8_t)(LCD_WIDTH - 4u - w - 8u), FP_Y + 4u, COLOR_SOFT, bg, 1);
		UI_Tag((uint8_t)(LCD_WIDTH - 4u - w), FP_Y + 3u, v->band, COLOR_INFO, COLOR_BG, bg);
	}
	if (!n)
		UI_PrintString("SEEKING", (uint8_t)((LCD_WIDTH - 84u) / 2u), FREQ_Y + 4u, COLOR_SOFT, bg, 2);
	else if (n == 9u && v->freq[3] == '.') {
		char big[7];
		for (unsigned i = 0; i < 6u; i++)
			big[i] = v->freq[i];
		big[6] = 0;
		UI_PrintString(big, 1, FREQ_Y, COLOR_TEXT, bg, 3);
		ISL_Unit(104, FREQ_Y + 1u, bg);
		UI_PrintString(v->freq + 6, 104, FREQ_Y + 14u, COLOR_TEXT, bg, 1);
	} else                               /* an airband 8.33 kHz name, or a frequency of four digits */
		UI_PrintString(v->freq, (uint8_t)((LCD_WIDTH - 12u * n) / 2u), FREQ_Y + 4u, COLOR_TEXT, bg, 2);
}

/* sweeping (as a Knight Rider scanner): a bright head of SWEEP_W segments going to and fro, a tail of SWEEP_T
 * fading behind it; else the level, green, yellow, red by thirds */
static void draw_bar(const UiCopy_t *v, bool full)
{
	int at = -1, dir = 0;

	if (v->sweep >= 0) {
		int span = UI_COPY_SEGS - SWEEP_W, p = v->sweep % (2 * span);
		at = p < span ? p : 2 * span - p;
		dir = p < span ? 1 : -1;
	}
	if (!changed(P_BAR, add_n(add_n(add_n(0, (unsigned)(at + 1)), (unsigned)(dir + 1)), v->lit), full))
		return;
	ST7735S_FillRect(0, BAR_Y, LCD_WIDTH, BAR_H, tint());
	for (int i = 0; i < UI_COPY_SEGS; i++) {
		uint16_t c;
		if (at >= 0) {
			/* how far behind the head, against the way it goes (1 = next to it) */
			int behind = dir > 0 ? at - i : i - (at + SWEEP_W - 1);
			c = i >= at && i < at + SWEEP_W ? COLOR_ACCENT
			  : behind > 0 && behind <= SWEEP_T ? mix(COLOR_FAINT, COLOR_ACCENT, SWEEP_T + 1 - behind, SWEEP_T + 1)
			  : COLOR_FAINT;
		} else
			c = i >= v->lit ? COLOR_FAINT : LEVEL_Range(i * 3, UI_COPY_SEGS * 2, COLOR_TX, COLOR_WARN, COLOR_RX);
		ST7735S_FillRect((uint8_t)(1 + 3 * i), BAR_Y, 2, BAR_H, c);
	}
}

static void draw_lower(const UiCopy_t *v, bool full)
{
	uint16_t bg = tint();
	uint16_t h = add(add(add(add(0, v->label), v->tag), v->value), v->unit);

	h = add_n(add_n(h, v->tag_color), v->value_color);
	if (!changed(P_LOWER, h, full))
		return;
	ST7735S_FillRect(0, TP_Y, LCD_WIDTH, TP_H, bg);
	UI_PrintString(v->label ? v->label : "", 4, TP_Y + 2u, COLOR_SOFT, bg, 1);
	if (v->tag && v->tag[0])
		UI_Tag((uint8_t)(LCD_WIDTH - 4u - UI_TagWidth(v->tag)), TP_Y + 2u, v->tag, v->tag_color, COLOR_BG, bg);
	if (v->value)
		UI_PrintString(v->value, 4, TP_Y + 12u, v->value_color, bg, 2);
	if (v->unit && v->unit[0])
		UI_PrintString(v->unit, (uint8_t)(7u + 12u * len(v->value)), TP_Y + 20u, v->value_color, bg, 1);
}

static void draw_status(const UiCopy_t *v, bool full)
{
	unsigned n = len(v->status);

	if (!changed(P_STATUS, add_n(add(0, v->status), v->status_color), full))
		return;
	ST7735S_FillRect(0, STAT_Y, LCD_WIDTH, 8, COLOR_BG);
	if (n)
		UI_PrintString(v->status, (uint8_t)((LCD_WIDTH - 6u * n) / 2u), STAT_Y, v->status_color, COLOR_BG, 1);
}

static void draw_keys(const UiCopy_t *v, bool full)
{
	uint8_t x;

	if (!changed(P_KEYS, add(add(add(add(0, v->k1), v->l1), v->k2), v->l2), full))
		return;
	ST7735S_FillRect(0, KEYS_Y - 2u, LCD_WIDTH, 11, COLOR_BG);
	if (gUiStyle == UI_STYLE_ISLAND) {   /* as every other bottom line: "* AGAIN|EXIT BACK" */
		char     b[44];
		unsigned n = 0;
		const char *const part[4] = { v->k1, v->l1, v->k2, v->l2 };
		for (unsigned i = 0; i < 4u; i++) {
			for (const char *s = part[i]; *s && n < sizeof b - 2u; s++)
				b[n++] = *s == ' ' && !(i & 1u) ? '_' : *s;
			if (i < 3u)
				b[n++] = i & 1u ? '|' : ' ';
		}
		b[n] = 0;
		ISL_KeyRow(b, 116, COLOR_BG, 1, LCD_WIDTH - 1u);
		return;
	}
	/* a cap, then 2 to its word, 8 between the two */
	x = (uint8_t)((LCD_WIDTH - (6u * (len(v->l1) + len(v->l2)) + UI_TagWidth(v->k1) + UI_TagWidth(v->k2) + 12u)) / 2u);
	x = (uint8_t)(UI_Tag(x, KEYS_Y - 1u, v->k1, COLOR_FAINT, COLOR_TEXT, COLOR_BG) + 2u);
	UI_PrintString(v->l1, x, KEYS_Y, COLOR_SOFT, COLOR_BG, 1);
	x = (uint8_t)(x + 6u * len(v->l1) + 8u);
	x = (uint8_t)(UI_Tag(x, KEYS_Y - 1u, v->k2, COLOR_FAINT, COLOR_TEXT, COLOR_BG) + 2u);
	UI_PrintString(v->l2, x, KEYS_Y, COLOR_SOFT, COLOR_BG, 1);
}

void UI_CopyDraw(const UiCopy_t *v, bool full)
{
	if (full) {
		ST7735S_FillRect(0, 0, LCD_WIDTH, LCD_HEIGHT, COLOR_BG);
		UI_TitleBar(v->title, v->right ? v->right : "");
		ST7735S_FillRect(0, FP_Y, LCD_WIDTH, FP_H, tint());
	}
	draw_steps(v, full);
	draw_freq(v, full);
	draw_bar(v, full);
	draw_lower(v, full);
	draw_status(v, full);
	draw_keys(v, full);
}
