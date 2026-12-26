/* Open-UV5R-Mini: SDR (ENABLE_APP_SDR; an app of the external flash until 1.12): a panadapter for the UV-5R Mini, in the main screen's look. The band around a center frequency is swept and drawn
 * as a spectrum over a waterfall; a cursor picks a signal, and MENU listens to it in FM, NFM, AM or USB. Three views,
 * A/B from one to the next:
 *   PAN    the spectrum (live, average or peak hold), the squelch line, and the waterfall under it
 *   LIST   the strongest signals of the last sweeps: where, how strong, how long ago
 *   LEVEL  one frequency's level, big: S-meter, lowest, average, highest and their history (antennas, fox hunting)
 *
 * What the radio can do: the BK4819 gives a level (RSSI) for one frequency at a time, not IQ samples, so each of the
 * 64 columns is tuned and measured in turn (RADIO_ProbeRssi, 3.2 ms each: a sweep is about a quarter of a second). On
 * wide spans a column is the strongest of up to four looks across its width, as GLASS does. Listening stops the
 * sweep: the receiver is the system's own on the cursor's frequency (gVfo, RADIO_Apply), so each mode is heard as
 * the main screen hears it, and the VFO is put back as it was when the app is left. WFM (broadcast FM, 64-108 MHz) is
 * heard through the MCU's own FM receiver instead, as FM RADIO and the main screen's VFO hear it, while the BK4819 is
 * kept quiet; listening in 87.5-108 MHz in NFM or FM takes WFM by itself (1.6), for that frequency only: the mode
 * chosen is kept, and the tag shows the one heard (1.7).
 *
 * The tone a station sends (CTCSS or DCS) is read while listening, as the main screen does, and saved with V/M. The
 * memory channels are ticks in the line under the spectrum, blue, and frequencies skipped red: AUTO, 7 and 9 and
 * LIST pass them by. F (#, claimed from the radio) then a key gives its second job, as F does on the main screen.
 *
 * Colors: the radio's own theme (SYS_FEATURE_THEME), read when the app opens: the marked column blue with a white
 * arrow under it, the levels green, yellow and red as on the main screen. Receive only: PTT is claimed while the
 * app is open, so a press neither sends nor closes it.
 *
 * 1.8: F MENU leaves with the radio's VFO on the frequency (EXIT puts it back as before); F 2 and F 8 are the volume;
 * a listen that has been quiet for a second lets the sweep go on in short bursts between its listens, as the main
 * screen's SCOPE VIEW does; UP and DOWN tune by the VFO's channel step while listening (100 kHz in WFM); LIST has
 * four large rows; the top bar is the system's own, with the battery and the key lock; a call on the radio's own
 * frequency shows as CALL (F 5 goes there and listens); nothing is drawn when nobody has touched the radio for as
 * long as the backlight or SLEEP is set to, and from SLEEP's time on the sweep rests too; a close look is spread
 * over ticks, and only what changed is drawn. The app is over
 * 16 KB now: it runs from the big slot (48 KB), which every system it could run on already has. */
#define APP_SHORTCUTS "LIST,LEVEL,AUTO"  /* BUTTON MAP: SDR LIST, SDR LEVEL, SDR AUTO (enter) */
#include "app/userapp.h"
#include "app/appdata.h"
#include "app/input.h"
#include "app/keys.h"
#include "app/live.h"
#include "app/memory.h"
#include "app/scratch.h"
#include "driver/bk4819.h"
#include "driver/st7735s.h"
#include "driver/system.h"
#include "platform/jl_sdk/fmrx.h"
#include "radio/radio.h"
#include "radio/tones.h"
#include "store/channels.h"
#include "ui/helper.h"
#include "ui/screen_main.h"
#include "ui/textentry.h"
#include "ui/level.h"
#include "ui/theme.h"

/* ------------------------------------------------------------------------------------------- layout (128 x 128) */
#define N          64u                   /* columns, 2 px each */
#define BAR_H      11u                   /* the top bar */
#define FREQ_Y     13u                   /* the cursor's frequency, twice the size */
#define TAG_Y      31u                   /* mode, trace, AUTO; the level at the right */
#define PY         41u                   /* the spectrum: y 41-76 */
#define PH         36u
#define ARROW_Y    78u                   /* the arrow under the cursor's column, its base in the line at y 79 */
#define WF_Y       81u                   /* the waterfall: y 81-111 */
#define WF_ROWS    31u
#define LINE2_Y    113u                  /* the line over the bottom text */
#define BOT_Y      117u                  /* the bottom text: the band's ends and the span, or a note */

#define SETTLE_US  3200u                 /* as SPECTRUM and ENH SPECTRUM: what RADIO_ProbeRssi needs */
#define PROBES     3u                    /* looks a tick: about 10 ms */
#define RANGE      140                   /* the spectrum's height: 70 dB (raw RSSI is 0.5 dB) */
#define LIST_N     7u                    /* signals kept */
#define LIST_ROWS  4u                    /* of them shown, twice the size */
#define ROW_H      18u
#define HIST_N     62u
#define NOTE_MS    2000u
#define QUIET_MS   1500u                 /* AUTO: this long under the squelch and the sweep goes on */
#define SKIP_MS    30000u                /* AUTO: a signal left with 7 or 9 is not taken again this long */
#define SKIP_N     8u                    /* frequencies skipped for good (F 3), kept with the settings */
#define FN_MS      3000u                 /* F waits this long for its key */
#define TONE_MS    5000u                 /* the tone is looked for this long into a signal */
#define CH_A_TICK  24u                   /* memory channels read a tick, at the start: 999 in about half a second */
#define BC_LO      8750000u              /* 10 Hz: the broadcast band, WFM by itself, as the main screen's VFO */
#define BC_HI      10800000u
#define FM_LEVEL_MS 250u                 /* WFM: the FM receiver's level read this often */
#define BURST_N    14u                   /* looks in a burst of the sweep between listens: about 50 ms (app.c SPEC_BURST) */
#define BURST_MS   400u                  /* on the frequency, untouched, between two bursts (SPEC_DWELL_MS) */
#define BURST_QUIET_MS 1000u             /* and only once the squelch has been closed this long (SPEC_QUIET_MS) */
#define BURST_HOLD_MS 1000u              /* a level over the frequency's own floor holds a burst off this long at most */
#define AIR_LO     11800000u             /* 8.33 kHz channels, as the personal build's main screen: VFO step 2.5 kHz here */
#define AIR_HI     13700000u

void BCAST_ClockCheck(void);             /* app/bcast.h: the timer's real rate while the FM receiver runs */

enum { V_PAN, V_LIST, V_LEVEL, V_COUNT };
enum { M_NFM, M_FM, M_AM, M_USB, M_WFM, M_COUNT };
enum { T_LIVE, T_AVG, T_PEAK, T_COUNT };

static const char *const VIEW_NAME[V_COUNT] = { "PAN", "LIST", "LEVEL" };
static const char *const MODE_NAME[M_COUNT] = { "NFM", "FM", "AM", "USB", "WFM" };
static const char *const TRACE_NAME[T_COUNT] = { "LIVE", "AVG", "PEAK" };
/* a column's width, 10 Hz: 1 kHz to 2.5 MHz, so the span is 64 kHz to 160 MHz */
static const uint32_t STEPS[] = { 100, 250, 500, 625, 1000, 1250, 2500, 5000, 6250, 10000, 25000, 31250, 50000, 100000,
	250000 };
#define STEP_N ((uint8_t)(sizeof STEPS / sizeof STEPS[0]))

/* F 4 and F 6: the bands, each with a span and the mode it is heard in (STEPS: 6250 is 4 MHz, 31250 is 20 MHz) */
typedef struct { const char *name; uint32_t center; uint8_t step, mode; } Band_t;
static const Band_t BANDS[] = {
	{ "2M 144-148",     14600000u,  8, M_NFM },
	{ "70CM 432-448",   44000000u, 10, M_NFM },
	{ "AIR 118-138",    12800000u, 11, M_AM },
	{ "MARINE 156-162", 15900000u,  9, M_FM },
	{ "WEATHER 162.4",  16247500u,  3, M_FM },
	{ "FRS GMRS 462",   46500000u,  9, M_FM },
	{ "FM BCAST 88-108", 9800000u, 11, M_FM },   /* heard in WFM there by itself */
};
#define BAND_N ((uint8_t)(sizeof BANDS / sizeof BANDS[0]))

/* ------------------------------------------------------------------------------------------- state */
typedef struct {                         /* kept in the app's own flash record (SYS_FEATURE_STORE) */
	uint32_t center;
	uint8_t  step, mode, trace, autol, view, sq;   /* sq: the squelch line, dBm + 160 */
	uint8_t  band, spare;                /* band: the last of BANDS chosen */
	uint32_t skip[SKIP_N];               /* skipped frequencies, 10 Hz; 0 empty; the newest first */
} Conf_t;
#define CONF_KEY 0x53445232u             /* "SDR2" (SDR1 had no skips, and other steps) */


static Conf_t   s_c;
/* seen: gAppsUptimeMs when last over the squelch; mode: the one chosen then (MENU in LIST hears it in that) */
typedef struct { uint32_t f, seen; uint16_t raw; uint8_t mode; } Sig_t;

/* the big parts, in the system's scratch RAM while the app is open (apps have 1536 bytes of their own) */
typedef struct {
	uint16_t raw[N];                     /* the last sweep, raw RSSI; 0: no reading (outside the radio's range) */
	uint16_t avg[N];                     /* times 4 */
	uint16_t pk[N];                      /* the peak hold */
	uint8_t  h[N];                       /* what is drawn: the level's height; 0xFF: drawn again */
	uint8_t  ph[N];                      /* and the rest of it: the peak dot's height, bit 6 a bright top, bit 7 the cursor */
	uint16_t v[48];                      /* a close look's readings (rf_step) */
	uint32_t rowsig[LIST_ROWS];          /* LIST: what each row shows (draw_list); 0 empty, ~0 drawn again */
	uint16_t hd[HIST_N];                 /* LEVEL: the history's columns as drawn, the sample + 1; 0 drawn again */
	uint8_t  off[N];                     /* where in the column its strongest look was, 64ths of its width */
	uint16_t last[N];                    /* wide columns: the sweep before's reading (sweep_tick) */
	uint8_t  wf[WF_ROWS][N / 2u];        /* 4 bits a column, s_wf_top the newest row */
	Sig_t    list[LIST_N];
	uint8_t  hist[HIST_N];               /* LEVEL: dBm + 160 a sample */
	uint32_t chf[CHANNEL_COUNT];         /* the memory channels' frequencies, read a few a tick at the start */
	uint16_t o_raw[N], o_avg[N], o_pk[N];   /* zoom: the picture as it was, to rescale from */
	uint8_t  o_wf[WF_ROWS][N / 2u];
} Big_t;
static Big_t   *B;
static uint8_t  s_wf_top;
static uint8_t  s_bin, s_sub, s_cur;     /* the sweep's column and its look; the cursor */
static uint16_t s_best;                  /* the column's strongest look so far */
static uint8_t  s_boff, s_swp;           /* where that look was (64ths of the column); the sweeps counted */
static int16_t  s_floor = -1;            /* the noise floor, raw, smoothed */
static uint8_t  s_sel;                   /* LIST's row */
static uint8_t  s_hist_n;
static uint16_t s_lo, s_hi;
static uint32_t s_sum, s_cnt;
static uint16_t s_hist_ms, s_settle_ms;   /* settle: the first readings after tuning are left out */
static bool     s_hist_dirty;            /* LEVEL: a sample was added, the history is drawn again */
static uint16_t s_list_ms;               /* LIST: looked at again once a second (the ages) */

static bool     s_listen, s_auto_live;
static bool     s_fmrx;                  /* listening in WFM: the FM receiver is on */
static bool     s_nofm;                  /* the FM receiver did not start: wide FM on the BK4819 instead */
static uint16_t s_fm_raw, s_fm_ms;       /* WFM: its level as the BK4819's RSSI would read (0.5 dB), and when read */
static uint32_t s_listen_f;
static uint16_t s_quiet_ms;
static uint32_t s_skip_f, s_skip_ms;
static Vfo_t    s_vfo;                   /* the VFO as it was: put back on leaving */
static uint32_t s_tune;                  /* F MENU: leaving with the VFO on this frequency */
static uint32_t s_exact;                 /* the radio's own frequency, or one typed: listened to as it is, not snapped */
static uint16_t s_q_ms, s_b_ms, s_own;   /* bursts: the squelch closed for, since the last one; the frequency's floor (8ths) */
static uint16_t s_sq_open;               /* the radio's own squelch: the level it opens at on the VFO (raw), 0 unknown */
static bool     s_call;                  /* a signal on the radio's own frequency */
static uint8_t  s_call_n;                /* sweeps in a row it was seen */
static uint32_t s_idle_ms, s_idle_lim;   /* since the last key; the screen is taken for dark after s_idle_lim (0 never) */
static uint32_t s_hold_lim;              /* and the radio for asleep after this (SLEEP's time; 0 never) */
static bool     s_dark;                  /* idle: nothing is drawn; the sweep goes on and is kept */
static bool     s_held;                  /* idle past SLEEP's time: the sweep held too (AUTO: slow) */
static uint8_t  s_slow;
static uint8_t  s_sq_h;                  /* the squelch line's height as the columns have it drawn */

static uint16_t s_ch_read, s_ch_n;       /* channels read so far; frequencies in B->chf */
static uint32_t s_chm[2], s_skm[2];      /* the columns with a channel, and skipped, one bit each */
static bool     s_marks_dirty;
static bool     s_frozen;                /* F 1: the sweep stops, the picture stays */

static const InputFeature_t *s_in;       /* the F key, claimed; 0 on a system without it */
static bool     s_lock;                  /* the radio's key lock is on (the menu feature; false where it cannot be read) */
#ifdef SYS_FEATURE_MENU
static const MenuFeature_t *s_menu;      /* system 1.0.26 on: the key lock, BACKLIGHT and SLEEP */
#endif
static bool     s_fn;                    /* F pressed: the next key does its second job */
static bool     s_sq_hold;               /* F UP or DOWN still held: its repeats step the squelch too */
static uint32_t s_saved;                 /* the settings as loaded (conf_sum): saved on leaving only when changed */
static uint16_t s_fn_ms;

static uint16_t s_tone;                  /* the tone heard on this frequency (radio/tones.h); 0 none yet */
static uint16_t s_tone_last, s_tone_ms, s_tone_poll;
static uint8_t  s_tone_same;
static bool     s_tone_on;               /* the chip's sub-audio scan turned on by us */

static char     s_typed[9];              /* = then digits: MMM DDDDD */
static uint8_t  s_typed_n;
static bool     s_typing;

static char     s_note[22];
static uint16_t s_note_ms, s_note_color;
static uint16_t s_draw_ms;
static bool     s_redraw_text, s_wf_dirty;

/* the theme's ten colors, and the waterfall's sixteen from them */
static uint16_t C[THEME_COUNT + 4u];
static uint16_t s_pal[16];
#define C_BG     C[THEME_BG]
#define C_BAR    C[THEME_BAR]
#define C_TEXT   C[THEME_TEXT]
#define C_DIM    C[THEME_DIM]
#define C_SOFT   C[THEME_COUNT + 3u]     /* small text: light blue, as the system's (grays are lost from the side on this LCD) */
#define C_FAINT  C[THEME_FAINT]
#define C_ACCENT C[THEME_ACCENT]
#define C_INFO   C[THEME_INFO]
#define C_RX     C[THEME_RX]
#define C_TX     C[THEME_TX]
#define C_WARN   C[THEME_WARN]
#define C_BODY   C[THEME_COUNT]          /* the spectrum's body, the cursor column's upper part, the squelch line */
#define C_CURBG  C[THEME_COUNT + 1u]
#define C_SQ     C[THEME_COUNT + 2u]
#define DIST(a, b) ((a) > (b) ? (a) - (b) : (b) - (a))

/* ------------------------------------------------------------------------------------------- small helpers */
/* num/den of the way from b to a, per RGB565 channel (screen_main.c's mix) */
static uint16_t mix(uint16_t b, uint16_t a, int num, int den)
{
	static const uint16_t MASK[3] = { 0xF800, 0x07E0, 0x001F };
	uint16_t out = 0;

	for (unsigned i = 0; i < 3; i++) {
		int cb = b & MASK[i], ca = a & MASK[i];
		out |= (uint16_t)((cb + (ca - cb) * num / den) & MASK[i]);
	}
	return out;
}

static unsigned len_of(const char *t)
{
	unsigned n = 0;
	while (t[n])
		n++;
	return n;
}

static char *put(char *o, const char *t)
{
	while (*t)
		*o++ = *t++;
	*o = 0;
	return o;
}

static char *put_num(char *o, int v)
{
	char t[8];
	unsigned n = 0, m = (unsigned)(v < 0 ? -v : v);

	if (v < 0)
		*o++ = '-';
	do
		t[n++] = (char)('0' + m % 10u);
	while ((m /= 10u) && n < sizeof t);
	while (n)
		*o++ = t[--n];
	*o = 0;
	return o;
}

/* the system's own badge (revision 4 of the theme's table, the Island edition), or NULL: this app's, below */
static const ThemeFeature_t *sys_tag(void)
{
#if THEME_FEATURE_REV >= 4u
	return (const ThemeFeature_t *)SYS_Feature(SYS_FEATURE_THEME, 4u);
#else
	return 0;
#endif
}

/* how wide a badge is */
static uint8_t tag_w(const char *t)
{
#if THEME_FEATURE_REV >= 4u
	if (sys_tag())
		return sys_tag()->tag_w(t);
#endif
	return (uint8_t)(6u * len_of(t) + 3u);
}

/* A tag: text in a filled pill, 9 px high, the corners rounded off (the main screen's pill) */
static uint8_t pill_in(uint8_t x, uint8_t y, const char *text, uint16_t fill, uint16_t fg, uint16_t around)
{
	uint8_t w = tag_w(text);

	if (x + w > LCD_WIDTH)
		return x;
#if THEME_FEATURE_REV >= 4u
	if (sys_tag())
		return (uint8_t)(sys_tag()->tag(x, y, text, fill, fg, around) + 3u);
#endif
	ST7735S_FillRect(x, y, w, 9, fill);
	UI_PrintString(text, (uint8_t)(x + 2), (uint8_t)(y + 1), fg, fill, 1);
	ST7735S_FillRect(x, y, 1, 1, around);
	ST7735S_FillRect((uint8_t)(x + w - 1), y, 1, 1, around);
	ST7735S_FillRect(x, (uint8_t)(y + 8), 1, 1, around);
	ST7735S_FillRect((uint8_t)(x + w - 1), (uint8_t)(y + 8), 1, 1, around);
	return (uint8_t)(x + w + 3);
}

static uint8_t pill(uint8_t x, uint8_t y, const char *text, uint16_t fill, uint16_t around)
{
	return pill_in(x, y, text, fill, C_BG, around);
}

static int dbm_of(uint16_t raw) { return (int)raw / 2 - 160; }

/* the level's color, as the main screen's signal */
static uint16_t level_color(int dbm) { return LEVEL_Color(dbm, C_TX, C_WARN, C_RX); }

/* "S9+10", "S7" */
static char *s_units(char *o, int dbm)
{
	int su = (dbm + 147) / 6;

	*o++ = 'S';
	*o++ = (char)('0' + (su < 0 ? 0 : su > 9 ? 9 : su));
	if (dbm > -93 + 9) {
		int over = (dbm + 93) / 10 * 10;
		*o++ = '+';
		o = put_num(o, over > 60 ? 60 : over);
	}
	*o = 0;
	return o;
}

/* a width in 10 Hz as "12.5K", "800K", "1.6M", "160M" */
static char *khz_text(char *o, uint32_t w)
{
	if (w >= 100000u) {                  /* 1 MHz and up */
		o = put_num(o, (int)(w / 100000u));
		if (w < 1000000u && w % 100000u >= 10000u) {
			*o++ = '.';
			*o++ = (char)('0' + w / 10000u % 10u);
		}
		*o++ = 'M';
	} else {
		o = put_num(o, (int)(w / 100u));
		if (w % 100u) {
			*o++ = '.';
			*o++ = (char)('0' + w / 10u % 10u);
			if (w % 10u)
				*o++ = (char)('0' + w % 10u);
		}
		*o++ = 'K';
	}
	*o = 0;
	return o;
}

/* "145.520" from 10 Hz: MHz with three decimals, for the band's ends */
static char *mhz3(char *o, uint32_t f)
{
	o = put_num(o, (int)(f / 100000u));
	*o++ = '.';
	*o++ = (char)('0' + f / 10000u % 10u);
	*o++ = (char)('0' + f / 1000u % 10u);
	*o++ = (char)('0' + f / 100u % 10u);
	*o = 0;
	return o;
}

static void note(const char *t, uint16_t color)
{
	unsigned i = 0;
	for (; t[i] && i < sizeof s_note - 1u; i++)
		s_note[i] = t[i];
	s_note[i] = 0;
	s_note_ms = NOTE_MS;
	s_note_color = color;
	s_redraw_text = true;
}

/* ------------------------------------------------------------------------------------------- the band */
static uint32_t step_w(void) { return STEPS[s_c.step]; }
static uint32_t span_w(void) { return step_w() * N; }
static uint32_t left_f(void) { return s_c.center - step_w() * (N / 2u); }
static uint32_t freq_at(unsigned i) { return left_f() + step_w() * i; }
static uint32_t cursor_f(void) { return s_listen ? s_listen_f : freq_at(s_cur); }

static void fit_center(void)
{
	uint32_t half = step_w() * (N / 2u);

	if (s_c.center < FREQ_MIN + half)
		s_c.center = FREQ_MIN + half;
	if (s_c.center > FREQ_MAX - half)
		s_c.center = FREQ_MAX - half;
}

static void traces_reset(void)
{
	for (unsigned i = 0; i < N; i++) {
		B->raw[i] = B->avg[i] = B->pk[i] = B->last[i] = 0;
		B->h[i] = 0xFF;                  /* drawn again */
	}
	memset(B->wf, 0, sizeof B->wf);
	s_bin = s_sub = 0;
	s_best = 0;                          /* the floor is kept: the last one is a better guess than none */
	s_wf_dirty = true;
	s_marks_dirty = true;
	s_frozen = false;
}

/* a skipped frequency in [f, f + w), or within 2.5 kHz of f */
static bool skip_in(uint32_t f, uint32_t w)
{
	for (unsigned k = 0; k < SKIP_N && s_c.skip[k]; k++) {
		uint32_t x = s_c.skip[k];
		if ((x >= f && x < f + w) || DIST(x, f) <= 250u)
			return true;
	}
	return false;
}

/* AUTO passes f by: skipped, or left with 7, 9 or MENU a short while ago */
static bool passed(uint32_t f, uint32_t w)
{
	return skip_in(f, w) || (s_skip_ms && DIST(f, s_skip_f) <= (step_w() > 250u ? step_w() : 250u));
}

static bool col_skipped(unsigned i) { return skip_in(freq_at(i), step_w()); }

#define BIT(m, i) ((m)[(i) >> 5] >> ((i) & 31u) & 1u)

/* which columns have a memory channel, and which are skipped */
static void marks(void)
{
	uint32_t l = left_f(), w = step_w();

	s_chm[0] = s_chm[1] = s_skm[0] = s_skm[1] = 0;
	for (unsigned n = 0; n < s_ch_n; n++) {
		uint32_t f = B->chf[n];
		if (f >= l && f - l < w * N) {
			unsigned i = (f - l) / w;
			s_chm[i >> 5] |= 1u << (i & 31u);
		}
	}
	for (unsigned i = 0; i < N; i++)
		if (col_skipped(i))
			s_skm[i >> 5] |= 1u << (i & 31u);
	s_marks_dirty = false;
}

/* the shown value of column i, by the trace */
static uint16_t shown_raw(unsigned i)
{
	return s_c.trace == T_PEAK ? B->pk[i] : s_c.trace == T_AVG ? (uint16_t)(B->avg[i] / 4u) : B->raw[i];
}

static int bottom_raw(void) { return (s_floor < 0 ? 100 : s_floor) - 10; }   /* 5 dB under the floor */

static uint8_t height_of(uint16_t raw)
{
	int h;

	if (!raw)
		return 0;
	h = ((int)raw - bottom_raw()) * (int)PH / RANGE;
	return (uint8_t)(h < 1 ? 1 : h > (int)PH ? PH : h);
}

/* ------------------------------------------------------------------------------------------- drawing */
static void palette(void)
{
	const ThemeFeature_t *t = (const ThemeFeature_t *)SYS_Feature(SYS_FEATURE_THEME, 1);
	static const uint16_t DEF[THEME_COUNT] = { THEME_DEFAULT_BG, THEME_DEFAULT_BAR, THEME_DEFAULT_TEXT, THEME_DEFAULT_DIM,
		THEME_DEFAULT_FAINT, THEME_DEFAULT_ACCENT, THEME_DEFAULT_INFO, THEME_DEFAULT_RX, THEME_DEFAULT_TX, THEME_DEFAULT_WARN };
	uint16_t stop[7];

	for (unsigned i = 0; i < THEME_COUNT; i++)
		C[i] = t && t->size >= 8u && t->get ? t->get(i) : DEF[i];
	C_SOFT = mix(C_INFO, C_TEXT, 1, 4);
	C_BODY = mix(C_BG, C_RX, 1, 3);
	C_CURBG = mix(C_BG, C_ACCENT, 1, 2);
	C_SQ = mix(C_BG, C_WARN, 2, 3);
	/* the waterfall: the background, through the theme's blue and light blue, yellow and red, to white */
	stop[0] = C_BG;
	stop[1] = mix(C_BG, C_ACCENT, 2, 5);
	stop[2] = C_ACCENT;
	stop[3] = C_INFO;
	stop[4] = C_WARN;
	stop[5] = C_TX;
	stop[6] = C_TEXT;
	for (unsigned k = 0; k < 16u; k++) {
		unsigned pos = k * 6u * 256u / 15u, i = pos >> 8, f = pos & 255u;
		s_pal[k] = i >= 6u ? stop[6] : mix(stop[i], stop[i + 1u], (int)f, 256);
	}
}

/* What the bar and the tags last showed: they are drawn again only when it changes. Wiped and drawn ten times a
 * second while listening, they flashed. ~0: drawn next time whatever it is (after the screen was cleared). */
static uint32_t s_bar_sig = ~0u, s_tags_sig = ~0u;
static uint8_t  s_tags_x;                /* where the pills end: the level is drawn right of it */
static uint16_t s_tags_lvl;              /* the level drawn there (raw / 2); 0xFFFF: drawn again */

/* the mode f is heard in: the one chosen, but WFM for FM and NFM in the broadcast band, and FM for WFM where the FM
 * receiver does not reach, or did not start */
static uint8_t eff_mode(uint32_t f)
{
	uint8_t m = s_c.mode;

	if (m != M_AM && m != M_USB) {
		if (s_nofm || f < FMRX_MIN_KHZ * 100u || f > FMRX_MAX_KHZ * 100u)
			m = m == M_WFM ? M_FM : m;
		else if (f >= BC_LO && f <= BC_HI)
			m = M_WFM;
	}
	return m;
}

/* the level heard, raw: the FM receiver's in WFM (the BK4819 is quiet then, and its reading an old one) */
static uint16_t listen_raw(void) { return s_fmrx ? s_fm_raw : RADIO_Rssi(); }

/* The top bar is the system's own (UI_TitleBar): it draws the battery, the key lock's padlock and its own sign at
 * the left, and keeps them current. Ours in it: the view's name, the state in a pill that ends where the bar's own
 * right text would (before the padlock when the keys are locked), and F at the left, where the system has it, while
 * it waits for its key. "SDR " goes from the name when the pill would run into it. */
static void draw_bar(void)
{
	static const char *const ST[] = { "SWEEP", "HOLD", "LISTEN", "RX", "IDLE" };
	char t[12];
	uint8_t x, st;
	uint16_t fill, bar;
	bool open = s_listen && (s_fmrx ? s_fm_raw >= s_c.sq * 2u : RADIO_State() == RADIO_RX_OPEN);
	uint32_t sig;

	st = s_dark ? 4u : s_listen ? (open ? 3u : 2u) : s_frozen ? 1u : 0u;
	sig = (uint32_t)s_c.view | (uint32_t)st << 4 | (uint32_t)s_fn << 8 | (uint32_t)s_lock << 9;
	if (sig == s_bar_sig)
		return;
	s_bar_sig = sig;
	fill = st == 0u ? C_ACCENT : st == 1u ? C_WARN : st == 3u ? C_RX : C_DIM;
	x = (uint8_t)((s_lock ? 90u : UI_BAR_RIGHT_END - 1u) - tag_w(ST[st]));
	put(put(t, "SDR "), VIEW_NAME[s_c.view]);
	UI_TitleBar(12u + 6u * len_of(t) + 2u <= x ? t : t + 4, "");
	bar = sys_tag() ? C_BG : C_BAR;      /* the Island edition's bar is in the background's color */
	pill(x, 1, ST[st], fill, bar);
	if (s_fn) {                          /* F waits for its key: the system's yellow tag, in its place */
		pill(sys_tag() ? 0 : 1, 1, "F", C_WARN, bar);
	}
}

/* as the main screen has it: "145.50" large, "000" small on its baseline (an 8.33 kHz airband "118.00" and "833") */
static void draw_freq(void)
{
	char b[12], big[7];
	unsigned n;
	uint8_t sx = 2u + 6u * 12u;

	if (s_typing) {
		unsigned i = 0, k = 0;
		for (; i < 9u; i++)
			b[i] = i == 3u ? '.' : k < s_typed_n ? s_typed[k++] : '_';
		b[9] = 0;
	} else
		UI_FormatFreq(b, cursor_f());
	for (n = 0; n < 6u; n++)
		big[n] = b[n];
	big[6] = 0;
	n = len_of(b + 6);
	UI_PrintString(big, 2, FREQ_Y, s_typing ? C_WARN : C_TEXT, C_BG, 2);
	ST7735S_FillRect(sx, FREQ_Y - 2u, LCD_WIDTH - sx, 11, C_BG);
	/* the unit over the small digits. The system's badge in the background's color has small letters; its 3 columns
	 * beside them are empty, so CALL may cover the last ones */
	if (sys_tag())
		pill_in((uint8_t)(sx - 2u), FREQ_Y - 1u, "MHz", C_BG, C_SOFT, C_BG);
	else
		UI_PrintString("MHZ", sx, FREQ_Y, C_SOFT, C_BG, 1);
	/* a signal on the radio's own frequency (call_check): F 5 goes there. Not while that is the one heard: the sweep
	 * that would take the mark away may not run then (LEVEL, WFM) */
	if (s_call && !(s_listen && DIST(s_listen_f, s_vfo.freq) <= 1250u))
		pill((uint8_t)(LCD_WIDTH - 1u - tag_w("CALL")), FREQ_Y - 1u, "CALL", C_RX, C_BG);
	UI_PrintString(b + 6, sx, FREQ_Y + 9u, s_typing ? C_WARN : C_TEXT, C_BG, 1);
	ST7735S_FillRect((uint8_t)(sx + 6u * n), FREQ_Y + 9u, (uint8_t)(LCD_WIDTH - sx - 6u * n), 8, C_BG);
}

/* the level at the cursor, raw: the receiver's own while listening, else the last sweep's */
static uint16_t cursor_raw(void) { return s_listen ? listen_raw() : B->raw[s_cur]; }

/* a pill's width with the gap after it */
static unsigned pill_w(const char *t) { return tag_w(t) + 3u; }

static const char *const TRACE_SHORT[T_COUNT] = { "", "AV", "PK" };
static const char *trace_tag(unsigned v) { return v ? TRACE_SHORT[s_c.trace] : TRACE_NAME[s_c.trace]; }
static const char *auto_tag(unsigned v) { return v > 1u ? "A" : "AUTO"; }

static void draw_tags(void)
{
	char b[16], tb[8], *o;
	uint8_t x = 2, tx;
	uint16_t raw = cursor_raw();
	uint16_t tone = s_listen ? s_tone : 0u;
	uint8_t mode = eff_mode(cursor_f());
	uint32_t sig = (uint32_t)mode | (uint32_t)s_c.trace << 3 | (uint32_t)(s_c.autol != 0) << 5 | (uint32_t)tone << 8;

	if (sig != s_tags_sig) {             /* the pills: only when one of them changes */
		unsigned v = 0;

		s_tags_sig = sig;
		tb[0] = 0;
		if (tone)
			TONE_Format(tb, tone);
		/* the level keeps its place at the right (four characters, "-105"): when the pills would run into it the
		 * trace's is shortened (PK, AV), then AUTO's (A) */
		while (v < 2u && 2u + pill_w(MODE_NAME[mode]) + (s_c.trace != T_LIVE ? pill_w(trace_tag(v)) : 0u)
		       + (s_c.autol ? pill_w(auto_tag(v)) : 0u) + (tone ? pill_w(tb) : 0u) > LCD_WIDTH - 2u - 24u)
			v++;
		ST7735S_FillRect(0, TAG_Y - 1u, LCD_WIDTH, 11, C_BG);
		x = pill(x, TAG_Y, MODE_NAME[mode], C_INFO, C_BG);
		if (s_c.trace != T_LIVE)
			x = pill(x, TAG_Y, trace_tag(v), C_DIM, C_BG);
		if (s_c.autol)
			x = pill(x, TAG_Y, auto_tag(v), C_ACCENT, C_BG);
		if (tone)                        /* the station's tone */
			x = pill(x, TAG_Y, tb, C_WARN, C_BG);
		s_tags_x = x;
		s_tags_lvl = 0xFFFF;
	}
	if (raw / 2u == s_tags_lvl)          /* the same number: left as it is */
		return;
	s_tags_lvl = raw / 2u;
	x = s_tags_x;
	/* the level, over itself: only what it no longer covers is cleared */
	b[0] = 0;
	if (raw && s_c.view != V_LEVEL) {    /* LEVEL has it big: not twice */
		o = put_num(b, dbm_of(raw));
		if ((unsigned)(LCD_WIDTH - 2u - x) >= 6u * (len_of(b) + 3u))
			put(o, "dBm");
	}
	tx = (uint8_t)(LCD_WIDTH - 2u - 6u * len_of(b));
	if (tx > x)
		ST7735S_FillRect(x, TAG_Y, (uint8_t)(tx - x), 9, C_BG);
	if (b[0]) {
		ST7735S_FillRect(tx, TAG_Y, (uint8_t)(LCD_WIDTH - tx), 1, C_BG);
		UI_PrintString(b, tx, (uint8_t)(TAG_Y + 1u), level_color(dbm_of(raw)), C_BG, 1);
	}
}

static uint8_t sq_height(void) { return height_of(s_c.sq * 2u); }

/* column i of the spectrum: its level (a green body, its top line bright), the peak hold as a gray dot, the squelch
 * line in yellow; the cursor's column blue, solid to the top half bright. Only when it is not what stands there
 * already (B->h, B->ph): most columns of a sweep read as they did. */
static void draw_col(unsigned i)
{
	/* the peak dot only where something stood 6 dB over the floor: on noise alone the dots would scatter into a
	 * broken line over the spectrum */
	int fl = s_floor < 0 ? 100 : s_floor;
	uint8_t x = (uint8_t)(2u * i), h = height_of(shown_raw(i));
	uint8_t ph = s_c.trace == T_LIVE && (int)B->pk[i] >= fl + 12 ? height_of(B->pk[i]) : 0;
	uint8_t sq = sq_height(), top;
	bool cur = i == s_cur && s_c.view == V_PAN;
	uint16_t above = cur ? C_CURBG : C_BG;
	uint16_t body = cur ? C_ACCENT : C_BODY;
	bool none = !B->raw[i] && s_c.trace == T_LIVE;
	/* the top edge bright only where something stands 6 dB over the floor: the noise stays a quiet dark band */
	bool lit = (int)shown_raw(i) >= fl + 12;
	uint16_t peak = cur ? C_TEXT : lit ? C_RX : body;
	uint8_t sig;

	if (none)
		h = 0;
	sig = (uint8_t)((ph > PH ? PH : ph) | (lit ? 0x40u : 0u) | (cur ? 0x80u : 0u));
	if (B->h[i] == h && B->ph[i] == sig)
		return;
	B->ph[i] = sig;
	top = (uint8_t)(PY + PH - h);
	if (h < PH)
		ST7735S_FillRect(x, PY, 2, (uint8_t)(PH - h), above);
	if (h) {
		ST7735S_FillRect(x, top, 2, 1, peak);
		if (h > 1u)
			ST7735S_FillRect(x, (uint8_t)(top + 1u), 2, (uint8_t)(h - 1u), body);
	} else
		ST7735S_FillRect(x, (uint8_t)(PY + PH - 1u), 2, 1, C_FAINT);   /* the floor */
	if (!cur && ph > h && ph <= PH)
		ST7735S_FillRect(x, (uint8_t)(PY + PH - ph), 2, 1, C_DIM);
	if (sq && sq <= PH && !cur)
		ST7735S_FillRect(x, (uint8_t)(PY + PH - sq), 2, 1, C_SQ);   /* one color across: solid */
	B->h[i] = h;
}

static void draw_arrow(void)
{
	ST7735S_FillRect(0, ARROW_Y, LCD_WIDTH, 1, C_BG);
	ST7735S_FillRect(0, ARROW_Y + 1u, LCD_WIDTH, 1, C_BAR);
	if (s_c.view == V_PAN) {             /* white, its point one row under the panel, its base set into the line */
		uint8_t mx = (uint8_t)(2u * s_cur);
		if (s_marks_dirty)
			marks();
		for (unsigned i = 0; i < N; i++)   /* the ticks: a memory channel blue, skipped red */
			if (BIT(s_skm, i) || BIT(s_chm, i))
				ST7735S_FillRect((uint8_t)(2u * i), ARROW_Y, 2, 2, BIT(s_skm, i) ? C_TX : C_INFO);
		if (s_call && s_vfo.freq >= left_f() && s_vfo.freq - left_f() < span_w())   /* the call: a green tick */
			ST7735S_FillRect((uint8_t)(2u * ((s_vfo.freq - left_f()) / step_w())), ARROW_Y, 2, 2, C_RX);
		/* on a tick it takes the tick's color, so the tick is not lost under it */
		uint16_t ac = BIT(s_skm, s_cur) ? C_TX : BIT(s_chm, s_cur) ? C_INFO : C_TEXT;
		ST7735S_FillRect(mx, ARROW_Y, 2, 1, ac);
		ST7735S_FillRect(mx ? (uint8_t)(mx - 1u) : 0u, ARROW_Y + 1u, mx ? 4u : 3u, 1, ac);
	}
}

static void draw_waterfall(void)
{
	s_wf_dirty = false;
	ST7735S_SetWindow(0, WF_Y, LCD_WIDTH, WF_ROWS);
	for (unsigned y = 0; y < WF_ROWS; y++) {
		const uint8_t *r = B->wf[(s_wf_top + y) % WF_ROWS];
		for (unsigned i = 0; i < N; i++) {
			uint16_t c = s_pal[i & 1u ? r[i / 2u] >> 4 : r[i / 2u] & 15u];
			ST7735S_PushPixel(c);
			ST7735S_PushPixel(c);
		}
	}
	ST7735S_End();
}

static uint32_t chan_w(uint32_t f);

static void draw_bottom(void)
{
	char b[24], *o;

	ST7735S_FillRect(0, BOT_Y - 1u, LCD_WIDTH, 10, C_BG);
	if (s_dark) {                        /* drawn once as the app goes idle, and once as the sweep stops: what a
		                                  * screen that is still lit shows */
		const char *t = !s_held ? "IDLE: SCREEN RESTS" : s_c.autol ? "IDLE: AUTO LISTENS ON" : "IDLE: ANY KEY SWEEPS";
		UI_PrintString(t, (uint8_t)((LCD_WIDTH - 6u * len_of(t)) / 2u), BOT_Y, C_SOFT, C_BG, 1);
		return;
	}
	if (s_note_ms) {
		UI_PrintString(s_note, (uint8_t)((LCD_WIDTH - 6u * len_of(s_note)) / 2u), BOT_Y, s_note_color, C_BG, 1);
		return;
	}
	if (s_typing) {
		UI_PrintString("MENU GO  * DEL", 2, BOT_Y, C_SOFT, C_BG, 1);
		return;
	}
	if (s_c.view == V_LEVEL) {
		o = put(b, "STEP ");               /* what UP and DOWN go by here: not the column's width (1.7) */
		khz_text(o, chan_w(cursor_f()));
		UI_PrintString(b, 2, BOT_Y, C_SOFT, C_BG, 1);
		o = put(b, "SQ ");
		put_num(o, dbm_of(s_c.sq * 2u));
		UI_PrintString(b, (uint8_t)(LCD_WIDTH - 2u - 6u * len_of(b)), BOT_Y, C_SOFT, C_BG, 1);
		return;
	}
	mhz3(b, left_f());
	UI_PrintString(b, 2, BOT_Y, C_SOFT, C_BG, 1);
	mhz3(b, left_f() + span_w());
	UI_PrintString(b, (uint8_t)(LCD_WIDTH - 2u - 6u * len_of(b)), BOT_Y, C_SOFT, C_BG, 1);
	khz_text(b, span_w());
	UI_PrintString(b, (uint8_t)((LCD_WIDTH - 6u * len_of(b)) / 2u), BOT_Y, C_TEXT, C_BG, 1);
}

/* LIST: four rows twice the size, to be read at arm's length. A row: the frequency as the top line has it ("146.52"
 * large, "000" small at its foot), how long ago small over that ("NOW", "12S", "5M"), and the level large at the
 * right, in its color, with its minus: the frequency's point is a narrow one, so that three digits and their sign
 * have room ("-107" read as "107" without it). The row chosen has a blue bar at the left and a blue ground; the list
 * moves under it when it is further down than the fourth. A row is drawn only when what it shows has changed
 * (B->rowsig). */
static void draw_list(void)
{
	unsigned top = s_sel >= LIST_ROWS ? s_sel - (LIST_ROWS - 1u) : 0u;

	if (!B->list[0].f) {
		if (B->rowsig[0] == 1u)
			return;
		ST7735S_FillRect(0, PY - 1u, LCD_WIDTH, WF_Y + WF_ROWS - PY + 1u, C_BG);
		UI_PrintString("NO SIGNALS YET", 22, PY + 24u, C_SOFT, C_BG, 1);
		UI_PrintString("OVER THE SQUELCH", 16, PY + 36u, C_SOFT, C_BG, 1);
		memset(B->rowsig, 0, sizeof B->rowsig);
		B->rowsig[0] = 1;
		return;
	}
	if (B->rowsig[0] == 1u) {            /* the words go */
		ST7735S_FillRect(0, PY - 1u, LCD_WIDTH, WF_Y + WF_ROWS - PY + 1u, C_BG);
		B->rowsig[0] = 0;
	}
	for (unsigned k = 0; k < LIST_ROWS; k++) {
		unsigned r = top + k, n;
		const Sig_t *g = &B->list[r];
		uint8_t y = (uint8_t)(PY + ROW_H * k), lx, x = 2;
		bool sel = r == s_sel;
		uint16_t bg = sel ? mix(C_BG, C_ACCENT, 1, 3) : C_BG, lc, fg = sel ? C_TEXT : C_SOFT;
		uint32_t ago, sig;
		char b[12], t[8], *o;
		int dbm;

		if (r >= LIST_N || !g->f) {
			if (B->rowsig[k])
				ST7735S_FillRect(0, y, LCD_WIDTH, ROW_H, C_BG);
			B->rowsig[k] = 0;
			continue;
		}
		ago = (gAppsUptimeMs - g->seen) / 1000u;
		ago = ago < 60u ? ago : 60u + (ago / 60u > 99u ? 99u : ago / 60u);   /* seconds, then 60 + minutes */
		dbm = dbm_of(g->raw);
		sig = ((g->f * 131u + (uint32_t)(dbm + 200)) * 131u + ago) * 2u + (sel ? 1u : 0u) + 2u;
		if (sig == B->rowsig[k])
			continue;
		B->rowsig[k] = sig;
		lc = level_color(dbm);
		UI_FormatFreq(b, g->f);
		ST7735S_FillRect(0, y, 2, ROW_H, sel ? C_ACCENT : C_BG);
		ST7735S_FillRect(2, y, LCD_WIDTH - 2u, 1, bg);   /* the rows over and under the text */
		ST7735S_FillRect(2, (uint8_t)(y + ROW_H - 1u), LCD_WIDTH - 2u, 1, bg);
		for (n = 0; n < 6u; n++) {       /* "146.52": the point 4 px wide, not a digit's 12 */
			if (b[n] == '.') {
				ST7735S_FillRect(x, (uint8_t)(y + 1u), 4, 16, bg);
				ST7735S_FillRect((uint8_t)(x + 1u), (uint8_t)(y + 13u), 2, 2, fg);
				x = (uint8_t)(x + 4u);
				continue;
			}
			t[0] = b[n];
			t[1] = 0;
			UI_PrintString(t, x, (uint8_t)(y + 1u), fg, bg, 2);
			x = (uint8_t)(x + 12u);
		}
		if (!ago)
			put(t, "NOW");
		else {
			o = put_num(t, (int)(ago < 60u ? ago : ago - 60u));
			put(o, ago < 60u ? "S" : "M");
		}
		UI_PrintPadded(t, x, (uint8_t)(y + 1u), C_SOFT, bg, 3);
		UI_PrintPadded(b + 6, x, (uint8_t)(y + 9u), fg, bg, 3);
		/* the level: its digits large, the minus a short bar before them (a little shorter before three digits) */
		put_num(t, dbm < 0 ? -dbm : dbm);
		n = len_of(t);
		lx = (uint8_t)(LCD_WIDTH - 12u * (n > 3u ? 3u : n));
		x = (uint8_t)(x + 18u);
		ST7735S_FillRect(x, (uint8_t)(y + 1u), (uint8_t)(lx - x), 16, bg);
		UI_PrintString(t, lx, (uint8_t)(y + 1u), lc, bg, 2);
		if (dbm < 0)
			ST7735S_FillRect((uint8_t)(lx - (n < 3u ? 8u : 6u)), (uint8_t)(y + 8u), n < 3u ? 6u : 5u, 2, lc);
	}
}

/* LEVEL: the level big, an S-meter of 20 segments, lowest / average / highest and the history. Each part is drawn
 * only when it changes: the number, the meter's segments between the old and the new level, the three figures, and
 * the history when a sample is added (four times a second, not ten), and of it the columns that differ. */
static void draw_level(bool full)
{
	static int shown = 1;                /* the dBm drawn big; 1: none yet */
	static uint8_t lit_shown;            /* the meter's segments lit; 0xFF: all drawn again */
	static uint16_t top_shown;           /* the color of the last lit one */
	static uint32_t stat_shown;          /* LO, AV and HI as drawn */
	uint16_t raw = s_listen && !s_settle_ms ? listen_raw() : 0;
	int dbm = raw ? dbm_of(raw) : 1;
	char b[12], *o;
	uint8_t lit = 0;

	if (full) {
		ST7735S_FillRect(0, PY - 1u, LCD_WIDTH, WF_Y + WF_ROWS - PY + 1u, C_BG);
		shown = 2;
		lit_shown = 0xFF;
		stat_shown = 0;
		s_hist_dirty = true;
		memset(B->hd, 0, sizeof B->hd);
	}
	/* the number three times the size, ending at x 80; beside it as the frequency has MHz: the unit over the small
	 * figures (the S-units), these on the big number's baseline */
	if (dbm != shown) {
		shown = dbm;
		if (raw) {
			unsigned w;
			put_num(b, dbm);
			w = 18u * len_of(b);
			ST7735S_FillRect(0, PY, (uint8_t)(80u - w), 24, C_BG);
			UI_PrintString(b, (uint8_t)(80u - w), PY, level_color(dbm), C_BG, 3);
			s_units(b, dbm);
			UI_PrintPadded(b, 84, PY + 16u, C_TEXT, C_BG, 7);
		} else {
			ST7735S_FillRect(0, PY, LCD_WIDTH, 24, C_BG);
			UI_PrintString("---", 26, PY, C_FAINT, C_BG, 3);
		}
		if (sys_tag())
			pill_in(82u, PY + 6u, "dBm", C_BG, C_SOFT, C_BG);
		else
			UI_PrintString("dBm", 84, PY + 7u, C_SOFT, C_BG, 1);
	}
	/* S-meter: S0 at -147, S9 at -93 (segment 12), +40 at the end */
	if (raw) {
		int l = (dbm + 147) * 12 / 54;
		lit = (uint8_t)(l < 0 ? 0 : l > 20 ? 20 : l);
	}
	/* the last lit one has the color of the level, as the number: a segment is 4.5 dB */
	if (lit != lit_shown || (lit && level_color(dbm) != top_shown)) {
		unsigned a = lit_shown > 20u ? 0u : lit < lit_shown ? lit : lit_shown;
		a -= a != 0u;
		unsigned e = lit_shown > 20u ? 20u : lit > lit_shown ? lit : lit_shown;

		for (unsigned i = a; i < e; i++) {
			uint16_t c = level_color(i + 1u == lit ? dbm : (int)(i + 1u) * 54 / 12 - 147);
			ST7735S_FillRect((uint8_t)(4u + 6u * i), PY + 28u, 5, 6, i < lit ? c : C_FAINT);
		}
		lit_shown = lit;
		top_shown = level_color(dbm);
	}
	/* lowest, average, highest since listening began (1 starts again) */
	if (s_cnt) {
		uint16_t av = (uint16_t)(s_sum / s_cnt);
		uint32_t st = 1u + s_lo / 2u + (s_hi / 2u << 10) + ((uint32_t)av / 2u << 20);

		if (st != stat_shown) {
			stat_shown = st;
			o = put(b, "LO");
			o = put_num(o, dbm_of(s_lo));
			put(o, " ");
			UI_PrintString(b, 2, PY + 38u, C_SOFT, C_BG, 1);
			o = put(b, " AV");
			o = put_num(o, dbm_of(av));
			put(o, " ");
			UI_PrintString(b, (uint8_t)((LCD_WIDTH - 6u * len_of(b)) / 2u), PY + 38u, C_TEXT, C_BG, 1);
			o = put(b, " HI");
			put_num(o, dbm_of(s_hi));
			UI_PrintString(b, (uint8_t)(LCD_WIDTH - 2u - 6u * len_of(b)), PY + 38u, C_SOFT, C_BG, 1);
		}
	}
	/* the history: a column 2 px wide a sample, four a second, the newest at the right; 24 px for -130 to -70 dBm,
	 * its top in the level's color over a darker body, as the spectrum */
	if (!s_hist_dirty)
		return;
	s_hist_dirty = false;
	for (unsigned i = 0; i < HIST_N; i++) {
		int v = B->hist[(s_hist_n + i) % HIST_N], hgt = v ? (v - 30) * 24 / 60 : 0;   /* dBm + 160 */
		uint8_t x = (uint8_t)(2u + 2u * i), hh = (uint8_t)(hgt < 1 ? (v ? 1 : 0) : hgt > 24 ? 24 : hgt);
		uint16_t c = level_color(v - 160);
		if (B->hd[i] == v + 1)           /* a steady level: the column that moves in is the one that was there */
			continue;
		B->hd[i] = (uint16_t)(v + 1);
		ST7735S_FillRect(x, PY + 47u, 2, (uint8_t)(24u - hh), C_BG);
		if (hh) {
			ST7735S_FillRect(x, (uint8_t)(PY + 47u + 24u - hh), 2, 1, c);
			if (hh > 1u)
				ST7735S_FillRect(x, (uint8_t)(PY + 48u + 24u - hh), 2, (uint8_t)(hh - 1u), mix(C_BG, c, 1, 3));
		} else
			ST7735S_FillRect(x, PY + 70u, 2, 1, C_FAINT);
	}
}

static void draw_panel(bool full)
{
	if (s_c.view == V_LIST) {
		if (full)
			memset(B->rowsig, 0xFF, sizeof B->rowsig);
		draw_list();
		return;
	}
	if (s_c.view == V_LEVEL) {
		draw_level(full);
		return;
	}
	if (full)
		memset(B->h, 0xFF, sizeof B->h);
	for (unsigned i = 0; i < N; i++)
		draw_col(i);
	draw_waterfall();
}

static void draw_all(void)
{
	ST7735S_FillRect(0, BAR_H, LCD_WIDTH, LCD_HEIGHT - BAR_H, C_BG);
	s_bar_sig = s_tags_sig = ~0u;        /* drawn whatever they showed */
	draw_bar();
	draw_freq();
	draw_tags();
	draw_arrow();
	ST7735S_FillRect(0, LINE2_Y, LCD_WIDTH, 1, C_BAR);
	draw_panel(true);
	draw_bottom();
	s_redraw_text = false;
}

/* ------------------------------------------------------------------------------------------- the sweep */
static void wf_row(void)
{
	int fl = s_floor < 0 ? 100 : s_floor;

	s_wf_top = (uint8_t)((s_wf_top + WF_ROWS - 1u) % WF_ROWS);
	for (unsigned i = 0; i < N; i++) {
		int v = B->raw[i] ? ((int)B->raw[i] - fl + 2) / 4 : 0;   /* 2 dB a color, from the floor up */
		uint8_t *p = &B->wf[s_wf_top][i / 2u];
		v = v < 0 ? 0 : v > 15 ? 15 : v;
		*p = (uint8_t)(i & 1u ? (*p & 15u) | v << 4 : (*p & 0xF0u) | v);
	}
}

/* the floor: the sweep's lowest quarter, followed slowly */
static void floor_update(void)
{
	uint16_t t[N];
	unsigned n = 0, k;

	for (unsigned i = 0; i < N; i++)
		if (B->raw[i])
			t[n++] = B->raw[i];
	if (n < 4u)
		return;
	k = n / 4u;
	for (unsigned i = 0; i <= k; i++)    /* a selection: t[k] is the k-th smallest */
		for (unsigned j = i + 1u; j < n; j++)
			if (t[j] < t[i]) {
				uint16_t x = t[i];
				t[i] = t[j];
				t[j] = x;
			}
	s_floor = s_floor < 0 ? (int16_t)t[k] : (int16_t)(s_floor + ((int)t[k] - s_floor) / 4);
}

/* a signal's top: the columns beside i within 2 dB of it and over the squelch. The lowest; the highest in *hi */
static unsigned hump(unsigned i, unsigned *hi)
{
	unsigned l = i, rr = i;

	while (l && B->raw[l - 1u] + 4u >= B->raw[i] && B->raw[l - 1u] >= s_c.sq * 2u)
		l--;
	while (rr + 1u < N && B->raw[rr + 1u] + 4u >= B->raw[i] && B->raw[rr + 1u] >= s_c.sq * 2u)
		rr++;
	*hi = rr;
	return l;
}

/* Each signal over the squelch, with when it was last there; the newest first, then the strongest. A signal is a
 * run of columns over the squelch: a dip of 6 dB and a rise of 6 dB after it makes it two, its top's jitter does
 * not, and it is listed at the middle of its top (a flat top's strongest column changes with every sweep). LIST's
 * row stays on its signal as the rows change places. */
static void list_update(void)
{
	uint32_t now = gAppsUptimeMs, near = step_w() > 1250u ? step_w() : 1250u;
	unsigned m = N;                      /* the strongest column of the signal walked over; N: none */
	uint16_t low = 0;                    /* the lowest since it */

	for (unsigned i = 0; i <= N; i++) {
		uint16_t v = i < N ? B->raw[i] : 0;
		bool over = v >= s_c.sq * 2u;
		unsigned e = m, r, w;
		uint16_t top;
		uint32_t f;

		if (m < N && over && !(low + 12u <= B->raw[m] && v >= low + 12u)) {   /* the same signal still */
			if (v > B->raw[m]) {
				m = i;
				low = v;
			} else if (v < low)
				low = v;
			continue;
		}
		m = over ? i : N;
		low = v;
		if (e >= N || col_skipped(e))    /* none ended here, or a skipped one */
			continue;
		top = B->raw[e];
		r = hump(e, &w);
		e = (r + w) / 2u;                /* the middle of its top */
		/* a wide column: where its strongest look was, to 2.5 kHz. A row keeps the frequency it has (a close
		 * look's, once there was one: close_step), so it does not change with the look that saw it last */
		f = freq_at(e) + (step_w() * B->off[e] / 64u + 125u) / 250u * 250u;
		for (r = 0; r < LIST_N && B->list[r].f; r++)
			if (DIST(B->list[r].f, f) <= near)
				break;
		if (r >= LIST_N || !B->list[r].f) {   /* new: in an empty row, or in place of the oldest */
			for (w = 0, r = 0; r < LIST_N; r++) {
				if (!B->list[r].f) {
					w = r;
					break;
				}
				if (now - B->list[r].seen > now - B->list[w].seen)
					w = r;
			}
			r = w;
			B->list[r].f = f;
		}
		B->list[r].raw = top;
		B->list[r].seen = now;
		B->list[r].mode = s_c.mode;
	}
	for (unsigned i = 1; i < LIST_N; i++)
		for (unsigned j = i; j && B->list[j].f && (!B->list[j - 1u].f || B->list[j].seen > B->list[j - 1u].seen
		     || (B->list[j].seen == B->list[j - 1u].seen && B->list[j].raw > B->list[j - 1u].raw)); j--) {
			Sig_t x = B->list[j];
			B->list[j] = B->list[j - 1u];
			B->list[j - 1u] = x;
			s_sel = (uint8_t)(s_sel == j ? j - 1u : s_sel == j - 1u ? j : s_sel);
		}
}

static void listen_on(uint32_t f);
static void save_channel(uint32_t f);
static void wake(void);

/* ---- the close look (tests/sdr_refine_host.py builds this part on a PC, from here to its end mark)
 * Where in [lo, hi] a signal really is: the middle between its -6 dB points, rounded to 1.25 kHz. One pass of up to
 * 48 looks finds the strongest and the run around it down to 6 dB under it; on a wide range, where the looks are
 * more than 2.5 kHz apart, each edge is then found to 2.5 kHz by halving the gap it lies in. A strong signal close
 * by fills the level reading flat over tens of kHz: the first column at the most was its low edge (443.345 for
 * 443.3775). The looks are on the 2.5 kHz grid most channels are on. The receiver must be the sweep's (not
 * listening). Nothing over the squelch: 0. s_edge: the run goes on to an end of the range, so the signal may reach
 * beyond it.
 *
 * It took 0.1 to 0.25 s in one go, and a key tapped in that time was lost (the keys are read once a tick). Now it is
 * a few looks a tick (rf_start, then rf_step until it says done), and whoever asked goes on from there (job_done). */
static bool s_edge;

static uint16_t look(uint32_t f) { return FREQ_OK(f) ? RADIO_ProbeRssi(f, SETTLE_US) : 0u; }

static struct {
	uint8_t  st;                         /* 1 the pass, 2 the low edge, 3 the high one */
	uint8_t  n, k, km;                   /* the pass: its looks, the next, the strongest */
	bool     el, er;                     /* an edge to be found */
	uint16_t thr;
	uint32_t lo, sp, a, b, left, right, at;   /* at: the result */
} R;

static void rf_start(uint32_t lo, uint32_t hi)
{
	uint32_t n;

	lo = lo / 250u * 250u;
	R.sp = 250u;
	if ((hi - lo) / R.sp + 1u > 48u)
		R.sp = ((hi - lo) / 47u + 249u) / 250u * 250u;
	n = (hi - lo) / R.sp + 1u;
	R.n = (uint8_t)(n > 48u ? 48u : n);
	R.lo = lo;
	R.k = R.km = 0;
	R.st = 1;
}

/* one look more; true: done, R.at is where it is (0: nothing) */
static bool rf_step(void)
{
	uint32_t m;
	unsigned l, rr;

	switch (R.st) {
	case 1:
		B->v[R.k] = look(R.lo + R.sp * R.k);
		if (B->v[R.k] > B->v[R.km])
			R.km = R.k;
		if (++R.k < R.n)
			return false;
		if (B->v[R.km] < s_c.sq * 2u) {
			R.at = 0;
			return true;
		}
		R.thr = (uint16_t)(B->v[R.km] > 12u ? B->v[R.km] - 12u : 0u);   /* 6 dB under the strongest, in half-dB steps */
		for (l = R.km; l && B->v[l - 1u] >= R.thr; l--)
			;
		for (rr = R.km; rr + 1u < R.n && B->v[rr + 1u] >= R.thr; rr++)
			;
		R.left = R.lo + R.sp * l;
		R.right = R.lo + R.sp * rr;
		s_edge = !l || rr + 1u >= R.n;
		R.el = R.sp > 250u && l;         /* each edge to 2.5 kHz: it lies between a look under and one over */
		R.er = R.sp > 250u && rr + 1u < R.n;
		R.a = R.left - R.sp;
		R.b = R.left;
		R.st = 2;
		/* fall through */
	case 2:
		if (R.el && R.b - R.a > 250u) {
			m = (R.a + (R.b - R.a) / 2u) / 250u * 250u;
			if (m <= R.a)
				m = R.a + 250u;
			if (look(m) >= R.thr)
				R.b = m;
			else
				R.a = m;
			return false;
		}
		if (R.el)
			R.left = R.b;
		R.a = R.right;
		R.b = R.right + R.sp;
		R.st = 3;
		/* fall through */
	default:
		if (R.er && R.b - R.a > 250u) {
			m = (R.a + (R.b - R.a) / 2u) / 250u * 250u;
			if (m <= R.a)
				m = R.a + 250u;
			if (look(m) >= R.thr)
				R.a = m;
			else
				R.b = m;
			return false;
		}
		if (R.er)
			R.right = R.a;
		R.at = (R.left + (R.right - R.left) / 2u + 62u) / 125u * 125u;
		return true;
	}
}

/* The signal that column i is part of, looked at closely; 0: nothing over the squelch there now. On columns under
 * 25 kHz: the columns beside it within 2 dB and over the squelch, and half a column out either side. A column of
 * 25 kHz and wider is not looked at all over (sweep_tick): there it is 25 kHz either side of the look that saw the
 * signal, the looks 2.5 kHz apart, so a stronger signal two channels away is not taken for it. Only when what is
 * found goes on to an end of that (a radio close by reads flat over tens of kHz, and the look that saw it can be
 * 40 kHz off) is it 100 kHz either side: looks 5 kHz apart, then each edge to 2.5 kHz. A LIST row of the signal
 * gets the frequency found. close_begin, then close_step until it says done: s_cl_at. */
static uint32_t s_cl_at, s_cl_f;
static uint8_t  s_cl_kind;               /* 0 the columns of a signal, 1 a wide column's 25 kHz, 2 its 100 kHz, 3 a range given */

static void close_begin(unsigned i)
{
	unsigned l, rr;
	uint32_t w = step_w(), f = freq_at(i);

	s_cl_at = 0;
	if (w >= 2500u) {
		s_cl_f = f + w * B->off[i] / 64u;
		s_cl_kind = 1;
		rf_start(s_cl_f - 2500u, s_cl_f + 2500u);
	} else {
		l = hump(i, &rr);
		s_cl_kind = 0;
		rf_start(freq_at(l) - w / 2u, freq_at(rr) + w + w / 2u);
	}
}

static bool close_step(void)
{
	uint32_t w = step_w();

	if (!rf_step())
		return false;
	if (s_cl_kind == 1u && R.at && s_edge) {
		s_cl_at = R.at;
		s_cl_kind = 2;
		rf_start(s_cl_f - 10000u, s_cl_f + 10000u);
		return false;
	}
	if (R.at || s_cl_kind != 2u)
		s_cl_at = R.at;
	for (unsigned l = 0; s_cl_at && l < LIST_N; l++)
		if (B->list[l].f && DIST(B->list[l].f, s_cl_at) <= (w > 1250u ? w : 1250u)) {
			B->list[l].f = s_cl_at;
			break;
		}
	return true;
}
/* ---- the close look's end */

/* the column f is in; N: not in the band shown */
static unsigned col_of(uint32_t f)
{
	return f >= left_f() && f - left_f() < span_w() ? (f - left_f()) / step_w() : N;
}

/* the cursor to column i, drawn: the column it was on, the new one and the arrow (i of N: it stays) */
static void cur_set(unsigned i)
{
	unsigned old = s_cur;

	if (i >= N)
		return;
	s_cur = (uint8_t)i;
	if (s_c.view == V_PAN && !s_dark) {
		draw_col(old);
		draw_col(i);
		draw_arrow();
	}
}

/* the cursor on the column of f, when it is in the band shown: drawn (cursor_on), or to be (cur_put) */
static void cursor_on(uint32_t f) { cur_set(col_of(f)); }

static void cur_put(uint32_t f)
{
	unsigned i = col_of(f);
	s_cur = (uint8_t)(i < N ? i : N / 2u);
}

static void pass_by(void)
{
	s_skip_f = s_listen_f;
	s_skip_ms = SKIP_MS;
}

/* ---- the channel raster. While listening on the BK4819, UP and DOWN go by the VFO's channel step (the radio's own
 * step table), on the raster the main screen's VFO is on: multiples of the step. In the airband with the VFO's step
 * at 2.5 kHz that is the 8.33 kHz channels, three in each 25 kHz (the personal build's main screen has them so;
 * RADIO_Air833 is not for apps). In USB a 25th of the step, as the VFO. */
static uint32_t next_chan(uint32_t f, int dir)
{
	uint32_t st, g;

	if (!s_vfo.step && eff_mode(f) != M_USB && f >= AIR_LO && f < AIR_HI) {
		static const uint16_t AT[4] = { 0u, 833u, 1667u, 2500u };
		uint32_t pos = f % 2500u, base = f - pos;
		unsigned i = 0;

		if (dir > 0) {
			while (AT[i] <= pos)
				i++;
			return base + AT[i];
		}
		for (i = 3u; i-- > 0u;)
			if (AT[i] < pos)
				return base + AT[i];
		return base - 2500u + AT[2];
	}
	st = RADIO_StepAt(s_vfo.step);
	if (eff_mode(f) == M_USB)
		st /= 25u;
	if (!st)
		st = 1;
	g = f - f % st;
	return dir > 0 ? g + st : g == f ? g - st : g;
}

/* what UP and DOWN go by while listening on f, 10 Hz (LEVEL's bottom line says it) */
static uint32_t chan_w(uint32_t f)
{
	uint8_t m = eff_mode(f);
	uint32_t st = RADIO_StepAt(s_vfo.step);

	if (m == M_WFM)
		return 10000u;
	if (!s_vfo.step && m != M_USB && f >= AIR_LO && f < AIR_HI)
		return 833u;
	return m == M_USB ? st / 25u : st;
}

/* The frequency a listen starts on; f is a column's low edge unless a close look found where the signal is (looked).
 * The radio's own frequency and one typed are heard as they are, from anywhere in the column they are in (F 5, then
 * MENU: the VFO's frequency, not a channel a column's width under it). WFM: the broadcast raster, 100 kHz (a close
 * look measures a 200 kHz wide, modulated station through a 12 kHz filter: its middle moves with the program). Else
 * what the close look found, or the first channel of the VFO's raster in the column; a column with no channel in it
 * (narrow columns, a coarse step) is heard at its low edge, as 1.7 heard it: the nearest channel could be several
 * columns away, or off the band shown. */
static uint32_t snap(uint32_t f, bool looked)
{
	uint32_t r;

	if (f == s_exact)
		return f;
	if (!looked && s_exact > f && s_exact - f < step_w())
		return s_exact;
	if (eff_mode(f) == M_WFM)
		r = (f + 5000u) / 10000u * 10000u;
	else if (looked)
		return f;
	else {
		r = next_chan(f + 1u, -1);       /* the channel at f or under it */
		if (r != f)
			r = next_chan(f, 1);
		if (r - f >= step_w())
			return f;
	}
	return FREQ_OK(r) ? r : f;
}

/* ---- what waits for a close look: it runs a few looks a tick (tick), and then */
enum { J_NONE, J_LISTEN, J_HOP, J_SAVE, J_AUTO };
static uint8_t  s_job;
static bool     s_job_snap;              /* J_LISTEN, J_HOP: with nothing found, the frequency goes to the raster */
static uint32_t s_job_f;                 /* the frequency asked about: the answer when nothing is found */

/* AUTO: the run of columns last found to be the skirt of a signal passed by (their frequencies), where that signal
 * is and how strong the run read: while it stands there it is not looked at closely again every sweep, only every
 * 16th and when it reads 3 dB stronger. */
static uint32_t s_rej_f, s_rej_lo, s_rej_hi;
static uint16_t s_rej_raw;
static uint32_t s_au_no[2];              /* this sweep: columns of a signal that turned out to be one passed by, or gone */
static uint8_t  s_au_try, s_au_best;

static void auto_next(void);
static void band_to(uint32_t f);

/* AUTO's close look at column s_au_best found f (0: nothing there now) */
static void auto_done(uint32_t f)
{
	unsigned best = s_au_best, a;

	if (f && !passed(f, 1u)) {
		f = snap(f, true);
		wake();                          /* idle: a signal lights the picture again */
		cur_set(best);
		cursor_on(f);
		s_auto_live = true;
		listen_on(f);
		if (!s_listen) {                 /* not heard after all: not tried again every sweep */
			s_auto_live = false;
			s_listen_f = f;
			pass_by();
		}
		return;
	}
	/* a skipped signal's skirt, in a column beside its own, or a signal that has just ended (nothing found): the
	 * whole run is left, the next strongest tried */
	if (f) {
		s_rej_f = f;
		s_rej_raw = B->raw[best];
	}
	for (a = best; a < N && B->raw[a] >= s_c.sq * 2u; a++)
		s_au_no[a >> 5] |= 1u << (a & 31u);
	if (f)
		s_rej_hi = freq_at(a - 1u);
	for (a = best; a-- && B->raw[a] >= s_c.sq * 2u;)
		s_au_no[a >> 5] |= 1u << (a & 31u);
	if (f)
		s_rej_lo = freq_at(a + 1u);
	if (++s_au_try < 3u)
		auto_next();
}

/* AUTO: the strongest over the squelch that is not passed by is looked at closely, then heard (auto_done) */
static void auto_next(void)
{
	unsigned best = N;
	uint32_t f;

	for (unsigned i = 0; i < N; i++)
		if (B->raw[i] >= s_c.sq * 2u && (best == N || B->raw[i] > B->raw[best]) && !BIT(s_au_no, i)
		    && !passed(freq_at(i), step_w()))
			best = i;
	if (best == N)
		return;
	s_au_best = (uint8_t)best;
	f = freq_at(best);
	if ((s_swp & 15u) && f >= s_rej_lo && f <= s_rej_hi && B->raw[best] < s_rej_raw + 6u && passed(s_rej_f, 1u))
		auto_done(s_rej_f);
	else {
		s_job = J_AUTO;                  /* where it really is, not its column's low edge */
		close_begin(best);
	}
}

static void job_done(void)
{
	uint8_t j = s_job;
	uint32_t f = s_cl_at ? s_cl_at : s_job_f;

	s_job = J_NONE;
	switch (j) {
	case J_AUTO:
		auto_done(s_cl_at);
		break;
	case J_SAVE:
		save_channel(f);
		s_redraw_text = true;
		break;
	case J_LISTEN:
	case J_HOP:
		f = snap(f, s_cl_at || !s_job_snap);
		if (j == J_LISTEN || f != s_skip_f || s_c.view == V_LEVEL)   /* J_HOP: the one just left is not heard again */
			listen_on(f);
		if (s_listen)
			band_to(f);                  /* WFM's raster can be off a narrow band: it slides there, as when tuning */
		else
			cursor_on(f);
		break;
	default:
		break;
	}
}

/* The signal on f is looked at closely when its column stands over the squelch in the sweep (the receiver must be
 * the sweep's for that), and job goes on with where it is; else with f, at once. */
static void sig_then(uint32_t f, uint8_t job, bool snp)
{
	unsigned i = col_of(f);

	s_job = job;
	s_job_f = f;
	s_job_snap = snp;
	s_cl_at = 0;
	if (!s_listen && i < N && B->raw[i] >= s_c.sq * 2u)
		close_begin(i);
	else
		job_done();
}

/* Once a sweep: is there a signal on the radio's own frequency? A call does not come over an app that has the
 * receiver, so the app looks itself: over the level the radio's squelch opens at there (REG_78 as the radio set it,
 * read when the app opened; our own squelch line with the radio's squelch at 0), and 6 dB over the noise. Two
 * sweeps in a row make it a CALL: a pill by the frequency, a green tick in the line, and F 5 goes there. */
static void call_check(void)
{
	uint16_t r = look(s_vfo.freq), thr = s_vfo.squelch && s_sq_open ? s_sq_open : (uint16_t)(s_c.sq * 2u);
	bool over = r + 4u >= thr && (int)r >= (s_floor < 0 ? 0 : s_floor) + 12
	            && !(s_listen && DIST(s_listen_f, s_vfo.freq) <= 1250u);

	s_call_n = (uint8_t)(over ? (s_call_n < 2u ? s_call_n + 1u : 2u) : 0u);
	if ((s_call_n >= 2u) != s_call) {
		s_call = !s_call;
		if (s_call)
			note("CALL: F 5 GOES THERE", C_RX);
		s_redraw_text = true;
	}
}

static void sweep_done(void)
{
	floor_update();
	if (sq_height() != s_sq_h) {         /* the floor moved the squelch line a row: every column has it drawn again, */
		s_sq_h = sq_height();            /* not only those whose own height changed (it stood broken across them) */
		memset(B->h, 0xFF, sizeof B->h);
	}
	wf_row();
	list_update();
	call_check();
	s_swp++;
	if (s_c.autol && !s_typing && s_c.view != V_LEVEL && !s_listen) {   /* AUTO: the strongest over the squelch is heard */
		s_au_no[0] = s_au_no[1] = 0;
		s_au_try = 0;
		auto_next();
	}
}

/* Up to max looks: a column is the strongest of up to four looks across it on wide spans. A column of 25 kHz and
 * wider is wider than what one look hears (about 12 kHz), so on every other sweep the looks are moved along the
 * column, a fifth of it further each time: over some sweeps all of it is looked at. Such a column shows the stronger
 * of this sweep's reading and the last one's, so a signal the moved looks miss does not blink. burst: between the
 * listens of a quiet frequency (burst_tick), so it goes on while listening. */
static void sweep_tick(unsigned max, bool burst)
{
	uint32_t w = step_w();
	unsigned looks = w >= 10000u ? (w >= 100000u ? 4u : 2u) : 1u;

	for (unsigned n = 0; n < max && !s_job && (burst || !s_listen); n++) {
		unsigned rot = w >= 2500u && (s_swp & 1u) ? s_swp * 13u / 2u : 0u;
		unsigned off = (64u * s_sub / looks + rot) & 63u;
		uint16_t r = look(freq_at(s_bin) + w * off / 64u);

		if (!s_sub || r > s_best) {
			s_best = r;
			s_boff = (uint8_t)off;
		}
		if (++s_sub < looks)
			continue;
		s_sub = 0;
		r = s_best;
		if (w >= 2500u && B->last[s_bin] > r) {
			uint16_t x = B->last[s_bin];
			B->last[s_bin] = r;
			r = x;
		} else {
			B->last[s_bin] = r;
			B->off[s_bin] = s_boff;
		}
		B->raw[s_bin] = r;
		B->avg[s_bin] = B->avg[s_bin] ? (uint16_t)(B->avg[s_bin] - B->avg[s_bin] / 4u + r) : (uint16_t)(r * 4u);
		if (r > B->pk[s_bin])
			B->pk[s_bin] = r;
		else if (s_c.trace == T_LIVE && B->pk[s_bin] > r)   /* the peak dot falls back in LIVE: an eighth of the way a sweep, */
			B->pk[s_bin] = (uint16_t)(B->pk[s_bin] - ((B->pk[s_bin] - r) / 8u ? (B->pk[s_bin] - r) / 8u : 1u));   /* gone in seconds */
		if (s_c.view == V_PAN && s_floor >= 0 && !s_dark)   /* the first sweep is only measured: drawn against a */
			draw_col(s_bin);                                  /* guessed floor it stood taller, then dropped */
		if (++s_bin >= N) {
			s_bin = 0;
			sweep_done();
			if (s_dark)
				continue;                /* idle: measured, not drawn */
			if (s_c.view == V_PAN) {     /* against the floor as it is now: only the columns that differ are drawn */
				for (unsigned i = 0; i < N; i++)
					draw_col(i);
				draw_waterfall();
			}
			else if (s_c.view == V_LIST)
				draw_list();
			if (!s_listen)
				draw_tags();
		}
	}
}

/* ------------------------------------------------------------------------------------------- listening */
/* The tone: the chip's sub-audio scan (REG_51 = 0x0300, as the system's own look when the squelch opens) read every
 * 100 ms while a signal is heard, until the same tone is read twice; then the scan is off again. The system looks
 * the same way for its first 3 s: if it turns the scan off before we have the tone, we turn it on again. */
static void tone_off(void)
{
	if (s_tone_on)
		BK4819_WriteRegister(0x51, 0x0000);
	s_tone_on = false;
}

static void tone_reset(void)
{
	tone_off();
	s_tone = s_tone_last = 0;
	s_tone_ms = s_tone_poll = 0;
	s_tone_same = 0;
}

static void tone_tick(uint16_t ms)
{
	uint32_t v;
	uint16_t t = 0;

	if (RADIO_State() != RADIO_RX_OPEN || !gVfo.squelch) {   /* no signal, or noise (squelch 0) would read as tones */
		tone_off();
		s_tone_ms = 0;
		s_tone_same = 0;
		return;
	}
	if (s_tone || s_tone_ms >= TONE_MS) {
		tone_off();
		return;
	}
	s_tone_ms = (uint16_t)(s_tone_ms + ms);
	if ((s_tone_poll = (uint16_t)(s_tone_poll + ms)) < 100u)
		return;
	s_tone_poll = 0;
	if (BK4819_ReadRegister(0x51) != 0x0300u) {
		BK4819_WriteRegister(0x51, 0x0300);
		s_tone_on = true;
		return;
	}
	switch (BK4819_CssScanRead(&v)) {
	case BK4819_TONE_CTCSS: t = TONE_FromCtcss(v); break;
	case BK4819_TONE_DCS_N: t = TONE_FromDcsWord(v); break;
	default: break;
	}
	s_tone_same = t && t == s_tone_last ? (uint8_t)(s_tone_same + 1u) : t ? 1u : 0u;
	s_tone_last = t;
	if (s_tone_same >= 2u) {
		s_tone = t;
		tone_off();
		s_redraw_text = true;
	}
}

/* WFM: the FM receiver's level as the BK4819's RSSI would read, 0.5 dB from -160 dBm (FM RADIO's reading: negative
 * and dBm-like on a radio, a positive one on the old 0-60 scale) */
static uint16_t fm_raw(void)
{
	int r = FMRX_Rssi(), dbm = r > 0 ? r - 100 : r < 0 ? r : -160;
	return (uint16_t)(dbm < -160 ? 0 : (dbm + 160) * 2);
}

static void fm_off(void)
{
	if (!s_fmrx)
		return;
	s_fmrx = false;
	SYSTEM_SetTicksPerSec(0);            /* the crystal's rate again */
	FMRX_Close();
	FMRX_BeepPrepare();                  /* the DAC back to the key beeps */
}

/* the sweep's receiver: the BK4819 quiet, and its filter the wide one whatever was heard last (after USB it stayed
 * at 3 kHz, after NFM narrow, and the levels read lower) */
static void probe_begin(void)
{
	RADIO_ProbeBegin();
	BK4819_WriteRegister(0x43, 0x3028);
}

static void stats_reset(void)
{
	s_cnt = s_sum = 0;
	s_lo = 0xFFFF;
	s_hi = 0;
}

static void listen_on(uint32_t f)
{
	bool quiet = !s_listen || s_fmrx;    /* the BK4819 kept quiet (RADIO_ProbeBegin) now */
	uint8_t mode = eff_mode(f);

	if (!FREQ_OK(f))
		return;
	tone_reset();
	if (mode == M_WFM) {                 /* the BK4819 quiet, the FM receiver plays */
		if (s_fmrx)
			(void)FMRX_Tune(f / 100u);
		else {
			if (!quiet)
				probe_begin();
			quiet = true;
			FMRX_SetVolume(s_vfo.volume > 15u ? 15u : s_vfo.volume);
			s_fmrx = FMRX_Open(f / 100u, FMRX_DAC | FMRX_RX | FMRX_FAST);
			if (!s_fmrx) {               /* it did not start: wide FM on the BK4819, here and from now on */
				SYSTEM_SetTicksPerSec(0);
				FMRX_BeepPrepare();
				note(FMRX_TooFast() ? "FM CLOCK WRONG" : "FM DID NOT START", C_TX);
				s_nofm = true;
				mode = M_FM;
			}
		}
		s_fm_raw = 0;
		s_fm_ms = FM_LEVEL_MS;
	}
	if (mode != M_WFM) {
		fm_off();
		if (quiet)
			RADIO_ProbeEnd();            /* the receiver is the system's again (it tunes to gVfo) */
		gVfo.freq = f;
		gVfo.tx_freq = 0;
		gVfo.rx_tone = 0;                /* everything heard, no tone needed */
		gVfo.wfm = false;
		gVfo.mod = mode == M_AM ? MOD_AM : mode == M_USB ? MOD_USB : MOD_FM;
		gVfo.narrow = mode == M_NFM;
		RADIO_Apply();
	}
	s_listen = true;
	s_listen_f = f;
	s_quiet_ms = 0;
	s_q_ms = s_b_ms = s_own = 0;
	stats_reset();
	s_settle_ms = 300u;
	s_redraw_text = true;
}

static void listen_off(void)
{
	if (!s_listen)
		return;
	tone_reset();
	if (s_fmrx)
		fm_off();                        /* the BK4819 has been quiet all along */
	else
		probe_begin();
	s_listen = s_auto_live = false;
	s_bin = s_sub = 0;
	memset(B->last, 0, sizeof B->last);   /* wide columns: the sweep after shows what is there now, not what was held */
	s_redraw_text = true;
}

static void listen_tick(void)
{
	uint16_t r;

	if (s_fmrx) {                        /* WFM: the FM receiver's level, a few times a second */
		BCAST_ClockCheck();
		if ((s_fm_ms += gAppTickMs) >= FM_LEVEL_MS) {
			s_fm_ms = 0;
			s_fm_raw = fm_raw();
		}
	} else
		tone_tick(gAppTickMs);
	r = listen_raw();
	if (s_settle_ms) {
		s_settle_ms = s_settle_ms > gAppTickMs ? (uint16_t)(s_settle_ms - gAppTickMs) : 0u;
		return;
	}
	if (r) {
		if (r < s_lo)
			s_lo = r;
		if (r > s_hi)
			s_hi = r;
		s_sum += r;
		s_cnt++;
	}
	if ((s_hist_ms += gAppTickMs) >= 250u) {   /* LEVEL's history: four samples a second */
		s_hist_ms = 0;
		B->hist[s_hist_n] = (uint8_t)(r / 2u);
		s_hist_n = (uint8_t)((s_hist_n + 1u) % HIST_N);
		s_hist_dirty = true;
	}
	if (s_auto_live) {                   /* AUTO: gone quiet a while, the sweep goes on (squelch 0 is always open) */
		if (r < s_c.sq * 2u && (s_fmrx || !gVfo.squelch || RADIO_State() != RADIO_RX_OPEN)) {
			if ((s_quiet_ms += gAppTickMs) >= QUIET_MS)
				listen_off();
		} else
			s_quiet_ms = 0;
	}
}

/* The sweep goes on while a listen is quiet, as the main screen's SCOPE VIEW does it (app.c spec_tick): once the
 * squelch has been closed for a second, a burst of 14 looks (about 50 ms off the frequency), then 400 ms on it
 * untouched, so a signal has the time to open the squelch. No burst while the frequency's own level stands 3 dB
 * over what it has been (something on its way to opening), for a second at most. The audio is off all the while
 * (the squelch is closed), so nothing clicks; with the radio's squelch at 0 it is always open, and there are none.
 * The way back is RADIO_ProbeEnd: the whole receiver set up again (the firmware's lighter RADIO_ProbeBack is not
 * for apps). Not in LEVEL (it measures all the time), not for AUTO's own listen (it ends by itself), not in WFM
 * (the FM receiver has no squelch to tell quiet by), not in HOLD: F 1 while listening turns them off and on, so a
 * signal that seems slow to open can be heard without them (on a radio the firmware's own sweep, coming back by a
 * whole set-up ten times a second, kept a modest signal from opening; ours comes back about twice a second). */
static void burst_tick(uint16_t ms)
{
	uint16_t own;

	if (s_fmrx || s_auto_live || s_c.view == V_LEVEL || s_typing || s_held || s_frozen || !gVfo.squelch
	    || RADIO_State() != RADIO_RX || RADIO_Carrier()) {
		s_q_ms = s_b_ms = 0;
		return;
	}
	if (s_q_ms < BURST_QUIET_MS) {
		s_q_ms = (uint16_t)(s_q_ms + ms);
		return;
	}
	if ((s_b_ms = (uint16_t)(s_b_ms + ms)) < BURST_MS)
		return;
	own = RADIO_Rssi();
	if (s_own && own >= s_own / 8u + 6u && s_b_ms < BURST_MS + BURST_HOLD_MS)
		return;
	if (!s_own || s_b_ms >= BURST_MS + BURST_HOLD_MS)
		s_own = (uint16_t)(own * 8u);    /* the first, or a carrier that never opens: the floor from here on */
	else if (own * 8u < s_own)
		s_own = (uint16_t)((s_own + own * 8u) / 2u);
	else
		s_own = (uint16_t)(s_own - s_own / 8u + own);
	tone_off();
	probe_begin();
	sweep_tick(BURST_N, true);
	RADIO_ProbeEnd();                    /* the receiver the system's again, on gVfo */
	s_b_ms = 0;
}

/* ------------------------------------------------------------------------------------------- the keys */
static void moved(bool keep_traces)
{
	fit_center();
	if (!keep_traces)
		traces_reset();
	s_redraw_text = true;
	if (s_c.view == V_PAN && keep_traces)
		for (unsigned i = 0; i < N; i++)
			B->h[i] = 0xFF;
}

static uint8_t wf_get(const uint8_t *row, unsigned i) { return (uint8_t)(i & 1u ? row[i / 2u] >> 4 : row[i / 2u] & 15u); }

static void wf_put(uint8_t *row, unsigned i, uint8_t v)
{
	row[i / 2u] = (uint8_t)(i & 1u ? (row[i / 2u] & 15u) | v << 4 : (row[i / 2u] & 0xF0u) | v);
}

/* the band moved k columns up (k < 0: down): what was measured slides over with it, and the new edge is measured next */
static void shift_cols(int k)
{
	if (k >= (int)N || -k >= (int)N) {
		traces_reset();
		return;
	}
	for (unsigned n = 0; n < N; n++) {
		unsigned i = k > 0 ? n : N - 1u - n;   /* the order that reads each source before it is written */
		int from = (int)i + k;
		bool in = from >= 0 && from < (int)N;
		B->raw[i] = in ? B->raw[from] : 0;
		B->avg[i] = in ? B->avg[from] : 0;
		B->pk[i] = in ? B->pk[from] : 0;
		B->last[i] = 0;
		B->h[i] = 0xFF;
		for (unsigned y = 0; y < WF_ROWS; y++)
			wf_put(B->wf[y], i, in ? wf_get(B->wf[y], (unsigned)from) : 0u);
	}
	s_wf_dirty = true;
	s_marks_dirty = true;
	if (k > 1 || k < -1)                 /* a slide of one column (the cursor held at the edge) goes on where it was */
		s_bin = s_sub = 0;
	s_frozen = false;
}

/* the center moved to c: slid when it moved by whole columns, else measured again */
static void recenter(uint32_t c)
{
	uint32_t was = s_c.center;
	int32_t d;

	s_c.center = c;
	fit_center();
	d = (int32_t)(s_c.center - was);
	if (!d)                              /* there already, or against the radio's end: the sweep and HOLD go on */
		return;
	if (d % (int32_t)step_w())
		traces_reset();
	else
		shift_cols(d / (int32_t)step_w());
	s_redraw_text = true;
}

static void cursor_to(int i)
{
	if (i < 0) {                         /* past the edge: the band slides a column */
		recenter(s_c.center - step_w());
		i = 0;
	} else if (i >= (int)N) {
		recenter(s_c.center + step_w());
		i = N - 1;
	}
	cur_set((unsigned)i);
	draw_freq();
	draw_tags();
}

/* The band was ol + ow * i and is left_f() + step_w() * i now: the picture is rescaled, not measured again. A new
 * column takes the strongest of the old ones it covers (zooming out), or the old one it lies in (zooming in); one
 * the old band did not reach starts empty. The sweep then measures each column again, starting over. */
static void rescale(uint32_t ol, uint32_t ow)
{
	uint32_t nl = left_f(), nw = step_w();

	memcpy(B->o_raw, B->raw, sizeof B->raw);
	memcpy(B->o_avg, B->avg, sizeof B->avg);
	memcpy(B->o_pk, B->pk, sizeof B->pk);
	memcpy(B->o_wf, B->wf, sizeof B->wf);
	for (unsigned i = 0; i < N; i++) {
		int32_t a = (int32_t)(nl + nw * i - ol), b = a + (int32_t)nw;   /* the new column, from the old band's left */
		int32_t j0 = a >= 0 ? a / (int32_t)ow : -((-a + (int32_t)ow - 1) / (int32_t)ow);
		int32_t j1 = b > 0 ? (b + (int32_t)ow - 1) / (int32_t)ow - 1 : -1;
		uint16_t rw = 0, av = 0, pk = 0;
		uint8_t w[WF_ROWS] = { 0 };

		if (j0 < 0)
			j0 = 0;
		if (j1 > (int32_t)N - 1)
			j1 = (int32_t)N - 1;
		for (int32_t j = j0; j <= j1; j++) {
			if (B->o_raw[j] > rw)
				rw = B->o_raw[j];
			if (B->o_avg[j] > av)
				av = B->o_avg[j];
			if (B->o_pk[j] > pk)
				pk = B->o_pk[j];
			for (unsigned y = 0; y < WF_ROWS; y++)
				if (wf_get(B->o_wf[y], (unsigned)j) > w[y])
					w[y] = wf_get(B->o_wf[y], (unsigned)j);
		}
		B->raw[i] = rw;
		B->avg[i] = av;
		B->pk[i] = nw < ow ? 0 : pk;     /* zooming in: one old peak over every new column it covers would stay */
		B->last[i] = B->off[i] = 0;
		B->h[i] = 0xFF;
		for (unsigned y = 0; y < WF_ROWS; y++)
			wf_put(B->wf[y], i, w[y]);
	}
	s_bin = s_sub = 0;
	s_best = 0;
	s_frozen = false;                    /* the empty edges have to be measured */
	s_wf_dirty = true;
	s_marks_dirty = true;
}

static void zoom(int dir)
{
	uint32_t f = cursor_f(), ol = left_f(), ow = step_w();   /* the frequency heard, when listening */
	int s = (int)s_c.step + dir;
	char b[16], *o;

	if (s < 0 || s >= STEP_N)
		return;
	s_c.step = (uint8_t)s;
	s_c.center = f;                      /* zoom about the cursor */
	fit_center();
	rescale(ol, ow);
	cur_put(f);
	o = put(b, "SPAN ");
	khz_text(o, span_w());
	note(b, C_INFO);
}

/* the next signal over the squelch from the cursor that way, in the last sweep */
static bool seek(int dir)
{
	int i = (int)s_cur + dir;

	if (B->raw[s_cur] >= s_c.sq * 2u)    /* past the rest of the signal the cursor is on: not its other edge */
		while (i >= 0 && i < (int)N && B->raw[i] >= s_c.sq * 2u)
			i += dir;
	for (; i >= 0 && i < (int)N; i += dir)
		if (B->raw[i] >= s_c.sq * 2u && (!i || B->raw[i - 1] <= B->raw[i]) && (i + 1 >= (int)N || B->raw[i + 1] <= B->raw[i])
		    && !col_skipped((unsigned)i)) {
			cursor_to(i);
			return true;
		}
	return false;
}

static void save_channel(uint32_t f)
{
	/* revision 1, and the table as far as save (size, rev, save: 8 bytes), whatever a later system adds */
	const MemoryFeature_t *m = (const MemoryFeature_t *)SYS_Feature(SYS_FEATURE_MEMORY, 1);
	Channel_t ch;
	char b[22], *o;
	uint8_t mode = eff_mode(f);

	if (!m || m->size < 8u) {
		note("SYSTEM TOO OLD", C_TX);
		return;
	}
	if (f > FREQ_SAVED_MAX) {
		note("NOT ABOVE 999 MHZ", C_TX);
		return;
	}
	for (unsigned n = 0; n < s_ch_n; n++)
		if (B->chf[n] == f) {
			note("ALREADY A CHANNEL", C_WARN);
			return;
		}
	for (uint16_t n = 0; n < CHANNEL_COUNT; n++) {
		if (CHANNEL_Load(n, &ch))
			continue;
		memset(&ch, 0, sizeof ch);
		ch.rx = f;
		ch.tx = 0;                       /* receive only: a find, not a channel to send on */
		ch.narrow = mode == M_NFM;
		ch.scan = true;
		ch.has_ext = true;
		ch.mod = (uint8_t)(mode == M_AM ? MOD_AM : mode == M_USB ? MOD_USB : MOD_FM);
		ch.step = s_vfo.step;
		ch.squelch = s_vfo.squelch;
		ch.rx_tone = s_listen && f == s_listen_f ? s_tone : 0;   /* the station's tone, as heard */
		if (!m->save(n, &ch)) {
			note("NOT SAVED", C_TX);
			return;
		}
		if (n < s_ch_read && s_ch_n < CHANNEL_COUNT)
			B->chf[s_ch_n++] = f;            /* its tick (a slot not read yet is, by tick) */
		s_marks_dirty = true;
		o = put(b, "SAVED CH ");
		o = put_num(o, n + 1);
		if (ch.rx_tone) {
			o = put(o, "  ");
			TONE_Format(o, ch.rx_tone);
		}
		note(b, C_RX);
		return;
	}
	note("CHANNELS FULL", C_TX);
}

static void typing_end(bool use)
{
	s_typing = false;
	gTextActive = false;
	if (use && s_typed_n) {
		uint32_t f = 0;
		for (unsigned i = 0; i < 8u; i++)
			f = f * 10u + (uint32_t)(i < s_typed_n ? s_typed[i] - '0' : 0);
		if (FREQ_OK(f)) {
			listen_off();
			s_c.center = f;
			moved(false);
			cur_put(f);                  /* near the radio's ends the band stops short: not the middle column */
			s_exact = f;                 /* heard as typed */
			if (s_c.view == V_LEVEL)
				listen_on(f);            /* LEVEL hears its frequency all the time */
		} else
			note("NOT IN RANGE", C_TX);
	}
	s_redraw_text = true;
}

static AppsResult_t key_typing(KEY_Code_t k)
{
	int d = KEY_Digit(k);

	if (d >= 0) {
		if (s_typed_n < 8u)
			s_typed[s_typed_n++] = (char)('0' + d);
		if (s_typed_n == 8u)
			typing_end(true);
	} else if (k == KEY_STAR) {
		if (s_typed_n)
			s_typed_n--;
	} else if (k == KEY_ACT_MENU || k == KEY_EQUALS)
		typing_end(true);
	else if (k == KEY_ACT_EXIT)
		typing_end(false);
	draw_freq();
	return APPS_STAY;
}

/* listening: on to f, the band shown sliding along when it leaves it */
static void retune(uint32_t f)
{
	if (!FREQ_OK(f))
		return;
	if (s_fmrx || eff_mode(f) == M_WFM)
		listen_on(f);                    /* WFM: the FM receiver tunes there; into the broadcast band it takes over,
		                                  * out of its range the BK4819 does */
	else {
		s_listen_f = f;
		gVfo.freq = f;
		RADIO_Apply();
		tone_reset();
		s_q_ms = s_b_ms = s_own = 0;
	}
	band_to(f);
	draw_freq();
}

/* the cursor on f; off the band shown, that slides along */
static void band_to(uint32_t f)
{
	if (f < left_f())
		recenter(s_c.center - step_w() * ((left_f() - f) / step_w() + 1u));
	else if (f >= left_f() + span_w())
		recenter(s_c.center + step_w() * ((f - left_f() - span_w()) / step_w() + 1u));
	cursor_on(f);
}

/* listen where the cursor is: on the signal there when its column stands over the squelch, else on the radio's own
 * frequency or the one typed when that is in the column, else on the column's first channel (snap) */
static void listen_here(void)
{
	sig_then(freq_at(s_cur), J_LISTEN, true);
}

static void squelch_to(int sq, bool auto_sq)
{
	char b[22], *o;

	s_c.sq = (uint8_t)(sq < 20 ? 20 : sq > 120 ? 120 : sq);   /* -140 to -40 dBm */
	o = put(b, auto_sq ? "AUTO SQ " : "SQUELCH ");
	o = put_num(o, dbm_of(s_c.sq * 2u));
	put(o, "dBm");
	note(b, C_WARN);
	moved(true);
}

/* F 3: the frequency to skip, or not: LIST's row, the one heard, or the cursor's column */
static void skip_toggle(void)
{
	bool list = s_c.view == V_LIST && B->list[s_sel].f;
	uint32_t f = list ? B->list[s_sel].f : s_listen ? s_listen_f : freq_at(s_cur);
	uint32_t w = s_listen && !list ? 1u : step_w();
	unsigned n = 0, had = 0;
	char b[22], fb[12];

	for (unsigned k = 0; k < SKIP_N; k++) {   /* the ones there go: unskipped */
		uint32_t x = s_c.skip[k];
		had += x ? 1u : 0u;
		if (x && !((x >= f && x < f + w) || DIST(x, f) <= 250u))
			s_c.skip[n++] = x;
	}
	for (unsigned k = n; k < SKIP_N; k++)
		s_c.skip[k] = 0;
	if (n < had)
		note("UNSKIPPED", C_INFO);
	else {                             /* new: the first, the oldest out if all are taken */
		for (unsigned k = SKIP_N - 1u; k; k--)
			s_c.skip[k] = s_c.skip[k - 1u];
		s_c.skip[0] = f;
		n = 0;
		for (unsigned r = 0; r < LIST_N; r++)   /* out of LIST too */
			if (B->list[r].f && !skip_in(B->list[r].f, step_w()))
				B->list[n++] = B->list[r];
		for (; n < LIST_N; n++)
			B->list[n].f = 0;
		s_sel = 0;
		put(put(b, "SKIP "), UI_FormatFreq(fb, f));
		note(b, C_TX);
		if (s_listen && skip_in(s_listen_f, 1u) && s_c.view != V_LEVEL)
			listen_off();                /* on with the sweep, and AUTO passes it by */
	}
	s_marks_dirty = true;
	if (s_c.view == V_LIST)
		draw_list();
}

static void band_go(int dir)
{
	const Band_t *b;

	s_c.band = (uint8_t)((s_c.band + BAND_N + (unsigned)dir) % BAND_N);
	b = &BANDS[s_c.band];
	listen_off();
	s_c.center = b->center;
	s_c.step = b->step;
	s_c.mode = b->mode;
	s_cur = N / 2u;
	s_c.view = V_PAN;                    /* the new band seen at once */
	moved(false);
	note(b->name, C_INFO);
	draw_all();
}

/* the second jobs, after F; false: none, the key does its first */
static bool key_fn(KEY_Code_t k)
{
	switch (k) {
	case KEY_ACT_UP:
	case KEY_ACT_DOWN:
		squelch_to((int)s_c.sq + (k == KEY_ACT_UP ? 3 : -3), false);   /* 3 dB */
		s_sq_hold = s_in != 0;           /* held on, its repeats come as plain keys: F is theirs until it is let go */
		return true;
	case KEY_1:
		if (s_c.view == V_LEVEL || s_fmrx) {   /* no sweep between these listens to stop */
			note("NOT WHILE LISTENING", C_SOFT);
			return true;
		}
		s_frozen = !s_frozen;            /* listening: the bursts between the listens stop, and go on (burst_tick) */
		note(s_frozen ? (s_listen ? "HOLD: LISTEN ONLY" : "HOLD: SWEEP STOPPED") : "SWEEPING", C_INFO);
		return true;
	case KEY_3: skip_toggle(); return true;
	case KEY_0:
		for (unsigned i = 0; i < SKIP_N; i++)
			s_c.skip[i] = 0;
		s_marks_dirty = true;
		note("SKIPS CLEARED", C_INFO);
		return true;
	case KEY_4: band_go(-1); return true;
	case KEY_6: band_go(+1); return true;
	case KEY_2:
	case KEY_8: {                        /* the volume, as the menu's VOLUME (0 to 15): kept when the app is left */
		int v = (int)s_vfo.volume + (k == KEY_2 ? 1 : -1);
		char b[12];

		s_vfo.volume = gVfo.volume = (uint8_t)(v < 0 ? 0 : v > 15 ? 15 : v);
		if (s_fmrx)
			FMRX_SetVolume(s_vfo.volume);
		else if (s_listen)
			RADIO_Apply();               /* as the menu applies it */
		put_num(put(b, "VOLUME "), s_vfo.volume);
		note(b, C_INFO);
		s_fn = true;                     /* F stays on: 2 and 8 again go on with it */
		s_fn_ms = FN_MS;
		return true;
	}
	case KEY_5: {                        /* to the radio's own frequency (where CALL is), and heard there: the top line
		                                  * has the frequency itself then, not its column's low edge; MENU stops */
		uint32_t f = s_vfo.freq;

		listen_off();
		if (col_of(f) >= N) {
			s_c.center = f;
			moved(false);
		}
		cur_set(col_of(f));
		s_exact = f;
		listen_on(f);
		return true;
	}
	case KEY_ACT_MENU:                   /* leave with the radio's VFO there, as the other spectrum apps' MENU */
		if (FREQ_OK(cursor_f()))
			s_tune = cursor_f();
		else                             /* a column in the radio's gap (660-840 MHz) reads nothing, and tunes nothing */
			note("NOT IN RANGE", C_TX);
		return true;
	case KEY_ACT_EXIT: return true;     /* F let go */
	default: return false;
	}
}

static AppsResult_t key(KEY_Code_t k)
{
	if (!B)
		return APPS_EXIT;
	k = KEY_BASE(k);
	wake();
	/* A close look under way. AUTO's is dropped: the key is what is wanted now. One a key asked for (MENU, V/M, 7,
	 * 9, A/B) is finished here first, in one go as 1.7 did all of them: dropped, the save was lost, and LEVEL was
	 * left on no frequency ("---") by a second 9 tapped before the first had its listen. */
	if (s_job == J_AUTO)
		s_job = J_NONE;
	while (s_job)
		if (close_step())
			job_done();
	if (s_typing)
		return key_typing(k);
	if (s_fn || (s_sq_hold && (k == KEY_ACT_UP || k == KEY_ACT_DOWN))) {
		s_fn = false;
		if (key_fn(k)) {
			draw_bar();
			s_redraw_text = true;
			if (s_tune) {                /* F MENU */
				gAppsTune = s_tune;
				return APPS_TUNE;
			}
			return APPS_STAY;
		}
		draw_bar();
	}
	switch (k) {
	case KEY_ACT_EXIT:                   /* leaves from any view; it opens again in the one left (MENU stops listening) */
		return APPS_EXIT;
	case KEY_ACT_UP:
	case KEY_ACT_DOWN: {
		int dir = k == KEY_ACT_UP ? 1 : -1;
		if (s_c.view == V_LIST) {
			if (dir > 0 ? s_sel > 0 : s_sel + 1u < LIST_N && B->list[s_sel + 1u].f)
				s_sel = (uint8_t)(s_sel - dir);
			draw_list();
			return APPS_STAY;
		}
		if (s_listen) {                  /* WFM: the next 100 kHz; else the next channel */
			retune(s_fmrx ? (dir > 0 ? s_listen_f / 10000u + 1u : (s_listen_f - 1u) / 10000u) * 10000u
			       : next_chan(s_listen_f, dir));
			s_auto_live = false;
		} else
			cursor_to((int)s_cur + dir);
		return APPS_STAY;
	}
	case KEY_4:
	case KEY_6: {
		int dir = k == KEY_6 ? 1 : -1;
		if (s_listen) {                  /* fine: 1 kHz, 100 Hz in USB; 50 kHz in WFM */
			int32_t fine = s_fmrx ? 5000 : eff_mode(s_listen_f) == M_USB ? 10 : 100;
			retune((uint32_t)((int32_t)s_listen_f + dir * fine));
			return APPS_STAY;
		}
		recenter((uint32_t)((int32_t)s_c.center + dir * (int32_t)(span_w() / 4u)));
		break;
	}
	case KEY_2: zoom(-1); break;
	case KEY_8: zoom(+1); break;
	case KEY_5:
		if (!s_listen) {
			uint32_t f = freq_at(s_cur);
			recenter(f);
			cur_put(f);                  /* the middle, or where the radio's end leaves it */
		}
		break;
	case KEY_7:
	case KEY_9: {
		int dir = k == KEY_9 ? 1 : -1;
		if (s_listen) {                  /* listening: on to the next signal of the last sweep (AUTO leaves this one) */
			uint32_t f = s_listen_f;
			pass_by();
			listen_off();
			if (seek(dir))
				sig_then(freq_at(s_cur), J_HOP, true);
			else {
				note("NO SIGNAL THAT WAY", C_SOFT);
				if (s_c.view == V_LEVEL)     /* none that way: the sweep goes on; LEVEL stays on this one */
					listen_on(f);
			}
			break;
		}
		if (!seek(dir))
			note("NO SIGNAL THAT WAY", C_SOFT);
		return APPS_STAY;
	}
	case KEY_0:                          /* the next mode that is one here: in the broadcast band FM and NFM are WFM */
		do
			s_c.mode = (uint8_t)((s_c.mode + 1u) % M_COUNT);
		while (eff_mode(cursor_f()) != s_c.mode);
		if (s_listen)
			listen_on(s_listen_f);
		draw_tags();
		return APPS_STAY;
	case KEY_1:
		if (s_c.view == V_LEVEL) {
			stats_reset();
			memset(B->hist, 0, sizeof B->hist);
			s_hist_dirty = true;
			note("RESET", C_INFO);
			break;
		}
		s_c.trace = (uint8_t)((s_c.trace + 1u) % T_COUNT);
		for (unsigned i = 0; i < N; i++)
			B->pk[i] = s_c.trace == T_PEAK ? 0 : B->pk[i];
		note(TRACE_NAME[s_c.trace], C_INFO);
		moved(true);
		break;
	case KEY_3:
		s_c.autol = !s_c.autol;
		if (!s_c.autol)
			s_auto_live = false;
		note(s_c.autol ? "AUTO LISTEN ON" : "AUTO LISTEN OFF", C_INFO);
		break;
	case KEY_STAR:
		if (!s_in) {                     /* no F of our own: * and # (the radio's F with DN and UP) step it */
			squelch_to((int)s_c.sq - 3, false);
			break;
		}
		if (s_floor < 0) {
			note("NO SWEEP YET", C_SOFT);
			return APPS_STAY;
		}
		squelch_to((s_floor + 20) / 2, true);   /* 10 dB over the noise floor */
		break;
	case KEY_HASH:
		squelch_to((int)s_c.sq + 3, false);
		break;
	case KEY_ACT_MENU:
		s_auto_live = false;             /* the listening is the user's from here */
		if (s_c.view == V_LIST) {
			if (!B->list[s_sel].f)
				return APPS_STAY;
			uint32_t f = B->list[s_sel].f;
			bool far = col_of(f) >= N;

			if (B->list[s_sel].mode < M_COUNT)
				s_c.mode = B->list[s_sel].mode;   /* heard in the mode it was found in */
			if (far) {                   /* not in the band shown: that moves there, and nothing is measured yet */
				s_c.center = f;
				moved(false);
			}
			cur_put(f);
			s_c.view = V_PAN;
			draw_all();
			/* where it really is: the whole signal its column is part of, looked at closely, then heard */
			if (far && !s_listen) {
				s_job = J_LISTEN;
				s_job_f = f;
				s_job_snap = false;
				s_cl_at = 0;
				s_cl_kind = 3;
				rf_start(f - 2500u, f + 2500u);
			} else
				sig_then(f, J_LISTEN, false);
			return APPS_STAY;
		}
		if (s_listen && s_c.view == V_PAN) {
			if (s_c.autol)               /* AUTO would take it again at once */
				pass_by();
			listen_off();
		} else if (!s_listen)
			listen_here();
		break;
	case KEY_ACT_VM:                     /* the signal, not its column's low edge */
		sig_then(s_c.view == V_LIST && B->list[s_sel].f ? B->list[s_sel].f : cursor_f(), J_SAVE, false);
		break;
	case KEY_ACT_AB:
		s_c.view = (uint8_t)((s_c.view + 1u) % V_COUNT);
		if (s_c.view == V_LEVEL) {       /* LEVEL hears the cursor's frequency all the time, AUTO or not */
			s_auto_live = false;
			if (!s_listen)
				listen_here();
		} else if (s_c.view == V_PAN && s_listen && !s_auto_live)
			listen_off();
		s_sel = 0;
		draw_all();
		return APPS_STAY;
	case KEY_EQUALS:
		s_typing = true;
		s_typed_n = 0;
		gTextActive = true;              /* # and * are this app's while typing */
		draw_freq();
		s_redraw_text = true;
		return APPS_STAY;
	default:
		return APPS_STAY;
	}
	s_redraw_text = true;
	return APPS_STAY;
}

/* ------------------------------------------------------------------------------------------- the app */
static void conf_default(void)
{
	s_c.center = gVfo.freq;
	s_c.step = 5;                        /* 12.5 kHz: 800 kHz shown */
	s_c.mode = M_FM;                     /* enter() takes the VFO's */
	s_c.trace = T_LIVE;
	s_c.autol = 0;
	s_c.view = V_PAN;
	s_c.sq = 60;                         /* dBm + 160: -100 dBm */
	s_c.band = 0;
	for (unsigned i = 0; i < SKIP_N; i++)
		s_c.skip[i] = 0;
}

static uint32_t conf_sum(void)
{
	const uint8_t *p = (const uint8_t *)&s_c;
	uint32_t h = 0;

	for (unsigned i = 0; i < sizeof s_c; i++)
		h = h * 31u + p[i];
	return h;
}

/* the app's flash record: revision 1 has load and save, all that is used (asking for the header's own, 2, found
 * nothing on system 1.0.25, and the settings were not kept there) */
static const StorageFeature_t *store(void)
{
	const StorageFeature_t *st = (const StorageFeature_t *)SYS_Feature(SYS_FEATURE_STORE, 1);
	return st && st->size >= 12u && st->load && st->save ? st : 0;
}

/* the mode the radio's VFO hears f in: automatic modulation is AM in the airband (108-136 MHz) */
static uint8_t vfo_mode(uint32_t f)
{
	return gVfo.mod == MOD_AM || (gVfo.mod == MOD_AUTO && f >= 10800000u && f < 13600000u) ? M_AM
	       : gVfo.mod == MOD_USB ? M_USB : gVfo.wfm ? M_WFM : gVfo.narrow ? M_NFM : M_FM;
}

#ifdef SYS_FEATURE_MENU
/* a setting's time in seconds, from its text ("10S", "5 MIN", "1 HOUR"); 0: ALWAYS, OFF, or no such setting */
static uint32_t setting_s(const char *name)
{
	SetRow_t r;

	for (int sec = 0; sec < s_menu->sections(); sec++)
		for (int k = 0, id; (id = s_menu->row(sec, k)) >= 0; k++) {
			const char *a, *b = name;
			uint32_t n = 0;

			if (!s_menu->get(id, &r) || !r.name || !r.value)
				continue;
			for (a = r.name; *a && *a == *b; a++, b++)
				;
			if (*a || *b)
				continue;
			for (a = r.value; *a >= '0' && *a <= '9'; a++)
				n = n * 10u + (uint32_t)(*a - '0');
			while (*a == ' ')
				a++;
			return *a == 'H' ? n * 3600u : *a == 'M' ? n * 60u : n;
		}
	return 0;
}
#endif

/* Somebody is at the radio (a key, PTT, the screen drawn afresh) or a signal is heard: the idle time starts again,
 * and a picture that was left alone is drawn again. */
static void wake(void)
{
	s_idle_ms = 0;
	s_held = false;
	if (s_dark) {
		s_dark = false;
		draw_all();
	}
}

/* ~LA (app/live.h): the view (0 PAN 1 LIST 2 LEVEL), the mode heard, AUTO, listening, the cursor's frequency, the middle of the
 * band, a column's width, the noise floor, the squelch and the level now in dBm, peak hold on, the tone heard, then the last sweep and
 * the peak hold, 64 columns each, 2 dB a step from -130 dBm (0: no reading) */
static const LiveFeature_t *s_live;
static void live_col(const uint16_t *raw)
{
	uint8_t h[N];

	for (unsigned i = 0; i < N; i++) {
		int v = raw[i] ? (dbm_of(raw[i]) + 132) / 2 : 0;
		h[i] = (uint8_t)(v < 0 ? 0 : v > 75 ? 75 : v);
	}
	s_live->bytes(h, N);
}

static void live(void)
{
	const LiveFeature_t *l = s_live;
	char t[8] = "";

	if (!B)
		return;
	l->num(s_c.view);
	l->text(MODE_NAME[eff_mode(cursor_f())]);
	l->num(s_c.autol);
	l->num(s_listen);
	l->num((int32_t)cursor_f());
	l->num((int32_t)s_c.center);
	l->num((int32_t)step_w());
	l->num(s_floor > 0 ? dbm_of((uint16_t)s_floor) : 0);
	l->num((int)s_c.sq - 160);
	l->num(s_listen ? dbm_of(listen_raw()) : 0);
	l->num(s_c.trace == T_PEAK);
	if (s_listen && s_tone)
		TONE_Format(t, s_tone);
	l->text(t);
	live_col(B->raw);
	live_col(B->pk);
}

/* "!go" (app/live.h), as the keys do it */
static bool act(char what, int32_t v)
{
	uint32_t f = (uint32_t)v;

	if (!B)
		return false;
	wake();
	if (s_job == J_AUTO)                 /* AUTO's close look is dropped, one that was asked for finished: as key() */
		s_job = J_NONE;
	while (s_job)
		if (close_step())
			job_done();
	if (s_typing)
		typing_end(false);
	switch (what) {
	case 'f':
	case 'r':
		if (!FREQ_OK(f))
			return false;
		if (what == 'r') {
			recenter(f);
			break;
		}
		s_auto_live = false;
		band_to(f);
		s_exact = f;
		listen_on(f);
		break;
	case 'l':
		s_auto_live = false;
		if (!v)
			listen_off();
		else if (!s_listen)
			listen_here();
		break;
	case 'z': zoom(v < 0 ? -1 : 1); break;
	case 'm':
		if (v < 0 || v >= M_COUNT)
			return false;
		s_c.mode = (uint8_t)v;
		if (s_listen)
			listen_on(s_listen_f);
		break;
	case 'b':
		if (v < 0 || v >= (int32_t)BAND_N)
			return false;
		band_go((int)v - (int)s_c.band);
		break;
	case 'a':
		s_c.autol = v != 0;
		if (!v)
			s_auto_live = false;
		break;
	case 'p':
		s_c.trace = v ? T_PEAK : T_LIVE;
		if (v)
			memset(B->pk, 0, sizeof B->pk);
		moved(true);
		break;
	case 'q': squelch_to((int)v + 160, false); break;
	default: return false;
	}
	draw_all();
	return true;
}

static void enter(void)
{
	if ((s_live = (const LiveFeature_t *)SYS_Feature(SYS_FEATURE_LIVE, 2u)) != 0) {
		s_live->app(live);
		s_live->go(act);
	}
	const StorageFeature_t *st = store();
	uint32_t room = 0;
	int cut;

	palette();
	s_lock = s_dark = s_held = false;
	s_idle_ms = s_idle_lim = s_hold_lim = 0;
#ifdef SYS_FEATURE_MENU
	{
		/* as far as keylock (40 bytes), whatever a later system adds. The idle time: the shorter of BACKLIGHT and
		 * SLEEP, and a second for the light to fade (read before the VFO is: reading a setting ends dual watch's
		 * look at the other side). The sweep is held only from SLEEP's time on */
		const MenuFeature_t *m = (const MenuFeature_t *)SYS_Feature(SYS_FEATURE_MENU, 1);
		s_menu = m && m->size >= 40u && m->sections && m->row && m->get && m->keylock ? m : 0;
		if (s_menu) {
			uint32_t a = setting_s("BACKLIGHT"), b = setting_s("SLEEP");
			if (!a || (b && b < a))
				a = b;
			s_idle_lim = a ? a * 1000u + 1000u : 0u;
			s_hold_lim = b * 1000u;
		}
	}
#endif
	B = (Big_t *)SCRATCH_Get(&room);
	if (!B || room < sizeof *B)
		B = 0;                           /* no room: tick says so, any key leaves */
	s_vfo = gVfo;
	s_tune = 0;
	if (!B)
		return;
	memset(B, 0, sizeof *B);             /* scratch RAM comes as the last user left it */
	if (!(st && st->load(CONF_KEY, &s_c, sizeof s_c) == sizeof s_c)
	    || s_c.step >= STEP_N || s_c.mode >= M_COUNT || s_c.trace >= T_COUNT || s_c.view >= V_COUNT || !FREQ_OK(s_c.center))
		conf_default();
	if (s_c.band >= BAND_N)
		s_c.band = 0;
	{
		/* revision 1, as far as release (20 bytes), whatever a later system adds. PTT is claimed apart from F: the
		 * app is receive only, and a claimed PTT neither keys the radio (on the VFO's frequency, not the one heard)
		 * nor closes the app */
		const InputFeature_t *in = (const InputFeature_t *)SYS_Feature(SYS_FEATURE_INPUT, 1);
		s_in = in && in->size >= 20u && in->claim(INPUT_BIT(KEY_HASH)) ? in : 0;
		if (s_in)
			(void)s_in->claim(INPUT_PTT);
	}
	s_fn = s_frozen = s_sq_hold = s_nofm = false;
	s_swp = 0;
	s_ch_read = s_ch_n = 0;
	s_job = J_NONE;
	s_call = false;
	s_call_n = 0;
	tone_reset();
	/* the level the radio's own squelch opens at on the VFO's frequency, as the radio set the chip up for it */
	s_sq_open = (uint16_t)(BK4819_ReadRegister(0x78) >> 8);
	/* it opens on the radio's own frequency, the cursor on it, in its mode; the rest is as it was left */
	if (FREQ_OK(gVfo.freq))
		s_c.center = gVfo.freq;
	s_exact = gVfo.freq;
	s_c.mode = vfo_mode(gVfo.freq);
	cut = APP_Shortcut();                /* BUTTON MAP's SDR LIST, SDR LEVEL, SDR AUTO: 1 to 3; 0 opened as ever */
	if (cut == 1 || cut == 2)
		s_c.view = (uint8_t)cut;
	else if (cut == 3) {
		s_c.view = V_PAN;
		s_c.autol = 1;
	}
	fit_center();
	cur_put(gVfo.freq);                  /* near the radio's ends the band stops short */
	s_saved = conf_sum();
	s_listen = s_auto_live = s_typing = false;
	s_note_ms = 0;
	s_floor = -1;                        /* measured again: the first sweep sets it */
	traces_reset();
	APP_HoldSaves(true);                 /* the VFO is the app's while it is open */
	probe_begin();
	if (s_c.view == V_LEVEL)
		listen_on(freq_at(s_cur));
}

static void leave(void)
{
	if (s_live)
		s_live->app(0);
	const StorageFeature_t *st = store();
	bool probing = !s_listen || s_fmrx;

	if (!B)
		return;
	if (s_typing)
		typing_end(false);
	if (s_in)
		s_in->release(INPUT_BIT(KEY_HASH) | INPUT_PTT);
	s_in = 0;
	tone_reset();
	fm_off();
	gVfo = s_vfo;                        /* the VFO as it was (with the volume as set here) */
	if (s_tune) {
		/* F MENU: the system puts the VFO on the frequency next (APPS_TUNE). The mode heard goes with it, where the
		 * VFO would not hear it so by itself */
		uint8_t m = eff_mode(s_tune);

		gVfo.freq = s_tune;
		if (m != M_AM && m != M_USB) {
			gVfo.wfm = m == M_WFM;
			gVfo.narrow = m == M_NFM;
		}
		if (vfo_mode(s_tune) != m)
			gVfo.mod = m == M_AM ? MOD_AM : m == M_USB ? MOD_USB : MOD_FM;
	}
	s_listen = s_auto_live = false;
	if (probing)                         /* the receiver set up for it once */
		RADIO_ProbeEnd();
	else
		RADIO_Apply();
	APP_HoldSaves(false);
	if (st && conf_sum() != s_saved)     /* a save erases a flash sector: only when something changed */
		st->save(CONF_KEY, &s_c, sizeof s_c);
}

static AppsResult_t tick(bool full)
{
	uint16_t ms = gAppTickMs;
	bool lock = false;

	if (!B) {
		if (full) {
			ST7735S_FillRect(0, 0, LCD_WIDTH, LCD_HEIGHT, C_BG);
			UI_PrintString("NO SCRATCH RAM", 22, 52, C_TX, C_BG, 1);
			UI_PrintString("ANOTHER APP HAS IT", 10, 64, C_SOFT, C_BG, 1);
		}
		return APPS_STAY;
	}
#ifdef SYS_FEATURE_MENU
	lock = s_menu && s_menu->keylock(-1) > 0;
#endif
	if (lock != s_lock) {                /* the padlock comes or goes: the pill makes room; somebody is there */
		s_lock = lock;
		if (lock)
			s_fn = false;
		wake();
		draw_bar();
	}
	if (full) {                          /* at the start, after the help page, after sleep */
		s_dark = s_held = false;
		s_idle_ms = 0;
		draw_all();
	}
	if (s_skip_ms)
		s_skip_ms = s_skip_ms > ms ? (uint16_t)(s_skip_ms - ms) : 0u;
	if (s_in) {                          /* F: pressed, it waits for the next key; pressed again, not */
		InputEdge_t e[4];
		uint8_t n = s_in->edges(e, 4);
		for (uint8_t i = 0; i < n; i++) {
			wake();                      /* every contact's edges come here, also a key the key lock keeps from key() */
			if (!e[i].down)
				s_sq_hold = false;       /* a key let go: F UP or DOWN is no longer held */
			else if (e[i].contact >= INPUT_PTT_A)
				note("RECEIVE ONLY", C_TX);
			else if (e[i].contact == KEY_HASH && !s_typing && !s_lock) {   /* locked: F is not armed either */
				s_fn = !s_fn;
				s_fn_ms = FN_MS;
				draw_bar();
			}
		}
	}
	if (s_fn && (s_fn_ms = s_fn_ms > ms ? (uint16_t)(s_fn_ms - ms) : 0u) == 0u) {
		s_fn = false;
		if (!s_dark)
			draw_bar();
	}
	if (s_ch_read < CHANNEL_COUNT) {     /* the memory channels, for their ticks */
		Channel_t ch;
		for (unsigned k = 0; k < CH_A_TICK && s_ch_read < CHANNEL_COUNT; k++, s_ch_read++)
			if (CHANNEL_Load(s_ch_read, &ch) && ch.rx && s_ch_n < CHANNEL_COUNT)
				B->chf[s_ch_n++] = ch.rx;
		if (s_ch_read >= CHANNEL_COUNT) {
			s_marks_dirty = true;
			if (s_c.view == V_PAN && !s_dark)
				draw_arrow();
		}
	}
	if (s_note_ms && (s_note_ms = s_note_ms > ms ? (uint16_t)(s_note_ms - ms) : 0u) == 0u)
		s_redraw_text = true;
	/* Idle. An app cannot ask whether the backlight is on or the radio asleep, so it is worked out: nobody at the
	 * keys, and nothing heard, for as long as BACKLIGHT or SLEEP is set to (s_idle_lim; never where those cannot be
	 * read, or with both off). Then nothing is drawn, but the sweep goes on: LIST, the peaks, the waterfall and CALL
	 * are there for whoever comes back (an app left open to see what came up). Only from SLEEP's time on (s_hold_lim)
	 * is the sweep held too; with AUTO on it goes on at a ninth of its rate. A signal AUTO takes wakes the picture,
	 * and so does any key. */
	if (s_listen && (s_fmrx ? s_fm_raw >= s_c.sq * 2u : RADIO_State() == RADIO_RX_OPEN))
		wake();                          /* a signal heard lights the screen (the system's RX light) */
	else if (s_idle_ms < 0xFFFF0000u)
		s_idle_ms += ms;
	if (!s_dark && s_idle_lim && s_idle_ms >= s_idle_lim) {
		s_dark = true;
		draw_bar();                      /* IDLE, and the line that says so: what a screen still lit shows */
		draw_bottom();
	}
	if (s_dark && !s_held && s_hold_lim && s_idle_ms >= s_hold_lim) {
		s_held = true;
		draw_bottom();
	}
	if (s_job) {                         /* a close look: a few looks a tick, the keys read in between */
		for (unsigned n = 0; n < PROBES && s_job; n++)
			if (close_step())
				job_done();
	} else if (s_listen) {
		listen_tick();
		if (s_listen)
			burst_tick(ms);
	} else if (!s_frozen) {
		if (!s_held)
			sweep_tick(PROBES, false);
		else if (s_c.autol && ++s_slow >= 3u) {
			s_slow = 0;
			sweep_tick(1, false);
		}
	}
	if (s_dark)
		return APPS_STAY;
	if (s_redraw_text) {
		s_redraw_text = false;
		draw_bar();
		draw_freq();
		draw_tags();
		if (s_c.view == V_PAN) {
			for (unsigned i = 0; i < N; i++)
				if (B->h[i] == 0xFF)
					draw_col(i);
			draw_arrow();
			if (s_wf_dirty)
				draw_waterfall();
		}
		draw_bottom();
	}
	if ((s_listen || s_c.view == V_LEVEL) && (s_draw_ms += ms) >= 100u) {   /* the level ten times a second while
	                                                                         * listening; LEVEL's "---" when not */
		s_draw_ms = 0;
		draw_bar();
		draw_tags();
		if (s_c.view == V_LEVEL)
			draw_level(false);
	}
	if (s_c.view == V_LIST && (s_list_ms = (uint16_t)(s_list_ms + ms)) >= 1000u) {   /* the ages, listening or not */
		s_list_ms = 0;
		draw_list();
	}
	return APPS_STAY;
}

static bool own_rx(void) { return true; }   /* the receiver is its own: no call comes over it, and dual watch waits */

const AppDef_t APP_SDR = { "SDR", enter, key, tick, leave, false, false,
	"UP/DN  CURSOR / TUNE\n"
	"4 6  PAN / FINE TUNE\n"
	"2 8  ZOOM IN / OUT\n"
	"5  CENTER ON CURSOR\n"
	"7 9  PREV/NEXT SIGNAL\n"
	"0  MODE\n"
	"1  TRACE\n"
	" (LEVEL: START AGAIN)\n"
	"3  AUTO LISTEN\n"
	"*  AUTO SQUELCH\n"
	"MENU  LISTEN\n"
	"V/M  SAVE CHANNEL\n"
	"A/B  PAN LIST LEVEL\n"
	"=  TYPE A FREQUENCY\n"
	"EXIT  LEAVE, VFO BACK\n"
	"F MENU  TUNE THERE\n"
	"F UP/DN  SQUELCH\n"
	"F 2 8  VOLUME UP / DN\n"
	"F 1  HOLD / SWEEP\n"
	" (LISTENING: NO SWEEP\n"
	" BETWEEN, OR AGAIN)\n"
	"F 3  SKIP / UNSKIP\n"
	"F 0  CLEAR SKIPS\n"
	"F 4 6  BANDS\n"
	"F 5  HEAR THE VFO'S\n"
	" FREQUENCY, A CALL\n"
	"PTT  RECEIVE ONLY\n"
	"LISTENING: UP/DN GO\n"
	"BY THE VFO'S STEP\n"
	"BLUE TICK: CHANNEL\n"
	"RED TICK: SKIPPED\n"
	"GREEN TICK: A CALL", own_rx };
