/* Open-UV5R-Mini: the main screen as data. See app/live.h. */
#include "app/live.h"
#include "app/apps.h"
#include "app/audiolink.h"
#include "app/mictrace.h"
#include "app/taskman.h"
#include "driver/crash.h"
#include "app/monitor.h"
#include "radio/radio.h"
#include "store/calib.h"
#if MON_ENABLE

enum { L_MAIN, L_APP, L_MORE, L_HEARD, L_HEARD2, L_A, L_B, L_NOW_A, L_NOW_B, L_SCOPE, L_N };
static const char KIND[L_N + 1] = "MABHI0123S";
static void    (*s_app)(void), (*s_more)(void);
static bool    (*s_act)(char what, int32_t v);
static uint32_t s_sum[L_N];              /* what each kind said last; 0: it goes again */
static uint8_t  s_at;
static char    *s_o, *s_end;

void LIVE_Start(void)
{
	for (unsigned i = 0; i < L_N; i++)
		s_sum[i] = 0;
	s_at = L_N - 1u;
}

static void put(char c)
{
	if (s_o < s_end)
		*s_o++ = c;
}

static void text(const char *t)
{
	unsigned n = 0;

	while (t[n])
		n++;
	while (n && t[n - 1u] == ' ')        /* a name's padding */
		n--;
	for (; n; n--, t++)
		put(*t < ' ' || *t > '}' || *t == '|' ? '?' : *t);
	put('|');
}

static void num(int32_t v)
{
	char d[10];
	unsigned n = 0;
	uint32_t u = v < 0 ? 0u - (uint32_t)v : (uint32_t)v;

	if (v < 0)
		put('-');
	do
		d[n++] = (char)('0' + u % 10u);
	while (u /= 10u);
	while (n)
		put(d[--n]);
	put('|');
}

static void bytes(const uint8_t *b, unsigned n)
{
	while (n--) {
		put((char)('0' + (*b > 75u ? 75u : *b)));
		b++;
	}
	put('|');
}

void LIVE_App(void (*fill)(void))
{
	s_app = fill;
	if (!fill) {
		s_act = 0;
		s_more = 0;
	}
}

static void act(bool (*a)(char, int32_t)) { s_act = a; }
static void more(void (*fill)(void)) { s_more = fill; }

const LiveFeature_t LIVE_FEATURE = { sizeof(LiveFeature_t), 3, LIVE_App, num, text, bytes, act, more };

const char *LIVE_Go(const char *s)
{
	char what = *s++;
	bool neg;
	int32_t v = 0;
	const char *why;

	while (*s == ' ')
		s++;
	neg = *s == '-';
	s += neg;
	if (!what || *s < '0' || *s > '9')
		return "go LETTER NUMBER";
	for (; *s >= '0' && *s <= '9'; s++)
		v = v * 10 + (*s - '0');
	v = neg ? -v : v;
	why = APP_Go(s_act && what != 'x' ? 0 : what, v);   /* 0: only whether anything may be done now */
	if (!why && s_act && what != 'x')
		return s_act(what, v) ? 0 : "not in this app";
	return why;
}

static void heard_line(int from)
{
	Reception_t h;

	for (int i = from; i < from + 5 && APP_Heard(i, &h); i++) {
		num((int32_t)h.freq);
		num((int32_t)(h.end / 1000u));
		num((int32_t)(h.len_ms / 100u));
		num(h.ch + 1);
		num(h.side);
		num(h.times);
	}
}

static void main_line(const Live_t *l, const UiMain_t *v)
{
	text(l->screen);
	text(l->app);
	if (!v)
		return;
	num(v->active);
	num(l->view);
	num(l->dual);
	num(v->dual_watch);
	num(v->scan ? 1 + v->scan_hold : 0);
	num(l->monitor);
	num(v->locked);
	num(v->fkey);
	num(l->battery);
	num(l->volume);
	num(v->lamp + v->strobe);
	text(v->entry);
	text(v->name);
	text(v->bottom);
}

static void side_line(const Live_t *l, const UiMain_t *v, unsigned n)
{
	static const char *const MOD[] = { "FM", "AM", "USB" };
	const UiSide_t *u = &v->side[n];
	bool ch = u->num && u->num != UI_NUM_NONE;

	num((int32_t)u->freq);
	num(u->rx_only ? 0 : (int32_t)u->tx_freq);
	num(ch ? u->num : 0);
	text(ch ? v->chan[n] : u->wfm ? u->label : "");
	text(ch ? l->zone[n] : "");
	text(u->wfm ? "WFM" : u->mode[0] ? u->mode : MOD[u->am > 2u ? 0u : u->am]);
	num(u->narrow);
	num(u->high_power);
	num(u->rx_only);
	text(u->rx_tone);
	text(u->tx_tone);
	num(u->squelch);
	num(u->step);
	num(u->scan_skip);
}

static void now_line(const UiSide_t *u)
{
	num(u->state);
	num(u->dbm_now);
	num(u->pk);
	num(u->noise);
	num(u->fm_level);
	num(u->mic);
	text(u->heard);
	text(u->since);
}

static void scope_line(const Live_t *l)
{
	const LiveScope_t *v = &l->scope;

	num(v->scope);
	if (v->scope == UI_SCOPE_NONE)
		return;
	num(v->col_mark);
	num((int32_t)l->spec_f);
	num((int32_t)l->spec_step);
	num((int32_t)v->pk_freq);
	num(v->pk_dbm);
	if (v->scope == UI_SCOPE_SPEC) {     /* the levels themselves: the radio's columns are 11 steps high */
		uint8_t c[UI_SCOPE_N];

		for (unsigned i = 0; i < UI_SCOPE_N; i++) {
			int h = l->spec[i] ? ((int)l->spec[i] / 2 - 28) / 2 : 0;
			c[i] = (uint8_t)(h < 0 ? 0 : h);
		}
		bytes(c, UI_SCOPE_N);
	} else
		bytes(v->col, UI_SCOPE_N);
}

/* What the receiver read about the squelch (~LT). A closing goes in four lines and an opening in two, the sound's lines
 * between them */
static void hex(uint32_t v, unsigned digits)
{
	while (digits--)
		put("0123456789ABCDEF"[v >> 4u * digits & 15u]);
}

static void tail_set(const TailTrace_t *t)
{
	num(t->squelch);
	for (unsigned i = 0; i < 4u; i++)
		hex(t->set[i], 4);
	put('|');
	for (unsigned i = 0xC1u; i <= 0xC9u; i++)
		hex(CALIB_Byte((uint16_t)i), 2);
	put('|');
}

static const uint8_t *reading(const TailTrace_t *t, unsigned i)
{
	return t->r[(t->at + TAIL_READINGS - t->n + i) % TAIL_READINGS];
}

static void tail_readings(const TailTrace_t *t, unsigned i, unsigned end)
{
	for (; i < t->n && i < end; i++) {
		const uint8_t *r = reading(t, i);

		hex((uint32_t)r[0] << 16 | (uint32_t)r[1] << 8 | r[2], 6);
	}
	put('|');
}

/* RSSI, noise or glitch of a quiet second's reading */
static unsigned tail_value(const uint8_t *r, unsigned what)
{
	return what == 0 ? r[0] * 2u + (r[2] >> 7) : what == 1u ? r[1] & 0x7Fu : (r[2] & 0x7Fu) * 2u;
}

/* the least, the middle and the most of them */
static void tail_spread(const TailTrace_t *t, unsigned what)
{
	uint16_t v[TAIL_READINGS];

	for (unsigned i = 0; i < t->n; i++) {
		uint16_t x = (uint16_t)tail_value(t->r[i], what);
		unsigned k = i;

		for (; k && v[k - 1u] > x; k--)
			v[k] = v[k - 1u];
		v[k] = x;
	}
	num(v[0]);
	num(v[t->n / 2u]);
	num(v[t->n - 1u]);
}

/* 113 characters at most: on a busy radio each start of the cable has three lines of the sound in it, and a longer line would find
 * no room behind them and hold up all the others (app/monitor.c SHORT_LINE) */
static bool tail_line(char *o, unsigned max)
{
	static uint8_t id, part, what;
	const TailTrace_t *t = RADIO_TailWaits();
	unsigned open = 0, each;

	if (!t)
		return false;
	if (t->id != id || t->what != what)
		part = 0;
	id = t->id;
	what = t->what;
	s_o = o;
	s_end = o + max - 1u;
	put('T');
	put(" COQ"[what & 3u]);
	put('|');
	if (what == TAIL_CLOSED)
		num(id);
	if (what != TAIL_QUIET)
		num(part);
	each = what == TAIL_OPENED ? TAIL_FIRST : 16u;
	if (part) {
		tail_readings(t, (part - 1u) * each, part * each);
	} else {
		num((int32_t)t->ms);
		num((int32_t)t->freq);
		if (what == TAIL_CLOSED) {
			num(t->n);
			num(t->idle);
			num(t->noise);
			num(t->level);
		} else if (what == TAIL_OPENED)
			num(t->late);
		else {
			for (unsigned i = 0; i < t->n; i++)
				open += t->r[i][1] >> 7;
			num((int32_t)open);
			for (unsigned i = 0; i < 3u; i++)
				tail_spread(t, i);
		}
		tail_set(t);
	}
	*s_o = 0;
	if (what != TAIL_QUIET && part * each < (what == TAIL_OPENED ? TAIL_FIRST : t->n)) {
		part++;
		return true;
	}
	part = 0;
	RADIO_TailSent();
	return true;
}

static void crash_fields(void)
{
	const CrashLast_t *c = CRASH_Last();

	put('R');
	put('|');
	num(c->how);
	num(c->vec);
	hex(c->pc, 8);
	put('|');
	hex(c->rets, 8);
	put('|');
	hex(c->hang_pc, 8);
	put('|');
	put(c->at ? (char)c->at : '-');
	put('|');
	num((int32_t)c->up_ms);
	num(c->stack);
	num(c->asserts);
	hex(c->assert_at, 8);
	put('|');
	num(c->view);
	num(c->screen);
	text(c->cmd);
	num((int32_t)(c->cmd_ms > 99999u ? 99999u : c->cmd_ms));
	num((int32_t)TASKS_StackLeft());
	num((int32_t)CRASH_Asserts());
}

void LIVE_Crash(char *o, unsigned max)
{
	s_o = o;
	s_end = o + max - 1u;
	for (const char *p = "@crash "; *p; p++)
		put(*p);
	crash_fields();
	*s_o = 0;
}

static bool crash_line(char *o, unsigned max)
{
	static bool was;
	static uint32_t at;
	bool on = AUDIO_On(), now = on && (!was || gAppsUptimeMs - at > 60000u);

	was = on;
	if (!now)
		return false;
	at = gAppsUptimeMs;
	s_o = o;
	s_end = o + max - 1u;
	put('T');
	crash_fields();
	*s_o = 0;
	return true;
}

/* A second of the microphone, or the whole transmission (~LTM): one every other call, the rest of the data between them */
static bool mic_line(char *o, unsigned max)
{
	static bool turn;
	const MicSecond_t *m = MICTRACE_Next();

	turn = m && !turn;
	if (!turn)
		return false;
	s_o = o;
	s_end = o + max - 1u;
	put('T');
	put('M');
	put('|');
	num(m->tx);
	num(m->second);
	num((int32_t)m->ms);
	num(m->n);
	num(m->least);
	num(m->middle);
	num(m->most);
	for (unsigned i = 0; i < 3u; i++)
		num(m->over[i]);
	hex(m->reg7d, 4);
	put('|');
	hex(CALIB_Byte(0x210), 2);
	put('|');
	num((int32_t)gRadioMicTrim - 15);
	*s_o = 0;
	MICTRACE_Sent();
	return true;
}

/* One kind a call, so that a tick has little to do; each comes round every 10 ticks */
bool LIVE_Line(char *o, unsigned max)
{
	Live_t l;
	uint32_t h = 5381u;

	if (crash_line(o, max) || (AUDIO_On() && tail_line(o, max)) || mic_line(o, max))
		return true;
	s_at = (uint8_t)((s_at + 1u) % L_N);
	APP_Live(&l);
	if ((!l.v && s_at >= L_A) || (s_at == L_APP && (!s_app || l.v)) || (s_at == L_MORE && (!s_more || l.v)))
		return false;
	s_o = o;
	s_end = o + max - 1u;
	put(KIND[s_at]);
	switch (s_at) {
	case L_MAIN:  main_line(&l, l.v); break;
	case L_APP:   s_app(); break;
	case L_MORE:  s_more(); break;
	case L_HEARD: heard_line(0); break;
	case L_HEARD2: heard_line(5); break;
	case L_A:     side_line(&l, l.v, 0); break;
	case L_B:     side_line(&l, l.v, 1); break;
	case L_NOW_A: now_line(&l.v->side[0]); break;
	case L_NOW_B: now_line(&l.v->side[1]); break;
	default:      scope_line(&l);
	}
	*s_o = 0;
	for (const char *p = o; *p; p++)
		h = h * 33u ^ (uint8_t)*p;
	h += !h;
	if (h == s_sum[s_at])
		return false;
	s_sum[s_at] = h;
	return true;
}
#endif
