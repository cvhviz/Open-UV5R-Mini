/* Open-UV5R-Mini: what ZONES (app/zones.c) and CHANNELS (app/channels.c) share: the zone table read from external 0xC000 and
 * made ready to be written, which channels are filled, a list of channels, and the look of both. Until 2026-12-24 it was all in
 * zones.c. Each app has its own copy of what it uses: a module is linked alone and gets the shared RAM when it opens. */
#ifndef APP_ZONEKIT_H
#define APP_ZONEKIT_H

#include <stddef.h>
#include "app/userapp.h"
#include "driver/extflash.h"
#include "app/scratch.h"
#include "ui/screen_menu.h"

#define KIT static __attribute__((unused))   /* one of the two may not need it */

#define SLOTS   999u
#define MAXZ    24u
#define NAMES   0x200u
#define MAPS    0x400u
#define SKIP_AT 14u                         /* in a zone's record at NAMES: bit 0, left out of a scan of all channels */
#define ROWS    UI_MENU_ROWS                /* a menu list's rows; ISLAND shows the five up to the chosen one */
#define CROWS   UI_MENU_ROWS

enum { T_NO = 0, T_NONE, T_BAD, T_OK, T_REFUSED };

/* SYS_FEATURE_ZONE as revision 2 has it (the personal build's zone writing). The site's headers have revision 1,
 * without write, so the app has its own copy: the same members at the same places. */
typedef struct {
	uint16_t size, rev;
	unsigned (*get)(unsigned side);
	bool     (*set)(unsigned zone);
	bool     (*write)(const uint8_t *sector);   /* revision 2 */
	const char *(*use)(unsigned zone);          /* revision 3: BANKS, which is in the firmware, so it is always there */
} ZoneTable_t;
KIT const ZoneTable_t *s_z;
KIT uint8_t  s_state;                      /* the table: T_ */
KIT uint8_t  s_n;                          /* how many zones, and the filled channels of each */
KIT uint32_t s_skips;                      /* those a scan of all channels leaves out (store/zones.h), a bit each */
KIT uint16_t s_live[MAXZ];
KIT uint8_t  s_liveset[125];               /* the filled channels, a bit each */
KIT uint16_t s_slot;                       /* how far they are read */
KIT char     s_side;                       /* 'A' or 'B': the selected side when the app opened */
KIT bool     s_zw;                         /* the system writes the table (the zone feature's revision 2) */
KIT bool     s_changed, s_clear;
KIT const char *s_note;                    /* the bottom row for a while: "SAVED", "SIDE A IS ON VFO" */
KIT uint16_t s_note_color;
KIT uint32_t s_note_at;
KIT char     s_name[13];
KIT TextEntry_t s_te;
KIT uint8_t *s_sec;                        /* scratch: the table being written, then the one before it */
KIT uint8_t  s_map[125];                   /* the list of channels: a zone's filled ones, or all */
KIT int      s_csel, s_ctop;
KIT uint8_t  s_cdig;
KIT int      s_cnum;

/* ------------------------------------------------------------------------------------------ the table */
KIT uint16_t crc16(uint16_t crc, const uint8_t *p, unsigned n)
{
	while (n--) {
		crc ^= (uint16_t)(*p++ << 8);
		for (int i = 0; i < 8; i++)
			crc = (crc & 0x8000u) ? (uint16_t)((crc << 1) ^ 0x1021u) : (uint16_t)(crc << 1);
	}
	return crc;
}

KIT unsigned ones(const uint8_t *p, unsigned n)
{
	unsigned k = 0;

	while (n--)
		for (uint8_t v = *p++; v; v &= (uint8_t)(v - 1))
			k++;
	return k;
}

KIT bool all_ff(const uint8_t *p, unsigned n)
{
	while (n--)
		if (*p++ != 0xFF)
			return false;
	return true;
}

/* a name's 12 bytes: 1 to 12 characters 0x20-0x7E, then only 00. Bytes 12-15 of the record are not checked. */
KIT bool name_ok(const uint8_t *p)
{
	unsigned n = 0;

	while (n < 12 && p[n] >= 0x20 && p[n] <= 0x7E)
		n++;
	if (!n)
		return false;
	for (unsigned i = n; i < 12; i++)
		if (p[i])
			return false;
	return true;
}

/* ZONES_Check's rules (store/zones.c): magic, version, count, byte 6, slot count 999, names, bitmap pad, CRC.
 * Byte 7 and bytes 10-61 are not checked. All FF is no table; a count of 0 that passes is no zones. */
KIT unsigned check_table(void)
{
	uint8_t b[64];
	uint16_t crc, want;
	unsigned count;

	s_skips = 0;
	EXTFLASH_Read(0xC000u, b, 64);
	if (all_ff(b, 64))
		return T_NONE;
	count = b[5];
	if (b[0] != 'M' || b[1] != 'M' || b[2] != 'Z' || b[3] != '1' || b[4] != 1 || count > MAXZ || b[6]
	    || (unsigned)(b[8] | b[9] << 8) != SLOTS)
		return T_BAD;
	want = (uint16_t)(b[62] | b[63] << 8);
	crc = crc16(0, b, 62);
	for (unsigned z = 0; z < count; z++) {
		EXTFLASH_Read(0xC000u + NAMES + 16u * z, b, 16);
		if (!name_ok(b))
			return T_BAD;
		s_skips |= (uint32_t)(b[SKIP_AT] & 1u) << z;
		crc = crc16(crc, b, 16);
	}
	for (unsigned z = 0; z < count; z++)
		for (unsigned at = 0; at < 128u; at += 64u) {
			EXTFLASH_Read(0xC000u + MAPS + 128u * z + at, b, 64);
			if (at && ((b[60] & 0x80u) || b[61] || b[62] || b[63]))
				return T_BAD;
			crc = crc16(crc, b, 64);
		}
	if (crc != want)
		return T_BAD;
	s_n = (uint8_t)count;
	return count ? T_OK : T_NO;
}

KIT bool members(unsigned i, uint8_t m[125])
{
	uint8_t b[64];

	EXTFLASH_Read(0xC000u + MAPS + 128u * i, b, 64);
	for (unsigned k = 0; k < 64; k++)
		m[k] = b[k];
	EXTFLASH_Read(0xC000u + MAPS + 128u * i + 64u, b, 64);
	for (unsigned k = 0; k < 61; k++)
		m[64 + k] = b[k];
	return true;
}

/* ------------------------------------------------------------------------------------------ the channels */
/* 64 more of them looked at; true once all are */
KIT bool read_live(void)
{
	for (unsigned k = 0; k < 64 && s_slot < SLOTS; k++, s_slot++) {
		Channel_t c;

		if (CHANNEL_Load((uint16_t)s_slot, &c))
			s_liveset[s_slot >> 3] |= (uint8_t)(1u << (s_slot & 7));
	}
	return s_slot >= SLOTS;
}

KIT void recount(void)                     /* the filled channels of each zone */
{
	for (unsigned i = 0; i < s_n; i++) {
		uint8_t m[125];

		members(i, m);
		for (unsigned j = 0; j < 125; j++)
			m[j] &= s_liveset[j];
		s_live[i] = (uint16_t)ones(m, 125);
	}
}

/* The system's part for zones, or none: a radio before it */
KIT void zone_feature(void)
{
	const ZoneTable_t *f = (const ZoneTable_t *)SYS_Feature(SYS_FEATURE_ZONE, 2u);

	if (f && f->size >= 16u && f->write)
		s_zw = true;
	else {
		s_zw = false;
		f = (const ZoneTable_t *)SYS_Feature(SYS_FEATURE_ZONE, 1u);
		if (f && f->size < 12u)
			f = 0;
	}
	s_z = f;
}

KIT unsigned side_i(void) { return s_side == 'B' ? 1u : 0u; }

KIT char *name_of(unsigned zone, char *b)
{
	uint8_t r[16];
	unsigned i = 0;

	if (!zone)
		return Put(b, "ALL");
	EXTFLASH_Read(0xC000u + NAMES + 16u * (zone - 1u), r, 16);
	for (; i < 12 && r[i]; i++)
		b[i] = (char)r[i];
	b[i] = 0;
	return b + i;
}

/* ------------------------------------------------------------------------------------- the system's look (2.4)
 * As THEME and the radio's own screens: numbers in badges, the row chosen on an accent bar, the keys as badges on
 * the bottom line, messages and the frequency in panels in the accent's faint tint, notes in amber. */

KIT uint16_t mix(uint16_t b, uint16_t a, unsigned num, unsigned den)
{
	unsigned r = (((b >> 11) & 31u) * (den - num) + ((a >> 11) & 31u) * num) / den;
	unsigned g = (((b >> 5) & 63u) * (den - num) + ((a >> 5) & 63u) * num) / den;
	unsigned l = ((b & 31u) * (den - num) + (a & 31u) * num) / den;

	return (uint16_t)(r << 11 | g << 5 | l);
}

KIT uint16_t tint(void) { return COLOR_BG; }   /* 2.5: black, as the ISLAND style's screens */

KIT unsigned slen(const char *s)
{
	unsigned n = 0;

	while (s[n])
		n++;
	return n;
}

/* a box with its corners cut to the color around it */
KIT void box(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint16_t fill, uint16_t around)
{
	ST7735S_FillRect(x, y, w, h, fill);
	ST7735S_FillRect(x, y, 1, 1, around);
	ST7735S_FillRect((uint8_t)(x + w - 1), y, 1, 1, around);
	ST7735S_FillRect(x, (uint8_t)(y + h - 1), 1, 1, around);
	ST7735S_FillRect((uint8_t)(x + w - 1), (uint8_t)(y + h - 1), 1, 1, around);
}

/* the system's own badge (revision 4 of the theme's table, the Island edition), or NULL: this app's, below */
KIT const ThemeFeature_t *sys_tag(void)
{
#if THEME_FEATURE_REV >= 4u
	return (const ThemeFeature_t *)SYS_Feature(SYS_FEATURE_THEME, 4u);
#else
	return 0;
#endif
}

/* how wide a badge is */
KIT uint8_t pill_w(const char *t)
{
#if THEME_FEATURE_REV >= 4u
	if (sys_tag())
		return sys_tag()->tag_w(t);
#endif
	return (uint8_t)(6u * slen(t) + 3u);
}

/* a word in a badge; the x after it and a gap */
KIT uint8_t pill(uint8_t x, uint8_t y, const char *t, uint16_t fill, uint16_t fg, uint16_t around)
{
	uint8_t w = pill_w(t);

#if THEME_FEATURE_REV >= 4u
	if (sys_tag())
		return (uint8_t)(sys_tag()->tag(x, y, t, fill, fg, around) + 3u);
#endif
	box(x, y, w, 9, fill, around);
	UI_PrintString(t, (uint8_t)(x + 2), (uint8_t)(y + 1), fg, fill, 1);
	return (uint8_t)(x + w + 3u);
}

/* The bottom line, the system's: "MENU USE|EXIT BACK", each a key and its word. The last of several is at the right. */
KIT void keys_line(const char *s)
{
	const ThemeFeature_t *f = (const ThemeFeature_t *)SYS_Feature(SYS_FEATURE_THEME, 5u);

	if (f)
		f->keys(s);
}

/* a message in a panel: its first line as a colored tag, the rest under it */
KIT void panel_msg(const char *tag, uint16_t c, const char *a, const char *b, const char *d)
{
	uint16_t t = tint();
	uint8_t  x = (uint8_t)((LCD_WIDTH - pill_w(tag)) / 2u);

	box(0, 16, LCD_WIDTH, 56, t, COLOR_BG);
	(void)pill(x, 21, tag, c, COLOR_BG, t);
	UI_PrintString(a, 4, 36, COLOR_TEXT, t, 1);
	UI_PrintString(b, 4, 46, COLOR_TEXT, t, 1);
	UI_PrintString(d, 4, 56, COLOR_TEXT, t, 1);
}

/* The lists are the menu's (UI_MenuDraw, 2.5), so they have its rows, letters and scroll mark in either screen style.
 * Under the rows: a notice, else the value and the keys. */
KIT void list_draw(UiMenu_t *m, const char *keys, bool full)
{
	m->cursor = -1;
	if (s_note) {
		m->value = s_note;
		m->warn = s_note_color == COLOR_TX;
	} else
		m->note = keys;
	UI_MenuDraw(m, full);
}

/* "\x0103 " or "\x01012 ": a number as a badge at the start of a row's name; the end */
KIT char *num_badge(char *o, unsigned v, unsigned digits)
{
	*o++ = MENU_BADGE;
	for (unsigned i = digits; i--; v /= 10u)
		o[i] = (char)('0' + v % 10u);
	o += digits;
	*o++ = ' ';
	*o = 0;
	return o;
}

KIT void note(const char *t, uint16_t color)
{
	s_note = t;
	s_note_color = color;
	s_note_at = gAppsUptimeMs;
	s_changed = true;
}

/* "SIDE A ZONE" */
KIT void side_title(char *b, const char *what)
{
	Put(Put(Put(b, "SIDE "), s_side == 'B' ? "B " : "A "), what);
}

/* a page with nothing but a message */
KIT void message(const char *title, const char *tag, uint16_t c, const char *b, const char *d, const char *e)
{
	Clear(title, "");
	panel_msg(tag, c, b, d, e);
	keys_line("|EXIT LEAVE");
}

/* ------------------------------------------------------------------------------------------ a list of channels */
KIT bool map_on(unsigned n) { return n < SLOTS && (s_map[n >> 3] >> (n & 7) & 1u); }

KIT int next_ch(int n, int dir)
{
	if (n < 0 && dir < 0)
		n = 0;
	for (unsigned k = 1; k <= SLOTS; k++) {
		int m = (n + dir * (int)k) % (int)SLOTS;
		if (m < 0)
			m += (int)SLOTS;
		if (map_on((unsigned)m))
			return m;
	}
	return -1;
}

KIT void follow_ch(void)
{
	int n = s_ctop, k = 0;

	if (s_ctop < 0 || s_csel < s_ctop) {
		s_ctop = s_csel;
		return;
	}
	while (n >= 0 && n != s_csel && k < CROWS - 1) {
		int nx = next_ch(n, +1);
		if (nx < 0 || nx <= n)
			break;
		n = nx;
		k++;
	}
	if (n != s_csel) {
		int t = s_csel;
		for (int i = 0; i < CROWS - 1; i++) {
			int p = next_ch(t, -1);
			if (p < 0 || p >= t)
				break;
			t = p;
		}
		s_ctop = t;
	}
}

/* s_map to a zone's filled channels (1-based), or all of them (0). false, and s_map as it was: there are none */
KIT bool map_zone(unsigned zone)
{
	uint8_t m[125];
	unsigned any = 0;

	if (zone)
		members(zone - 1u, m);
	for (unsigned j = 0; j < 125; j++) {
		m[j] = zone ? (uint8_t)(m[j] & s_liveset[j]) : s_liveset[j];
		any |= m[j];
	}
	if (any)
		memcpy(s_map, m, 125);
	return any != 0;
}

/* The channel chosen: cur if it is in the list, else its first one */
KIT void list_at(int cur)
{
	unsigned after = 0;

	s_csel = cur >= 0 && map_on((unsigned)cur) ? cur : next_ch(-1, +1);
	s_ctop = s_csel;
	for (int n = s_csel; after < 2u && n >= 0; after++) {   /* two of those before it above it, more where few come after */
		int nx = next_ch(n, +1);

		if (nx <= n)
			break;
		n = nx;
	}
	for (unsigned k = 4u - after; k && s_ctop >= 0; k--) {
		int p = next_ch(s_ctop, -1);

		if (p < 0 || p >= s_ctop)
			break;
		s_ctop = p;
	}
	s_cdig = 0;
	s_changed = s_clear = true;
}

/* "146.520", "462.6125": a frequency as it is, not rounded to three decimals */
KIT void mhz(char *b, uint32_t f)
{
	char t[16], *p = t;
	unsigned n;

	UI_FormatFreq(t, f);
	p += *p == ' ';
	for (n = slen(p); n > 5u && p[n - 1u] == '0' && p[n - 4u] != '.'; n--)
		p[n - 1u] = 0;
	Put(b, p);
}

/* "[012] CITY RPTR", or the frequency when the channel has no name; own: the one the side is on, with the side's badge, or
 * -1. The chosen one's frequency is under the list, and beside it what about() says of it, or keys. skip: they are a zone's that
 * a scan leaves out, said beside a title that leaves room. */
KIT void draw_chans(const char *title, bool skip, int own, void (*about)(char *, const char *, const Channel_t *), const char *keys, bool full)
{
	UiMenu_t m;
	char     name[CROWS][24], f[16], said[24];
	int      n = s_ctop;
	unsigned total = ones(s_map, 125), before = 0, k = 0;

	memset(&m, 0, sizeof m);
	m.title = title;
	if (s_cdig) {
		for (unsigned i = s_cdig, v = (unsigned)s_cnum; i--; v /= 10u)   /* as typed, "01_" */
			m.corner[i] = (char)('0' + v % 10u);
		m.corner[s_cdig] = '_';
		m.corner_warn = true;
	} else if (skip && slen(title) <= 8u) {
		Put(m.corner, "SKIP");
		m.corner_warn = true;
	}
	for (int i = 0; i < n; i++)
		before += map_on((unsigned)i);
	f[0] = 0;
	for (unsigned r = 0; r < CROWS; r++) {
		Channel_t c;
		char     *o = name[r];

		if (n < 0 || !CHANNEL_Load((uint16_t)n, &c))
			break;
		if (n == own) {
			*o++ = MENU_BADGE;
			*o++ = s_side;
			*o++ = ' ';
		}
		o = num_badge(o, (unsigned)n + 1u, 3);
		if (c.name[0]) {
			unsigned i = 0;

			for (; i < 12 && c.name[i]; i++)
				o[i] = c.name[i];
			o[i] = 0;
		} else
			mhz(o, c.rx);
		m.name[r] = name[r];
		if (n == s_csel) {
			k = r;
			mhz(f, c.rx);
			if (about) {
				about(said, f, &c);
				keys = said;
			}
		}
		{
			int nx = next_ch(n, +1);
			n = nx > n ? nx : -1;
		}
	}
	if (total > 240u) {                        /* the menu counts to 255: the place in a long list to scale */
		before = before + CROWS >= total ? 240u - CROWS : before * (240u - CROWS) / total;
		total = 240u;
	}
	m.count = (uint8_t)total;
	m.top = (uint8_t)before;
	m.sel = (uint8_t)(before + k);
	m.value = f;
	list_draw(&m, keys, full);
}

/* ------------------------------------------------------------------------------------------ writing */
/* The table as it is into scratch, and a copy for undo after it; no table yet (or none that passes): a new one. */
KIT bool begin(void)
{
	uint32_t len = 0;

	s_sec = SCRATCH_Get(&len);
	if (!s_sec || len < 8192u)
		return false;
	EXTFLASH_Read(0xC000u, s_sec, 4096u);
	memcpy(s_sec + 4096, s_sec, 4096u);
	if (s_state != T_OK)
		memset(s_sec, 0, 4096u);
	return true;
}

/* a key in the help's badge and what it does */
KIT void key_row(uint8_t y, const char *k, const char *w)
{
	(void)pill(2, y, k, mix(COLOR_BG, COLOR_ACCENT, 1, 4), COLOR_INFO, COLOR_BG);
	UI_PrintString(w, 46, (uint8_t)(y + 1u), COLOR_TEXT, COLOR_BG, 1);
}

/* typing s_name */
KIT void draw_name(const char *title, bool full)
{
	char     b[24];
	uint16_t t = tint();

	if (full) {
		Clear(title, "");
		box(0, 15, LCD_WIDTH, 36, t, COLOR_BG);
		UI_PrintString("ITS NAME, UP TO 12", 4, 18, COLOR_SOFT, t, 1);
		key_row(60, "2-9", "LETTERS");
		key_row(72, "*", "DELETE");
		key_row(84, "F", "ABC / 123");
		key_row(96, "UP/DN", "EDIT");
		keys_line("MENU SAVE|EXIT BACK");
	}
	TEXT_Line(&s_te, b, 13);
	UI_PrintPadded(b, 4, 31, COLOR_TEXT, t, 13);
	ST7735S_FillRect(84, 29, 42, 11, t);
	(void)pill((uint8_t)(124u - pill_w(TEXT_ModeName(&s_te))), 30, TEXT_ModeName(&s_te),
	           mix(COLOR_BG, COLOR_ACCENT, 1, 4), COLOR_INFO, t);
}

#endif
