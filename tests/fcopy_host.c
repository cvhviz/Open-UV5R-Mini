/* FREQ COPY (fcopy/fcopy.c of UV-5R-Mini-Apps, the real file) with a made-up BK4819: the band picked with #, two
 * counter results that agree, a harmonic folded down, the crystal trim taken off, the tone, listening there, saving to
 * the VFO and to channels, and EXIT. It also draws the screens it shows into build/fcopy/ (PPM, made PNG by
 * tests/fcopy_host.py). Run by tests/fcopy_host.py. */
#include <stdio.h>
#include <string.h>
#include "app/apps.h"
extern const AppDef_t APP_USER;
#include "app/app.h"
#include "app/keys.h"
#include "driver/bk4819.h"
#include "driver/st7735s.h"
#include "radio/radio.h"
#include "store/channels.h"
#include "ui/font.h"
#include "ui/status.h"
#include "ui/theme.h"

Vfo_t    gVfo = { .freq = 44600000u };
uint32_t gAppsUptimeMs;
uint16_t gAppTickMs = 10;
static uint32_t on_air;                  /* what the counter reads (10 Hz), 0 = nothing keyed */
static uint32_t wobble = 12;             /* every second result this much higher */
static bool uhf_front, counting, mr;
static uint32_t reads, tuned_reg, trim_ppm10;   /* trim: parts in 10 million, the radio tunes this much high */
static uint16_t tone_raw, rssi = 60;     /* 0.1 Hz; raw RSSI (-130 dBm) */
static uint32_t now_ms, css_at, listen_f;
static bool not_a_code;
static uint32_t saved_f;
static uint16_t saved_t;
static int saved_ch = -2, left, bad;

/* ------------------------------------------------------------------ the chip */
void BK4819_WriteRegister(uint8_t r, uint16_t v)
{
	if (r == 0x32)
		counting = v == 0x4245u;
}
void BK4819_SetFrequency(uint32_t f) { tuned_reg = f + (uint32_t)((uint64_t)f * trim_ppm10 / 10000000u); }
uint16_t BK4819_ReadRegister(uint8_t r)
{
	bool hears = on_air && counting && uhf_front == (on_air >= 30000000u || on_air >= 52000000u);
	uint32_t v = on_air + (reads & 1u ? wobble : 0);

	if (r == 0x0D) {
		reads++;
		return hears ? (uint16_t)(v >> 16) : 0x8000u;
	}
	if (r == 0x0E)
		return (uint16_t)(on_air + (reads & 1u ? wobble : 0));
	if (r == 0x38)
		return (uint16_t)tuned_reg;
	if (r == 0x39)
		return (uint16_t)(tuned_reg >> 16);
	if (r == 0x68)
		return (uint16_t)(tone_raw * 206489u / 100000u);
	return 0;
}
uint16_t BK4819_GetRSSI(void) { return rssi; }
uint16_t RADIO_ProbeRssi(uint32_t f, uint16_t us) { (void)us; uhf_front = f >= 30000000u; return 0; }
void RADIO_ProbeBegin(void) {}
void RADIO_ProbeEnd(void) { left++; }
void RADIO_ProbeListen(uint32_t f) { listen_f = f; }
void RADIO_Beep(uint16_t hz, uint16_t ms) { (void)hz; (void)ms; }
void BK4819_CssScanStart(void) { css_at = now_ms; }
BK4819_Tone_t BK4819_CssScanRead(uint32_t *v)
{
	if (now_ms - css_at < 500u || rssi < 120u)
		return BK4819_TONE_OFF;
	*v = not_a_code ? 0 : tone_raw;
	if (not_a_code)
		return BK4819_TONE_DCS_N;
	return tone_raw ? BK4819_TONE_CTCSS : BK4819_TONE_OFF;
}

/* ------------------------------------------------------------------ the radio */
bool APP_ChannelMode(void) { return mr; }
int  APP_Channel(void) { return mr ? 4 : -1; }
char APP_Side(void) { return 'A'; }
bool APP_CopySave(uint32_t f, uint16_t t, int ch) { saved_f = f; saved_t = t; saved_ch = ch; return true; }
bool CHANNEL_Load(uint16_t n, Channel_t *c)       /* 1 to 10 are in use, 5 named */
{
	memset(c, 0, sizeof *c);
	c->rx = 14652000u + n * 2500u;
	if (n == 4)
		strcpy(c->name, "TOWER");
	return n < 10;
}

/* ------------------------------------------------------------------ the screen, into a picture */
uint16_t gTheme[THEME_COUNT] = { THEME_DEFAULT_BG, THEME_DEFAULT_BAR, THEME_DEFAULT_TEXT, THEME_DEFAULT_DIM,
                                 THEME_DEFAULT_FAINT, THEME_DEFAULT_ACCENT, THEME_DEFAULT_INFO, THEME_DEFAULT_RX,
                                 THEME_DEFAULT_TX, THEME_DEFAULT_WARN };
static uint16_t fb[LCD_HEIGHT][LCD_WIDTH];
static unsigned fills;                   /* FillRect calls, to see a tick that draws nothing new draws nothing */

void ST7735S_FillRect(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint16_t c)
{
	fills++;
	if (x + w > LCD_WIDTH || y + h > LCD_HEIGHT) {
		printf("off the screen: %u,%u %ux%u\n", x, y, w, h);
		bad++;
	}
	for (unsigned j = y; j < (unsigned)y + h && j < LCD_HEIGHT; j++)
		for (unsigned i = x; i < (unsigned)x + w && i < LCD_WIDTH; i++)
			fb[j][i] = c;
}
uint8_t UI_PrintString(const char *s, uint8_t x, uint8_t y, uint16_t f, uint16_t b, uint8_t k)
{
	if (x + 6 * k * (int)strlen(s) > LCD_WIDTH) {
		printf("too wide: %s\n", s);
		bad++;
	}
	for (; *s && x + 6 * k <= LCD_WIDTH; s++, x = (uint8_t)(x + 6 * k)) {
		char c = *s >= FONT_FIRST && *s <= FONT_LAST ? *s : '?';
		for (unsigned r = 0; r < 8u * k; r++)
			for (unsigned col = 0; col < 6u * k; col++) {
				unsigned gc = col / k, gr = r / k;
				if (y + r < LCD_HEIGHT)
					fb[y + r][x + col] = gc < 5 && (gFont5x7[c - FONT_FIRST][gc] >> gr & 1) ? f : b;
			}
	}
	return x;
}
void UI_TitleBar(const char *t, const char *r)
{
	(void)r;
	ST7735S_FillRect(0, 0, LCD_WIDTH, UI_BAR_H, COLOR_BAR);
	UI_PrintString(t, 12, 2, COLOR_TEXT, COLOR_BAR, 1);
}
char *UI_FormatDec(char *b, uint32_t v, uint8_t n)
{
	b[n] = 0;
	while (n--) {
		b[n] = (char)('0' + v % 10);
		v /= 10;
	}
	return b;
}
char *APPS_PutInt(char *b, int v) { return b + sprintf(b, "%d", v); }

static const char *dir = "build/fcopy";
static void shot(const char *name)
{
	char path[128];
	FILE *f;

	snprintf(path, sizeof path, "%s/%s.ppm", dir, name);
	f = fopen(path, "wb");
	if (!f)
		return;
	fprintf(f, "P6\n%d %d\n255\n", LCD_WIDTH, LCD_HEIGHT);
	for (int y = 0; y < LCD_HEIGHT; y++)
		for (int x = 0; x < LCD_WIDTH; x++) {
			uint16_t c = fb[y][x];
			fputc((c >> 11) * 255 / 31, f);
			fputc((c >> 5 & 63) * 255 / 63, f);
			fputc((c & 31) * 255 / 31, f);
		}
	fclose(f);
}

/* ------------------------------------------------------------------ the test */
static void run(unsigned ms)
{
	for (unsigned t = 0; t < ms; t += APP_TICK_MS)
		now_ms += APP_TICK_MS, APP_USER.tick(false);
}
static void ck(const char *what, bool ok) { printf("%-60s %s\n", what, ok ? "ok" : "FAIL"); bad += !ok; }
static AppsResult_t k(KEY_Code_t c) { return APP_USER.key(c); }

int main(int argc, char **argv)
{
	if (argc > 1)
		dir = argv[1];
	APP_USER.enter();
	APP_USER.tick(true);
	run(2000);
	shot("fcopy_seek");
	ck("starts on the VFO's band (UHF): the UHF front end", uhf_front);
	ck("EXIT leaves while looking", k(KEY_ACT_EXIT) == APPS_EXIT);
	k(KEY_ACT_MENU);
	ck("MENU with nothing found saves nothing", saved_ch == -2);
	{
		unsigned before = fills;
		APP_USER.tick(false);
		ck("a tick between looks draws nothing", fills == before);
	}

	/* a VHF radio while on UHF: nothing, as stock (one front end); # to VHF finds it */
	on_air = 14652013u;
	tone_raw = 1000;
	rssi = 200;
	run(3000);
	ck("a VHF radio is not heard on UHF", saved_ch == -2 && listen_f == 0);
	k(KEY_HASH);
	ck("# : the VHF front end", !uhf_front);
	run(400);
	shot("fcopy_tone");
	run(2500);
	shot("fcopy_found");
	ck("listening there once found", listen_f == 14652000u);
	ck("EXIT leaves once found", k(KEY_ACT_EXIT) == APPS_EXIT);
	k(KEY_ACT_MENU);
	shot("fcopy_pick_vfo");
	ck("EXIT steps back from the pick", k(KEY_ACT_EXIT) == APPS_STAY);
	k(KEY_ACT_MENU);
	k(KEY_ACT_MENU);
	shot("fcopy_saved");
	ck("VFO: 146.52000, 100.0 Hz", saved_f == 14652000u && saved_t == 1000u && saved_ch == -1);
	ck("EXIT leaves after saving", k(KEY_ACT_EXIT) == APPS_EXIT);

	/* the signal gone: the audio closes; back: it opens */
	rssi = 60;
	run(300);
	ck("signal gone: the audio closed", listen_f == 0);
	rssi = 200;
	run(300);
	ck("signal back: the audio open again", listen_f == 14652000u);

	/* results that do not agree are never a frequency */
	saved_ch = -2;
	wobble = 41;
	k(KEY_STAR);
	run(3000);
	k(KEY_ACT_MENU);
	ck("results 410 Hz apart: nothing found", saved_ch == -2);
	wobble = 12;

	/* the second harmonic of 146.52 on VHF: folded down */
	on_air = 29304026u;
	k(KEY_STAR);
	run(3000);
	k(KEY_ACT_MENU);
	k(KEY_ACT_MENU);
	ck("293.04 on VHF: the harmonic of 146.52000", saved_f == 14652000u);

	/* UHF with the crystal trim: 462.56250 read 4 ppm high (the radio tunes 4 ppm high) */
	k(KEY_HASH);
	k(KEY_HASH);                             /* VHF, 350, UHF */
	ck("# twice more: UHF", uhf_front);
	trim_ppm10 = 40;
	on_air = 46256435u;
	tone_raw = 0;
	saved_f = 0;
	mr = true;
	run(5000);
	shot("fcopy_none");
	k(KEY_ACT_MENU);
	shot("fcopy_pick_empty");
	k(KEY_ACT_MENU);
	ck("channel mode: the first empty (11), 462.56250 trim taken off, no tone",
	   saved_f == 46256250u && !saved_t && saved_ch == 10);
	trim_ppm10 = 0;

	/* a channel in use asks first; EXIT takes back a digit */
	k(KEY_ACT_MENU);
	k(KEY_0);
	k(KEY_7);
	ck("EXIT takes back a digit", k(KEY_ACT_EXIT) == APPS_STAY);
	k(KEY_0);
	k(KEY_5);
	shot("fcopy_pick_used");
	saved_ch = -2;
	k(KEY_ACT_MENU);
	shot("fcopy_replace");
	ck("channel 5 in use: asks first", saved_ch == -2);
	k(KEY_ACT_EXIT);
	k(KEY_ACT_MENU);
	k(KEY_ACT_MENU);
	ck("MENU again: channel 5 replaced", saved_ch == 4);
	k(KEY_ACT_MENU);
	k(KEY_ACT_UP);
	k(KEY_ACT_DOWN);
	k(KEY_ACT_DOWN);
	k(KEY_ACT_MENU);
	ck("UP/DOWN from 11: channel 10, in use, asks", saved_ch == 4);
	k(KEY_ACT_EXIT);
	k(KEY_ACT_EXIT);
	ck("EXIT twice: out of the pick, then out", k(KEY_ACT_EXIT) == APPS_EXIT);
	mr = false;

	/* a DCS word that is no code doesn't hide the CTCSS tone */
	tone_raw = 885;
	not_a_code = true;
	k(KEY_STAR);
	run(4000);
	k(KEY_ACT_MENU);
	k(KEY_ACT_MENU);
	ck("88.5 Hz with a DCS word that is no code", saved_t == 885u);
	APP_USER.leave();
	ck("the receiver is given back", left == 1);
	printf(bad ? "FAIL\n" : "fcopy_host: all passed\n");
	return bad != 0;
}
