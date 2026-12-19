/* Open-UV5R-Mini: the key help as a table (ui/screen_help.h). */
#include <stdbool.h>
#include "ui/screen_help.h"
#include "driver/st7735s.h"
#include "ui/helper.h"
#include "ui/status.h"
#include "ui/theme.h"

#define KEY_COLS  9u                /* characters of the keys column */
#define ACT_COLS  11u               /* ... and of what they do, with the widest keys */
#define NOTE_COLS 20u
#define ROW_Y     13u
#define ROW_H     11u

static const char *const KEY_WORDS[] = { "MENU", "EXIT", "UP", "DN", "DOWN", "UP/DN", "UP/DOWN", "LAMP", "PTT", "HOLD",
                                         "TAP", "F", "A/B", "V/M", "X2" };

static bool is_digit(char c) { return c >= '0' && c <= '9'; }

/* is s[0..n) the name of a key */
static bool key_word(const char *s, unsigned n)
{
	if (n == 1u && (is_digit(s[0]) || s[0] == '*' || s[0] == '#' || s[0] == '='))
		return true;
	if (n == 3u && is_digit(s[0]) && s[1] == '-' && is_digit(s[2]))
		return true;
	for (unsigned i = 0; i < sizeof KEY_WORDS / sizeof *KEY_WORDS; i++) {
		const char *w = KEY_WORDS[i];
		unsigned k = 0;

		while (k < n && w[k] && w[k] == s[k])
			k++;
		if (k == n && !w[k])
			return true;
	}
	return false;
}

/* How much of the line s[0..n) is key names (to the end of the last one). 0: a note. Two spaces or more after a key
 * name end the keys: what follows is the action even if it begins like one ("1 7     SCAN STEP", "#  F ON/OFF"). */
static unsigned keys_in(const char *s, unsigned n)
{
	unsigned i = 0, end = 0;

	while (i < n) {
		unsigned j = i;

		while (j < n && s[j] != ' ')
			j++;
		if (!key_word(s + i, j - i))
			break;
		end = j;
		for (i = j; i < n && s[i] == ' ';)
			i++;
		if (i - j >= 2u)
			break;
	}
	return end;
}

/* The next row's worth of s[*at..n), at most `cols` characters, split at a space where there is one. */
static unsigned take(const char *s, unsigned n, unsigned *at, unsigned cols, char *out)
{
	unsigned i = *at, len, cut;

	while (i < n && s[i] == ' ')
		i++;
	len = n - i;
	if (len > cols) {
		for (cut = cols; cut && s[i + cut] != ' ';)
			cut--;
		len = cut ? cut : cols;
	}
	*at = i + len;
	while (len && s[i + len - 1u] == ' ')
		len--;
	for (unsigned k = 0; k < len; k++)
		out[k] = s[i + k];
	out[len] = 0;
	return len;
}

/* Personal build: the look of FM RADIO and ABOUT. A key is a badge in a tint of the accent, the keys' words in INFO on
 * it; what it does in TEXT beside it; no grid lines. The bottom line's keys are accent badges ("UP/DN MORE", "EXIT BACK"
 * at the right), as FM RADIO's. */
static uint16_t mix(uint16_t b, uint16_t a, unsigned num, unsigned den)
{
	unsigned r = (((b >> 11) & 31u) * (den - num) + ((a >> 11) & 31u) * num) / den;
	unsigned g = (((b >> 5) & 63u) * (den - num) + ((a >> 5) & 63u) * num) / den;
	unsigned l = ((b & 31u) * (den - num) + (a & 31u) * num) / den;

	return (uint16_t)(r << 11 | g << 5 | l);
}

/* a box with its corners cut, as the FM screen's panels */
static void box(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint16_t fill)
{
	ST7735S_FillRect(x, y, w, h, fill);
	ST7735S_FillRect(x, y, 1, 1, COLOR_BG);
	ST7735S_FillRect((uint8_t)(x + w - 1), y, 1, 1, COLOR_BG);
	ST7735S_FillRect(x, (uint8_t)(y + h - 1), 1, 1, COLOR_BG);
	ST7735S_FillRect((uint8_t)(x + w - 1), (uint8_t)(y + h - 1), 1, 1, COLOR_BG);
}

static unsigned len(const char *s)
{
	unsigned n = 0;

	while (s[n])
		n++;
	return n;
}

/* a key in a badge, its word after it; the x after them */
static uint8_t key_pill(uint8_t x, const char *k, const char *w)
{
	uint8_t kw = (uint8_t)(6u * len(k) + 3u);

	box(x, 117, kw, 9, COLOR_ACCENT);
	UI_PrintString(k, (uint8_t)(x + 2), 118, COLOR_BG, COLOR_ACCENT, 1);
	x = (uint8_t)(x + kw + 2u);
	UI_PrintString(w, x, 118, COLOR_DIM, COLOR_BG, 1);
	return (uint8_t)(x + 6u * len(w));
}

static bool left(const char *s, unsigned n, unsigned at)
{
	while (at < n)
		if (s[at++] != ' ')
			return true;
	return false;
}

/* Personal build: what they do starts after the widest key of the section (up to the next heading or note), so short
 * keys ("1", "#") leave no gap and their words need fewer rows */
static unsigned widest(const char *p)
{
	unsigned most = 1;

	while (p && *p) {
		unsigned n = 0, k;

		while (p[n] && p[n] != '\n')
			n++;
		k = *p == ' ' ? 0u : keys_in(p, n);
		if (*p != ' ' && (!k || !left(p + k, n - k, 0)))
			break;                  /* a note or a heading: the next section */
		if (k) {
			while (k && p[k - 1u] == ' ')
				k--;
			if (k > most)
				most = k > KEY_COLS ? KEY_COLS : k;
		}
		p += n;
		if (*p)
			p++;
	}
	return most;
}

/* Personal build: how to press is a note, in WARN, here and in the key badges. A word that says how: "HOLD, OR F THEN
 * KEY:", "SHORT PRESS:", "AFTER F:" (a heading of context, "WHILE SCANNING:", keeps its band). */
static bool how_word(const char *w, unsigned n)
{
	static const char *const HOW[] = { "HOLD", "PRESS", "TAP", "TWICE", "X2", "THEN", "AFTER", "LONG" };

	for (unsigned i = 0; i < sizeof HOW / sizeof HOW[0]; i++) {
		unsigned k = 0;

		while (k < n && HOW[i][k] == w[k])
			k++;
		if (k == n && !HOW[i][k])
			return true;
	}
	return false;
}

static bool says_how(const char *s, unsigned n)
{
	for (unsigned i = 0; i < n;) {
		unsigned j = i;

		while (j < n && s[j] != ' ' && s[j] != ',' && s[j] != ':')
			j++;
		if (j > i && how_word(s + i, j - i))
			return true;
		i = j + 1u;
	}
	return false;
}

/* how many leading characters of a key badge say how to press ("HOLD =", "X2 =", "F UP/DN"): 0 for none */
static unsigned how_prefix(const char *b)
{
	unsigned at = 0;

	for (;;) {
		unsigned j = at;

		while (b[j] && b[j] != ' ')
			j++;
		if (!b[j] || !(how_word(b + at, j - at) || (j - at == 1u && b[at] == 'F')))
			return at ? at - 1u : 0u;
		at = j + 1u;
	}
}

static unsigned s_top, s_rows;
static uint8_t s_act_x;             /* personal build: the column in use, so a text added after (HELP_APP's rows) keeps it */

static void table(const char *p, unsigned top, unsigned *row)
{
	bool note = true;               /* what an indented line continues */
	unsigned act_x = 0, act_cols = 0;
	bool fresh = true;              /* a new section starts here: its column again */
	bool cont = true;               /* still the section of the text before: no heading yet */

	while (p && *p) {
		unsigned n = 0, k, kat = 0, aat = 0;
		bool first = true, indented = *p == ' ';

		while (p[n] && p[n] != '\n')
			n++;
		k = indented ? 0u : keys_in(p, n);
		if (!indented)
			note = !k;
		const char *act = p + k;
		unsigned an = n - k;
		/* a line of key names alone ("TAP", "SCAN") is a heading */
		bool head = k && !left(act, an, 0);

		if (head)
			note = true;
		if (!indented && !note && fresh) {
			act_x = 6u * widest(p) + 8u;
			if (cont && s_act_x > act_x)    /* the rows above go on: their column, when it is wider */
				act_x = s_act_x;
			s_act_x = (uint8_t)act_x;
			act_cols = (124u - act_x) / 6u > NOTE_COLS ? NOTE_COLS : (124u - act_x) / 6u;
			fresh = false;
		}
		if (!indented && note)
			fresh = true, cont = false;
		while (n && (first || left(p, k, kat) || left(act, an, aat))) {
			bool on = *row >= top && *row < top + UI_HELP_ROWS;
			uint8_t y = (uint8_t)(ROW_Y + (*row - top) * ROW_H);
			char b[NOTE_COLS + 1u];

			if (note) {
				/* a heading ("YOUR BUTTONS:", a line of key names alone) in a band of the panels' tint, the
				 * accent at its left; how to press ("SHORT PRESS:") a note in WARN with a mark of it; other notes
				 * in DIM */
				bool colon = n && p[n - 1u] == ':', how = colon && says_how(p, n);
				bool band = head || (colon && !how);

				take(p, n, &aat, NOTE_COLS, b);
				if (on && how) {
					ST7735S_FillRect(0, (uint8_t)(y + 4), 2, 4, COLOR_WARN);
					UI_PrintString(b, 4, (uint8_t)(y + 2), COLOR_WARN, COLOR_BG, 1);
				} else if (on && band) {
					uint16_t tint = mix(COLOR_BG, COLOR_ACCENT, 1, 6);

					box(0, (uint8_t)(y + 1), 124, 10, tint);
					ST7735S_FillRect(0, (uint8_t)(y + 2), 2, 8, COLOR_ACCENT);
					UI_PrintString(b, 4, (uint8_t)(y + 2), COLOR_INFO, tint, 1);
				} else if (on)
					UI_PrintString(b, 2, (uint8_t)(y + 2), COLOR_DIM, COLOR_BG, 1);
			} else {
				bool key = take(p, k, &kat, KEY_COLS, b) != 0;

				if (on && key) {             /* the keys in a badge, as wide as their words */
					uint16_t tint = mix(COLOR_BG, COLOR_ACCENT, 1, 4);
					uint8_t  w = (uint8_t)(6u * len(b) + 3u);

					unsigned how = how_prefix(b);

					box(0, (uint8_t)(y + 1), w, 9, tint);
					if (how) {                   /* "HOLD", "X2", "F": how to press, in WARN as the notes */
						b[how] = 0;
						UI_PrintString(b, 2, (uint8_t)(y + 2), COLOR_WARN, tint, 1);
						UI_PrintString(b + how + 1u, (uint8_t)(2u + 6u * (how + 1u)), (uint8_t)(y + 2), COLOR_INFO,
						               tint, 1);
					} else
						UI_PrintString(b, 2, (uint8_t)(y + 2), COLOR_INFO, tint, 1);
				}
				take(act, an, &aat, act_cols, b);
				if (on)
					UI_PrintString(b, (uint8_t)act_x, (uint8_t)(y + 2), COLOR_TEXT, COLOR_BG, 1);
			}
			(*row)++;
			first = false;
		}
		p += n;
		if (*p)
			p++;
	}
}

void UI_HelpBegin(const char *title, unsigned top)
{
	s_top = top;
	s_rows = 0;
	s_act_x = 0;
	ST7735S_FillRect(0, 0, LCD_WIDTH, LCD_HEIGHT, COLOR_BG);
	UI_TitleBar("KEYS", title);
}

void UI_HelpAdd(const char *text) { table(text, s_top, &s_rows); }

unsigned UI_HelpEnd(void)
{
	if (s_rows > UI_HELP_ROWS) {     /* where in the list this is */
		unsigned all = UI_HELP_ROWS * ROW_H, h = all * UI_HELP_ROWS / s_rows;

		ST7735S_FillRect(126, ROW_Y, 2, (uint8_t)all, COLOR_FAINT);
		ST7735S_FillRect(126, (uint8_t)(ROW_Y + all * s_top / s_rows), 2, (uint8_t)h, COLOR_ACCENT);
	}
	if (s_rows > UI_HELP_ROWS)
		(void)key_pill(1, "UP/DN", "MORE");
	(void)key_pill((uint8_t)(LCD_WIDTH - 53u), "EXIT", "BACK");   /* at the right: a badge of 4 letters (27), 2, and 4 letters */
	return s_rows;
}
