/* Open-UV5R-Mini: ZONES (ENABLE_APP_ZONES; an app of the external flash until 2.6): the selected side's zone, from
 * the MMZ1 table Codeplug Studio writes at external 0xC000, and the table
 * itself: zones added, renamed and deleted.
 *
 * The system keeps each side's zone (SYS_FEATURE_ZONE, get and set). This app reads the table itself, with the
 * same rules as the system's ZONES_Check, lists every zone (one with no filled channel in gray), and sets the
 * selected side only. The title names that side. No key changes side. The table is written through the system
 * (revision 2's write), which checks it, fills in the CRC and writes the header last; on an older system the app
 * only reads.
 *
 * Screen 1: ALL (every channel), then each zone ("03 HILLS 12", the number in a badge), nine rows. UP/DOWN move and MENU uses the zone;
 * 0-9 use that one at once (0 ALL; 1 and 2 wait 1.5 s for a second digit where there are 10 or 20). Either leaves for the main
 * screen, on the zone's channel (app/zone.h use). V/M held on the main screen opens the app. Here V/M opens screen 2, * the zone's actions, EXIT leaves with nothing changed. The
 * bottom line is the keys as badges, or a notice while there is one. 2.4: the system's look, as THEME.
 * Screen 2: that zone's filled channels ("012 CITY RPTR", or the frequency when the channel has no name). MENU sets
 * the zone and leaves on that channel. EXIT goes back to the list.
 * Actions (*): ADD A ZONE (named on the keypad, up to 12 characters), RENAME and DELETE the selected zone, SKIP IN SCAN (a scan of
 * all channels leaves out what is only in zones marked so: SKIP on its row), and
 * UNDO LAST CHANGE (the table before the last write is kept while the app is open; undo again puts the change back).
 * DELETE asks first. It takes the zone out of the table, the later zones move up one, and no channel is touched.
 * A side that is on VFO goes to channels with it. */
#include "app/zonekit.h"

enum { P_READ = 0, P_LIST, P_CHANS, P_ACT, P_NAME, P_DEL };
enum { A_ADD, A_RENAME, A_SKIP, A_DELETE, A_UNDO };

static uint8_t  s_phase;
static uint8_t  s_row[MAXZ + 1];
static uint8_t  s_rows, s_sel, s_top;
static uint8_t  s_typed;
static uint32_t s_typed_at;
static bool     s_undo;                     /* scratch's second 4 KB: the table before the last write */
static uint8_t  s_act, s_acts, s_actv[5];   /* the actions: the one chosen, how many, which */
static uint8_t  s_actz;                     /* the zone they are for (1-based), 0 for none */
static uint8_t  s_edit;                     /* typing: 0 a new zone, else the zone renamed */
static uint8_t  s_czone;                    /* screen 2: whose channels */

static void build_rows(void)                /* every zone, the empty ones too: a zone just added is one */
{
	s_rows = 1;
	s_row[0] = 0;
	for (unsigned i = 0; i < s_n; i++)
		s_row[s_rows++] = (uint8_t)(i + 1);
}

static int find_row(unsigned zone)
{
	for (unsigned r = 0; r < s_rows; r++)
		if (s_row[r] == zone)
			return (int)r;
	return -1;
}

static void follow(void)
{
	if (s_sel < s_top)
		s_top = s_sel;
	if (s_sel >= s_top + ROWS)
		s_top = (uint8_t)(s_sel - ROWS + 1);
}

static void go_to(unsigned zone)
{
	int r = find_row(zone);

	if (r >= 0) {
		s_sel = (uint8_t)r;
		follow();
	}
}

/* "[A] [03] HILLS   12": the side's own zone with the side's badge, the number in a badge, the filled count at the
 * right, after SKIP when a scan of all channels leaves the zone out; a zone with no filled channel in gray */
static void draw_list(bool full)
{
	UiMenu_t m;
	char title[16], name[ROWS][24], cnt[ROWS][12];
	unsigned cur = s_z->get(side_i());

	memset(&m, 0, sizeof m);
	side_title(title, "BANK");
	m.title = title;
	m.count = s_rows;
	m.sel = s_sel;
	m.top = s_top;
	if (s_typed) {
		Put(PutInt(m.corner, s_typed), "_");
		m.corner_warn = true;
	}
	for (unsigned r = 0; r < ROWS && s_top + r < s_rows; r++) {
		unsigned z = s_row[s_top + r];
		char *o = name[r];

		if (z == cur) {
			*o++ = MENU_BADGE;
			*o++ = s_side;
			*o++ = ' ';
		}
		name_of(z, num_badge(o, z, 2));
		cnt[r][0] = 0;
		if (z)
			PutInt(Put(cnt[r], s_skips >> (z - 1u) & 1u ? "SKIP  " : ""), s_live[z - 1]);
		m.name[r] = name[r];
		m.right[r] = cnt[r];
		m.hidden[r] = z && !s_live[z - 1];
	}
	list_draw(&m, s_zw ? "MENU|V/M ch|* edit" : "MENU use|V/M channels", full);
}

static void say(const char *tag, uint16_t c, const char *b, const char *d, const char *e)
{
	char title[16];

	side_title(title, "BANK");
	message(s_z ? title : "BANKS", tag, c, b, d, e);
}

static void draw_state(void)
{
	if (!s_z)
		say("NO BANK SUPPORT", COLOR_WARN, "IN THIS SYSTEM", "", "");
	else if (!gAppsFlashOk)
		say("NO FLASH", COLOR_TX, "", "", "");
	else if (s_state == T_BAD)
		say("BANK TABLE IS BAD", COLOR_TX, "WRITE IT AGAIN", "WITH THE CPS OR", "CODEPLUG STUDIO");
	else if (s_state == T_REFUSED)
		say("NOT TAKEN", COLOR_WARN, "THE RADIO HAS NOT", "TAKEN THIS TABLE.", "RESTART IT");
	else if (s_phase == P_READ)
		say("READING CHANNELS", COLOR_ACCENT, "", "", "");
	else if (s_zw)
		say("NO BANKS YET", COLOR_ACCENT, "* ADDS ONE", "", "");
	else
		say("NO BANKS", COLOR_SOFT, "WRITE BANKS WITH THE", "CPS OR CODEPLUG", "STUDIO");
}

/* ------------------------------------------------------------------------------------------ a zone's channels */
static bool open_chans(unsigned zone)
{
	if (!zone || !map_zone(zone))
		return false;
	s_czone = (uint8_t)zone;
	s_phase = P_CHANS;
	list_at(APP_Channel());
	return true;
}

/* MENU, or a zone's number: out to the main screen in that zone, a side on VFO too. use refuses: the radio has not taken the table. */
static AppsResult_t pick(unsigned zone, int channel)
{
	if (zone && !s_live[zone - 1u]) {          /* the system takes only a zone with a filled channel */
		note("THE BANK IS EMPTY", COLOR_WARN);
		return APPS_STAY;
	}
	if (s_z->use(zone)) {
		s_state = T_REFUSED;
		s_phase = P_LIST;
		s_clear = true;
		return APPS_STAY;
	}
	if (channel >= 0) {
		gAppsChannel = channel;
		return APPS_CHANNEL;
	}
	return APPS_EXIT;
}

/* the number typed */
static AppsResult_t number(unsigned zone)
{
	s_typed = 0;
	s_changed = true;
	if (find_row(zone) < 0) {
		note("NO SUCH BANK", COLOR_WARN);
		return APPS_STAY;
	}
	go_to(zone);
	return pick(zone, -1);
}

/* ------------------------------------------------------------------------------------------ writing */
/* The table read again after a write, with zone sel (1-based, 0 ALL) selected. */
static void reload(unsigned sel)
{
	s_state = (uint8_t)check_table();
	if (s_state != T_OK)
		s_n = 0;
	recount();
	build_rows();
	s_sel = s_top = 0;
	go_to(sel);
	s_phase = P_LIST;
	s_changed = s_clear = true;
}

/* s_sec written; undoable: what was there before is a table to go back to. */
static bool commit(unsigned sel, bool undoable)
{
	bool ok = s_z->write(s_sec);

	if (ok)
		s_undo = undoable;
	reload(sel);
	note(ok ? "SAVED" : "SAVE FAILED", ok ? COLOR_RX : COLOR_TX);
	return ok;
}

static void put_name(unsigned i, const char *name)
{
	uint8_t *p = s_sec + NAMES + 16u * i;

	memset(p, 0, 12);                          /* not its skip mark */
	for (unsigned k = 0; k < 12u && name[k]; k++)
		p[k] = (uint8_t)name[k];
}

static void save_name(void)
{
	unsigned len = 0, i;
	bool undoable = s_state == T_OK || s_state == T_NO;

	while (len < 12u && s_name[len])
		len++;
	while (len && s_name[len - 1u] == ' ')
		s_name[--len] = 0;
	if (!len) {
		s_phase = P_LIST;
		s_clear = true;
		note("NO NAME: NOT SAVED", COLOR_WARN);
		return;
	}
	if (!begin()) {
		s_phase = P_LIST;
		s_clear = true;
		note("NO ROOM TO WORK", COLOR_TX);
		return;
	}
	if (s_edit) {
		put_name(s_edit - 1u, s_name);
		commit(s_edit, undoable);
		return;
	}
	i = s_n;
	memset(s_sec + NAMES + 16u * i, 0, 16);
	put_name(i, s_name);
	memset(s_sec + MAPS + 128u * i, 0, 128);
	s_sec[5] = (uint8_t)(i + 1u);
	commit(i + 1u, undoable);
}

/* Zone z (1-based) out of the table: the later ones move up one. Its channels stay as they are. The selected side
 * follows: in z it is in all channels after, in a later zone it moves with it. */
static void delete_zone(unsigned z)
{
	unsigned i = z - 1u, n = s_n, cur = s_z->get(side_i());

	if (!z || z > n || !begin()) {
		s_phase = P_LIST;
		s_clear = true;
		note("NOT DELETED", COLOR_TX);
		return;
	}
	for (unsigned k = i; k + 1u < n; k++) {
		memcpy(s_sec + NAMES + 16u * k, s_sec + NAMES + 16u * (k + 1u), 16);
		memcpy(s_sec + MAPS + 128u * k, s_sec + MAPS + 128u * (k + 1u), 128);
	}
	memset(s_sec + NAMES + 16u * (n - 1u), 0, 16);
	memset(s_sec + MAPS + 128u * (n - 1u), 0, 128);
	s_sec[5] = (uint8_t)(n - 1u);
	if (!commit(z < n ? z : z - 1u, true))
		return;
	if (cur == z)
		s_z->set(0);
	else if (cur > z)
		s_z->set(cur - 1u);
}

static void undo(void)
{
	uint32_t len = 0;

	s_sec = SCRATCH_Get(&len);
	if (!s_undo || !s_sec || len < 8192u)
		return;
	memcpy(s_sec, s_sec + 4096, 4096u);
	EXTFLASH_Read(0xC000u, s_sec + 4096, 4096u);   /* and what is there now: undo again puts it back */
	commit(s_row[s_sel], s_state == T_OK || s_state == T_NO);
}

/* ------------------------------------------------------------------------------------------ the actions */
static void open_act(void)
{
	unsigned z = s_state == T_OK && s_sel < s_rows ? s_row[s_sel] : 0u;

	if (!s_zw) {
		note("UPDATE THE SYSTEM", COLOR_WARN);
		return;
	}
	if (s_state != T_OK && s_state != T_NO && s_state != T_NONE)
		return;
	s_acts = 0;
	s_actv[s_acts++] = A_ADD;
	if (z) {
		s_actv[s_acts++] = A_RENAME;
		s_actv[s_acts++] = A_SKIP;
		s_actv[s_acts++] = A_DELETE;
	}
	if (s_undo)
		s_actv[s_acts++] = A_UNDO;
	s_actz = (uint8_t)z;
	s_act = 0;
	s_phase = P_ACT;
	s_note = 0;
	s_changed = s_clear = true;
}

static void draw_act(bool full)
{
	UiMenu_t m;
	char t[16];

	memset(&m, 0, sizeof m);
	if (s_actz)
		name_of(s_actz, t);
	m.title = s_actz ? t : "BANKS";
	m.count = s_acts;
	m.sel = s_act;
	for (unsigned r = 0; r < s_acts; r++) {
		static const char *const NAME[] = { "Add a bank", "Rename it", "Skip in scan", "Delete it", "Undo last change" };

		m.name[r] = NAME[s_actv[r]];
		if (s_actv[r] == A_SKIP)
			m.right[r] = s_skips >> (s_actz - 1u) & 1u ? "ON" : "OFF";
	}
	list_draw(&m, s_actv[s_act] == A_DELETE ? "Its channels stay" : "MENU pick|EXIT back", full);
}

static void draw_del(bool full)
{
	char b[24], *p = b;

	if (!full)
		return;
	Clear("DELETE BANK", "");
	*p++ = (char)('0' + s_actz / 10);
	*p++ = (char)('0' + s_actz % 10);
	*p++ = ' ';
	name_of(s_actz, p);
	panel_msg(b, COLOR_WARN, "THE BANK GOES. ITS", "CHANNELS STAY IN THE", "RADIO AS THEY ARE.");
	keys_line("MENU DELETE|EXIT KEEP");
}

static void do_act(void)
{
	switch (s_actv[s_act]) {
	case A_ADD:
		if (s_n >= MAXZ) {
			s_phase = P_LIST;
			s_clear = true;
			note("24 BANKS: NO ROOM", COLOR_WARN);
			return;
		}
		s_edit = 0;
		s_name[0] = 0;
		break;
	case A_RENAME:
		s_edit = s_actz;
		name_of(s_actz, s_name);
		break;
	case A_SKIP:
		if (begin()) {
			s_sec[NAMES + 16u * (s_actz - 1u) + SKIP_AT] ^= 1u;
			commit(s_actz, true);
		} else {
			s_phase = P_LIST;
			s_clear = true;
			note("NO ROOM TO WORK", COLOR_TX);
		}
		return;
	case A_DELETE:
		s_phase = P_DEL;
		s_changed = s_clear = true;
		return;
	default:
		undo();
		return;
	}
	TEXT_Start(&s_te, s_name, 12, TEXT_NAME);
	s_phase = P_NAME;
	s_changed = s_clear = true;
}

/* ------------------------------------------------------------------------------------------ the app */
static void enter(void)
{
	zone_feature();
	s_n = 0;
	s_undo = false;
	s_note = 0;
	s_phase = P_READ;
	s_slot = 0;
	s_typed = 0;
	s_cdig = 0;
	s_sel = s_top = 0;
	s_rows = 0;
	s_changed = s_clear = true;
	s_side = APP_Side();
	memset(s_liveset, 0, sizeof s_liveset);
	if (!s_z || !gAppsFlashOk)
		return;
	s_state = (uint8_t)check_table();
	if (s_state != T_OK && !(s_zw && (s_state == T_NO || s_state == T_NONE)))
		s_phase = P_LIST;
}

static void leave(void)
{
	if (s_phase == P_NAME)
		TEXT_End();
}

static void ready(void)
{
	int r;

	build_rows();
	r = find_row(s_z->get(side_i()));
	s_sel = (uint8_t)(r < 0 ? 0 : r);
	follow();
	s_phase = P_LIST;
	s_changed = s_clear = true;
}

static AppsResult_t key(KEY_Code_t k)
{
	int d = KEY_Digit(k);
	unsigned typed = s_typed;

	if (s_phase == P_NAME) {                   /* the typing service has every key, EXIT too */
		TextResult_t t = TEXT_Key(&s_te, k, gAppsUptimeMs);

		if (t == TEXT_DONE)
			save_name();
		else if (t == TEXT_CANCEL) {
			s_phase = P_LIST;
			s_clear = true;
		}
		s_changed = true;
		return APPS_STAY;
	}
	if (d < 0)
		s_typed = 0;                           /* another key: the number is not waited for */
	if (s_note && k != KEY_ACT_EXIT) {
		s_note = 0;
		s_changed = true;
	}
	if (s_phase == P_ACT || s_phase == P_DEL) {
		if (k == KEY_ACT_EXIT) {
			s_phase = P_LIST;
			s_clear = true;
		} else if (s_phase == P_DEL && k == KEY_ACT_MENU)
			delete_zone(s_actz);
		else if (s_phase == P_ACT && k == KEY_ACT_MENU)
			do_act();
		else if (s_phase == P_ACT && (k == KEY_ACT_UP || k == KEY_ACT_DOWN))
			s_act = (uint8_t)((s_act + s_acts + (k == KEY_ACT_UP ? -1 : 1)) % s_acts);
		s_changed = true;
		return APPS_STAY;
	}
	if (k == KEY_STAR && s_phase != P_READ && s_phase != P_CHANS && s_z && gAppsFlashOk) {
		open_act();
		return APPS_STAY;
	}
	if (k == KEY_ACT_EXIT) {
		if (s_phase == P_CHANS && s_state == T_OK) {
			s_phase = P_LIST;
			s_cdig = 0;
			s_changed = s_clear = true;
			return APPS_STAY;
		}
		return APPS_EXIT;
	}
	if (!s_z || !gAppsFlashOk || s_state != T_OK)
		return APPS_STAY;
	if (s_phase == P_READ) {                   /* V/M held and a number right after it: the number counts, so the rest is read now */
		while (!read_live())
			;
		recount();
		ready();
	}
	if (s_phase == P_CHANS) {
		if (d >= 0) {
			s_cnum = s_cdig ? s_cnum * 10 + d : d;
			if (++s_cdig == 3) {
				s_cdig = 0;
				if (s_cnum >= 1 && s_cnum <= (int)SLOTS && map_on((unsigned)s_cnum - 1u)) {
					s_csel = s_cnum - 1;
					follow_ch();
				}
			}
		} else if (k == KEY_ACT_MENU) {
			return pick(s_czone, s_csel);
		} else if (k == KEY_ACT_UP || k == KEY_ACT_DOWN) {
			int n = next_ch(s_csel, k == KEY_ACT_UP ? -1 : +1);
			if (n >= 0) {
				s_csel = n;
				follow_ch();
			}
		}
		s_changed = true;
		return APPS_STAY;
	}
	if (d >= 0) {
		if (s_typed)
			return number(s_typed * 10u + (unsigned)d);
		if (!d || !s_rows || s_row[s_rows - 1] < d * 10)
			return number((unsigned)d);
		s_typed = (uint8_t)d;              /* there is a zone 10, or 20: a second digit, or a moment */
		s_typed_at = gAppsUptimeMs;
	} else if (k == KEY_ACT_MENU) {
		return typed ? number(typed) : pick(s_row[s_sel], -1);
	} else if (k == KEY_ACT_VM) {
		if (!open_chans(s_row[s_sel]))
			note(s_row[s_sel] ? "NO CHANNELS IN IT" : "ALL: USE THE RADIO", COLOR_WARN);
	} else if (k == KEY_ACT_UP) {
		s_sel = s_sel ? (uint8_t)(s_sel - 1) : (uint8_t)(s_rows - 1);
		follow();
	} else if (k == KEY_ACT_DOWN) {
		s_sel = s_sel + 1 < s_rows ? (uint8_t)(s_sel + 1) : 0;
		follow();
	}
	s_changed = true;
	return APPS_STAY;
}

static AppsResult_t tick(bool full)
{
	full = full || s_clear;
	if (s_phase == P_READ && s_z && gAppsFlashOk) {
		if (!read_live()) {
			if (full)
				draw_state();
			s_clear = false;
			return APPS_STAY;
		}
		recount();
		ready();
		full = true;
	}
	if (s_typed && gAppsUptimeMs - s_typed_at > 1500u) {
		AppsResult_t r = number(s_typed);

		if (r != APPS_STAY)
			return r;
	}
	if (s_note && gAppsUptimeMs - s_note_at > 2500u) {
		s_note = 0;
		s_changed = true;
	}
	if (full || s_changed) {
		switch (s_phase) {
		case P_ACT:   draw_act(full); break;
		case P_NAME:  draw_name(s_edit ? "RENAME BANK" : "NEW BANK", full); break;
		case P_DEL:   draw_del(full); break;
		case P_CHANS: {
			char title[16];

			name_of(s_czone, title);
			draw_chans(title, s_skips >> (s_czone - 1u) & 1u, -1, 0, "MENU use", full);
			break;
		}
		default:
			if (s_z && gAppsFlashOk && s_state == T_OK)
				draw_list(full);
			else
				draw_state();
		}
		s_clear = s_changed = false;
	}
	return APPS_STAY;
}

const AppDef_t APP_ZONES = { "BANKS", enter, key, tick, leave, false, false,
	"0-9     USE THAT BANK\n        0 IS ALL\nUP/DN   MOVE\nMENU    USE THE BANK\nV/M     ITS CHANNELS\n*       ADD, RENAME,\n        SKIP, DELETE,\n        UNDO\nEXIT    LEAVE", 0 };
