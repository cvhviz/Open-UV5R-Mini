/* Open-UV5R-Mini: HEARD (ENABLE_APP_HEARD): the last receptions, newest first, one row a channel (in VFO a
 * frequency: heard again, the row moves to the top with the new time): side, channel or frequency, how long,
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
static int16_t  s_key_ch;                /* the chosen row's channel, or -1 and its frequency: the choice stays on it */
static uint32_t s_key_f;                 /* as rows move; 0: none chosen yet */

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
	char        rows[UI_MENU_ROWS][22], ago[UI_MENU_ROWS][6], val[12], note[24], *o;   /* note: "9999H LONG  255+X" */
	UiMenu_t    m = ZERO;
	Reception_t h;
	Channel_t   c;
	int         n = 0, top;

	m.title = "HEARD";
	m.cursor = -1;
	while (n < HEARD_MAX && APP_Heard(n, &h))
		n++;
	if (s_sel >= n && n)
		s_sel = (uint8_t)(n - 1);
	top = s_sel < UI_MENU_ROWS ? 0 : s_sel - UI_MENU_ROWS + 1;   /* the list scrolls (as UI_MenuTop, which an app
	                                                               * module does not have): HEARD_MAX rows, UI_MENU_ROWS shown */
	for (int i = top; i < n && i < top + UI_MENU_ROWS; i++) {
		int r = i - top;

		(void)APP_Heard(i, &h);
		/* the main screen's "(B) [003] PMR3": the side and the channel's number (VFO for a frequency) as badges
		 * (ui/screen_menu.c, MENU_BADGE), then the name, or the frequency */
		o = rows[r];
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
		m.name[r] = rows[r];
		(void)span(ago[r], (gAppsUptimeMs - h.end) / 1000u);
		m.right[r] = ago[r];
	}
	if (!n) {
		m.count = 1;
		m.name[0] = "Nobody yet";
		m.value = "-";
		m.note = "RECEPTIONS SHOW HERE";
		UI_MenuDraw(&m, full);
		return;
	}
	m.count = (uint8_t)n;
	m.sel = s_sel;
	m.top = (uint8_t)top;
	o = APPS_PutInt(m.corner, s_sel + 1);
	*o++ = '/';
	(void)APPS_PutInt(o, n);
	(void)APP_Heard(s_sel, &h);
	(void)APPS_FormatMhz(val, h.freq);
	m.value = val;
	o = put(span(note, h.len_ms / 1000u), " LONG");      /* the side and how long ago are on the row */
	if (h.times > 1u) {                  /* heard before: how many times in all, short to fit beside the frequency */
		o = put(o, "  ");
		o = APPS_PutInt(o, h.times);
		o = put(o, h.times == 255u ? "+X" : "X");
	}
	m.note = note;
	UI_MenuDraw(&m, full);
}

static void remember(void)
{
	Reception_t h;

	if (APP_Heard(s_sel, &h)) {
		s_key_ch = h.ch;
		s_key_f = h.freq;
	} else
		s_key_f = 0;
}

static void follow(void)                 /* rows move (a new one on top, one heard again to the top): the choice with its own */
{
	Reception_t h;

	for (int i = 0; s_key_f && i < HEARD_MAX && APP_Heard(i, &h); i++)
		if (s_key_ch >= 0 ? h.ch == s_key_ch : h.ch < 0 && h.freq == s_key_f) {
			s_sel = (uint8_t)i;
			break;
		}
	while (s_sel && !APP_Heard(s_sel, &h))
		s_sel--;
	remember();
}

static void enter(void)
{
	s_sel = 0;
	s_ms = 0;
	s_key_f = 0;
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
	} else if (k == KEY_ACT_MENU && APP_Heard(s_sel, &h)) {
		if (h.ch >= 0) {
			gAppsChannel = h.ch;
			return APPS_CHANNEL;
		}
		gAppsTune = h.freq;
		return APPS_TUNE;
	}
	remember();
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
	"WHO WAS HEARD, NEWEST\nFIRST, ONE ROW EACH:\nHOW LONG, HOW OFTEN\nAND HOW LONG AGO\nUP/DN   CHOOSE\nMENU    TUNE THERE\n"
	"0       CLEAR\nEXIT    LEAVE", 0 };
#endif
