/* Open-UV5R-Mini: TASK MANAGER. See app/taskman.h. Four pages, UP / DOWN:
 *   MEMORY    the system's variables, the buffers (FM radio, decoders), the apps' RAM, the stack (the most ever used)
 *             and Bluetooth's RAM
 *   STORAGE   the app slot's parts in flash: core, system, apps; the external flash
 *   RUNNING   CPU load and what is going on
 *   APPS      the app modules and their size; MENU opens one
 * A module of the main flash since 1.0.19 (app/tasksys.c has the system's part). */
#include "app/taskman.h"
#include "app/app.h"
#include "app/bcast.h"
#include "app/keys.h"
#include "bt/bt.h"
#include "driver/st7735s.h"
#include "module/loader.h"
#include "module/shelf.h"
#include "radio/radio.h"
#include "radio/scan.h"
#include "store/settings.h"
#include "ui/helper.h"
#include "ui/status.h"
#include "ui/theme.h"
#include "ui/screen_apps.h"
#include "ui/screen_menu.h"

static uint8_t  s_page, s_sel;
static uint16_t s_ms;

static char *put(char *o, const char *s) { while (*s) *o++ = *s++; *o = 0; return o; }

static char *kb(char *o, uint32_t n)     /* "51K", "0.9K" */
{
	if (n < 10240u) {
		o = APPS_PutInt(o, (int)(n / 1024u));
		*o++ = '.';
		o = APPS_PutInt(o, (int)(n % 1024u * 10u / 1024u));
	} else
		o = APPS_PutInt(o, (int)(n / 1024u));
	return put(o, "K");
}

/* Personal build: FM RADIO's look. MEMORY and STORAGE are panels in the accent's faint tint, each a name, "used/of" and
 * a bar; RUNNING is the info page (UI_InfoDraw) and APPS the menu's list (UI_MenuDraw), so their look is the system's;
 * the keys are badges on the bottom line. A module cannot call the system's own helpers, so these few are TASKS'. */
static __attribute__((noinline)) uint16_t tint(void) { return THEME_Mix(COLOR_BG, COLOR_ACCENT, 1u, 6u); }

static void box(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint16_t fill, uint16_t around)
{
	ST7735S_FillRect(x, y, w, h, fill);
	ST7735S_FillRect(x, y, 1, 1, around);
	ST7735S_FillRect((uint8_t)(x + w - 1u), y, 1, 1, around);
	ST7735S_FillRect(x, (uint8_t)(y + h - 1u), 1, 1, around);
	ST7735S_FillRect((uint8_t)(x + w - 1u), (uint8_t)(y + h - 1u), 1, 1, around);
}

/* a key in an accent badge and its word after it; the x after them */
static uint8_t key_badge(uint8_t x, const char *k, unsigned n, const char *w)
{
	box(x, 116, (uint8_t)(6u * n + 3u), 9, COLOR_ACCENT, COLOR_BG);
	UI_PrintString(k, (uint8_t)(x + 2u), 117, COLOR_BG, COLOR_ACCENT, 1);
	return UI_PrintString(w, (uint8_t)(x + 6u * n + 4u), 117, COLOR_DIM, COLOR_BG, 1);
}

/* a name, "used/of", a bar: on a panel of its own */
static void bar(int row, const char *name, uint32_t used, uint32_t of)
{
	char     v[16], *o;
	uint8_t  y = (uint8_t)(16 + 20 * row), w = of ? (uint8_t)(used >= of ? 120u : used * 120u / of) : 0;
	uint16_t t = tint();
	unsigned n;

	box(0, (uint8_t)(y - 2u), LCD_WIDTH, 18, t, COLOR_BG);
	o = kb(v, used);
	*o++ = '/';
	kb(o, of);
	for (n = 0; v[n]; n++)
		;
	UI_PrintString(name, 4, y, COLOR_TEXT, t, 1);
	UI_PrintString(v, (uint8_t)(124u - 6u * n), y, COLOR_DIM, t, 1);
	if (w)
		ST7735S_FillRect(4, (uint8_t)(y + 10), w, 4, used * 10u >= of * 9u ? COLOR_WARN : COLOR_ACCENT);
	if (w < 120u)
		ST7735S_FillRect((uint8_t)(4 + w), (uint8_t)(y + 10), (uint8_t)(120 - w), 4, THEME_Mix(t, COLOR_DIM, 1u, 4u));
}

static uint32_t mods_ram(void)
{
	const ModHead_t *h;
	uint32_t n = MOD_RAM_SHARED;

	for (int i = 0; (h = MODULES_Head(i)) != 0; i++)
		if (!(h->flags & MOD_F_SHARED))
			n += h->bss_end - h->data_start;
	return n;
}

static uint32_t mods_flash(void)
{
	const ModHead_t *h;
	uint32_t n = 0;

	for (int i = 0; (h = MODULES_Head(i)) != 0; i++)
		n += h->units * MAP_UNIT;
	return n;
}

static int mods_count(void)
{
	ModRow_t m;
	int n = 0;

	while (MODULES_Row(n, &m))
		n++;
	return n;
}

static void running(bool full)            /* the info page's rows (UI_InfoDraw): labels of 8 letters at most */
{
	static const UiInfo_t ZERO;
	char     cpu[8], tick[10];
	uint32_t v[TASKS_MEM_N];
	UiInfo_t p = ZERO;
	int      r = 0;

	TASKS_Mem(v);
	put(APPS_PutInt(cpu, (int)v[5]), "%");
	put(APPS_PutInt(tick, gAppTickMs), " MS");
	p.title = "RUNNING";
	p.hint = "UP/DN PAGE|EXIT BACK";
	p.label[r] = "CPU";        p.value[r++] = cpu;
	p.label[r] = "TICK";       p.value[r++] = tick;
	p.label[r] = "RADIO";      p.value[r++] = RADIO_State() == RADIO_TX ? "TRANSMIT" : RADIO_State() == RADIO_RX_OPEN ? "RECEIVING" : "LISTENING";
	p.label[r] = "WATCH";      p.value[r++] = v[6] & 1u ? "ON" : "OFF";
	p.label[r] = "SCAN";       p.value[r++] = SCAN_Active() ? "ON" : "OFF";
	if (v[6] & 8u) {
		p.label[r] = "FM RADIO"; p.value[r++] = v[6] & 4u ? "ON" : "OFF";
	}
	p.label[r] = "BT";         p.value[r++] = BT_IsConnected() ? "CONNECTED" : BT_IsAvailable() ? "READY" : "OFF";
	p.label[r] = "VOX";        p.value[r] = v[6] & 2u ? "ON" : "OFF";
	UI_InfoDraw(&p, full);
}

static char *ver(char *o, const ModRow_t *h)   /* "1.0"; nothing for an app from before there were versions */
{
	if (h->ver) {
		o = APPS_PutInt(o, h->ver >> 8);
		*o++ = '.';
		o = APPS_PutInt(o, h->ver & 255);
	}
	return o;
}

static void apps(bool full)               /* the menu's list (UI_MenuDraw): the version at the right, the size large */
{
	static const UiMenu_t ZERO;
	char     names[UI_MENU_ROWS][14], vers[UI_MENU_ROWS][8], size[10], *o;
	UiMenu_t m = ZERO;
	ModRow_t h;
	int      n = mods_count();

	m.title = "APPS";
	m.cursor = -1;
	if (!n) {
		m.count = 1;
		m.name[0] = "NO APPS";
		UI_MenuDraw(&m, full);
		return;
	}
	m.count = (uint8_t)n;
	m.sel = s_sel;
	m.top = (uint8_t)(s_sel < UI_MENU_ROWS ? 0 : s_sel - UI_MENU_ROWS + 1);   /* UI_MenuTop is not in the app interface */
	o = APPS_PutInt(m.corner, s_sel + 1);
	*o++ = '/';
	(void)APPS_PutInt(o, n);
	for (int r = 0; r < UI_MENU_ROWS && MODULES_Row(m.top + r, &h); r++) {
		put(names[r], h.name);
		names[r][12] = 0;
		*ver(vers[r], &h) = 0;
		m.name[r] = names[r];
		m.right[r] = vers[r];
	}
	(void)MODULES_Row(s_sel, &h);
	kb(size, h.size);
	m.value = size;
	m.note = h.shelf ? "IN THE EXTERNAL FLASH" : "IN THE RADIO'S FLASH";
	UI_MenuDraw(&m, full);
}

static void draw(bool full)
{
	static const char *const TITLE[] = { "MEMORY", "STORAGE", "RUNNING", "APPS" };

	if (s_page == 2) {
		running(full);
		return;
	}
	if (s_page == 3) {
		apps(full);
		return;
	}
	if (full) {
		ST7735S_FillRect(0, 0, LCD_WIDTH, LCD_HEIGHT, COLOR_BG);
		UI_TitleBar(TITLE[s_page], "");
		(void)key_badge(1, "UP/DN", 5, "PAGE");
		(void)key_badge(LCD_WIDTH - 54u, "EXIT", 4, "BACK");
	}
	if (s_page == 0) {
		uint32_t v[TASKS_MEM_N];
		TASKS_Mem(v);
		bar(0, "VARIABLES", v[0], 0xE000u);
		bar(1, "BUFFERS", v[1], 0x8900u);
		bar(2, "APPS", mods_ram(), MOD_RAM_END - MOD_RAM);
		bar(3, "STACK", v[3], v[4]);
		bar(4, "BLUETOOTH", v[2], 0x9000u);
	} else if (s_page == 1) {
		const SysHead_t *sys = (const SysHead_t *)(uintptr_t)MAP_SYSTEM;
		bar(0, "SYSTEM", sys->magic == SYS_MAGIC ? sys->end - MAP_SYSTEM : 0u, MAP_SYSTEM_LEN);
		bar(1, "APPS", mods_flash(), MAP_MODULES_END - MAP_MODULES);
		bar(2, "CORE", MAP_SYSTEM - MAP_CORE, MAP_SYSTEM - MAP_CORE);
		bar(3, "FREE", MAP_MODULES_END - MAP_MODULES - mods_flash() + MAP_SYSTEM_END - (sys->magic == SYS_MAGIC ? sys->end : MAP_SYSTEM),
		    MAP_MODULES_END - MAP_SYSTEM);
		if (gAppsFlashOk)
			bar(4, "EXTERNAL", (SHELF_SECTORS - SHELF_Free()) * MAP_SECTOR, SHELF_SECTORS * MAP_SECTOR);
		else
			UI_PrintPadded("EXT FLASH MISSING", 2, 98, COLOR_WARN, COLOR_BG, 21);
	}
}

static void enter(void)
{
	s_page = s_sel = 0;
	s_ms = 0;
}

static void leave(void) {}


static AppsResult_t key(KEY_Code_t k)
{
	ModRow_t m;

	if (k == KEY_ACT_EXIT)
		return APPS_EXIT;
	if (k == KEY_EQUALS || k == KEY_STAR || k == KEY_HASH) {
		s_page = (uint8_t)((s_page + 1u) % 4u);
		draw(true);
	} else if (s_page == 3 && k == KEY_ACT_MENU && MODULES_Row(s_sel, &m)) {
		TASKS_Go(m.def);
		return APPS_EXIT;
	} else if (k == KEY_ACT_UP || k == KEY_ACT_DOWN) {
		if (s_page == 3) {
			int n = mods_count();
			if (n)
				s_sel = (uint8_t)((s_sel + n + (k == KEY_ACT_UP ? -1 : 1)) % n);
			draw(false);
		} else {
			s_page = (uint8_t)((s_page + (k == KEY_ACT_UP ? 3u : 1u)) % 4u);
			draw(true);
		}
	}
	return APPS_STAY;
}

static AppsResult_t tick(bool full)
{
	if ((s_ms = (uint16_t)(s_ms + APP_TICK_MS)) >= 500u || full) {
		s_ms = 0;
		draw(full);
	}
	return APPS_STAY;
}

const AppDef_t APP_TASKS = { "TASK MANAGER", enter, key, tick, leave, false, false,
	"UP/DN   PAGE, OR PICK\n        AN APP\n=       NEXT PAGE\nMENU    OPEN THE APP\nEXIT    LEAVE", 0 };
