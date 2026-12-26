/* The squelch at levels 1 to 4 with one NRFB radio's own readings (2026-12-24, RADIO_TailTrace on firmware 1.7), played to the
 * real radio/radio.c: how often an empty channel opens it, how much of a weak station is heard, how long the noise after a station
 * is. Built by tests/squelch_levels_host.py on radio_host.c's stand-in drivers.
 *
 * The chip's verdict is a model: in 149 recorded readings beside its squelch bit it closed after 8 in a row over a limit, noise or
 * glitch (each the mean of two), and this has 144 of them as they were. How fast it opens was not recorded: 3 readings in a row
 * under both limits, less than it likely needs (REG_4E gives the opening the longer delay). A second, slower model, the mean of 5
 * and 9 in a row, has 143 to 144.
 * The empty channels: 443.375 has the recorded spreads (least, middle, most of 48 readings in ten different seconds), drawn at random;
 * 450.150 and 444.150 those of the readings after a station had gone. */
#define main radio_host_main
#include "radio_host.c"
#undef main
#include <stdlib.h>

#ifndef OLD
#define LIMITS gate_reg
#else                                    /* 1.7: stock's at every level */
#define RADIO_Opening() false
static const uint16_t LIMITS[3] = { 0x2928, 0xA015, 0x5C10 };
#endif
#if defined(OLD) || defined(NO_SAMPLE)
#define RADIO_Sample() ((void)0)         /* before 1.11 a draw did not read the receiver */
#endif

/* the weak station of 444.150, reading by reading: RSSI (REG_67), noise, glitch. It could be understood */
static const short WEAK[][3] = {
	{ 134, 35, 20 }, { 132, 38, 20 }, { 132, 42, 16 }, { 134, 42, 18 }, { 132, 40, 22 }, { 134, 38, 22 }, { 132, 37, 24 }, { 132, 39, 14 },
	{ 132, 35, 18 }, { 132, 36, 18 }, { 134, 37, 16 }, { 132, 41, 18 }, { 134, 35, 12 }, { 138, 41, 30 }, { 138, 41, 30 }, { 134, 37, 20 },
	{ 132, 39, 18 }, { 132, 38, 22 }, { 132, 43, 26 }, { 132, 41, 12 }, { 132, 38, 24 }, { 132, 41, 26 }, { 130, 39, 24 }, { 134, 46, 40 },
	{ 132, 45, 44 }, { 130, 39, 22 }, { 130, 39, 22 }, { 132, 42, 32 }, { 130, 40, 28 }, { 130, 44, 28 }, { 132, 39, 28 }, { 132, 39, 26 },
	{ 132, 43, 22 }, { 134, 40, 26 }, { 132, 42, 30 }, { 130, 40, 22 }, { 130, 41, 32 }, { 130, 43, 32 }, { 130, 43, 32 }, { 132, 42, 34 },
	{ 132, 40, 22 }, { 132, 39, 20 }, { 132, 39, 20 }, { 132, 39, 20 }, { 130, 43, 44 }, { 132, 37, 24 }, { 132, 37, 24 }, { 130, 37, 22 },
	{ 130, 39, 24 }, { 130, 39, 24 }, { 132, 41, 32 }, { 132, 41, 32 }, { 132, 45, 48 }, { 132, 41, 26 }, { 132, 41, 26 }, { 132, 40, 18 },
	{ 132, 39, 24 }, { 132, 40, 22 }, { 132, 40, 22 }, { 132, 40, 22 }, { 130, 37, 18 }, { 132, 35, 18 }, { 132, 35, 18 }, { 134, 39, 26 },
	{ 134, 39, 26 }, { 130, 42, 22 }, { 130, 42, 22 }, { 132, 41, 32 }, { 134, 38, 22 }, { 130, 39, 18 }, { 130, 39, 18 }, { 132, 40, 20 },
	{ 134, 38, 18 }, { 134, 38, 18 }, { 134, 38, 18 }, { 134, 38, 18 }, { 132, 39, 20 }, { 134, 40, 22 }, { 134, 40, 22 }, { 134, 37, 16 },
	{ 132, 35, 24 }, { 132, 35, 24 }, { 132, 35, 24 }, { 136, 39, 18 }, { 134, 36, 18 }, { 134, 36, 18 }, { 134, 38, 16 }, { 136, 39, 20 },
	{ 134, 39, 20 }, { 134, 39, 20 }, { 136, 37, 12 }, { 136, 37, 12 }, { 134, 39, 14 }, { 134, 39, 14 }, { 134, 39, 14 },
};
#define WEAK_N (sizeof WEAK / sizeof WEAK[0])

typedef struct { const char *name; uint32_t f; short v[9]; } Empty_t;   /* RSSI, noise, glitch: least, middle, most */
static const Empty_t EMPTY[] = {
	{ "443.375", 44337500, { 127, 134, 140, 42, 59, 66, 42, 118, 186 } }, { "443.375", 44337500, { 126, 129, 133, 50, 55, 58, 56, 80, 108 } },
	{ "443.375", 44337500, { 127, 129, 132, 52, 55, 58, 62, 82, 102 } },  { "443.375", 44337500, { 126, 128, 134, 49, 55, 59, 46, 82, 102 } },
	{ "443.375", 44337500, { 124, 128, 132, 44, 48, 57, 36, 56, 100 } },  { "443.375", 44337500, { 129, 132, 136, 51, 55, 58, 64, 84, 100 } },
	{ "443.375", 44337500, { 128, 131, 136, 52, 55, 57, 62, 82, 98 } },   { "443.375", 44337500, { 136, 140, 146, 59, 62, 64, 114, 130, 160 } },
	{ "443.375", 44337500, { 137, 139, 142, 59, 62, 64, 110, 130, 150 } }, { "443.375", 44337500, { 133, 136, 143, 43, 53, 61, 34, 66, 112 } },
	{ "450.150", 45015000, { 114, 116, 120, 49, 51, 57, 22, 32, 50 } },
	{ "444.150", 44415000, { 132, 136, 138, 44, 48, 52, 26, 38, 56 } },
};

static int bad, model_w = 2, model_n = 8, model_open = 3;
static void check(bool ok, const char *what) { bad += !ok; printf("%s %s\n", ok ? "ok   " : "FAIL ", what); }

/* ---- the chip */
static struct { bool open; int run, cal, k; int n[8], g[8]; } chip;
static void chip_read(int r, int n, int g)
{
	int mn = 0, mg = 0, w;

	if (chip.cal != cal_n) {             /* the receiver was started again: it begins shut */
		memset(&chip, 0, sizeof chip);
		chip.cal = cal_n;
	}
	chip.n[chip.k % 8] = n;
	chip.g[chip.k % 8] = g;
	chip.k++;
	w = chip.k < model_w ? chip.k : model_w;
	for (int i = 1; i <= w; i++) {
		mn += chip.n[(chip.k - i) % 8];
		mg += chip.g[(chip.k - i) % 8];
	}
	if (chip.open)
		chip.run = mn > w * (LIMITS[0] >> 8 & 0x7F) || mg > w * (LIMITS[1] & 0xFF) || r < (int)(reg78 & 0xFF) ? chip.run + 1 : 0;
	else
		chip.run = mn <= w * (LIMITS[0] & 0x7F) && mg <= w * (LIMITS[2] & 0xFF) && r >= (int)(reg78 >> 8) ? chip.run + 1 : 0;
	if (chip.run >= (chip.open ? model_n : model_open)) {
		chip.open = !chip.open;
		chip.run = 0;
	}
	rssi = (uint16_t)r;
	noise_now = (uint8_t)n;
	glitch_now = (uint8_t)g;
	chip_open = chip.open;
	chip_shut = !chip.open;
}

/* One 10 ms step. With per_pass > 1 the main loop takes so many of them a pass, as with BLUETOOTH off and a screen to draw: the draw takes
 * the readings (RADIO_Sample) unless undrawn, and the pass then owes its steps (app.c). */
static int per_pass = 1, undrawn, owed;
static void step10(void)
{
	ms_clock += 10;
	if (++owed < per_pass) {
		if (!undrawn)
			RADIO_Sample();
		return;
	}
	for (; owed > 1; owed--)
		RADIO_TickLate();
	RADIO_Tick();
	owed = 0;
}

/* ---- the readings */
static uint32_t seed = 1, first_seed = 1;
static double rnd(void) { seed = seed * 1103515245u + 12345u; return (seed >> 8 & 0xFFFFu) / 65536.0; }
static double bell(void) { double s = 0; for (int i = 0; i < 12; i++) s += rnd(); return s - 6; }
static int draw(const short *v, double z)    /* the least and the most of 48 lie two sigma out */
{
	double x = v[1] + z * (z < 0 ? v[1] - v[0] : v[2] - v[1]) / 2.05;
	return x < 0 ? 0 : (int)(x + 0.5);
}
static double z_noise, z_glitch;
static void empty(const Empty_t *e)          /* neighbors are a little alike, and so are noise and glitch */
{
	double both = bell();
	z_noise = 0.3 * z_noise + 0.954 * (0.7 * both + 0.714 * bell());
	z_glitch = 0.3 * z_glitch + 0.954 * (0.7 * both + 0.714 * bell());
	chip_read(draw(e->v, bell()), draw(e->v + 3, z_noise), draw(e->v + 6, z_glitch));
	step10();
}
static void weak(unsigned i) { chip_read(WEAK[i % WEAK_N][0], WEAK[i % WEAK_N][1], WEAK[i % WEAK_N][2]); step10(); }
static void strong(void) { chip_read(304 + (int)(rnd() * 3), 8, (int)(rnd() * 2)); step10(); }

/* tuned, at a level. first: the receiver has been on 443.375 before, so the band's noise is known from there */
static void tune(uint32_t f, uint8_t level, bool first)
{
	seed = first_seed;                   /* the same readings at each level, and for another radio.c */
	z_noise = z_glitch = 0;
	if (first) {
		gVfo.squelch = 4;
		at(44337500);
		for (int i = 0; i < 1000; i++)
			empty(&EMPTY[i / 100 % 10]);
	}
	gVfo.squelch = level;
	at(f);
}

typedef struct { int opened, open_ms, longest, ms; } Idle_t;
static Idle_t idle(const char *name, uint8_t level, int minutes)
{
	Idle_t r = { 0, 0, 0, minutes * 60000 };
	const Empty_t *set[12];
	int n = 0, run = 0;

	for (unsigned i = 0; i < sizeof EMPTY / sizeof EMPTY[0]; i++)
		if (!strcmp(EMPTY[i].name, name))
			set[n++] = &EMPTY[i];
	tune(set[0]->f, level, true);
	for (int t = 0; t < minutes * 6000; t++) {
		empty(set[t / 500 % n]);             /* five seconds of each */
		if (RADIO_State() == RADIO_RX_OPEN) {
			r.opened += !run;
			run += 10;
			r.open_ms += 10;
			r.longest = run > r.longest ? run : r.longest;
		} else
			run = 0;
	}
	return r;
}

/* the weak station for a while, after 3 s of the empty channel: how much of it the audio was on, in 1/10 %; *pieces: how often it went off */
static int weak_heard(uint8_t level, int seconds, int *pieces)
{
	int on = 0, was = 0;

	tune(44415000, level, true);
	for (int t = 0; t < 300; t++)
		empty(&EMPTY[11]);
	*pieces = 0;
	for (int t = 0; t < seconds * 100; t++) {
		int now;

		weak((unsigned)t);
		now = af == BK4819_AF_FM;
		on += now;
		*pieces += was && !now;
		was = now;
	}
	return on * 1000 / (seconds * 100);
}

/* the noise heard after a station, ms, the mean of twenty ends of a station that was heard to its end; *state: until the squelch closed */
static int tail(uint8_t level, bool is_weak, int *state)
{
	int heard = 0, shut = 0, ends = 0;
	const Empty_t *e = &EMPTY[is_weak ? 11 : 10];

	tune(e->f, level, true);
	for (int k = 0; k < 60 && ends < 20; k++) {
		int done = 0;

		for (int t = 0; t < 300; t++)
			empty(e);
		for (int t = 0; t < 300 + 7 * k; t++) {
			if (is_weak)
				weak((unsigned)t);
			else
				strong();
		}
		if (af != BK4819_AF_FM)              /* it was not heard to its end */
			continue;
		ends++;
		for (int t = 0; t < 300; t++) {
			empty(e);
			heard += af == BK4819_AF_FM ? 10 : 0;
			done = done || RADIO_State() == RADIO_RX;
			shut += done ? 0 : 10;
		}
	}
	*state = ends ? shut / ends : -1;
	return ends ? heard / ends : -1;
}

/* dual watch on two empty channels for ten minutes, 300 ms on one and 200 on the other: how often a signal is taken to be there */
static int dual(uint8_t level)
{
	static const int AT[2] = { 0, 11 };
	int n = 0;

	tune(EMPTY[11].f, level, true);
	for (int t = 0; t < 1200; t++) {
		int side = t & 1, was = 0;

		at(EMPTY[AT[side]].f);
		for (int i = 0; i < (side ? 20 : 30); i++) {
			empty(&EMPTY[side ? 11 : t / 20 % 10]);
			n += !was && RADIO_Carrier();
			was |= RADIO_Carrier();
		}
	}
	return n;
}

/* a scan over 40 empty channels for ten minutes, 100 ms on each: how often it would stop */
static int scanned(uint8_t level)
{
	int n = 0;

	tune(44337500, level, true);
	for (int t = 0; t < 6000; t++) {
		const Empty_t *e = &EMPTY[t % 12];

		at(43000000u + 12500u * (uint32_t)(t % 40));
		for (int i = 0; i < 10; i++)
			empty(e);
		n += RADIO_Carrier();
	}
	return n;
}

/* battery save, 100 ms awake and 400 asleep, a second more while a signal is there (app.c duty_tick). station: ms until the weak one is heard,
 * the middle of 21 times; without: how often in ten minutes an empty channel kept it awake */
static int save(uint8_t level, bool station)
{
	int kept = 0, got[21], turns = station ? 21 : 1;

	for (int turn = 0; turn < turns; turn++) {
		int t = 0;

		tune(44415000, level, true);
		for (int i = 0; i < 300; i++)
			empty(&EMPTY[11]);
		seed += (uint32_t)turn * 977u;
		for (; t < (station ? 60000 : 600000) && af != BK4819_AF_FM;) {
			RADIO_RxSleep();
			t += 400;
			RADIO_Apply();
			for (int ms = 0; ms < (RADIO_Carrier() || RADIO_Opening() ? 1000 : 100) && af != BK4819_AF_FM; ms += 10, t += 10) {
				if (station)
					weak((unsigned)(t / 10 + 31 * turn));
				else
					empty(&EMPTY[t / 5000 % 12]);
				kept += ms == 100;
			}
		}
		for (int i = turn; i >= 0; i--)
			if (i && got[i - 1] > t)
				got[i] = got[i - 1];
			else {
				got[i] = t;
				break;
			}
	}
	return station ? got[turns / 2] : kept;
}

/* the weak station already there when it is tuned in, a frequency the radio does not remember: ms until it is heard */
static int arrive(uint8_t level)
{
	int t = 0;

	tune(46000000, level, true);
	at(46100000);
	at(44415000);
	for (; t < 1000 && af != BK4819_AF_FM; t++)
		weak((unsigned)t);
	return t * 10;
}

int main(int argc, char **argv)
{
	static const struct { const char *what; int w, n, open; } MODEL[] = { { "the chip as recorded", 2, 8, 3 }, { "a slower one", 5, 9, 3 }, { "one that opens on 1 reading", 2, 8, 1 } };
	bool report = argc > 1;
	char b[400];
	int minutes = argc > 2 ? atoi(argv[2]) : 10;

	make_cal();
	for (int i = 0; i < 9; i++)          /* this radio's own table: too flat, so stock's formula */
		cal[0xC1 + i] = (uint8_t)(0x74 + i);
	CALIB_Set(cal);
	for (unsigned m = 0; m < sizeof MODEL / sizeof MODEL[0]; m++) {
		model_w = MODEL[m].w; model_n = MODEL[m].n; model_open = MODEL[m].open;
		printf("%s:\n", MODEL[m].what);
		for (uint8_t level = 1; level <= 4; level++) {
			Idle_t a = idle("443.375", level, minutes), c = idle("450.150", level, minutes), d = idle("444.150", level, minutes);
			int pieces, state_s, state_w, w = weak_heard(level, 60, &pieces), ts = tail(level, false, &state_s), tw = tail(level, true, &state_w), dw = dual(level), sc = scanned(level), kept = save(level, false);

			snprintf(b, sizeof b, "level %u: %d min empty: 443.375 %d (%d ms), 450.150 %d (%d ms), 444.150 %d (%d ms, longest %d); weak heard %d.%d %%, %d breaks a minute; "
			         "hiss after a strong %d ms (closed %d), a weak %d ms (closed %d); 10 min of dual watch %d, of a scan %d; tuned in: heard after %d ms; battery save: heard after %d ms, kept awake %d", level, minutes, a.opened, a.open_ms, c.opened, c.open_ms, d.opened, d.open_ms, d.longest,
			         w / 10, w % 10, pieces, ts, state_s, tw, state_w, dw, sc, arrive(level), save(level, true), kept);
			if (report)
				printf("      %s\n", b);
			else
				check((m == 2 && level == 1 ? a.opened + dw <= 6 : !a.opened && !dw) && !c.opened && !d.opened && !sc && kept <= (m == 2 ? 6 : 2) && (level > 3 || w > 950) && ts > 0 && ts <= 70 && state_s <= 320, b);
		}
	}
	model_w = 2; model_n = 8; model_open = 3;
	for (int how = 0; how < 2; how++) {  /* passes of 50 ms (2026-12-25: a weak station opened late, and the channel closed late) */
		per_pass = 5;
		undrawn = how;
		printf("passes of 50 ms, %s:\n", how ? "nothing drawn (flash written)" : "most of it a draw");
		for (uint8_t level = 1; level <= 4; level++) {
			Idle_t a = idle("443.375", level, minutes), c = idle("450.150", level, minutes), d = idle("444.150", level, minutes);
			int pieces, state_s, state_w, w = weak_heard(level, 60, &pieces), ts = tail(level, false, &state_s), tw = tail(level, true, &state_w), dw = dual(level);

			snprintf(b, sizeof b, "level %u: %d min empty: opened %d, %d and %d times (%d ms); weak heard %d.%d %%, %d breaks a minute; hiss after a strong %d ms (closed %d), "
			         "a weak %d ms (closed %d); 10 min of dual watch %d; tuned in: heard after %d ms", level, minutes, a.opened, c.opened, d.opened, a.open_ms + c.open_ms + d.open_ms,
			         w / 10, w % 10, pieces, ts, state_s, tw, state_w, dw, arrive(level));
			if (report)
				printf("      %s\n", b);
			else
				check(!a.opened && !c.opened && !d.opened && !dw && (how || ((level > 3 || w > 950) && ts > 0 && ts <= 100 && state_s <= 320)), b);
		}
	}
	per_pass = 1;
	if (!report)
		printf(bad ? "%d FAILED\n" : "squelch_levels_host: all passed\n", bad);
	return bad != 0;
}
