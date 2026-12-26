/* Open-UV5R-Mini: WEATHER (ENABLE_APP_WEATHER): the seven weather radio channels of the US (NOAA) and Canada, receive
 * only. Opens on the strongest one; the receiver is held by RADIO_Probe*, the audio always on (no squelch: the
 * stations send all the time). The 1050 Hz alert tone is not listened for.
 *
 * Keys: 1-7 a channel, UP / DOWN the next one, * the strongest again, EXIT back. PTT leaves and transmits on the
 * selected side as ever. */
#include "app/apps.h"
#if APP_WEATHER_ENABLE
#include "app/app.h"
#include "app/keys.h"
#include "app/live.h"
#include "driver/st7735s.h"
#include "driver/system.h"
#include "module/feature.h"
#include "radio/radio.h"
#include "ui/helper.h"
#include "ui/screen_main.h"
#include "ui/status.h"
#include "ui/level.h"
#include "ui/theme.h"

#define NCH 7
static const uint32_t FREQ[NCH] = { 16255000u, 16240000u, 16247500u, 16242500u, 16245000u, 16250000u, 16252500u };

static uint8_t  s_ch, s_looks;
static uint16_t s_all[NCH];              /* the channels' levels at the last look at all of them */
static uint16_t s_level, s_ms;

/* a word in the system's badge (ui/theme.h, revision 4 of its table); the x after it and a gap */
static uint8_t tag(uint8_t x, uint8_t y, const char *t, uint16_t fill, uint16_t fg)
{
	const ThemeFeature_t *f = (const ThemeFeature_t *)SYS_Feature(SYS_FEATURE_THEME, 4u);

	return (uint8_t)((f ? f->tag(x, y, t, fill, fg, COLOR_BG) : UI_PrintString(t, x, (uint8_t)(y + 1u), fg, fill, 1)) + 3u);
}

static __attribute__((noinline)) uint16_t mix(uint16_t b, uint16_t a, unsigned num, unsigned den)
{
	return THEME_Mix(b, a, num, den);
}

static uint16_t tint(void) { return COLOR_BG; }   /* Island edition: no tint, which washes out what is on it */

/* the level and its dBm, in the second panel: 30 segments */
static void draw_level(void)
{
	char     b[12], *o;
	int      dbm = (int)s_level / 2 - 160, lit = (dbm + 130) * 30 / 90;
	uint16_t t = tint();

	o = APPS_PutInt(b, dbm);
	*o++ = ' ';
	*o++ = 'd';
	*o++ = 'B';
	*o++ = 'm';
	*o = 0;
	UI_PrintPadded(b, 74, 52, COLOR_TEXT, t, 8);
	for (int i = 0; i < 30; i++)
		ST7735S_FillRect((uint8_t)(4 + 4 * i), 63, 3, 8,
		                 i >= lit ? mix(t, COLOR_DIM, 1u, 4u) : LEVEL_Color(3 * i - 127, COLOR_TX, COLOR_WARN, COLOR_RX));
}

static void keys(const char *s)
{
	const ThemeFeature_t *f = (const ThemeFeature_t *)SYS_Feature(SYS_FEATURE_THEME, 5u);

	if (f)
		f->keys(s);
}

static void draw(bool full)
{
	char     b[22];
	uint16_t t = tint();
	uint8_t  x;

	if (full) {
		ST7735S_FillRect(0, 0, LCD_WIDTH, LCD_HEIGHT, COLOR_BG);
		UI_TitleBar("WEATHER", "RX ONLY");
		UI_PrintString("NOAA / CANADA", 40, 17, COLOR_SOFT, t, 1);
		(void)tag(85, 34, "MHz", t, COLOR_SOFT);   /* clear of the digits' cells, to x 87, which are drawn again */
		UI_PrintString("SIGNAL", 4, 52, COLOR_SOFT, t, 1);
		UI_PrintString("CHANNEL", 4, 80, COLOR_SOFT, t, 1);
		/* the keys, FM RADIO's bottom line: badges, the last at the right */
		keys("1-7 CH|* BEST|EXIT");
	}
	b[0] = 'W';
	b[1] = 'X';
	b[2] = (char)('1' + s_ch);
	b[3] = 0;
	(void)tag(4, 16, b, COLOR_ACCENT, COLOR_BG);
	UI_FormatFreq(b, FREQ[s_ch]);
	b[7] = 0;                            /* "162.475": the channels need three places */
	UI_PrintString(b, 4, 28, COLOR_TEXT, t, 2);
	draw_level();
	/* the seven channels as tags, the one tuned in the accent */
	x = 4;
	for (int i = 0; i < NCH; i++) {
		b[0] = (char)('1' + i);
		b[1] = 0;
		x = tag(x, 90, b, i == s_ch ? COLOR_ACCENT : mix(t, COLOR_DIM, 1u, 3u), i == s_ch ? COLOR_BG : COLOR_TEXT);
	}
}

static void tune(int ch)
{
	s_ch = (uint8_t)((ch + NCH) % NCH);
	RADIO_ProbeListen(FREQ[s_ch]);
	s_level = RADIO_ProbeLevel();
}

/* Each channel read three times, 40 ms to settle the first time (the front end and the AGC change), summed: one
 * read 20 ms after a hop often picked a channel of noise (1.0.20). */
static void look(bool best)
{
	uint16_t sum[NCH] = { 0 };
	int ch = 0;

	RADIO_ProbeListen(0);
	(void)RADIO_ProbeRssi(FREQ[0], 20000);           /* the VHF front end on before the first counts */
	for (int round = 0; round < 3; round++)
		for (int i = 0; i < NCH; i++) {
			SYSTEM_WatchdogClear();
			sum[i] = (uint16_t)(sum[i] + RADIO_ProbeRssi(FREQ[i], round ? 15000 : 40000));
		}
	for (int i = 0; i < NCH; i++) {
		if (sum[i] > sum[ch])
			ch = i;
		s_all[i] = (uint16_t)(sum[i] / 3u);
	}
	s_looks++;
	tune(best ? ch : s_ch);
}

static void strongest(void) { look(true); }

/* ~LA (app/live.h): the frequency, its level in dBm, the channel 1-7 */
static const LiveFeature_t *s_live;
static void live(void)
{
	s_live->num((int32_t)FREQ[s_ch]);
	s_live->num((int)s_level / 2 - 160);
	s_live->num(s_ch + 1);
}

/* ~LB: how often all seven were looked at, and their levels then */
static void live_more(void)
{
	s_live->num(s_looks);
	for (int i = 0; i < NCH; i++)
		s_live->num((int)s_all[i] / 2 - 160);
}

static bool act(char what, int32_t v)
{
	if (what == 'c' && v >= 1 && v <= NCH)
		tune((int)v - 1);
	else if (what == 's' && (v == 0 || v == 1))
		look(v == 1);
	else
		return false;
	draw(false);
	return true;
}

static void enter(void)
{
	if ((s_live = (const LiveFeature_t *)SYS_Feature(SYS_FEATURE_LIVE, 2u)) != 0) {
		s_live->app(live);
		s_live->go(act);
		if (s_live->rev >= 3u)
			s_live->more(live_more);
	}
	RADIO_ProbeBegin();
	s_ms = 0;
	strongest();
}

static void leave(void)
{
	if (s_live)
		s_live->app(0);
	RADIO_ProbeListen(0);
	RADIO_ProbeEnd();
}

static AppsResult_t key(KEY_Code_t k)
{
	int d = KEY_Digit(k);

	if (k == KEY_ACT_EXIT)
		return APPS_EXIT;
	if (d >= 1 && d <= NCH)
		tune(d - 1);
	else if (k == KEY_ACT_UP)
		tune(s_ch + 1);
	else if (k == KEY_ACT_DOWN)
		tune(s_ch - 1);
	else if (k == KEY_STAR)
		strongest();
	draw(false);
	return APPS_STAY;
}

static AppsResult_t tick(bool full)
{
	bool now = (s_ms = (uint16_t)(s_ms + APP_TICK_MS)) >= 250u;

	if (now) {
		s_ms = 0;
		s_level = RADIO_ProbeLevel();
	}
	if (full)
		draw(true);
	else if (now)
		draw_level();                    /* only the level moves */
	return APPS_STAY;
}

const AppDef_t APP_WEATHER = { "WEATHER", enter, key, tick, leave, false, false,
	"NOAA / CANADA WEATHER\n1-7     CHANNEL\nUP/DN   NEXT ONE\n*       STRONGEST\nEXIT    LEAVE", 0 };
#endif
