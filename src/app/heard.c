/* Open-UV5R-Mini: HEARD (ENABLE_APP_HEARD): the last receptions, newest first: side, channel or frequency, how long,
 * how long ago (app.c keeps the list; lost at power-off, as there is no clock). MENU tunes to one, 0 clears the list.
 *
 * Personal build (1.1): drawn by the menu's list (UI_MenuDraw, ui/screen_menu.c), so HEARD has the menu's look and
 * draws nothing of its own. A row is the side and the channel's number as badges (VFO for a frequency), then the
 * channel's name or the frequency, how long ago at its right; the chosen one's frequency large under the list, how long and how long ago in the note. The choice stays on
 * the same reception when a new one pushes the list down.
 *
 * Keys: UP / DOWN choose, MENU tune there, 0 clear, EXIT back. */
#include "app/apps.h"
#if APP_HEARD_ENABLE
#include "app/app.h"
#include "app/keys.h"
#include "store/channels.h"
#include "ui/helper.h"
#include "ui/screen_menu.h"

static uint8_t  s_sel;
static uint16_t s_ms;
static uint32_t s_first;                 /* when the newest one ended: a new one moves the choice down with its row */

static char *span(char *o, uint32_t s)   /* "45S", "12M", "3H" */
{
	o = APPS_PutInt(o, (int)(s < 100u ? s : s < 6000u ? s / 60u : s / 3600u));
	*o++ = s < 100u ? 'S' : s < 6000u ? 'M' : 'H';
	*o = 0;
	return o;
}

static char *put(char *o, const char *s)
{
	while (*s)
		*o++ = *s++;
	*o = 0;
	return o;
}

static void draw(bool full)
{
	static const UiMenu_t ZERO;
	char        rows[UI_MENU_ROWS][22], ago[UI_MENU_ROWS][6], val[12], note[24], *o;   /* note: "9999H LONG, 9999H AGO" */
	UiMenu_t    m = ZERO;
	Reception_t h;
	Channel_t   c;
	int         n = 0;

	m.title = "HEARD";
	m.cursor = -1;
	for (; n < UI_MENU_ROWS && APP_Heard(n, &h); n++) {
		/* the main screen's "(B) [003] PMR3": the side and the channel's number (VFO for a frequency) as badges
		 * (ui/screen_menu.c, MENU_BADGE), then the name, or the frequency */
		o = rows[n];
		*o++ = MENU_BADGE;
		*o++ = h.side ? 'B' : 'A';
		*o++ = ' ';
		*o++ = MENU_BADGE;
		if (h.ch < 0) {
			o = put(o, "VFO ");
			o = APPS_FormatMhz(o, h.freq);
		} else {
			UI_FormatDec(o, (uint32_t)h.ch + 1u, 3);
			o += 3;
			*o++ = ' ';
			*o = 0;
			if (CHANNEL_Load((uint16_t)h.ch, &c) && c.name[0]) {
				c.name[10] = 0;          /* the row leaves room for how long ago */
				o = put(o, c.name);
			} else
				o = APPS_FormatMhz(o, h.freq);
		}
		*o = 0;
		m.name[n] = rows[n];
		(void)span(ago[n], (gAppsUptimeMs - h.end) / 1000u);
		m.right[n] = ago[n];
	}
	if (!n) {
		m.count = 1;
		m.name[0] = "NOBODY YET";
		m.value = "-";
		m.note = "RECEPTIONS SHOW HERE";
		UI_MenuDraw(&m, full);
		return;
	}
	if (s_sel >= n)
		s_sel = (uint8_t)(n - 1);
	m.count = (uint8_t)n;
	m.sel = s_sel;
	o = APPS_PutInt(m.corner, s_sel + 1);
	*o++ = '/';
	(void)APPS_PutInt(o, n);
	(void)APP_Heard(s_sel, &h);
	(void)APPS_FormatMhz(val, h.freq);
	m.value = val;
	o = put(span(note, h.len_ms / 1000u), " LONG, ");   /* the side is on the row */
	(void)put(span(o, (gAppsUptimeMs - h.end) / 1000u), " AGO");
	m.note = note;
	UI_MenuDraw(&m, full);
}

static void follow(void)                 /* a new reception on top: the choice moves down with its own */
{
	Reception_t h;

	if (APP_Heard(0, &h)) {
		if (s_first && h.end != s_first && s_sel + 1 < UI_MENU_ROWS && APP_Heard(s_sel + 1, &h))
			s_sel++;
		(void)APP_Heard(0, &h);
		s_first = h.end;
	} else
		s_first = 0;
}

static void enter(void)
{
	s_sel = 0;
	s_ms = 0;
	s_first = 0;
	follow();
}

static void leave(void) {}

static AppsResult_t key(KEY_Code_t k)
{
	Reception_t h;

	if (k == KEY_ACT_EXIT)
		return APPS_EXIT;
	if (k == KEY_ACT_DOWN && APP_Heard(s_sel + 1, &h))
		s_sel++;
	else if (k == KEY_ACT_UP && s_sel)
		s_sel--;
	else if (k == KEY_0) {
		APP_HeardClear();
		s_sel = 0;
		s_first = 0;
	} else if (k == KEY_ACT_MENU && APP_Heard(s_sel, &h)) {
		if (h.ch >= 0) {
			gAppsChannel = h.ch;
			return APPS_CHANNEL;
		}
		gAppsTune = h.freq;
		return APPS_TUNE;
	}
	draw(true);
	return APPS_STAY;
}

static AppsResult_t tick(bool full)
{
	if ((s_ms = (uint16_t)(s_ms + APP_TICK_MS)) >= 1000u || full) {
		s_ms = 0;
		follow();
		draw(true);                      /* the times move on every row; the menu paints over, it does not clear */
	}
	return APPS_STAY;
}

const AppDef_t APP_HEARD = { "HEARD", enter, key, tick, leave, false, false,
	"WHO WAS HEARD, NEWEST\nFIRST: HOW LONG, AND\nHOW LONG AGO\nUP/DN   CHOOSE\nMENU    TUNE THERE\n"
	"0       CLEAR\nEXIT    LEAVE", 0 };
#endif
