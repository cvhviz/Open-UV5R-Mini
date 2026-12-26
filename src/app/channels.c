/* Open-UV5R-Mini: CHANNELS (ENABLE_APP_CHANS): the memory channels in a list, for the selected side, in ZONES' look and with its
 * list (app/zonekit.h). Until 2026-12-24 an app of the apps repo (chbook.c, after F4HWN's ChannelBook), of which a radio's old
 * copy gives way to this one by its name (module/loader.c MODULES_Moved).
 *
 * The list: "[A] [012] CITY RPTR", the frequency when a channel has no name, [A] on the one the side is on. Under it the chosen
 * one's frequency and, as the main screen says them, the mode when it is not wide FM, the power and the tone. UP/DOWN move,
 * 0-9 jump (three digits, or fewer and a moment), V/M goes through the zones (ALL, then each with a filled channel), MENU puts
 * the side on the channel and leaves, and in a zone's list the side into that zone too, as ZONES does. A side on VFO goes to channels with it. EXIT leaves with nothing changed.
 * Actions (*): RENAME (no name: the frequency is shown), IN THE SCAN, ITS ZONES, DELETE, which asks first, and UNDO of the last
 * change to a channel, while the app is open; undo again puts the change back. A zone is undone by taking the channel out of it. */
#include "app/zonekit.h"
#include "radio/tones.h"

enum { C_READ = 0, C_LIST, C_ACT, C_NAME, C_DEL, C_ZONES };
enum { A_NAME, A_SCAN, A_ZONES, A_DELETE, A_UNDO };

typedef struct {
	bool      on, filled;
	uint16_t  n;
	Channel_t ch;
	uint8_t   rec[CHANNEL_SIZE];           /* as it is in the flash: Channel_t does not have every byte */
} Was_t;

static const MemoryFeature_t *s_m;
static uint8_t  s_phase, s_filter;         /* the zone listed (1-based), 0 all channels */
static uint8_t  s_act, s_acts, s_actv[5];
static uint8_t  s_zsel, s_ztop;
static uint32_t s_typed_at;
static Was_t    s_was;                     /* the channel before the last change */

/* ------------------------------------------------------------------------------------------ the list */
static bool empty(void) { return next_ch(-1, +1) < 0; }

/* The list again, as the channels and the zones are now, on channel n if it is in it */
static void relist(int n)
{
	if (!s_filter || !map_zone(s_filter)) {
		s_filter = 0;
		if (!map_zone(0))
			memset(s_map, 0, sizeof s_map);
	}
	if (n >= 0 && !map_on((unsigned)n))      /* gone: the next one */
		n = next_ch(n, +1);
	list_at(n);
}

static void next_filter(void)
{
	if (s_state != T_OK) {
		note(s_state == T_BAD ? "BANK TABLE IS BAD" : "NO BANKS YET", COLOR_WARN);
		return;
	}
	for (unsigned k = 1; k <= s_n; k++) {
		unsigned z = (s_filter + k) % (s_n + 1u);

		if (map_zone(z)) {
			s_filter = (uint8_t)z;
			list_at(map_on((unsigned)s_csel) ? s_csel : APP_Channel());   /* where it was, else the side's, else the first */
			return;
		}
	}
	note("THE BANKS ARE EMPTY", COLOR_WARN);
}

/* "NFM", "AM", "WFM", "USB" as the main screen; "" for wide FM */
static const char *mode_word(const Channel_t *c)
{
	unsigned mod = c->has_ext ? c->mod : MOD_AUTO;

	if (c->rx >= 8750000u && c->rx <= 10800000u && !c->no_wfm)
		return "WFM";
	if (mod == MOD_USB)
		return "USB";
	if (mod == MOD_AM || (mod == MOD_AUTO && c->rx >= 10800000u && c->rx < 13600000u))
		return "AM";
	return c->narrow ? "NFM" : "";
}

static char *word(char *o, const char *start, const char *w, unsigned gap)
{
	while (*w && o != start && gap--)
		*o++ = ' ';
	return Put(o, w);
}

/* how wide ISLAND's small letters are (its size S), at most; one more each in the size of the frequency */
static unsigned wide(const char *s, unsigned more)
{
	unsigned w = 0;

	for (; *s; s++)
		w += more + (*s == ' ' ? 2u : *s == '.' || *s == 'I' ? 3u : *s == '1' ? 4u : *s == 'M' || *s == 'N' ? 8u : *s == 'W' ? 10u
		             : *s == 'F' || (*s >= '0' && *s <= '9' && *s != '4') ? 6u : 7u);
	return w;
}

/* what is said of a channel, as much of it as has room beside its frequency: "NFM HIGH 100.0", "NFM H 100.0", "NFM 100.0" */
static void about(char *b, const char *freq, const Channel_t *c)
{
	const char *mode = mode_word(c), *power = !c->tx || mode[0] == 'W' ? "NO TX" : c->low_power ? "LOW" : "HIGH";
	uint16_t    t = c->tx_tone ? c->tx_tone : c->rx_tone;
	char        tone[8], letter[2] = { power[0], 0 };

	tone[0] = 0;
	if (TONE_Kind(t) != TONE_NONE)
		TONE_Format(tone, t);
	for (unsigned k = 0; k < 6u; k++) {      /* the words two spaces apart, or one */
		if (k / 2u == 1u && power[0] == 'N')  /* a letter for HIGH and LOW only */
			continue;
		word(word(word(b, b, mode, 0), b, k < 2u ? power : k < 4u ? letter : "", 2u - k % 2u), b, tone, 2u - k % 2u);
		if (wide(b, 0) + wide(freq, 1u) + 6u <= 122u)
			return;
	}
}

static void draw_list(bool full)
{
	char title[16];

	if (s_cdig)
		Put(title, "CHANNELS");              /* the digits are beside it */
	else if (s_filter)
		name_of(s_filter, title);
	else
		side_title(title, "CHANNEL");
	draw_chans(title, s_filter && (s_skips >> (s_filter - 1u) & 1u), APP_Channel(), about, 0, full);
}

static void draw_state(void)
{
	char title[16];

	side_title(title, "CHANNEL");
	if (!gAppsFlashOk)
		message(title, "NO FLASH", COLOR_TX, "", "", "");
	else if (s_phase == C_READ)
		message(title, "READING CHANNELS", COLOR_ACCENT, "", "", "");
	else
		message(title, "NO CHANNELS", COLOR_ACCENT, s_note ? s_note : "", "", "");
}

/* MENU: the side goes to the channel, from VFO too: who picks one wants to be on it. (ZONES only says that the side is on VFO: a
 * zone says nothing of a frequency.) The zone is set after that: the system takes one on channels only */
static AppsResult_t pick(void)
{
	if (!APP_ChannelMode())
		APP_SetChannelMode(true);
	if (s_filter && !s_z->set(s_filter)) {
		note("BANK NOT TAKEN", COLOR_WARN);
		return APPS_STAY;
	}
	gAppsChannel = s_csel;
	return APPS_CHANNEL;
}

static void go_typed(void)
{
	int n = s_cnum - 1;
	static char b[20];

	s_cdig = 0;
	s_changed = s_clear = true;
	if (map_on((unsigned)n)) {
		s_csel = n;
		follow_ch();
		return;
	}
	if (n < 0 || n >= (int)SLOTS)
		note("CHANNELS 1 TO 999", COLOR_WARN);
	else {
		Put(PutInt(Put(b, "CH "), s_cnum), s_filter && (s_liveset[n >> 3] >> (n & 7) & 1u) ? " NOT IN BANK" : " IS EMPTY");
		note(b, COLOR_WARN);
	}
}

/* ------------------------------------------------------------------------------------------ changes */
static void keep(Was_t *w, unsigned n)
{
	w->on = true;
	w->n = (uint16_t)n;
	w->filled = CHANNEL_Load(w->n, &w->ch);
	EXTFLASH_Read(n * CHANNEL_SIZE, w->rec, CHANNEL_SIZE);
}

/* Channel n as c, or empty (c 0): written by the system, which refuses while transmitting or programmed */
static bool put(unsigned n, const Channel_t *c)
{
	bool ok = c ? s_m->save((uint16_t)n, c) : s_m->remove((uint16_t)n);

	if (ok) {
		if (c)
			s_liveset[n >> 3] |= (uint8_t)(1u << (n & 7u));
		else
			s_liveset[n >> 3] &= (uint8_t)~(1u << (n & 7u));
		recount();
	}
	note(ok ? "SAVED" : "SAVE FAILED", ok ? COLOR_RX : COLOR_TX);
	return ok;
}

static bool change(unsigned n, const Channel_t *c)
{
	Was_t w;

	keep(&w, n);
	if (!put(n, c))
		return false;
	s_was = w;
	return true;
}

static void undo(void)
{
	Was_t now;

	keep(&now, s_was.n);
	if (put(s_was.n, s_was.filled ? &s_was.ch : 0)) {
		if (s_was.filled)                    /* and the bytes that are not in Channel_t */
			(void)STORE_Put(s_was.n * CHANNEL_SIZE, s_was.rec);
		s_was = now;
	}
	s_phase = C_LIST;
	relist(s_was.n);
}

static void save_name(void)
{
	Channel_t c;
	unsigned len = slen(s_name);

	while (len && s_name[len - 1u] == ' ')
		s_name[--len] = 0;
	s_phase = C_LIST;
	s_clear = true;
	if (!CHANNEL_Load((uint16_t)s_csel, &c))
		return;
	memset(c.name, 0, sizeof c.name);
	memcpy(c.name, s_name, len);
	change((unsigned)s_csel, &c);
	relist(s_csel);
}

/* The chosen channel into zone z (1-based) or out of it */
static void zone_put(unsigned z)
{
	bool ok;

	if (!begin()) {
		note("NO ROOM TO WORK", COLOR_TX);
		return;
	}
	s_sec[MAPS + 128u * (z - 1u) + ((unsigned)s_csel >> 3)] ^= (uint8_t)(1u << (s_csel & 7));
	ok = s_z->write(s_sec);
	s_state = (uint8_t)check_table();
	if (s_state != T_OK)
		s_n = 0;
	recount();
	note(ok ? "SAVED" : "SAVE FAILED", ok ? COLOR_RX : COLOR_TX);
}

/* ------------------------------------------------------------------------------------------ the actions */
static void list_acts(void)
{
	s_acts = 0;
	if (s_m && !empty()) {
		s_actv[s_acts++] = A_NAME;
		s_actv[s_acts++] = A_SCAN;
		if (s_state == T_OK && s_zw)
			s_actv[s_acts++] = A_ZONES;
		s_actv[s_acts++] = A_DELETE;
	}
	if (s_was.on)
		s_actv[s_acts++] = A_UNDO;
}

static void open_act(void)
{
	list_acts();
	if (!s_acts)
		return;
	s_act = 0;
	s_phase = C_ACT;
	s_note = 0;
	s_changed = s_clear = true;
}

/* "CHANNEL 012": not its name, which a list's title would put in small letters */
static char *title_of(char *b, const char *what)
{
	unsigned n = (unsigned)s_csel + 1u;

	b = Put(b, what);
	*b++ = (char)('0' + n / 100u);
	*b++ = (char)('0' + n / 10u % 10u);
	*b++ = (char)('0' + n % 10u);
	*b = 0;
	return b;
}

/* "012 CITY RPTR", or without the name "012 146.520" */
static void number_name(char *b)
{
	Channel_t c;

	b = Put(title_of(b, ""), " ");
	if (!CHANNEL_Load((uint16_t)s_csel, &c))
		return;
	if (c.name[0])
		Put(b, c.name);
	else
		mhz(b, c.rx);
}

static void draw_act(bool full)
{
	static const char *const NAME[] = { "Rename it", "In the scan", "Its banks", "Delete it", "Undo last change" };
	UiMenu_t  m;
	Channel_t c;
	char      t[20], in[8];
	unsigned  k = 0;

	memset(&m, 0, sizeof m);
	memset(&c, 0, sizeof c);
	(void)CHANNEL_Load((uint16_t)s_csel, &c);
	title_of(t, "CHANNEL ");
	m.title = empty() ? "CHANNELS" : t;
	m.count = s_acts;
	m.sel = s_act;
	for (unsigned z = 0; z < s_n; z++) {
		uint8_t b[125];

		members(z, b);
		k += b[s_csel >> 3] >> (s_csel & 7) & 1u;
	}
	Put(PutInt(Put(in, "IN "), (int)k), "");
	for (unsigned r = 0; r < s_acts; r++) {
		m.name[r] = NAME[s_actv[r]];
		m.right[r] = s_actv[r] == A_SCAN ? (c.scan ? "ON" : "OFF") : s_actv[r] == A_ZONES ? in : 0;
	}
	list_draw(&m, "MENU pick|EXIT back", full);
}

static void draw_zones(bool full)
{
	UiMenu_t m;
	char     t[20], name[ROWS][24];

	memset(&m, 0, sizeof m);
	title_of(t, "CHANNEL ");
	m.title = t;
	m.count = s_n;
	m.sel = s_zsel;
	m.top = s_ztop;
	for (unsigned r = 0; r < ROWS && s_ztop + r < s_n; r++) {
		uint8_t b[125];

		name_of(s_ztop + r + 1u, num_badge(name[r], s_ztop + r + 1u, 2));
		members(s_ztop + r, b);
		m.name[r] = name[r];
		m.right[r] = b[s_csel >> 3] >> (s_csel & 7) & 1u ? "IN" : "OUT";
	}
	list_draw(&m, "MENU in/out|EXIT back", full);
}

static void draw_del(bool full)
{
	char b[24];

	if (!full)
		return;
	Clear("DELETE CHANNEL", "");
	number_name(b);
	panel_msg(b, COLOR_WARN, "THE CHANNEL AND", "WHAT IT HOLDS GO", "FROM THE RADIO.");
	keys_line("MENU DELETE|EXIT KEEP");
}

static void do_act(void)
{
	Channel_t c;

	s_changed = s_clear = true;
	switch (s_actv[s_act]) {
	case A_NAME:
		if (!CHANNEL_Load((uint16_t)s_csel, &c))
			return;
		memcpy(s_name, c.name, sizeof s_name);
		TEXT_Start(&s_te, s_name, 12, TEXT_NAME);
		s_phase = C_NAME;
		return;
	case A_SCAN:
		if (!CHANNEL_Load((uint16_t)s_csel, &c))
			return;
		c.scan = !c.scan;
		change((unsigned)s_csel, &c);
		list_acts();                           /* UNDO is there now */
		return;
	case A_ZONES:
		s_zsel = s_ztop = 0;
		s_phase = C_ZONES;
		return;
	case A_DELETE:
		s_phase = C_DEL;
		return;
	default:
		undo();
	}
}

/* ------------------------------------------------------------------------------------------ the app */
static void enter(void)
{
	zone_feature();
	s_m = (const MemoryFeature_t *)SYS_Feature(SYS_FEATURE_MEMORY, 1u);
	if (s_m && s_m->size < 12u)
		s_m = 0;
	s_state = T_NONE;
	s_n = 0;
	s_note = 0;
	s_phase = C_READ;
	s_filter = 0;
	s_slot = 0;
	s_cdig = 0;
	s_was.on = false;
	s_changed = s_clear = true;
	s_side = APP_Side();
	memset(s_liveset, 0, sizeof s_liveset);
	memset(s_map, 0, sizeof s_map);
	if (s_z && gAppsFlashOk)
		s_state = (uint8_t)check_table();
	if (s_state != T_OK)
		s_n = 0;
}

static void leave(void)
{
	if (s_phase == C_NAME)
		TEXT_End();
}

static AppsResult_t key(KEY_Code_t k)
{
	int  d = KEY_Digit(k);
	bool up = k == KEY_ACT_UP, down = k == KEY_ACT_DOWN;

	s_changed = true;
	if (s_phase == C_NAME) {                   /* the typing service has every key, EXIT too */
		TextResult_t t = TEXT_Key(&s_te, k, gAppsUptimeMs);

		if (t == TEXT_DONE)
			save_name();
		else if (t == TEXT_CANCEL) {
			s_phase = C_LIST;
			s_clear = true;
		}
		return APPS_STAY;
	}
	if (s_note && k != KEY_ACT_EXIT)
		s_note = 0;
	if (k == KEY_ACT_EXIT) {
		if (s_phase == C_ACT || s_phase == C_DEL || s_phase == C_ZONES) {
			bool again = s_phase == C_ZONES;   /* back to the actions; the others to the list */

			s_phase = again ? C_ACT : C_LIST;
			s_clear = true;
			if (!again)
				relist(s_csel);
			return APPS_STAY;
		}
		if (s_cdig) {
			s_cdig = 0;
			s_clear = true;
			return APPS_STAY;
		}
		return APPS_EXIT;
	}
	if (!gAppsFlashOk || s_phase == C_READ)
		return APPS_STAY;
	switch (s_phase) {
	case C_ACT:
		if (k == KEY_ACT_MENU)
			do_act();
		else if (up || down)
			s_act = (uint8_t)((s_act + s_acts + (up ? -1 : 1)) % s_acts);
		return APPS_STAY;
	case C_DEL:
		if (k == KEY_ACT_MENU) {
			s_phase = C_LIST;
			change((unsigned)s_csel, 0);
			relist(s_csel);
		}
		return APPS_STAY;
	case C_ZONES:
		if (k == KEY_ACT_MENU)
			zone_put(s_zsel + 1u);
		else if ((up || down) && s_n) {
			s_zsel = (uint8_t)((s_zsel + s_n + (up ? -1 : 1)) % s_n);
			if (s_zsel < s_ztop)
				s_ztop = s_zsel;
			if (s_zsel >= s_ztop + ROWS)
				s_ztop = (uint8_t)(s_zsel - ROWS + 1);
		}
		if (!s_n) {                            /* the table did not come back as it was */
			s_phase = C_LIST;
			s_clear = true;
		}
		return APPS_STAY;
	default:
		break;
	}
	if (k == KEY_STAR) {
		open_act();
		return APPS_STAY;
	}
	if (empty())
		return APPS_STAY;
	if (d >= 0) {
		s_clear = !s_cdig;                     /* the title gives way to the digits */
		s_cnum = s_cdig ? s_cnum * 10 + d : d;
		s_typed_at = gAppsUptimeMs;
		if (++s_cdig == 3)
			go_typed();
		return APPS_STAY;
	}
	if (s_cdig && (k == KEY_ACT_MENU || up || down || k == KEY_ACT_VM)) {
		go_typed();                            /* what was typed counts first */
		return APPS_STAY;
	}
	if (k == KEY_ACT_MENU)
		return pick();
	if (k == KEY_ACT_VM)
		next_filter();
	else if (up || down) {
		int n = next_ch(s_csel, up ? -1 : +1);

		if (n >= 0) {
			s_csel = n;
			follow_ch();
		}
	}
	return APPS_STAY;
}

static AppsResult_t tick(bool full)
{
	full = full || s_clear;
	if (s_phase == C_READ && gAppsFlashOk) {
		if (!read_live()) {
			if (full)
				draw_state();
			s_clear = false;
			return APPS_STAY;
		}
		recount();
		s_phase = C_LIST;
		relist(APP_Channel());
		full = true;
	}
	if (s_cdig && gAppsUptimeMs - s_typed_at > 1500u) {
		go_typed();
		full = true;
	}
	if (s_note && gAppsUptimeMs - s_note_at > 2500u) {
		s_note = 0;
		s_changed = true;
	}
	if (full || s_changed) {
		switch (s_phase) {
		case C_ACT:   draw_act(full); break;
		case C_NAME:  draw_name("RENAME CHANNEL", full); break;
		case C_DEL:   draw_del(full); break;
		case C_ZONES: draw_zones(full); break;
		default:
			if (gAppsFlashOk && s_phase == C_LIST && !empty())
				draw_list(full);
			else
				draw_state();
		}
		s_clear = s_changed = false;
	}
	return APPS_STAY;
}

const AppDef_t APP_CHANS = { "CHANNELS", enter, key, tick, leave, false, false,
	"UP/DN   MOVE\n0-9     GO TO\nV/M     BANKS, ALL\nMENU    USE IT\n*       NAME, SCAN,\n        BANKS, DELETE,\n        UNDO\nEXIT    LEAVE", 0 };
