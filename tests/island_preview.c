/* PC preview of the ISLAND screen style (src/ui/island.c): made-up scenes drawn through tests/ui_preview.c's stand-in
 * LCD, which counts anything drawn off the screen or a window not filled. tests/island_preview.py builds and runs it. */
#define main ui_preview_main
#include "ui_preview.c"
#undef main
#include "ui/island.h"
#include "ui/island_gfx.h"
#include "store/name.h"
#include "ui/screen_copy.h"

char gRadioName[16];

static const char *s_dir;
static unsigned s_bad;

static void ok(bool good, const char *what)
{
	printf("%s %s\n", good ? "ok  " : "FAIL", what);
	s_bad += !good;
}

static void shot(const char *name)
{
	char path[512];
	snprintf(path, sizeof path, "%s/%s.ppm", s_dir, name);
	dump(path);
}

static void paint(uint16_t c) { for (unsigned i = 0; i < LCD_WIDTH * LCD_HEIGHT; i++) (&fb[0][0])[i] = c; }

/* the scene drawn whole over a color no screen has: every pixel of the panel must be covered */
static void whole(const UiMain_t *v, const char *name)
{
	unsigned left = 0;
	static uint16_t first[LCD_HEIGHT][LCD_WIDTH];

	paint(0xF81F);
	ISL_MainDraw(v, true);
	for (unsigned i = 0; i < LCD_WIDTH * LCD_HEIGHT; i++)
		left += (&fb[0][0])[i] == 0xF81F;
	ok(!left, name);
	memcpy(first, fb, sizeof fb);
	drawn = 0;
	ISL_MainDraw(v, false);
	ok(!drawn && !memcmp(first, fb, sizeof fb), "  drawn again unchanged: nothing sent");
	shot(name);
}

static UiMain_t base(void)
{
	UiMain_t v;

	memset(&v, 0, sizeof v);
	side(&v.side[0], 14652000u, "", UI_TONE_NONE, "");
	v.side[0].num = 0; v.side[0].step = 1250; v.side[0].squelch = 3; v.side[0].noise = -121; v.side[0].big[0] = 0;
	strcpy(v.side[0].since, "5M");
	side(&v.side[1], 44600625u, "", UI_TONE_NONE, "");
	v.side[1].num = 0; v.side[1].squelch = 3; v.side[1].big[0] = 0;
	v.single = true;
	v.battery = 3;
	v.bottom_num = UI_NUM_NONE;
	v.bottom_side = 2;
	strcpy(v.bottom, "      446.00625  -121");
	return v;
}

static void channel(UiSide_t *s)
{
	side(s, 46271250u, "", UI_TONE_CTCSS, "141.3");
	s->num = 22; s->squelch = 3; s->high_power = true; s->shift = 1; s->tx_freq = 46771250u; s->step = 1250;
	strcpy(s->big, "RPT 70CM"); strcpy(s->head, "GMRS"); strcpy(s->tone, "141.3"); strcpy(s->rx_tone, "141.3"); strcpy(s->tx_tone, "141.3");
}

static const char *const NAMES[] = { "SCOPE SHOWS", "BACKLIGHT", "BRIGHTNESS", "RX LIGHT", "SHOW A", "SHOW B", "BATTERY" };
static const char *const VALS[] = { "ISLAND", "10S", "100%", "STAY DARK", "NAME", "FREQ", "ICON" };

static UiMenuSys_t list(void)
{
	UiMenuSys_t m;

	memset(&m, 0, sizeof m);
	m.title = "DISP/SOUND"; m.count = 11; m.sel = 1; m.cursor = -1; m.value = "10S";
	strcpy(m.corner, "46/78");
	for (int i = 0; i < 7; i++)
		m.name[i] = NAMES[i], m.right[i] = VALS[i], m.num[i] = (uint8_t)(45 + i);
	return m;
}

static void listed(const UiMenuSys_t *m, const char *name)
{
	unsigned left = 0;

	paint(0xF81F);
	ISL_MenuDraw(m, true);
	for (unsigned i = 0; i < LCD_WIDTH * LCD_HEIGHT; i++)
		left += (&fb[0][0])[i] == 0xF81F;
	ok(!left, name);
	shot(name);
}

int main(int argc, char **argv)
{
	UiMain_t v = base();

	if (argc > 2) {                      /* every scene of tests/ui_preview.c, the apps' too, in the ISLAND letters */
		char *a[] = { argv[0], argv[2], 0 };
		return ui_preview_main(2, a);
	}

	s_dir = argc > 1 ? argv[1] : ".";
	strcpy(gRadioName, "FOX 42");
	gUiStatus.battery = 3;
	whole(&v, "isl_vfo");
	{                                    /* FREQ COPY: seeking, a tone, saving */
		UiCopy_t c = { .title = "FREQ COPY", .right = "", .step = { "FREQ", "TONE", "SAVE" }, .step_st = { COPY_NOW, COPY_WAIT, COPY_WAIT },
		               .band = "VHF", .sweep = 14, .label = "TONE", .value = "-", .value_color = COLOR_DIM,
		               .status = "KEY THE OTHER RADIO", .status_color = COLOR_DIM, .k1 = "#", .l1 = "BAND", .k2 = "EXIT", .l2 = "CLOSE" };
		UI_CopyDraw(&c, true); shot("isl_copy_seek");
		c.freq = "146.52000"; c.sweep = -1; c.lit = 33; c.step_st[0] = c.step_st[1] = COPY_DONE; c.step_st[2] = COPY_NOW;
		c.value = "100.0"; c.unit = "HZ"; c.value_color = COLOR_RX; c.tag = "CTCSS"; c.tag_color = COLOR_INFO;
		c.status = "FOUND"; c.status_color = COLOR_RX; c.k1 = "MENU"; c.l1 = "SAVE"; c.k2 = "*"; c.l2 = "AGAIN";
		UI_CopyDraw(&c, false); shot("isl_copy");
		c.label = "SAVE TO"; c.value = "CH-022"; c.unit = 0; c.tag = "IN USE"; c.tag_color = COLOR_WARN; c.value_color = COLOR_TEXT;
		UI_CopyDraw(&c, false); shot("isl_copy_save");
	}

	v.side[0].state = UI_STATE_RX; v.side[0].dbm = v.side[0].dbm_now = -79; v.side[0].meter = 5; v.side[0].pk = 70;
	strcpy(v.side[0].heard, "100.0");
	v.bottom_side = 0; v.bottom_split = 12; v.bottom_color2 = COLOR_WARN; v.bottom_color = COLOR_RX;
	strcpy(v.bottom, "RX 0:42     S9+10 -79");
	whole(&v, "isl_rx");
	{                                    /* the time counts and nothing else moves: the letters and the colon stay */
		static uint16_t was[LCD_HEIGHT][LCD_WIDTH];
		unsigned moved = 0;
		for (int i = 0; i < 60; i++) {
			snprintf(v.bottom, sizeof v.bottom, "RX 0:%02d     S9+10 -79", i);
			ISL_MainDraw(&v, true);
			if (i)                       /* the minute and the colon: left of the last two digits, 12 wide at x 125 */
				for (unsigned y = 53; y < 70; y++)
					for (unsigned x = 0; x < 112; x++)
						moved += was[y][x] != fb[y][x];
			memcpy(was, fb, sizeof fb);
		}
		ok(!moved, "a time that counts stands still");
	}
	strcpy(v.bottom, "RX 0:42    DTMF 123*#"); v.bottom_split = 11;
	whole(&v, "isl_dtmf");

	v = base();                          /* SHOW A: NAME, FREQ, NUMBER; in a zone; a name in small letters */
	channel(&v.side[0]); strcpy(v.chan[0], "RPT 70CM");
	strcpy(v.side[0].since, "5M");
	whole(&v, "isl_channel");
	v.side[0].big[0] = 0;
	whole(&v, "isl_channel_freq");
	strcpy(v.chan[0], "MAPLE CO EMS");
	whole(&v, "isl_channel_freq_long");
	for (v.ms = 1500; v.ms < 1500 + 40 * 30; v.ms += 40)   /* 30 pixels on */
		ISL_MainDraw(&v, false);
	whole(&v, "isl_channel_freq_roll");
	strcpy(v.side[0].big, "MOUNT MITCHELL"); v.side[0].big[12] = 0; strcpy(v.chan[0], v.side[0].big);
	whole(&v, "isl_name_long");
	{
		static uint16_t start[LCD_HEIGHT][LCD_WIDTH];
		uint32_t t = v.ms;
		memcpy(start, fb, sizeof fb);
		drawn = 0; v.ms = t + 1400; ISL_MainDraw(&v, false);
		ok(!drawn, "a long name waits at its start");
		{
			/* ticks of 2 ms and one of 50 now and then: every picture is the last one, or that a pixel to the left */
			static uint16_t last[20][LCD_WIDTH];
			unsigned jumps = 0, moves = 0, k = 0;
			while (moves < 40u && k < 5000u) {
				memcpy(last, fb[33], sizeof last);
				v.ms += ++k % 150u ? 2u : 50u;
				ISL_MainDraw(&v, false);
				if (!memcmp(last, fb[33], sizeof last))
					continue;
				moves++;
				for (unsigned y = 0; y < 20u; y++)
					jumps += memcmp(&last[y][11], &fb[33 + y][10], 100u * sizeof last[0][0]) != 0;
			}
			ok(moves == 40u && !jumps, "a long name goes a pixel at a time, after a slow tick too");
		}
		ok(drawn && memcmp(start, fb, sizeof fb), "then it scrolls");
		unsigned out = 0;
		for (unsigned y = 0; y < LCD_HEIGHT; y++)
			if (y < 33 || y > 52)
				out += memcmp(start[y], fb[y], sizeof fb[y]) != 0;
		ok(!out, "  and nothing but its own line changes");
		whole(&v, "isl_name_roll");
		v.still = true; ISL_MainDraw(&v, false);
		ok(!memcmp(start, fb, sizeof fb), "scanning or in the dark: at its start");
		drawn = 0; v.ms += 5000; ISL_MainDraw(&v, false);
		ok(!drawn, "  and it stays there");
		v.still = false;
	}
	v.ms = 0;
	strcpy(v.chan[0], "RPT 70CM"); strcpy(v.side[0].big, "CH-022"); strcpy(v.side[0].head, "RPT 70CM");
	whole(&v, "isl_channel_num");
	strcpy(v.chan[0], "Tower west"); strcpy(v.side[0].big, "Tower west"); v.side[0].head[0] = 0; v.side[0].state = UI_STATE_RX;
	v.bottom_side = 0; strcpy(v.bottom, "RX 0:42");
	whole(&v, "isl_channel_rx");
	v.side[0].dbm = v.side[0].dbm_now = -79; v.side[0].pk = 70; strcpy(v.side[0].heard, "141.3");   /* no room for the time beside the badges */
	v.side[0].narrow = v.side[0].rx_only = true; v.side[0].freq = 44600625u;
	whole(&v, "isl_channel_rx_full");
	v = base();                          /* the noise read, and a shift and a tone: both on the bottom line */
	channel(&v.side[0]); strcpy(v.chan[0], "RPT 70CM"); v.side[0].noise = -121;
	strcpy(v.side[0].since, "42S");      /* when it was heard, where the time of a call is */
	channel(&v.side[1]); v.side[1].num = 5; strcpy(v.side[1].big, "MAPLE CO EMS"); strcpy(v.chan[1], "MAPLE CO EMS"); strcpy(v.side[1].since, "5M");
	whole(&v, "isl_channel_noise");      /* the other side as SHOW B says: its name, frequency, number */
	v.side[1].big[0] = 0;
	whole(&v, "isl_other_freq");
	strcpy(v.side[1].big, "CH-005");
	whole(&v, "isl_other_num");
	strcpy(v.side[1].big, "MAPLE CO EMS"); v.side[1].state = UI_STATE_RX; v.side[1].dbm = -80;
	whole(&v, "isl_other_rx");
	v = base();
	channel(&v.side[0]);
	v.side[0].scan_skip = 1; v.side[0].ptt_id = true; v.side[0].narrow = true; v.side[0].rx_only = true;
	strcpy(v.side[0].big, "MAPLE CO EMS"); strcpy(v.chan[0], "MAPLE CO EMS"); strcpy(v.side[0].tone, "254.1/D023N"); strcpy(v.side[0].rx_tone, "254.1"); strcpy(v.side[0].tx_tone, "D023N"); strcpy(v.side[0].head, "REPEATERS");
	v.locked = gUiStatus.locked = true; v.lamp = true; v.warning = true;
	gUiStatus.fkey = UI_F_BT; strcpy(gUiStatus.battery_text, "100%");
	whole(&v, "isl_full");
	gUiStatus.locked = false; gUiStatus.fkey = 0; gUiStatus.battery_text[0] = 0;

	v = base();
	channel(&v.side[0]); strcpy(v.chan[0], "RPT 70CM");
	v.side[0].state = UI_STATE_TX; v.side[0].mic = 30; v.side[0].meter = 7;
	v.bottom_side = 0; v.bottom_color = COLOR_TX; strcpy(v.bottom, "TX 0:07");
	whole(&v, "isl_tx");
	{
		static uint16_t was[LCD_HEIGHT][LCD_WIDTH];
		unsigned moved = 0;
		for (int i = 0; i < 60; i++) {
			snprintf(v.bottom, sizeof v.bottom, "TX 0:%02d", i);
			ISL_MainDraw(&v, true);
			for (unsigned y = 83; i && y < 97; y++)
				for (unsigned x = 0; x < 110; x++)
					moved += was[y][x] != fb[y][x];
			memcpy(was, fb, sizeof fb);
		}
		ok(!moved, "the time on air stands still");
	}
	strcpy(v.bottom, "TX ENDS IN 9S");
	whole(&v, "isl_tx_end");

	v = base();                          /* dual watch: a call on the other side */
	v.single = false; v.dual_watch = true; v.bottom_side = 0; v.bottom[0] = 0;
	whole(&v, "isl_dual");
	channel(&v.side[0]); strcpy(v.chan[0], "RPT 70CM"); v.side[0].since[0] = 0; strcpy(v.side[1].since, "42S");
	channel(&v.side[1]); strcpy(v.chan[1], "MAPLE CO EMS"); v.side[1].num = 5; v.side[1].big[0] = 0; v.side[1].narrow = v.side[1].rx_only = true;
	whole(&v, "isl_dual_names");
	strcpy(v.entry, "CH 02-   ");
	whole(&v, "isl_dual_entry");
	v.entry[0] = 0; v.side[0].state = UI_STATE_TX; strcpy(v.bottom, "TX 0:07");
	whole(&v, "isl_dual_tx");
	v = base(); v.single = false; v.dual_watch = true; v.bottom_side = 0; v.bottom[0] = 0;
	strcpy(v.chan[1], "MAPLE CO EMS");
	channel(&v.side[1]); v.side[1].state = UI_STATE_RX; v.side[1].meter = 6; v.side[1].dbm = -80;
	v.bottom_side = 2; v.bottom_split = 12; strcpy(v.bottom, "  0:12      S9+10 -80");
	whole(&v, "isl_dual_rx");

	v = base();
	v.bottom_side = 0; v.bottom_color = COLOR_WARN; strcpy(v.bottom, "NO TONE MATCH");
	whole(&v, "isl_note");
	v = base();
	strcpy(v.entry, "146.5----");
	whole(&v, "isl_entry");
	strcpy(v.entry, "CH 02-   ");
	whole(&v, "isl_entry_ch");
	v = base();
	v.scan = true;
	v.scope = UI_SCOPE_MAP;
	for (int i = 0; i < UI_SCOPE_N; i++)
		v.col[i] = (uint8_t)(i * 7 % 12);
	v.col_mark = UI_SCOPE_N;
	whole(&v, "isl_scan");
	v.scan = false;
	v.scope = UI_SCOPE_SPEC;
	for (int i = 0; i < UI_SCOPE_N; i++) {
		int d = i > 28 ? i - 28 : 28 - i;
		v.col[i] = (uint8_t)(d < 4 ? 11 - 2 * d : i * 5 % 3);
		v.pk[i] = (uint8_t)(v.col[i] + (i % 4 ? 1 : 2) > 11 ? 11 : v.col[i] + 1);
	}
	v.col_mark = 28;
	whole(&v, "isl_scope");
	v.scope = UI_SCOPE_WAVE;
	for (int i = 0; i < UI_SCOPE_N; i++)
		v.col[i] = (uint8_t)(i * i % 6);
	whole(&v, "isl_wave");
	v.side[0].state = UI_STATE_RX; v.side[0].dbm = -79;
	whole(&v, "isl_wave_rx");
	v.side[0].state = UI_STATE_IDLE; v.side[0].dbm = 0;
	memset(v.col, 0, sizeof v.col);          /* nothing received: the window and its dots stay */
	whole(&v, "isl_wave_empty");
	v.scope = UI_SCOPE_SPEC; v.col_mark = UI_SCOPE_N;
	memset(v.pk, 0, sizeof v.pk);
	whole(&v, "isl_scope_empty");

	{
		static const char *const N[] = { "Channel", "Heard", "Radio", "Utilities", "Settings", "Scan", "BT link" };
		static const uint8_t I[] = { ISL_S_CHANNEL, ISL_S_HEARD, ISL_S_RADIO, ISL_S_APPS, ISL_S_SYSTEM, ISL_S_SCAN, ISL_S_BT }, C[] = { 1, 2, 0, 3, 6, 6, 0 };
		static const char *const K[] = { "1", "2", "3", "4", "5", "6", "7" };
		static const char *const UN[] = { "FM RADIO", "WEATHER", "BANKS", "SDR", "THEME", "FREQ COPY", "AES TEXT", "TEXT", "MORSE", "DMR",
		                                  "MARINE", "TIMER", "METER", "CALC", "SNAKE" };
		static const uint8_t UI[] = { ISL_S_FM, ISL_S_WEATHER, ISL_S_ZONES, ISL_S_SCOPE, ISL_S_THEME, ISL_S_COPY, ISL_S_LOCK, ISL_S_TEXT, ISL_S_MORSE,
			ISL_S_VOICE, ISL_S_ANCHOR, ISL_S_TIMER, ISL_S_GAUGE, ISL_S_CALC, ISL_S_GAME }, UC[] = { 7, 4, 1, 8, 3, 4, 9, 1, 8, 5, 4, 2, 7, 6, 3 };
		static const char *const V[] = { "V1.0.25", "V1.3", "V2.5", "V1.8", "V1.5", "V1.4", "V1.2", "V1.3", "V1.1", "V1.0", "V1.0", "V1.2", "V1.1", "V1.0", "V1.0" };
		for (unsigned s = 0; s < 5u; s++) {
			char n[] = "isl_menu0", u[] = "isl_util0";
			bool top = s < 2u;
			UiMenuSys_t m;
			memset(&m, 0, sizeof m);
			m.title = top ? "MENU" : "UTILITIES"; m.count = top ? sizeof I : sizeof UI; m.cursor = -1; m.list = !top;
			m.top = (uint8_t)(top ? 2u * s : 5u * (s - 2u)); m.sel = (uint8_t)(top ? 4u * s : m.top + s - 2u);
			m.value = s ? "APPS, VERSIONS" : "FREQ, TONES, POWER";
			for (unsigned r = 0; r < ISL_LIST_ROWS; r++) {
				unsigned k = m.top + r;
				m.name[r] = top ? N[k] : UN[k]; m.icon[r] = (uint8_t)((top ? I[k] : UI[k]) + 1u); m.color[r] = top ? C[k] : UC[k];
				m.right[r] = top ? K[k] : V[k]; m.raw[r] = !top;
			}
			n[8] = (char)('0' + s); u[8] = (char)('0' + s - 2u);
			listed(&m, top ? n : u);
		}
	}
	{
		UiMenuSys_t m = list();
		m.onoff[3] = m.onoff[4] = true; m.name[3] = "BEEP"; m.right[3] = "ON"; m.name[4] = "AWAKE LED"; m.right[4] = "OFF";
		listed(&m, "isl_list");
		m.sel = 3;
		listed(&m, "isl_switch");
		m.sel = 1;
		m.edit = true; m.right[1] = 0;
		listed(&m, "isl_edit");
		m = list();
		m.title = "SYSTEM"; m.name[1] = "RADIO NAME"; m.edit = true; m.right[1] = 0; m.value = "FOX 42"; m.cursor = 6; m.raw[1] = true;
		strcpy(m.corner, "ABC"); m.corner_warn = true;
		listed(&m, "isl_name");
		m = list();
		m.title = "SETTINGS"; m.corner[0] = 0; m.value = "TIMEOUT, MIC, VOX"; m.sel = 0; m.count = 6;
		static const char *const S[] = { "TRANSMIT", "DISPLAY/SOUND", "POWER", "BATTERY", "SYSTEM" }, *const N[] = { 0, 0, 0, "84%", 0 };
		static const uint8_t I[] = { ISL_S_TX, ISL_S_DISPLAY, ISL_S_POWER, ISL_S_BATTERY, ISL_S_SYSTEM }, C[] = { 2, 0, 5, 1, 6 };
		memset(m.onoff, 0, sizeof m.onoff);
		for (int i = 0; i < 5; i++)
			m.name[i] = S[i], m.right[i] = N[i], m.num[i] = 0, m.icon[i] = (uint8_t)(I[i] + 1), m.color[i] = C[i];
		listed(&m, "isl_settings");
		m = list();
		m.title = "UTILITIES"; m.list = m.raw_name = true; m.value = "DELETE?"; m.note = "MENU YES|EXIT NO"; m.warn = true; m.list = false;
		listed(&m, "isl_ask");
	}
	{
		static const struct { int pc; unsigned mv; const char *t; uint16_t c; } B[] = { { 84, 7920, "Good", 1 }, { 33, 7310, "Fair", 2 }, { 8, 6890, "Low", 3 },
			{ 100, 8390, "Charging", 1 }, { -1, 0, "No data", 0 } };
		for (unsigned i = 0; i < 5; i++) {
			char n[16];
			unsigned left = 0;
			snprintf(n, sizeof n, i ? "isl_battery%u" : "isl_battery", i);
			paint(0xF81F);
			ISL_BatteryDraw(B[i].pc, B[i].mv, B[i].t, B[i].c == 1 ? COLOR_RX : B[i].c == 2 ? COLOR_WARN : B[i].c ? COLOR_TX : COLOR_DIM, true);
			for (unsigned k = 0; k < LCD_WIDTH * LCD_HEIGHT; k++)
				left += (&fb[0][0])[k] == 0xF81F;
			ok(!left, n);
			shot(n);
		}
	}
	{
		unsigned left = 0;

		paint(0xF81F);
		ISL_LogoDraw();
		for (unsigned k = 0; k < LCD_WIDTH * LCD_HEIGHT; k++)
			left += (&fb[0][0])[k] == 0xF81F;
		ok(!left, "isl_logo");
		shot("isl_logo");
	}
	ok(!bad, "nothing drawn off the screen, every window filled");
	printf(s_bad ? "island_preview: FAILED\n" : "island_preview: all passed\n");
	return s_bad != 0;
}
