/* Open-UV5R-Mini: the menu screen. See ui/screen_menu.h. */
#include "ui/screen_menu.h"
#include "ui/island.h"
#include "driver/st7735s.h"
#include "ui/helper.h"
#include "ui/theme.h"
#include "ui/status.h"
#include "ui/keyline.h"

/* Where the parts of the panel are. ui/screen_menu.h has the layout itself.
 * The screen is not cleared before it is drawn, so between them these parts have to cover every row of the panel.
 * tests/ui_preview.c checks that. */
#define MENU_ROW_Y(r)  (15 + 12 * (r))     /* the y of row r's text */
#define MENU_ROW_H     11                  /* a row's background: 2 rows above its text and 1 below */
#define MENU_GAP_Y(r)  (MENU_ROW_Y(r) + 9) /* the 1-pixel gap under row r: 24, 36, ... */
#define MENU_END(n)    (12 + 12 * (n))     /* the first y under n rows' backgrounds */

/* The three layouts. An app's (UI_MenuDraw) is as it always was: 7 rows, the rule at 98, the value at 99-127. */
enum { L_APP = 0, L_SET, L_LIST };
static const struct { uint8_t rows, rule; } LAYOUT[] = {
	[L_APP]  = { UI_MENU_ROWS,      98 },
	[L_SET]  = { UI_MENU_SET_ROWS,  108 },
	[L_LIST] = { UI_MENU_LIST_ROWS, 0 },   /* no rule, no value */
};

static unsigned text_len(const char *s)
{
	unsigned n = 0;
	while (s && s[n])
		n++;
	return n;
}

/* A 32-bit hash of a text, to tell whether what the app asks for is still what was drawn. hash_add goes on from a hash
 * already begun, which is how two texts are made into one hash.
 * The texts are not kept: .bss is full (the RAM region is 0x14000..0x22000), and the app's own buffer (draw_menu's
 * char b[14]) is overwritten by the next call anyway (2026-12-05). */
static uint32_t hash_add(uint32_t h, const char *s)
{
	for (; s && *s; s++)
		h = h * 31u + (uint8_t)*s;
	return h;
}

static uint32_t hash(const char *s) { return hash_add(0u, s); }

/* What was drawn last time. The rows of a page are the section's items starting at top, so the list is drawn again when
 * top moves or the highlight moves. The corner and the value line are drawn again when their text or colour changes. */
static struct {
	bool     ok;                           /* something has been drawn, so there is something to compare with */
	uint32_t value, corner;                /* hash of the value line (the value and its note), hash of the corner */
	uint8_t  top, sel, flags;
	int8_t   cursor;
} s_menu_drawn;
/* A byte of the hash of each row's text at the right, so a row whose value changed is drawn again (a setting's value,
 * 2026-12-18). In .ram2: .bss is full. */
static uint8_t s_row_right[UI_MENU_LIST_ROWS] __attribute__((section(".ram2.menurows")));

static uint8_t hash8(const char *s)
{
	uint32_t h = hash(s);
	return (uint8_t)(h ^ h >> 8 ^ h >> 16 ^ h >> 24);
}

enum { F_WARN = 1, F_EDIT = 2, F_CORNER_WARN = 4, F_LAYOUT = 24, F_LAYOUT_SHIFT = 3 };   /* m->warn, m->edit, m->corner_warn, the layout */
#define F_VALUE (F_WARN | F_EDIT)         /* the flags that decide the colour of the value line */

static uint8_t top_of(uint8_t sel, uint8_t rows) { return sel < rows ? 0 : (uint8_t)(sel - rows + 1); }

uint8_t UI_MenuTop(uint8_t sel) { return top_of(sel, UI_MENU_ROWS); }

uint8_t UI_MenuTopSys(uint8_t sel, bool list) { return top_of(sel, list ? UI_MENU_LIST_ROWS : UI_MENU_SET_ROWS); }

/* Personal build: a row's name with badges in it. "\x01A \x01022 GMRS 15": the word after each \x01 is a badge (the
 * main screen's side and channel), the rest plain. A name with no \x01 is drawn as it always was. */
/* Personal build: the value under the list in a display window, as the main screen's big name: darker than the
 * panels, a rim in the accent's tint, the corners cut. Drawn whole when the value changes. */
static uint16_t win_fill(void) { return THEME_Mix(COLOR_BG, COLOR_ACCENT, 1u, 16u); }

static void win_frame(uint8_t y, uint8_t h)
{
	uint16_t rim = THEME_Mix(COLOR_BG, COLOR_ACCENT, 1u, 3u);

	ST7735S_FillRect(1, y, 126, 1, rim);
	ST7735S_FillRect(1, (uint8_t)(y + h - 1u), 126, 1, rim);
	ST7735S_FillRect(0, (uint8_t)(y + 1u), 1, (uint8_t)(h - 2u), rim);
	ST7735S_FillRect(127, (uint8_t)(y + 1u), 1, (uint8_t)(h - 2u), rim);
	ST7735S_FillRect(0, y, 1, 1, COLOR_BG);
	ST7735S_FillRect(127, y, 1, 1, COLOR_BG);
	ST7735S_FillRect(0, (uint8_t)(y + h - 1u), 1, 1, COLOR_BG);
	ST7735S_FillRect(127, (uint8_t)(y + h - 1u), 1, 1, COLOR_BG);
}

/* a word as a badge on a row: on the selected row the background's color with the accent's text, else the accent's
 * tint; the x after it */
static uint8_t badge(const char *w, unsigned n, uint8_t x, uint8_t y, uint16_t bg, bool sel, uint16_t fg)
{
	uint16_t fill = sel ? COLOR_BG : THEME_Mix(COLOR_BG, COLOR_ACCENT, 1u, 4u);
	uint8_t  e = (uint8_t)(x + 6u * n + 2u);

	ST7735S_FillRect(x, (uint8_t)(y - 1u), (uint8_t)(6u * n + 3u), 9, fill);
	ST7735S_FillRect(x, (uint8_t)(y - 1u), 1, 1, bg);           /* the corners cut, as the tags */
	ST7735S_FillRect(e, (uint8_t)(y - 1u), 1, 1, bg);
	ST7735S_FillRect(x, (uint8_t)(y + 7u), 1, 1, bg);
	ST7735S_FillRect(e, (uint8_t)(y + 7u), 1, 1, bg);
	UI_PrintString(w, (uint8_t)(x + 2u), y, sel ? COLOR_ACCENT : fg, fill, 1);
	return (uint8_t)(e + 1u);
}

bool UI_MenuColor(const char *s, uint16_t *c)
{
	unsigned v = 0;

	if (*s != MENU_COLOR)
		return false;
	for (unsigned i = 1; i < 5u; i++) {
		if (!s[i])
			return false;
		v = v << 4 | (unsigned)(s[i] >= 'A' ? s[i] - 'A' + 10 : s[i] - '0');
	}
	*c = (uint16_t)v;
	return true;
}

static void row_name(const char *t, uint8_t x, uint8_t y, uint16_t bg, bool sel)
{

	while (*t && x < 125u) {
		char     w[14];
		unsigned n = 0;
		bool     mark = *t == MENU_BADGE;

		if (mark)
			t++;
		while (*t && *t != MENU_BADGE && (!mark || *t != ' ') && n < sizeof w - 1u)
			w[n++] = *t++;
		w[n] = 0;
		if (!mark) {
			x = UI_PrintString(w, x, y, COLOR_TEXT, bg, 1);
			continue;
		}
		x = badge(w, n, x, y, bg, sel, COLOR_INFO);
		if (*t == ' ')
			t++, x = (uint8_t)(x + 3u);
	}
}

static void draw(const UiMenuSys_t *m, unsigned layout, bool full)
{
	uint8_t rows = LAYOUT[layout].rows, rule = LAYOUT[layout].rule;
	const char *title = m->title ? m->title : "MENU", *value = m->value ? m->value : "", *note = m->note ? m->note : "";
	uint8_t flags = (uint8_t)((m->warn ? F_WARN : 0u) | (m->edit ? F_EDIT : 0u) | (m->corner_warn ? F_CORNER_WARN : 0u)
	                          | layout << F_LAYOUT_SHIFT);
	/* The value line is one part of the panel: the value, and the note under it, so both are hashed together. On the
	 * APPS page every row's value is the word OPEN and the note is that app's version, so the selection can move while
	 * the value stays the same (2026-12-05). */
	uint32_t vhash = hash_add(hash(value), note), chash = hash(m->corner);
	bool all, value_again, corner_again;
	char n[4];

	all = full || !s_menu_drawn.ok         /* nothing has been drawn yet: draw everything */
	      || (flags & F_LAYOUT) != (s_menu_drawn.flags & F_LAYOUT);   /* another layout than the one on the panel */
	value_again = rule && (all || vhash != s_menu_drawn.value || (flags & F_VALUE) != (s_menu_drawn.flags & F_VALUE)
	              || m->cursor != s_menu_drawn.cursor);
	corner_again = all || chash != s_menu_drawn.corner
	               || (flags & F_CORNER_WARN) != (s_menu_drawn.flags & F_CORNER_WARN);

	if (all) {
		/* The screen is not cleared first: the bar, the rows with their gaps, what is under the last row and the
		 * value area cover every row of the panel, so a new page is drawn over the old one. An app's layout: 0-10 the
		 * bar, 11-12 under it, 13-95 seven rows and their gaps, 96-97 above the rule, 99-127 the value. A page of
		 * settings: eight rows to 107, the rule at 108, the value at 109-127. A list: nine rows to 119, 120-127 blank.
		 * Clearing first made the screen flicker (2026-12-05). */
		uint8_t end = (uint8_t)MENU_END(rows);

		UI_TitleBar(title, 0);
		ST7735S_FillRect(0, (uint8_t)UI_BAR_H, 128, 2, COLOR_BG);            /* under the bar */
		for (int r = 0; r < rows - 1; r++)                      /* the gap under each row except the last */
			ST7735S_FillRect(0, (uint8_t)MENU_GAP_Y(r), 128, 1, COLOR_BG);
		if (!rule)
			ST7735S_FillRect(0, end, 128, (uint8_t)(128 - end), COLOR_BG);
		else {
			if (rule > end)
				ST7735S_FillRect(0, end, 128, (uint8_t)(rule - end), COLOR_BG);   /* above the rule */
			ST7735S_FillRect(0, rule, 128, 1, COLOR_BG);   /* personal build: the display window instead */
		}
	}
	if (corner_again)
		UI_TitleRight(m->corner, m->corner_warn ? COLOR_WARN : COLOR_SOFT);

	{
		bool moved = all || m->top != s_menu_drawn.top || m->sel != s_menu_drawn.sel;
		for (int r = 0; r < rows; r++) {
			uint8_t y = (uint8_t)MENU_ROW_Y(r);
			const char *right = m->right[r];
			unsigned rlen = text_len(right);
			uint8_t nx = m->num[r] ? 22 : 6, rh = hash8(right);
			bool sel = m->top + r == m->sel;
			uint16_t bg = sel ? COLOR_ACCENT : COLOR_BG;

			if (!all && rh == s_row_right[r]
			    && (!moved || (m->top == s_menu_drawn.top && !sel && s_menu_drawn.top + r != s_menu_drawn.sel)))
				continue;                  /* not a row that changed: its value is the same, and it is neither the one
				                            * selected now nor the one before */
			s_row_right[r] = rh;
			/* A page of settings: the name whole, and the value only if it fits beside it (a part of one could be read as
			 * the whole); the selected one's is under the rule anyway */
			if (layout == L_SET && text_len(m->name[r]) + rlen > (unsigned)(119 - nx) / 6u)
				rlen = 0;
			ST7735S_FillRect(0, (uint8_t)(y - 2), 128, MENU_ROW_H, bg);
			if (m->top + r >= m->count)
				continue;                  /* past the last item: only its background, so the rows of a longer page before it are cleared */
			if (m->num[r])                 /* personal build: the item's number as a badge, a hidden one's in WARN */
				(void)badge(UI_FormatDec(n, m->num[r], 2), 2, 2, y, bg, sel, m->hidden[r] ? COLOR_WARN : COLOR_INFO);
			if (layout == L_APP)
				row_name(m->name[r] ? m->name[r] : "", nx, y, bg, sel);   /* no number: from the left */
			else {                         /* the name, cut short of the text at the right */
				char name[20];
				unsigned room = (unsigned)((rlen ? 125 - 6 * rlen - 6 : 128) - nx) / 6, i = 0;
				const char *t = m->name[r] ? m->name[r] : "";
				for (; i < room && i < sizeof name - 1 && t[i]; i++)
					name[i] = t[i];
				name[i] = 0;
				row_name(name, nx, y, bg, sel);
			}
			if (rlen && right[0] == MENU_COLOR) {
				unsigned k = 0;
				uint16_t c[4];
				for (; k < 4u && UI_MenuColor(right + 5u * k, &c[k]); k++)
					;
				for (unsigned i = 0; i < k; i++)
					ST7735S_FillRect((uint8_t)(125u - 9u * (k - i)), y, 9, 7, c[i]);
			} else if (rlen)
				UI_PrintString(right, (uint8_t)(125 - 6 * rlen), y, sel ? COLOR_TEXT : COLOR_SOFT, bg, 1);
		}
	}

	/* The value of the selected row, large if it fits, and the note under it */
	if (value_again) {
		unsigned len = text_len(value);
		uint16_t fg = m->warn ? COLOR_TX : m->edit ? COLOR_RX : COLOR_WARN;
		uint8_t up = *note ? 5 : 0;
		/* An app's layout: the value large if it fits, 5 rows higher with a note. A page of settings has 19 rows
		 * under the rule: the value large only without a note, else small on the line above it. */
		bool app = layout == L_APP, big = len <= 10 && (app || !up);
		uint8_t by = app ? (uint8_t)(107 - up) : 111, bc = app ? 123 : 126;
		uint8_t sy = app ? (uint8_t)(110 - up) : up ? 110 : 114;

		uint8_t  wy = app ? 99u : 109u;      /* personal build: the display window, to the screen's bottom */
		uint16_t win = win_fill();
		bool     keys = false;

		for (const char *q = note; *q; q++)
			keys = keys || *q == '|';
		if (wy > rule + 1)
			ST7735S_FillRect(0, (uint8_t)(rule + 1), 128, (uint8_t)(wy - rule - 1), COLOR_BG);   /* above the window */
		ST7735S_FillRect(1, (uint8_t)(wy + 1u), 126, (uint8_t)(126u - wy), win);
		if (big) {
			uint8_t x = (uint8_t)((128 - 12 * len) / 2);
			UI_PrintString(value, x, by, fg, win, 2);
			if (m->cursor >= 0)
				ST7735S_FillRect((uint8_t)(x + 12 * m->cursor), bc, 10, 2, COLOR_TEXT);
		} else {
			uint8_t x = (uint8_t)(len < 21 ? (128 - 6 * len) / 2 : 0);
			UI_PrintString(value, x, sy, fg, win, 1);
			if (m->cursor >= 0)
				ST7735S_FillRect((uint8_t)(x + 6 * m->cursor), (uint8_t)(sy + 9), 5, 1, COLOR_TEXT);
		}
		if (up && keys)                      /* "MENU YES|EXIT NO": the keys as badges */
			UI_KeyLineIn(note, 118, win, 3, 125);
		else if (up) {
			len = text_len(note);
			UI_PrintString(note, (uint8_t)(len < 21 ? (128 - 6 * len) / 2 : 0), 119, COLOR_SOFT, win, 1);
		}
		win_frame(wy, (uint8_t)(128u - wy));
	}

	s_menu_drawn.ok = true;
	s_menu_drawn.value = vhash;
	s_menu_drawn.corner = chash;
	s_menu_drawn.top = m->top;
	s_menu_drawn.sel = m->sel;
	s_menu_drawn.flags = flags;
	s_menu_drawn.cursor = m->cursor;
}

void UI_MenuDrawSys(const UiMenuSys_t *m, bool full) { draw(m, m->list ? L_LIST : L_SET, full); }

/* An app's menu, in the layout apps have always had. Its UiMenu_t is copied into the system's, which has the same
 * fields and longer rows. */
void UI_MenuDraw(const UiMenu_t *a, bool full)
{
	UiMenuSys_t m = { 0 };

	m.title = a->title;
	for (unsigned i = 0; i < sizeof m.corner; i++)
		m.corner[i] = a->corner[i];
	m.corner_warn = a->corner_warn;
	m.count = a->count;
	m.sel = a->sel;
	m.top = a->top;
	m.edit = a->edit;
	for (int r = 0; r < UI_MENU_ROWS; r++) {
		m.name[r] = a->name[r];
		m.num[r] = a->num[r];
		m.hidden[r] = a->hidden[r];
		m.right[r] = a->right[r];
	}
	m.value = a->value;
	m.note = a->note;
	m.warn = a->warn;
	m.cursor = a->cursor;
	if (gUiStyle == UI_STYLE_ISLAND) {   /* the rows of its own lists, fewer of them: those up to the chosen one */
		unsigned d = a->sel - a->top >= ISL_LIST_ROWS ? (unsigned)(a->sel - a->top - ISL_LIST_ROWS + 1) : 0u;
		for (unsigned r = 0; r < ISL_LIST_ROWS && d && r + d < UI_MENU_ROWS; r++) {
			m.name[r] = m.name[r + d];
			m.num[r] = m.num[r + d];
			m.hidden[r] = m.hidden[r + d];
			m.right[r] = m.right[r + d];
		}
		m.top = (uint8_t)(m.top + d);
		m.app = m.raw_name = true;
		for (unsigned r = 0; r < ISL_LIST_ROWS; r++)
			m.raw[r] = true;
		ISL_MenuDraw(&m, full);
		return;
	}
	draw(&m, L_APP, full);
}
