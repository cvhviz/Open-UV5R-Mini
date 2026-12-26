/* Open-UV5R-Mini: the shared top bar. See ui/status.h. */
#include "ui/status.h"
#include "ui/island.h"
#include "driver/st7735s.h"
#include "ui/helper.h"
#include "ui/icons.h"
#include "ui/theme.h"

UiStatus_t gUiStatus = { .battery = -1 };

static UiStatus_t s_drawn;
static bool       s_bar;                 /* a UI_TitleBar bar is on screen */
static uint8_t    s_title_end;           /* x after the title */
static char       s_title[15], s_right[16];   /* the screen's own, for after a call */
static uint16_t   s_right_color;

static unsigned text_len(const char *s)
{
	unsigned n = 0;
	while (s && s[n])
		n++;
	return n;
}

static int differ(const char *a, const char *b)
{
	while (*a && *a == *b)
		a++, b++;
	return *a != *b;
}

static void keep(char *d, const char *s, unsigned n)
{
	unsigned i = 0;

	for (; s && i + 1u < n && s[i]; i++)
		d[i] = s[i];
	d[i] = 0;
}

/* The main screen's bar has a color of its own (screen_main.c); F and the battery are drawn on it while it says so */
static bool     s_main;
static uint16_t s_main_bg;

void UI_StatusMainBar(bool on, uint16_t bg)
{
	s_main = on;
	s_main_bg = bg;
}

bool gIslBar;                            /* ISLAND's own bar is on screen (ui/island.c), not this one */

static uint16_t bar_bg(void) { return s_main ? s_main_bg : gUiStyle == UI_STYLE_ISLAND ? COLOR_BG : COLOR_BAR; }

void UI_DrawFKey(uint8_t what)
{
	UI_DrawFKeyAt(1, what);
}

void UI_DrawFKeyAt(uint8_t x, uint8_t what)
{
	bool isl = gUiStyle == UI_STYLE_ISLAND;

	if (what != UI_F_KEY || isl)
		ST7735S_FillRect(x, 1, isl ? 10 : 9, 9, bar_bg());
	if (what != UI_F_KEY) {
		if (what == UI_F_NEWS)
			UI_DrawIcon(&ICON_STATUS_NEWS, x, 1, COLOR_WARN, bar_bg());
		else if (what)
			UI_DrawIcon(&ICON_STATUS_BT, (uint8_t)(x + 2u), 1, what == UI_F_BT ? COLOR_INFO : COLOR_DIM, bar_bg());
		return;
	}
	if (isl) {
		ISL_Tag(x, 1, 9, "F", COLOR_WARN, COLOR_BG, bar_bg());
		return;
	}
	ST7735S_FillRect(x, 1, 9, 9, COLOR_WARN);   /* "F" in a yellow tag, corners off */
	UI_PrintString("F", (uint8_t)(x + 2u), 2, COLOR_BG, COLOR_WARN, 1);
	ST7735S_FillRect(x, 1, 1, 1, bar_bg());
	ST7735S_FillRect((uint8_t)(x + 8u), 1, 1, 1, bar_bg());
	ST7735S_FillRect(x, 9, 1, 1, bar_bg());
	ST7735S_FillRect((uint8_t)(x + 8u), 9, 1, 1, bar_bg());
}

void UI_DrawBattery(const UiStatus_t *v)
{
	const uint8_t x = 109;
	uint16_t c = v->battery_low ? COLOR_TX : COLOR_RX;
	bool charging = v->battery >= UI_CHARGING;
	int bars = charging ? v->battery - UI_CHARGING : v->battery;

	ST7735S_FillRect(101, 1, (uint8_t)(LCD_WIDTH - 101), 9, bar_bg());   /* the text is wider than the icon */
	if (v->timer) {                         /* "12:34": the colon is 3 wide, so five characters fit */
		const char *s = v->battery_text;
		char c[2] = { 0, 0 };
		uint8_t w = 0, p;
		for (const char *q = s; *q; q++)
			w = (uint8_t)(w + (*q == ':' ? 3 : 6));
		p = (uint8_t)(LCD_WIDTH - w);
		for (; *s; s++) {
			if (*s == ':') {
				ST7735S_FillRect(p, 4, 2, 1, v->timer);
				ST7735S_FillRect(p, 7, 2, 1, v->timer);
				p = (uint8_t)(p + 3);
				continue;
			}
			c[0] = *s;
			UI_PrintString(c, p, 2, v->timer, bar_bg(), 1);
			p = (uint8_t)(p + 6);
		}
		return;
	}
	if (v->battery_hide)
		return;
	if (v->battery_text[0]) {               /* percent or volts, right-aligned */
		UI_PrintString(v->battery_text, (uint8_t)(LCD_WIDTH - 1 - 6 * text_len(v->battery_text)), 2,
		               v->battery_low ? COLOR_TX : charging ? COLOR_RX : COLOR_TEXT, bar_bg(), 1);
		return;
	}
	UI_DrawIcon(charging ? &ICON_STATUS_CHARGE : &ICON_STATUS_BATTERY, x, 1, v->battery_low ? COLOR_TX : charging ? COLOR_RX : COLOR_DIM, bar_bg());
	if (charging)                           /* a bolt in the frame */
		return;
	for (int i = 0; i < 4; i++)       /* four cells of 2 x 5 inside the frame */
		ST7735S_FillRect((uint8_t)(x + 2 + 3 * i), 3, 2, 5, i < bars ? c : bar_bg());
}

/* the whole bar for a call; full = not only the bars */
static void draw_call(const UiStatus_t *v, bool full)
{
	/* personal build: the unlit bars a shade of the call's color toward the background, so they follow THEME */
	uint16_t c = v->call_tx ? COLOR_TX : COLOR_RX, faint = THEME_Mix(c, COLOR_BG, 2u, 5u);

	if (full) {
		ST7735S_FillRect(0, 0, LCD_WIDTH, UI_BAR_H, c);
		UI_PrintString(v->call, 3, 2, COLOR_BG, c, 1);
	}
	for (int i = 0; i < UI_CALL_BARS; i++) {
		uint8_t h = (uint8_t)(3 + i);
		ST7735S_FillRect((uint8_t)(105 + 3 * i), (uint8_t)(10 - h), 2, h, i < v->call_bars ? COLOR_BG : faint);
	}
}

void UI_TitleRight(const char *right, uint16_t color)
{
	unsigned n = text_len(right), room;
	char b[16];

	if (right != s_right)
		keep(s_right, right, sizeof s_right);
	s_right_color = color;
	if (gUiStatus.call[0])
		return;
	ST7735S_FillRect(s_title_end, 0, (uint8_t)(UI_BAR_RIGHT_END + 2u - s_title_end), UI_BAR_H, bar_bg());
	room = (UI_BAR_RIGHT_END - s_title_end - 3u) / 6u;
	if (!n || !room)
		return;
	if (n > room) {                      /* "43/63" too long after the title: "43" alone, not "43/6" */
		unsigned k = 0;
		while (k < n && right[k] != '/')
			k++;
		n = k < n && k <= room ? k : room;
	}
	if (n > sizeof b - 1u)
		n = sizeof b - 1u;
	for (unsigned i = 0; i < n; i++)
		b[i] = right[i];
	b[n] = 0;
	UI_PrintString(b, (uint8_t)(UI_BAR_RIGHT_END - 6u * n), 2, color, bar_bg(), 1);
}

void UI_TitleBar(const char *title, const char *right)
{
	unsigned n = text_len(title);

	if (n > 14u)
		n = 14u;
	if (title != s_title)
		keep(s_title, title, sizeof s_title);
	if (right != s_right) {
		keep(s_right, right, sizeof s_right);
		s_right_color = COLOR_SOFT;
	}
	s_bar = true;
	gIslBar = false;
	if (gUiStatus.call[0]) {
		s_drawn = gUiStatus;
		s_title_end = (uint8_t)(12u + 6u * n);
		draw_call(&s_drawn, true);
		return;
	}
	ST7735S_FillRect(0, 0, LCD_WIDTH, UI_BAR_H, bar_bg());
	UI_PrintString(s_title, 12, 2, COLOR_TEXT, bar_bg(), 1);
	s_title_end = (uint8_t)(12u + 6u * n);
	if (s_title_end > UI_BAR_RIGHT_END)
		s_title_end = UI_BAR_RIGHT_END;
	if (s_right[0])
		UI_TitleRight(s_right, s_right_color);
	s_drawn = gUiStatus;
	UI_DrawFKey(s_drawn.fkey);
	UI_DrawBattery(&s_drawn);
	if (s_drawn.locked)                 /* where the main screen has it (ui/screen_main.c) */
		UI_DrawIcon(&ICON_STATUS_LOCK, 92, 1, COLOR_WARN, bar_bg());
}

void UI_StatusRefresh(void)
{
	const UiStatus_t *v = &gUiStatus;

	if (!s_bar)
		return;
	if (v->call[0]) {
		bool full = differ(v->call, s_drawn.call) || v->call_tx != s_drawn.call_tx;
		if (full || v->call_bars != s_drawn.call_bars)
			draw_call(v, full);
		s_drawn = *v;
		return;
	}
	if (s_drawn.call[0]) {                  /* over: the screen's own bar again */
		UI_TitleBar(s_title, s_right);
		return;
	}
	if (v->fkey != s_drawn.fkey)
		UI_DrawFKey(v->fkey);
	if (v->battery != s_drawn.battery || v->battery_low != s_drawn.battery_low
	    || v->battery_hide != s_drawn.battery_hide || v->timer != s_drawn.timer || differ(v->battery_text, s_drawn.battery_text))
		UI_DrawBattery(v);
	if (v->locked != s_drawn.locked) {
		if (!v->locked) {                   /* the padlock may sit over the right text: the whole bar again */
			UI_TitleBar(s_title, s_right);
			return;
		}
		UI_DrawIcon(&ICON_STATUS_LOCK, 92, 1, COLOR_WARN, bar_bg());
	}
	s_drawn = *v;
}

void UI_StatusHide(void)
{
	s_bar = false;
}
