/* Open-UV5R-Mini: FM broadcast radio (ENABLE_APP_FM), 64-108 MHz, on the AC695N's own FM receiver through the
 * speaker (platform/jl_sdk/fmrx.h). Stock has one too (its FM RADIO side-key action); this is ours, on JieLi's FM
 * library from the public SDK.
 *
 * Keys: UP/DOWN 100 kHz; digits type a frequency (4 digits from 100 MHz up, "1015" = 101.5, else 3, "885" = 88.5;
 * MENU takes it early); = searches up to the next station; A/B goes round the views (the bars, a tuning dial, all of
 * RDS); EXIT goes back to the bars, then leaves. PTT closes it (the BK4819
 * has the speaker again) as for the other apps. The BK4819's receiver is held quiet while FM plays (RADIO_Probe*).
 *
 * MENU with no digits typed, once the station plays (personal build, 2026-12-20): the system menu over the app
 * (APPS_MENU, app/apps.h). The receiver stays open and tuned, the sound and RDS (idle_rds) go on; the app gets no
 * keys and no ticks meanwhile, and draws its view whole when the menu is left. A search under way stops where it is.
 *
 * It does not start by itself (Sean's first try, 2026-11-24, restarted the radio during the start): the screen first
 * shows how far the last start got (breadcrumbs that survive a restart, fmrx.h), then MENU starts the FM radio, 1 the
 * FM receiver alone (no sound), 2 the DAC alone with a 1 kHz tone.
 *
 * Once running, the three dim lines are (Sean, 2026-11-24): S = how far the start got (9 = all),
 * CK = the clock registers 0x1E0008 / 0x1E000C, H = heap bytes, A = library asserts; IRQ/s should be about 1302 and
 * OUT/s about 48000 when the CPU keeps up. Not tried on a radio yet.
 *
 * Transmit (ENABLE_APP_FMTX, off by default; platform/jl_sdk/fmtx.h): 0 (before any digit) switches the FM block from
 * receiving to transmitting on the same frequency (87.5-108 MHz) and back. While on air: = picks the sound (carrier,
 * 1 kHz tone, a Morse ID), * and # the power (0-3), tuning as when listening; it stops by itself after 15 minutes.
 * The output is the MCU's PB11 with no antenna: range of a few metres, the low-power unlicensed kind. */
#include "app/live.h"
#include "module/feature.h"
#include "app/apps.h"
#if APP_FM_ENABLE
#include "app/app.h"
#include "app/bcast.h"
#include "app/fmdiag.h"
#include "app/keys.h"
#include "platform/jl_sdk/fmrx.h"
#if APP_FMTX_ENABLE
#include "platform/jl_sdk/fmtx.h"
#endif
#include "radio/radio.h"
#include "radio/rds.h"
#include "ui/screen_apps.h"
#include "driver/system.h"
#include "ui/helper.h"
#include "ui/theme.h"

#define FM_SEEK_STEP 100u                /* kHz */
#if APP_FMTX_ENABLE
#define APP_FMTX_HELP "0       TRANSMIT\n"
#else
#define APP_FMTX_HELP ""
#endif
#if APP_FMTX_ENABLE
static bool s_tx;                        /* on air (fmtx.h) */
#define APP_FMTX_ON() s_tx
#else
#define APP_FMTX_ON() false
#endif

static UiFm_t   s_f;
static uint32_t s_khz = 100700u;         /* kept while the radio is on */
static uint8_t  s_vol = 10;              /* the system's VOLUME (gVfo.volume, personal build); the knob does the rest */
static uint32_t s_typed_v;
static uint8_t  s_typed;
static bool     s_seek;
static uint32_t s_seek_from;
static uint16_t s_ms, s_msg_ms;
static bool     s_ok, s_started;
static uint32_t s_mode;
static uint8_t  s_rt_len, s_rt_off;      /* the text shown: its length, where the scrolling window starts */
/* The text shown is a copy that stays put while the station's is on its way (2.14). RDS sends the radio text four
 * characters at a time, clears it for each new one, and many stations clear it for the same one again; a wrong
 * character comes and goes. Scrolled as it came, the line went back to its start at each of those and never got
 * away from it. A new text is taken once it has been the same for TEXT_STILL_MS, or after TEXT_LATE_MS as it is. */
#define TEXT_STILL_MS 1500u
#define TEXT_LATE_MS  8000u
static char     s_text[65];
static bool     s_text_ps;               /* put together from a name that passes a song by, with no radio text */
static uint16_t s_text_sum, s_text_same, s_text_late;   /* the one on its way: what it is, unchanged for, waited for */
static char     s_song[65];              /* that name's pieces so far */
static uint8_t  s_song_n;
static uint16_t s_rt_ms;
/* personal build: a station that puts passing text in its name ("NOW", "PLAYING", ...; or a line sliding along). Its
 * name changed 3 times with less than 20 s between: the radio text scrolls large in the name's place and the name goes
 * on the line under it. A name that stays a minute puts it back. */
static char     s_ps_last[9];
static uint8_t  s_ps_flips, s_ps_quiet;
static bool     s_ps_dyn;
/* A/B goes round the views; EXIT from the other two goes to the first. The dial is kept when the app is entered
 * again (after a call or sleep paused it, or opened again) while the module's RAM lives; the RDS page is not. */
enum { VIEW_BARS, VIEW_DIAL, VIEW_RDS };
static uint8_t  s_view;                  /* the FM screen with its bars, the same with a tuning dial, all of RDS */
static UiRds_t  s_r;

static void draw(bool full);

static char *put_hex(char *p, uint32_t v, int digits)
{
	for (int i = digits - 1; i >= 0; i--) {
		uint32_t d = (v >> (4 * i)) & 0xFu;
		*p++ = (char)(d < 10u ? '0' + d : 'A' + d - 10u);
	}
	*p = 0;
	return p;
}

static void copy(char *d, const char *s, unsigned n)
{
	while (n-- > 1 && *s)
		*d++ = *s++;
	*d = 0;
}

static int differ(const char *a, const char *b)
{
	while (*a && *a == *b)
		a++, b++;
	return *a != *b;
}

#if APP_FMTX_ENABLE
static char *copy_to(char *d, const char *s)
{
	while (*s)
		*d++ = *s++;
	*d = 0;
	return d;
}
#endif

static void freq_text(void)
{
	char *p = APPS_PutInt(s_f.freq, (int)(s_khz / 1000u));
	*p++ = '.';
	*p++ = (char)('0' + s_khz / 100u % 10u);
	*p = 0;
}

static void say(const char *t, bool warn)
{
	copy(s_f.bottom, t, sizeof s_f.bottom);
	s_f.bottom_warn = warn;
	s_msg_ms = 2000;
}

static void hint(void)
{
	copy(s_f.bottom, s_seek ? "SEARCHING..." : s_view == VIEW_BARS ? "=SEEK|MENU|A/B DIAL" : "=SEEK|MENU|A/B RDS", sizeof s_f.bottom);
	s_f.bottom_warn = false;
}

static void typed_text(void)
{
	char *p = s_f.bottom;

	copy(p, "TUNE ", sizeof s_f.bottom);
	while (*p)
		p++;
	p = APPS_PutInt(p, (int)s_typed_v);
	*p++ = '_';
	*p = 0;
	s_f.bottom_warn = true;
	s_msg_ms = 0;
}

/* the radio text window: 21 characters of it, scrolling when it is longer */
static void rt_window(void)
{
	const char *rt = s_text;
	unsigned i;

	s_f.roll_mark = UI_FM_ROLL;          /* the system scrolls it by pixels; an older one shows the parts made here */
	s_f.roll = s_rt_len > (s_ps_dyn ? 10u : 21u) ? rt : 0;

	s_f.title[0] = 0;
	if (s_ps_dyn && s_rt_len) {          /* the radio text large, 10 at a time; the name on the line under it */
		for (i = 0; i < 10u; i++) {
			unsigned k = s_rt_len <= 10u ? i : (s_rt_off + i) % (s_rt_len + 3u);
			s_f.title[i] = k < s_rt_len ? rt[k] : ' ';
		}
		s_f.title[10] = 0;
		copy(s_f.rt, RDS_Info()->ps, sizeof s_f.ps);
		return;
	}
	if (s_rt_len <= 21u) {
		for (i = 0; i < s_rt_len; i++)
			s_f.rt[i] = rt[i];
		s_f.rt[i] = 0;
		return;
	}
	for (i = 0; i < 21u; i++) {          /* round and round, three spaces between the end and the start */
		unsigned k = (s_rt_off + i) % (s_rt_len + 3u);
		s_f.rt[i] = k < s_rt_len ? rt[k] : ' ';
	}
	s_f.rt[21] = 0;
}

static char *put_2(char *p, unsigned v);

/* "14:05": the station's local time from RDS (4A); "" when none came */
static void put_local(char *p, const RdsInfo_t *r)
{
	int32_t m;

	*p = 0;
	if (!r->ct)
		return;
	m = (int32_t)r->ct_hour * 60 + r->ct_min + r->ct_offset * 30;
	m = (m % 1440 + 1440) % 1440;
	p = put_2(p, (unsigned)(m / 60));
	*p++ = ':';
	put_2(p, (unsigned)(m % 60));
}

static bool same(const char *a, const char *b, unsigned n)
{
	while (n && a[n - 1u] == b[n - 1u])
		n--;
	return !n;
}

static void text_take(const char *t, unsigned n, bool ps)
{
	for (unsigned i = 0; i < n; i++)
		s_text[i] = t[i];
	s_text[n] = 0;
	s_rt_len = (uint8_t)n;
	s_rt_off = 0;
	s_text_ps = ps;
	s_text_same = s_text_late = 0;
	rt_window();
}

/* each tick: the station's radio text, once it stands still. True: another one is shown */
static bool text_tick(void)
{
	const char *rt = RDS_Info()->rt;
	unsigned n = 64;
	uint16_t sum = 1;

	while (n && rt[n - 1u] == ' ')
		n--;
	if ((n == s_rt_len && same(rt, s_text, n)) || (!n && s_text_ps)) {
		s_text_same = s_text_late = 0;
		return false;
	}
	for (unsigned i = 0; i < n; i++)
		sum = (uint16_t)(sum * 31u + (uint8_t)rt[i]);
	s_text_same = sum == s_text_sum ? (uint16_t)(s_text_same + APP_TICK_MS) : 0;
	s_text_sum = sum;
	s_text_late = (uint16_t)(s_text_late + APP_TICK_MS);
	if (s_text_late < TEXT_LATE_MS && (!n || s_text_same < TEXT_STILL_MS))   /* cleared: the next one is on its way */
		return false;
	text_take(rt, n, false);
	return true;
}

/* A station with no radio text that passes the song by in its name, a word or a letter at a time: the pieces are put
 * together until they come round again (or a blank, or 64 characters), and that is what scrolls. */
static void song_done(void)
{
	if (s_song_n > 10u && !(s_song_n == s_rt_len && same(s_song, s_text, s_song_n)) && (!s_rt_len || s_text_ps))
		text_take(s_song, s_song_n, true);
	s_song_n = 0;
}

static void song_add(const char *ps, bool blank)
{
	unsigned a = 0, n = 8, k;

	if (blank) {
		song_done();
		return;
	}
	for (k = 7; k >= 4u; k--)            /* sliding along: what is new at its end */
		if (s_song_n >= k && same(s_song + s_song_n - k, ps, k))
			break;
	if (k >= 4u)
		a = k;
	else {
		while (n && ps[n - 1u] == ' ')
			n--;
		while (a < n && ps[a] == ' ')
			a++;
		if (s_song_n > 10u && n - a >= 3u && same(s_song, ps + a, n - a))
			song_done();                 /* round again */
	}
	if (s_song_n + (n - a) + 1u > 64u)
		song_done();
	if (s_song_n && k < 4u)
		s_song[s_song_n++] = ' ';
	while (a < n)
		s_song[s_song_n++] = ps[a++];
}

/* RDS changed: the station name (once its PI is known), the radio text, and (personal build) the call sign, the
 * programme type and the time for the tags and the title bar */
static void rds_text(void)
{
	const RdsInfo_t *r = RDS_Info();

	s_f.call[0] = s_f.pty[0] = 0;
	if (r->pi) {
		RDS_CallSign(r->pi, s_f.call);
		if (!s_f.call[0])
			put_hex(s_f.call, r->pi, 4);
		if (r->pty)
			copy(s_f.pty, RDS_PtyName(r->pty), sizeof s_f.pty);
	}
	put_local(s_f.clock, r);
	if (r->pi) {
		bool blank = true;

		for (unsigned i = 0; i < 8u && r->ps[i]; i++)
			blank = blank && r->ps[i] == ' ';
		/* personal build: no name yet, or a blank one (a station that scrolls the song through its name sends
		 * blanks between titles): the call sign, or the PI, in its place, as RDS is coming in */
		copy(s_f.ps, blank ? s_f.call : r->ps, sizeof s_f.ps);
		if (blank ? s_song_n != 0 : differ(r->ps, s_ps_last))
			song_add(r->ps, blank);
		if (!blank && differ(r->ps, s_ps_last)) {
			copy(s_ps_last, r->ps, sizeof s_ps_last);
			s_ps_quiet = 0;
			if (s_ps_flips < 3u && ++s_ps_flips == 3u)
				s_ps_dyn = true;
		}
	} else
		s_f.ps[0] = 0;
	rt_window();
}

/* "98.9" style: tenths of MHz */
static char *put_mhz(char *p, uint32_t tenths)
{
	p = APPS_PutInt(p, (int)(tenths / 10u));
	*p++ = '.';
	*p++ = (char)('0' + tenths % 10u);
	*p = 0;
	return p;
}

static char *put_str(char *p, const char *t)
{
	while (*t)
		*p++ = *t++;
	*p = 0;
	return p;
}

static char *put_2(char *p, unsigned v)
{
	*p++ = (char)('0' + v / 10u % 10u);
	*p++ = (char)('0' + v % 10u);
	*p = 0;
	return p;
}

/* A row of the RDS page with nothing to show yet: "NOT SENT" once the decoder says the station does not send it
 * (RdsInfo_t's ct_state, ptyn_state, af_state), "RECEIVING" while its groups come and nothing is confirmed, else
 * empty, which the page draws as a waiting mark. A system before 2026-12-20 leaves the states 0: the mark. */
static void put_state(char *p, uint8_t st)
{
	put_str(p, st == RDS_OPT_NONE ? "NOT SENT" : st == RDS_OPT_COMING ? "RECEIVING" : "");
}

/* The station's local date from RDS's UTC date and the offset: the day before or after when the local time is on
 * the other side of midnight (21:45 at -5 h is 02:45 UTC of the next day). The years are 2020-2099 (radio/rds.c). */
static void local_date(const RdsInfo_t *r, unsigned *mo, unsigned *d)
{
	static const uint8_t DAYS[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
	int32_t m = (int32_t)r->ct_hour * 60 + r->ct_min + r->ct_offset * 30;
	unsigned leap = r->ct_year % 4u == 0;

	*mo = r->ct_month;
	*d = r->ct_day;
	if (*mo < 1u || *mo > 12u)
		return;
	if (m < 0) {
		if (--*d == 0) {
			*mo = *mo == 1u ? 12u : *mo - 1u;
			*d = DAYS[*mo - 1u] + (*mo == 2u && leap);
		}
	} else if (m >= 1440 && ++*d > DAYS[*mo - 1u] + (*mo == 2u && leap)) {
		*d = 1;
		*mo = *mo == 12u ? 1u : *mo + 1u;
	}
}

/* The radio text on the page's 3 lines of 21: a line ends at a space when one is in its second half, and the next
 * starts at a letter. A word longer than that is cut. A text that does not fit the 3 lines that way is cut every 21
 * characters instead, as before 2.10: 63 of its 64 are shown then (2.10 lost the end, "WOPN" of a 62-character
 * text). */
static void rt_wrap(const char *rt)
{
	unsigned n = 64, at = 0;

	while (n && rt[n - 1u] == ' ')
		n--;
	for (unsigned l = 0; l < 3u; l++) {
		unsigned k = 21;

		while (at < n && rt[at] == ' ')
			at++;
		if (n - at <= 21u)
			k = n - at;
		else if (rt[at + 21u] != ' ') {
			while (k > 10u && rt[at + k - 1u] != ' ')
				k--;
			if (k == 10u)
				k = 21;
		}
		for (unsigned i = 0; i < k; i++)
			s_r.line[2u + l][i] = rt[at + i];
		s_r.line[2u + l][k] = 0;
		at += k;
	}
	while (at < n && rt[at] == ' ')
		at++;
	if (at < n)
		for (unsigned l = 0; l < 3u; l++) {
			for (unsigned i = 0; i < 21u; i++)
				s_r.line[2u + l][i] = rt[21u * l + i];
			s_r.line[2u + l][21] = 0;
		}
}

/* the RDS page: everything the decoder has, in the lines UI_RdsDraw draws (ui/screen_apps.h) */
static void rds_page(bool full)
{
	const RdsInfo_t *r = RDS_Info();
	char *p, cs[5];
	unsigned own = s_khz / 100u, left = 0;

	for (unsigned i = 0; i < UI_RDS_LINES; i++)
		s_r.line[i][0] = 0;
	put_mhz(s_r.right, s_khz / 100u);
	if (r->pi)
		put_str(s_r.line[0], r->ps);
	cs[0] = 0;
	if (r->pi)                                       /* tags: "WOPN|ROCK|TP|M" */
		RDS_CallSign(r->pi, cs);
	p = s_r.line[1];
	if (cs[0])
		p = put_str(p, cs);
	else if (r->pi)
		p = put_hex(p, r->pi, 4);
	else
		p = put_str(p, "NO PI");
	if (r->pty) {
		*p++ = '|';
		p = put_str(p, RDS_PtyName(r->pty));
	}
	if (r->tp)
		p = put_str(p, "|TP");
	if (r->ta)
		p = put_str(p, "|TA");
	if (r->pi)                                       /* music or speech, a letter: with every tag the line is its 21
		                                              * characters ("WOPN|SOFT RCK|TP|TA|M"; the words ran over
		                                              * it). No station yet: neither */
		put_str(p, r->ms ? "|M" : "|S");
	rt_wrap(r->rt);
	p = put_str(s_r.line[5], "PI|");                 /* "PI|7B33 ECC A0" */
	if (r->pi) {
		p = put_hex(p, r->pi, 4);
		if (r->ecc) {
			p = put_str(p, " ECC ");
			put_hex(p, r->ecc, 2);
		}
	}
	p = put_str(s_r.line[6], "PTYN|");
	if (differ(r->ptyn, "        "))
		put_str(p, r->ptyn);
	else
		put_state(p, r->ptyn_state);
	p = put_str(s_r.line[7], "TIME|");               /* "TIME|21:45 11-26 -5H": the local time and its date */
	if (r->ct) {
		unsigned h = (unsigned)(r->ct_offset < 0 ? -r->ct_offset : r->ct_offset), mo, d;
		local_date(r, &mo, &d);
		put_local(p, r);
		p += 5;
		*p++ = ' ';
		p = put_2(p, mo);
		*p++ = '-';
		p = put_2(p, d);
		*p++ = ' ';
		*p++ = r->ct_offset < 0 ? '-' : '+';
		p = APPS_PutInt(p, (int)(h / 2u));
		put_str(p, !(h & 1u) ? "H" : h < 20u ? ".5" : "");   /* 16 characters at most: "+5.5", "+12" for 12.5 */
	} else
		put_state(p, r->ct_state);
	/* "AF|98.9 101.1 +3": as many as fit the row's 16 characters, then how many more; not the station's own
	 * (method B lists it) */
	for (unsigned i = 0; i < r->naf; i++)
		left += 875u + r->af[i] != own;
	p = put_str(s_r.line[8], "AF|");
	for (unsigned i = 0; i < r->naf; i++) {
		unsigned v = 875u + r->af[i], used = (unsigned)(p - s_r.line[8]) - 3u;
		if (v == own)
			continue;
		if (used + (used ? 1u : 0u) + (v >= 1000u ? 5u : 4u) + (left > 10u ? 4u : left > 1u ? 3u : 0u) > 16u)
			break;
		if (used)
			*p++ = ' ';
		p = put_mhz(p, v);
		left--;
	}
	if (p[-1] == '|') {                              /* a list with the station's own frequency alone: NO OTHER */
		if (r->af_state == RDS_OPT_HEARD && r->naf)
			put_str(p, "NO OTHER");
		else
			put_state(p, r->af_state);
	}
	else if (left) {
		p = put_str(p, " +");
		APPS_PutInt(p, (int)left);
	}
	/* personal build: "G108D S3 D420", the last 5 s: the longest wait for a read in ms (the main loop late; 108 is the
	 * ring full) and where the FM app was when it fell 50 ms behind (gRdsAt, radio/rds.h), times sync was lost,
	 * samples dropped */
	p = put_str(s_r.line[9], "G");
	p = APPS_PutInt(p, (int)(r->late_ms > 999u ? 999u : r->late_ms));
	if (r->late_at)
		*p++ = (char)r->late_at;
	p = put_str(p, " S");
	p = APPS_PutInt(p, r->win_lost > 99u ? 99 : r->win_lost);
	p = put_str(p, " D");
	p = APPS_PutInt(p, r->win_drop > 9999u ? 9999 : (int)r->win_drop);
	*p = 0;
	s_r.line[10][0] = r->sync ? '1' : '0';
	s_r.line[10][1] = r->pilot ? '1' : '0';
	s_r.line[10][2] = 0;
	if (r->blocks_ok + r->blocks_bad) {              /* "BAD 3%": the blocks since tuning that could not be read; "B3%"
		                                              * when the numbers after it are long, so that none is cut */
		uint32_t all = r->blocks_ok + r->blocks_bad;
		unsigned pc = all >= 0x1000000u ? r->blocks_bad / (all / 100u) : r->blocks_bad * 100u / all;
		p = put_str(s_r.line[11], (unsigned)(p - s_r.line[9]) + (pc > 99u ? 9u : pc > 9u ? 8u : 7u) > 21u ? "B" : "BAD ");
		p = APPS_PutInt(p, (int)pc);
		put_str(p, "%");
	}
	UI_RdsDraw(&s_r, full);
}

static void draw(bool full)
{
	if (s_view == VIEW_RDS) {
		rds_page(full);
		return;
	}
	s_f.dial = s_view == VIEW_DIAL ? (uint16_t)(s_khz / 100u) : 0u;   /* the needle follows every way of tuning */
	UI_FmDraw(&s_f, full);
}

static void tune(uint32_t khz)
{
	s_f.ps[0] = s_f.rt[0] = s_f.call[0] = s_f.pty[0] = s_f.clock[0] = 0;
	s_rt_len = s_rt_off = s_song_n = 0;
	s_text[0] = 0;
	s_text_same = s_text_late = 0;
	s_text_ps = false;
	s_f.title[0] = s_ps_last[0] = 0;
	s_f.roll = 0;
	s_ps_flips = s_ps_quiet = 0;
	s_ps_dyn = false;
	if (khz < FMRX_MIN_KHZ)
		khz = FMRX_MAX_KHZ;
	else if (khz > FMRX_MAX_KHZ)
		khz = FMRX_MIN_KHZ;
	s_khz = khz;
	freq_text();
	draw(false);              /* the new number first: tuning takes a moment */
#if APP_FMTX_ENABLE
	if (s_tx) {
		if (khz < FMTX_MIN_KHZ || khz > FMTX_MAX_KHZ) {
			s_khz = khz < FMTX_MIN_KHZ ? FMTX_MAX_KHZ : FMTX_MIN_KHZ;
			freq_text();
		}
		(void)FMTX_Tune(s_khz);
		return;
	}
#endif
	(void)FMRX_Tune(khz);
}

/* digits: "1015" -> 101.5 MHz, "885" -> 88.5 MHz */
static void typed_tune(void)
{
	uint32_t v = s_typed_v, khz;

	s_typed = 0;
	if (v >= 640u && v <= 1080u)
		khz = v * 100u;
	else if (v >= 64u && v <= 108u)
		khz = v * 1000u;
	else {
		say("64-108 MHZ ONLY", true);
		return;
	}
	hint();
	tune(khz);
}

static void diag(void) { FMDIAG_Live(s_f.diag); }

static void last_try(void) { FMDIAG_Last(s_f.diag); }

static void start(uint32_t mode)
{
	s_mode = mode;
	s_started = true;
	copy(s_f.bottom, "STARTING...", sizeof s_f.bottom);
	draw(false);
	FMRX_SetVolume(s_vol);
	s_ok = FMDIAG_Open(s_khz, mode);
	diag();
	if (!s_ok)
		say(FMRX_TooFast() ? "FM CLOCK WRONG: OFF" : "FM DID NOT START", true);
	else if (!(mode & FMRX_RX))
		copy(s_f.bottom, "1KHZ TONE", sizeof s_f.bottom);
	else
		hint();
	draw(false);
}

#if APP_FMTX_ENABLE
#define TX_LIMIT_S 900u                  /* on air at most 15 minutes, then back to listening */
static uint8_t  s_tx_pwr, s_tx_what = FMTX_TONE;
static uint16_t s_tx_s, s_tx_ms;
static uint16_t s_mo_ms;                 /* Morse: time left in this element */
static uint8_t  s_mo_ch, s_mo_el;        /* the character, the element in it */
static bool     s_mo_on;
static const char MORSE_TEXT[] = "VVV DE OPEN UV5R MINI   ";
#define DOT_MS 80u                       /* 15 words a minute */
/* letters and digits as dots (1) and dashes (3), most significant first, ended by a 1 bit above them */
static uint8_t morse_code(char c)
{
	static const uint8_t L[26] = { 0x06, 0x11, 0x15, 0x09, 0x02, 0x14, 0x0B, 0x10, 0x04, 0x1E, 0x0D, 0x12, 0x07,
		0x05, 0x0F, 0x16, 0x1B, 0x0A, 0x08, 0x03, 0x0C, 0x18, 0x0E, 0x19, 0x1D, 0x13 };
	static const uint8_t D[10] = { 0x3F, 0x2F, 0x27, 0x23, 0x21, 0x20, 0x30, 0x38, 0x3C, 0x3E };
	if (c >= 'A' && c <= 'Z')
		return L[c - 'A'];
	if (c >= '0' && c <= '9')
		return D[c - '0'];
	return 0;                            /* a space */
}
static uint8_t code_len(uint8_t c) { uint8_t n = 0; while (c > 1u) { c >>= 1; n++; } return n; }

static void morse_tick(void)
{
	if (s_mo_ms > APP_TICK_MS) {
		s_mo_ms = (uint16_t)(s_mo_ms - APP_TICK_MS);
		return;
	}
	if (s_mo_on) {                       /* an element ends: a gap of one dot, or three at the character's end */
		uint8_t c = morse_code(MORSE_TEXT[s_mo_ch]);
		s_mo_on = false;
		FMTX_Key(false);
		if (++s_mo_el >= code_len(c)) {
			s_mo_el = 0;
			s_mo_ch = (uint8_t)((s_mo_ch + 1u) % (sizeof MORSE_TEXT - 1u));
			s_mo_ms = 3u * DOT_MS;
		} else
			s_mo_ms = DOT_MS;
		return;
	}
	uint8_t c = morse_code(MORSE_TEXT[s_mo_ch]);
	if (!c) {                            /* a space: seven dots in all (three already) */
		s_mo_ch = (uint8_t)((s_mo_ch + 1u) % (sizeof MORSE_TEXT - 1u));
		s_mo_ms = 4u * DOT_MS;
		return;
	}
	uint8_t n = code_len(c);
	bool dash = (c >> (n - 1u - s_mo_el)) & 1u;
	s_mo_on = true;
	FMTX_Key(true);
	s_mo_ms = (uint16_t)((dash ? 3u : 1u) * DOT_MS);
}

static void tx_text(void)
{
	static const char *const WHAT[] = { "CARRIER", "1KHZ TONE", "MORSE ID" };
	char *p = s_f.diag[0];
	p = APPS_PutInt((char *)copy_to(p, "ON AIR  PWR "), s_tx_pwr);
	*p = 0;
	copy(s_f.diag[1], WHAT[s_tx_what], sizeof s_f.diag[1]);
	p = (char *)copy_to(s_f.diag[2], "RATE ");
	p = APPS_PutInt(p, (int)FMTX_RateHz());
	p = (char *)copy_to(p, "  T ");
	p = APPS_PutInt(p, s_tx_s);
	*p = 0;
	copy(s_f.bottom, "0 RX = SOUND * # PWR", sizeof s_f.bottom);
	s_f.bottom_warn = true;
	s_f.ps[0] = s_f.rt[0] = 0;
}

static void tx_on(bool on)
{
	if (on) {
		if (s_khz < FMTX_MIN_KHZ || s_khz > FMTX_MAX_KHZ) {
			say("TX 87.5-108 MHZ ONLY", true);
			return;
		}
		FMRX_Close();
		s_ok = false;
		s_seek = false;
		s_view = VIEW_BARS;
		s_tx_s = s_tx_ms = 0;
		s_mo_ch = s_mo_el = 0;
		s_mo_ms = 0;
		s_mo_on = false;
		FMTX_SetAudio(s_tx_what, 1000);
		if (!FMTX_Open(s_khz, s_tx_pwr)) {
			say("FM TX DID NOT START", true);
			start(FMRX_DAC | FMRX_RX | FMRX_FAST);
			return;
		}
		s_tx = true;
		tx_text();
		draw(true);
	} else {
		FMTX_Close();
		s_tx = false;
		for (int i = 0; i < 3; i++)
			s_f.diag[i][0] = 0;
		start(FMRX_DAC | FMRX_RX | FMRX_FAST);
		draw(true);
	}
}
#endif

/* personal build (2026-12-19): read every 100 ms, as the SDR app's meter: up at once, down a quarter of the way;
 * the peak hold stays a second, then falls 2 a reading */
static uint8_t  s_lv_ms, s_pk_hold;

static void level(void)
{
	int r = FMRX_Rssi();
	/* negative and dBm-like on a radio (strong stations -40 and -30 on one NRFB, 2026-12-15): -100 empty, -20 full,
	 * as the main screen's WFM bar (app.c); a positive reading keeps the old 0-60 scale */
	int l = r > 0 ? r * 100 / 60 : r < 0 ? (r + 100) * 100 / 80 : 0;   /* 0: no reading */
	uint8_t v = (uint8_t)(l < 0 ? 0 : l > 100 ? 100 : l);

	s_f.level = v >= s_f.level ? v : (uint8_t)(s_f.level - (s_f.level - v + 3u) / 4u);
	if (s_f.level >= s_f.level_pk) {
		s_f.level_pk = s_f.level;
		s_pk_hold = 10u;
	} else if (s_pk_hold)
		s_pk_hold--;
	else
		s_f.level_pk = s_f.level_pk > s_f.level + 2u ? (uint8_t)(s_f.level_pk - 2u) : s_f.level;
	s_f.stereo = FMRX_Stereo();
}

/* ~LA (app/live.h): the frequency, the level and its peak (0-100), stereo, volume, seeking, the station's name, the song, the
 * program type, the call sign or PI, the station's time */
static const LiveFeature_t *s_live;
static void live(void)
{
	const LiveFeature_t *l = s_live;

	l->num((int32_t)(s_khz * 100u));
	l->num(s_f.level);
	l->num(s_f.level_pk);
	l->num(s_f.stereo);
	l->num(s_vol);
	l->num(s_seek);
	l->text(s_f.ps);
	l->text(s_text);
	l->text(s_f.pty);
	l->text(s_f.call);
	l->text(s_f.clock);
}

/* the rest of what the station says of itself, for a program on the computer (app/live.h ~LB) */
static void live_more(void)
{
	const LiveFeature_t *l = s_live;
	const RdsInfo_t *r = RDS_Info();
	uint32_t all = r->blocks_ok + r->blocks_bad;
	char t[12 * 5 + 1], *p = t;

	l->num(r->pi);
	l->num((r->pilot ? 1 : 0) | (r->sync ? 2 : 0) | (r->pi && r->tp ? 4 : 0) | (r->pi && r->ta ? 8 : 0) | (r->pi && r->ms ? 16 : 0));
	l->num(all < 40u ? -1 : (int32_t)(20u * r->blocks_ok / all) * 5);   /* in steps, or the line would change all the time */
	l->num(r->ecc);
	l->text(r->ptyn);
	for (unsigned i = 0; i < r->naf && i < 12u; i++) {
		if (p > t)
			*p++ = ' ';
		p = APPS_PutInt(p, 875 + r->af[i]);
	}
	*p = 0;
	l->text(t);
}

static bool act(char what, int32_t v)
{
	if (!s_ok || !(s_mode & FMRX_RX) || v < 0)
		return false;
	if (what == 'f' && (uint32_t)v >= FMRX_MIN_KHZ * 100u && (uint32_t)v <= FMRX_MAX_KHZ * 100u) {
		s_seek = false;
		tune((uint32_t)v / 100u);
	} else if (what == 'k') {
		s_seek = v != 0;
		s_seek_from = s_khz;
	} else if (what == 'v' && v <= 15)
		FMRX_SetVolume(s_vol = (uint8_t)v);
	else
		return false;
	hint();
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
	if (APP_FmKhz() >= FMRX_MIN_KHZ && APP_FmKhz() <= FMRX_MAX_KHZ)
		s_khz = APP_FmKhz();             /* where it was last (saved with the settings) */
	s_vol = gVfo.volume > 15u ? 15u : gVfo.volume;   /* the system's volume, as the main screen plays at */
	s_typed = 0;
	s_seek = false;
	s_ms = 0;
	s_msg_ms = 0;
	s_f = (UiFm_t){ 0 };
	s_f.vol = s_vol;
	s_ok = s_started = false;
	if (s_view != VIEW_DIAL)             /* the dial stays over a call or sleep (leave, then enter again) */
		s_view = VIEW_BARS;
	freq_text();
	last_try();
	copy(s_f.bottom, "STARTING...", sizeof s_f.bottom);
	s_f.bottom_warn = true;
	draw(true);
	RADIO_ProbeBegin();                  /* the BK4819 quiet: no squelch, no audio */
}

static void leave(void)
{
	if (s_live)
		s_live->app(0);
	APP_SetFm(s_khz, s_vol);
	gSystemIdle = 0;
	SYSTEM_SetTicksPerSec(0);
#if APP_FMTX_ENABLE
	if (s_tx) {
		FMTX_Close();
		s_tx = false;
	}
#endif
	FMRX_Close();
	FMRX_BeepPrepare();                  /* the DAC back to the key beeps */
	RADIO_ProbeEnd();
}

static AppsResult_t key(KEY_Code_t k)
{
	int d = KEY_Digit(k);

	if (!s_started) {                    /* the start screen */
		if (k == KEY_ACT_EXIT)
			return APPS_EXIT;
		if (k == KEY_ACT_MENU)
			start(FMRX_DAC | FMRX_RX | FMRX_FAST);   /* the receiver needs 96 MHz (fmrx.h) */
		else if (k == KEY_1)
			start(FMRX_RX | FMRX_FAST);
		else if (k == KEY_2)
			start(FMRX_DAC);
		return APPS_STAY;
	}
#if APP_FMTX_ENABLE
	if (k == KEY_0 && !s_typed) {        /* transmit / listen */
		tx_on(!s_tx);
		return APPS_STAY;
	}
	if (s_tx) {
		if (d >= 0 || (s_typed && (k == KEY_ACT_MENU || k == KEY_ACT_EXIT)) || k == KEY_ACT_UP || k == KEY_ACT_DOWN)
			;                            /* tuning, below */
		else if (k == KEY_ACT_EXIT)
			return APPS_EXIT;
		else {
			if (k == KEY_EQUALS) {
				s_tx_what = (uint8_t)((s_tx_what + 1u) % 3u);
				FMTX_SetAudio(s_tx_what, 0);
				FMTX_Key(false);
			} else if (k == KEY_STAR && s_tx_pwr > 0)
				s_tx_pwr--;
			else if (k == KEY_HASH && s_tx_pwr < FMTX_POWER_MAX)
				s_tx_pwr++;
			FMTX_SetPower(s_tx_pwr);
			tx_text();
			draw(false);
			return APPS_STAY;
		}
	}
#endif
	if ((k == KEY_ACT_AB && (s_mode & FMRX_RX))   /* the next view: the bars, the dial, all of RDS */
	    || (k == KEY_ACT_EXIT && (s_view == VIEW_RDS || (s_view == VIEW_DIAL && !s_typed)))) {   /* or back to the
	                                          * first; typed digits on the dial are dropped first, below */
		bool whole = s_view == VIEW_RDS || (k == KEY_ACT_AB && s_view == VIEW_DIAL);   /* from or to the RDS page */

		s_view = k == KEY_ACT_AB ? (uint8_t)((s_view + 1u) % 3u) : VIEW_BARS;
		if (!s_typed && !s_msg_ms)
			hint();                      /* the A/B key's word says the next view */
		draw(whole);                     /* between the bars and the dial only the panel and the bottom line change */
		return APPS_STAY;
	}
	if (!(s_mode & FMRX_RX) && d >= 0 && !APP_FMTX_ON())
		d = -1;                          /* tone test: no tuning */
	if (d >= 0) {
		s_seek = false;
		s_typed_v = s_typed ? s_typed_v * 10u + (uint32_t)d : (uint32_t)d;
		s_typed++;
		/* 4 digits from 100 MHz up ("1015"), 3 below ("885") */
		if (s_typed >= 4u || (s_typed == 3u && s_typed_v / 100u != 1u))
			typed_tune();
		else
			typed_text();
	} else if (s_typed && k == KEY_ACT_MENU)
		typed_tune();
	else if (k == KEY_ACT_MENU && s_ok && (s_mode & FMRX_RX)) {   /* playing: the system menu, the station going on */
		if (s_seek) {
			s_seek = false;              /* no ticks under the menu to step it */
			hint();
		}
		return APPS_MENU;
	}
	else if (s_typed && k == KEY_ACT_EXIT) {
		s_typed = 0;
		hint();
	} else if (k == KEY_ACT_EXIT)
		return APPS_EXIT;
	else if (k == KEY_ACT_UP || k == KEY_ACT_DOWN) {
		s_seek = false;
		tune(k == KEY_ACT_UP ? s_khz + FM_SEEK_STEP : s_khz - FM_SEEK_STEP);
		hint();
	} else if (k == KEY_EQUALS) {
		s_seek = !s_seek;
		s_seek_from = s_khz;
		hint();
	}                                    /* no volume keys: the knob sets it (personal build) */
	draw(false);
	return APPS_STAY;
}

/* RDS between ticks: the main loop's wait calls this over and over (driver/system.h gSystemIdle). Decoding more
 * often than every 10 ms decoded far more groups (Sean, 2026-11-27, when the ticks ran 9x fast by mistake). */
static bool s_rds_new;

static void idle_rds(void)
{
	if (s_ok && (s_mode & FMRX_RX) && RDS_Poll())
		s_rds_new = true;
}

static AppsResult_t tick(bool full)
{
	if (!s_started) {                    /* the receiver starts by itself on the first tick, after the screen is up
	                                      * (Sean, 2026-11-26: no key press to start it) */
		start(FMRX_DAC | FMRX_RX | FMRX_FAST);
		return APPS_STAY;
	}
#if APP_FMTX_ENABLE
	if (s_tx) {
		if (s_tx_what == FMTX_MORSE)
			morse_tick();
		if ((s_tx_ms = (uint16_t)(s_tx_ms + APP_TICK_MS)) >= 1000u) {
			s_tx_ms = 0;
			FMTX_Second();
			if (++s_tx_s >= TX_LIMIT_S) {
				tx_on(false);
				say("TX TIME LIMIT", true);
				return APPS_STAY;
			}
			tx_text();
			draw(false);
		}
		if (s_msg_ms && (s_msg_ms = s_msg_ms > APP_TICK_MS ? (uint16_t)(s_msg_ms - APP_TICK_MS) : 0) == 0)
			tx_text();
		if (full)
			draw(true);
		return APPS_STAY;
	}
#endif
	if (s_ok && !(s_mode & FMRX_RX))
		FMRX_ToneFill();
	if (s_ok && s_seek) {                /* one step a tick, stop on a station or after the whole band */
		uint32_t f = s_khz + FM_SEEK_STEP > FMRX_MAX_KHZ ? FMRX_MIN_KHZ : s_khz + FM_SEEK_STEP;
		s_khz = f;
		freq_text();
		if (FMRX_Tune(f) || f == s_seek_from) {
			s_seek = false;
			hint();
		}
		draw(false);
	}
	if (s_msg_ms && (s_msg_ms = s_msg_ms > APP_TICK_MS ? (uint16_t)(s_msg_ms - APP_TICK_MS) : 0) == 0)
		hint();
	if (s_ok)
		APP_SetFm(s_khz, s_vol);         /* saved once it stays put (app.c) */
	if (s_ok && (s_mode & FMRX_RX)) {    /* RDS: decode what the FM interrupt gathered; the text scrolls */
		bool redraw = false;
		gSystemIdle = idle_rds;
		BCAST_ClockCheck();             /* the timer's real rate (app/bcast.c) */
		if (!s_seek && (s_lv_ms = (uint8_t)(s_lv_ms + APP_TICK_MS)) >= 100u) {
			s_lv_ms = 0;
			level();                     /* the meter, 10 times a second */
		}
		if (RDS_Poll() || s_rds_new) {
			s_rds_new = false;
			rds_text();
			redraw = true;
		}
		redraw = text_tick() || redraw;
		if (s_rt_len > (s_ps_dyn ? 10u : 21u) && (s_rt_ms = (uint16_t)(s_rt_ms + APP_TICK_MS)) >= 400u) {
			s_rt_ms = 0;
			s_rt_off = (uint8_t)((s_rt_off + 1u) % (s_rt_len + 3u));
			rt_window();
			redraw = true;
		}
		if (redraw || s_view != VIEW_RDS)
			draw(false);                 /* BARS or WAVE move with the sound */
	}
	if ((s_ms = (uint16_t)(s_ms + APP_TICK_MS)) >= 1000u) {
		s_ms = 0;
		if (s_ps_quiet < 255u && ++s_ps_quiet == 20u)
			s_ps_flips = 0;              /* the name stayed 20 s: start counting again */
		if (s_ps_dyn && s_ps_quiet == 60u) {
			s_ps_dyn = false;            /* it stayed a minute: a name again */
			rt_window();
		}
		diag();
		if (s_ok && !s_seek && !(s_mode & FMRX_RX))
			level();
		draw(false);
	}
	if (full)
		draw(true);
	return APPS_STAY;
}

const AppDef_t APP_FM = { "FM RADIO", enter, key, tick, leave, false, false, "UP/DN   TUNE\n0-9     FREQUENCY\n=       SEEK ON/OFF\n" APP_FMTX_HELP "A/B     NEXT VIEW\nMENU    SYSTEM MENU\nEXIT    BACK, LEAVE", 0 };
#endif
