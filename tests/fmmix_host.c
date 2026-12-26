/* Beeps over broadcast FM: the real beep code of src/platform/jl_sdk/fmrx.c (beep.inc) and the FM interrupt's own
 * sample loop (fmblock.inc), both cut out by tests/fmmix_host.py, fed blocks of made-up station audio (32 stereo
 * frames at 37.5 kHz, as JieLi's FM block hands them over) at volumes 3, 10 and 15. FMRX_Beep is called between two
 * blocks, as the main loop does with interrupts held. Checked:
 * - with no beep, and again once the station is back up after one, every sample is bit for bit what the loop made
 *   before the mix was added (ref_block, a copy of it);
 * - the beep's samples are those beep_fill makes for the DAC alone, bit for bit, at level 0 dB;
 * - the station steadily 12 +- 0.3 dB down under a beep and its hold, measured on the sound;
 * - the way down at least 5 ms and the way up at least 140 ms, each one way only, and held 100 ms after the beep;
 * - key repeats 60 ms apart keep the station down: no pumping;
 * - no clamp once the station is down, even at volume 15 over a full-scale station; none at all at volume 3;
 * - the level: 0 dB at volume 10 and 15, -18 dB for a key beep and -6 dB for a warning at volume 3;
 * - FMRX_Beeping while the beep or its hold plays, not after; END BEEP and a sent tone heard locally are refused;
 * - a key beep and a warning that meet at a low volume, a cancel over FM: no step;
 * - the interrupt stopped under a beep: FMRX_Beeping false after BEEP_STALL_MS; FMRX_Close ends a note list. */
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DAC_RATE           48000
#define FMRX_DAC           1u
#define FMRX_RX            2u
#define AUDIO_FM           1u
#define AUDIO_BEEP         2u
#define RADIO_KEY_BEEP_HZ  1000u
#define RADIO_KEY_BEEP_MS  40u
#define FM_RATE            37500u
#define STEP_Q16           ((uint32_t)((FM_RATE * 65536ull) / DAC_RATE))
#define MS                 48u
#define MAXN               (2u * DAC_RATE)
#define RING               1024u

static uint32_t s_mode;
static uint8_t  s_vol = 10;
static bool     s_open, s_beep;
static int32_t  s_prev;
static uint32_t s_phase;
static struct { uint32_t frames; uint16_t peak; } s_st;
static int      s_held;                  /* IRQ_Save depth */
static int      s_fail;

static int16_t  s_out[MAXN];             /* the interrupt's output, or the DAC's ring as beep_fill fills it */
static uint32_t s_n;
static uint32_t s_fill;                  /* the DAC-alone model: room in the ring */
static int32_t  s_pre[MAXN];             /* fm_mix's result, before the clamp */
static uint32_t s_duck_at[MAXN];         /* s_duck after each sample */
static uint32_t s_pre_n;

#define DAC_SWN (RING - s_fill)
static void dac_put(const int16_t *d, uint32_t n)
{
	for (uint32_t i = 0; i < n && s_n < MAXN; i++)
		s_out[s_n++] = d[i];
	if (!(s_mode & FMRX_RX))
		s_fill += n;
}
static void IO_Amp(uint8_t who, bool on) { (void)who; (void)on; }
static bool FMRX_Open(uint32_t khz, uint32_t mode) { (void)khz; s_mode = mode; s_open = true; return true; }
static void FMRX_Close(void) { s_open = false; s_beep = false; }
static bool bt_on(void) { return false; }
static void out_drive(bool on) { (void)on; }   /* the output let go of for Listen (tests/listen_emu.mjs) */
static void FMRX_PcmPump(void) { }
static uint32_t IRQ_Save(void) { s_held++; return 1; }
static void IRQ_Restore(uint32_t was) { (void)was; s_held--; }
typedef struct BeepNote { uint16_t hz, ms; } BeepNote_t;
#define BEEP_SEEN(i) ((void)0)

#include "beep.inc"

/* every sample through fm_mix seen: its result before the clamp, and the duck */
static int32_t fm_mix_seen(int32_t y)
{
	int32_t r = fm_mix(y);

	if (s_pre_n < MAXN) {
		s_pre[s_pre_n] = r;
		s_duck_at[s_pre_n++] = s_duck;
	}
	return r;
}
#define fm_mix fm_mix_seen
#include "fmblock.inc"
#undef fm_mix

#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: " __VA_ARGS__); printf("\n"); s_fail++; } } while (0)

/* the loop as it was before the mix (fmrx.c, 2026-12-22): resample, volume, clamp */
static int32_t  r_prev;
static uint32_t r_phase;
static int16_t  r_out[MAXN];
static uint32_t r_n;
static void ref_block(const int16_t *buf, int len)
{
	int32_t vol = (int32_t)s_vol * (int32_t)s_vol;

	for (uint32_t f = 0; f < (uint32_t)len / 4u; f++) {
		int32_t x = ((int32_t)buf[2 * f] + (int32_t)buf[2 * f + 1]) / 2;
		while (r_phase < 65536u) {
			int32_t y = r_prev + (int32_t)(((int64_t)(x - r_prev) * (int32_t)r_phase) >> 16);
			y = y * vol / 160;
			if (y > 32767)
				y = 32767;
			else if (y < -32768)
				y = -32768;
			if (r_n < MAXN)
				r_out[r_n++] = (int16_t)y;
			r_phase += STEP_Q16;
		}
		r_phase -= 65536u;
		r_prev = x;
	}
}

/* the station: 0 silence, 1 a 1 kHz tone at amp, 2 noise at amp (both channels the same: mono is exact) */
static uint32_t s_seed, s_frame;
static int16_t station(int kind, int32_t amp)
{
	double t = (double)s_frame / FM_RATE;

	if (kind == 1)
		return (int16_t)lround(amp * sin(2.0 * M_PI * 1000.0 * t));
	if (kind == 2) {
		s_seed = s_seed * 1103515245u + 12345u;
		return (int16_t)((int32_t)((s_seed >> 8) % (2u * (uint32_t)amp + 1u)) - amp);
	}
	return 0;
}

static uint32_t s_ev_at[16];             /* the sample each beep started at */

typedef struct {
	uint32_t at_ms;                      /* FMRX_Beep before the first block at or after this time */
	uint16_t hz, ms;
} Ev_t;

/* run the station and the beeps for ms; out in s_out, the old loop's in r_out */
static void run(int kind, int32_t amp, uint8_t vol, const Ev_t *ev, unsigned nev, uint32_t ms)
{
	int16_t buf[64];
	unsigned e = 0;

	s_open = true;
	s_beep = false;
	s_mode = FMRX_DAC | FMRX_RX;
	s_vol = vol;
	s_prev = r_prev = 0;
	s_phase = r_phase = 0;
	s_n = r_n = s_pre_n = 0;
	s_seed = 1;
	s_frame = 0;
	fm_mix_clear();
	s_bph = 0;
	while (s_n < ms * MS) {
		while (e < nev && ev[e].at_ms * MS <= s_n) {
			s_ev_at[e] = s_n;
			CHECK(FMRX_Beep(ev[e].hz, ev[e].ms), "FMRX_Beep refused over FM");
			CHECK(s_held == 0, "interrupts left held");
			e++;
		}
		for (unsigned f = 0; f < 32u; f++, s_frame++)
			buf[2 * f] = buf[2 * f + 1] = station(kind, amp);
		fm_block(buf, (int)sizeof buf);
		ref_block(buf, (int)sizeof buf);
	}
	CHECK(s_n == r_n, "%u samples against %u", (unsigned)s_n, (unsigned)r_n);
}

/* the same beep on the DAC alone (beep_fill), from phase 0: the reference stream */
static int16_t  b_ref[MAXN];
static uint32_t b_n;
static void dac_alone(uint16_t hz, uint16_t ms)
{
	s_open = s_beep = false;
	s_mode = FMRX_DAC;
	fm_mix_clear();
	s_bph = 0;
	FMRX_BeepPrepare();                  /* opens the ring: fills it with silence */
	s_fill = 0;
	s_n = 0;
	FMRX_Beep(hz, ms);
	while (s_n < (ms + 10u) * MS) {
		s_fill = 0;                      /* the DAC took all */
		beep_fill();
	}
	memcpy(b_ref, s_out, s_n * sizeof b_ref[0]);
	b_n = s_n;
	FMRX_BeepCancel();
	s_beep = false;
}

static double rms(const int16_t *a, const int16_t *b, uint32_t from, uint32_t to)
{
	double s = 0;

	for (uint32_t i = from; i < to; i++) {
		double d = (double)a[i] - (b ? b[i] : 0);
		s += d * d;
	}
	return sqrt(s / (double)(to - from));
}

/* Listen (FMRX_Listen): 24 000 a second, 32 at a time, a quarter as large, whatever the volume and a beep over it; and what the DAC
 * gets is what it got before */
static int16_t  l_out[MAXN];
static uint32_t l_n;
static void lis_take(const int16_t *x, uint32_t n)
{
	CHECK(n == 32u, "a block of %u", (unsigned)n);
	for (uint32_t i = 0; i < n && l_n < MAXN; i++)
		l_out[l_n++] = x[i];
}

static void listen_check(void)
{
	static const Ev_t EV = { 300, 1000, 40 };
	static int16_t one[MAXN];
	double re = 0, im = 0;
	uint32_t n1, peak = 0;

	s_lis = 0;
	run(1, 20000, 3, &EV, 1, 1000);
	n1 = s_n;
	memcpy(one, s_out, n1 * sizeof one[0]);
	l_n = 0;
	s_lis_n = 0;
	s_lis = lis_take;
	run(1, 20000, 3, &EV, 1, 1000);
	s_lis = 0;
	CHECK(s_n == n1 && !memcmp(one, s_out, n1 * sizeof one[0]), "the DAC's sound changed with Listen");
	CHECK(l_n >= 23900u && l_n <= 24064u, "%u samples in a second", (unsigned)l_n);
	for (uint32_t i = 2400; i < 21600u; i++) {
		double w = 2.0 * M_PI * 1000.0 * i / 24000.0;
		re += l_out[i] * cos(w);
		im += l_out[i] * sin(w);
		if ((uint32_t)abs(l_out[i]) > peak)
			peak = (uint32_t)abs(l_out[i]);
	}
	double a = 2.0 / 19200.0 * sqrt(re * re + im * im);
	CHECK(a > 4850 && a < 5010 && peak < 5010u, "1 kHz at %.0f, peak %u", a, (unsigned)peak);
	printf("Listen: %u samples a second, 1 kHz of 20000 at %.0f, the DAC as without\n", (unsigned)l_n, a);
}

int main(void)
{
	static int16_t ducked[MAXN];
	static const Ev_t KEY[] = { { 20, 1000, 40 } };
	static const uint8_t VOLS[] = { 3, 10, 15 };
	uint32_t at;

	/* 1. no beep: bit for bit the old loop, tone and noise, every volume (0 to 15) */
	for (uint8_t v = 0; v <= 15u; v++)
		for (int kind = 1; kind <= 2; kind++) {
			run(kind, 32767, v, 0, 0, 200);
			CHECK(!memcmp(s_out, r_out, s_n * sizeof s_out[0]), "no beep, volume %u, kind %d: not the old samples",
			      v, kind);
			CHECK(s_pre_n == 0 && !FMRX_Beeping(), "no beep, volume %u: the mix ran", v);
		}
	printf("%-44s bit for bit, volume 0-15, tone and noise\n", "no beep: the station as before");

	/* 2. the beep alone over silence at 0 dB (volume 15): beep_fill's samples */
	dac_alone(1000, 40);
	run(0, 0, 15, KEY, 1, 400);
	at = s_ev_at[0];
	{
		uint32_t diff = 0;

		for (uint32_t i = 0; i < b_n; i++)
			diff += s_out[at + i] != b_ref[i];
		for (uint32_t i = 0; i < at; i++)
			diff += s_out[i] != 0;
		CHECK(diff == 0, "%u samples differ from beep_fill's", (unsigned)diff);
		printf("%-44s %u differ of %u\n", "beep over FM against beep_fill's", (unsigned)diff, (unsigned)b_n);
	}

	/* 3. the duck, on the sound: a 1 kHz station at volume 10 (no clamp at all), with the beep, less the beep alone */
	{
		static const Ev_t KEY10[] = { { 20, 1000, 40 } };
		int16_t b10[MAXN];
		uint32_t down = 0, up = 0, first = 0, last = 0, end_at;
		bool mono = true;

		run(0, 0, 10, KEY10, 1, 500);
		memcpy(b10, s_out, s_n * sizeof s_out[0]);
		run(1, 16000, 10, KEY10, 1, 500);
		at = s_ev_at[0];
		end_at = at + 40u * MS;
		for (uint32_t i = 0; i < s_n; i++)
			ducked[i] = (int16_t)(s_out[i] - b10[i]);
		{
			double db = 20.0 * log10(rms(ducked, 0, at + 10u * MS, end_at + 95u * MS) /
			                         rms(r_out, 0, at + 10u * MS, end_at + 95u * MS));
			CHECK(fabs(db + 12.0) <= 0.3, "duck %.2f dB", db);
			printf("%-44s %.2f dB\n", "station under the beep and its hold", db);
		}
		/* the envelope, as fm_mix kept it: down from the beep's first sample, held, back up, then off */
		for (uint32_t i = 0; i < s_pre_n; i++) {
			uint32_t d = s_duck_at[i], p = i ? s_duck_at[i - 1] : 0;

			if (d > p) {
				down++;
				mono = mono && !up;
			} else if (d < p) {
				up++;
				if (!first)
					first = i;
				last = i;
			}
		}
		CHECK(down * 1000u >= 5u * DAC_RATE && down * 1000u <= 6u * DAC_RATE, "down in %u samples", (unsigned)down);
		CHECK(up * 1000u >= 140u * DAC_RATE && up * 1000u <= 160u * DAC_RATE, "up in %u samples", (unsigned)up);
		CHECK(mono, "down and up mixed");
		/* held from the end of the way down to 100 ms after the beep's last sample (the sample that ends the hold
		 * is its last, so the way up starts one sample earlier) */
		CHECK(first == 40u * MS + DUCK_HOLD - 1u, "up from %u samples after the beep's start", (unsigned)first);
		CHECK(last + 1u == s_pre_n, "the mix ran on after the station was back up");
		printf("%-44s down %.2f ms, held to %.1f ms after the beep, up %.1f ms\n", "envelope",
		       down / 48.0, (first - 40.0 * MS) / 48.0, up / 48.0);
		/* once up again: the old samples */
		{
			uint32_t from = at + s_pre_n + 1u, diff = 0;

			for (uint32_t i = from; i < s_n; i++)
				diff += s_out[i] != r_out[i];
			CHECK(diff == 0 && !s_fmix, "after the duck: %u samples not the old ones", (unsigned)diff);
		}
	}

	/* 4. FMRX_Beeping: the beep and its hold, not the way up */
	{
		static const Ev_t ONE[] = { { 0, 1000, 40 } };
		bool ok = true;

		run(0, 0, 10, ONE, 1, 1);
		for (uint32_t t = 1; t < 400u && ok; t++) {
			int16_t buf[64] = { 0 };
			uint32_t to = t * MS;

			while (s_n < to)
				fm_block(buf, (int)sizeof buf);
			bool want = s_n < 40u * MS + DUCK_HOLD;
			if (s_n > 40u * MS + DUCK_HOLD - 2u * MS && s_n < 40u * MS + DUCK_HOLD + 2u * MS)
				continue;                /* the block that ends the hold */
			ok = FMRX_Beeping() == want;
			CHECK(ok, "FMRX_Beeping %d at %u ms", FMRX_Beeping(), (unsigned)t);
		}
		printf("%-44s %s\n", "FMRX_Beeping: the beep and its hold", ok ? "yes" : "no");
	}

	/* 5. key repeats 60 ms apart while tuning: down once, held through, up once */
	{
		Ev_t rep[10];
		uint32_t downs = 0, ups = 0;
		bool was_up = false;

		for (unsigned i = 0; i < 10u; i++)
			rep[i] = (Ev_t){ 20u + 60u * i, 1000, 40 };
		run(2, 16000, 10, rep, 10, 1200);
		for (uint32_t i = 1; i < s_pre_n; i++) {
			if (s_duck_at[i] < s_duck_at[i - 1] && !was_up) {
				ups++;
				was_up = true;
			}
			if (s_duck_at[i] > s_duck_at[i - 1] && was_up)
				downs++;
		}
		CHECK(ups == 1 && downs == 0, "pumping: %u ups, %u downs again", (unsigned)ups, (unsigned)downs);
		printf("%-44s %u way up, %u down again\n", "10 key repeats 60 ms apart", (unsigned)ups, (unsigned)downs);
	}

	/* 6. no clamp: once down, at volume 15 over a full-scale station; at volume 3, none at all */
	for (unsigned k = 0; k < sizeof VOLS; k++)
		for (int kind = 1; kind <= 2; kind++) {
			static const Ev_t WARN[] = { { 20, 400, 300 } };
			uint32_t hits = 0, moving = 0;

			run(kind, 32767, VOLS[k], WARN, 1, 600);
			for (uint32_t i = 0; i < s_pre_n; i++)
				if (s_pre[i] > 32767 || s_pre[i] < -32768) {
					if (s_duck_at[i] < DUCK_DEPTH)
						moving++;        /* the station going down or up: the clamp guards it, as before */
					else
						hits++;
				}
			CHECK(hits == 0, "volume %u kind %d: %u clamps with the station down", VOLS[k], kind, (unsigned)hits);
			CHECK(VOLS[k] != 3u || moving == 0, "volume 3: %u clamps", (unsigned)moving);
			printf("volume %2u, full-scale %-5s %-22s %u clamps down, %u going down or up\n", VOLS[k],
			       kind == 1 ? "1 kHz" : "noise", "", (unsigned)hits, (unsigned)moving);
		}

	/* 7. the level, from the beep's steady peak over silence */
	{
		static const struct { uint8_t vol; uint16_t hz, ms; double db; } L[] = {
			{ 15, 1000, 40, 0.0 }, { 10, 1000, 40, 0.0 }, { 3, 1000, 40, -18.0 }, { 3, 400, 120, -6.0 },
			{ 0, 1000, 40, -18.0 }, { 0, 400, 120, -6.0 },
		};
		for (unsigned k = 0; k < sizeof L / sizeof L[0]; k++) {
			Ev_t one = { 0, L[k].hz, L[k].ms };
			int16_t peak = 0;
			double db;

			run(0, 0, L[k].vol, &one, 1, 200);
			for (uint32_t i = 5u * MS; i < (L[k].ms - 5u) * MS; i++)
				if (s_out[i] > peak)
					peak = s_out[i];
			db = 20.0 * log10(peak / 12000.0);
			CHECK(fabs(db - L[k].db) < 0.1, "volume %u, %u Hz: %.2f dB", L[k].vol, L[k].hz, db);
			printf("level, volume %2u, %-4u Hz %-21s %.2f dB (peak %d)\n", L[k].vol, L[k].hz,
			       L[k].hz == 1000 ? "(key beep)" : "(warning)", db, peak);
		}
	}

	/* 8. a beep started over one still playing: no step (phase and edge go on); one between two blocks at any point */
	{
		uint32_t worst = 0, limit = (uint32_t)ceil(12000.0 * 2.0 * M_PI * 1000.0 / DAC_RATE) + 1u;

		for (uint32_t off = 0; off < 60u; off += 3u) {
			Ev_t two[2] = { { 20, 1000, 40 }, { 20u + off, 1000, 40 } };

			run(0, 0, 15, two, 2, 200);
			for (uint32_t i = 1; i < s_n; i++) {
				uint32_t d = (uint32_t)abs(s_out[i] - s_out[i - 1]);
				if (d > worst)
					worst = d;
			}
		}
		CHECK(worst <= limit, "a step of %u (the tone's own steepest %u)", (unsigned)worst, (unsigned)limit);
		printf("%-44s largest step %u (limit %u)\n", "a key beep over a key beep", (unsigned)worst, (unsigned)limit);
	}

	/* 9. END BEEP and the sent tones heard locally are refused over FM; nothing mixed. END BEEP is taken as played, so
	 * RADIO_BeepSeq does not play its first note as a beep (FMRX_Beep) instead */
	{
		static const BeepNote_t EB[2] = { { 1000, 20 }, { 1500, 20 } };

		run(0, 0, 10, 0, 0, 1);
		CHECK(FMRX_BeepSeq(EB, 2) && !s_fmix && !s_bseq, "END BEEP over FM");
		CHECK(!FMRX_Tone2(1000, 0, 100) && !s_fmix, "a sent tone over FM");
		CHECK(!FMRX_Tone2(697, 1209, 100) && !s_fmix, "a DTMF over FM");
		printf("%-44s refused\n", "END BEEP, roger, DTMF over FM");
	}

	/* 10. a key beep (-18 dB) and a warning (-6 dB) meet at volume 3, either way round and at any point: no step
	 * beyond the louder tone's own steepest at the louder level (12 dB in one sample until 2026-12-23: up to 4500) */
	{
		static const struct { uint16_t hz1, ms1, hz2, ms2; } M[] = {
			{ 1000, 40, 400, 120 }, { 400, 120, 1000, 40 }, { 1000, 40, 1200, 80 }, { 1200, 80, 1000, 40 },
		};
		for (unsigned k = 0; k < sizeof M / sizeof M[0]; k++) {
			uint32_t worst = 0, at_off = 0;
			uint16_t top = M[k].hz1 > M[k].hz2 ? M[k].hz1 : M[k].hz2;
			uint32_t limit = (uint32_t)ceil(12000.0 * FM_LVL_WARN / 32768.0 * 2.0 * sin(M_PI * top / DAC_RATE)) + 100u;

			for (uint32_t off = 1; off < M[k].ms1 + 4u; off += 1u) {
				Ev_t two[2] = { { 20, M[k].hz1, M[k].ms1 }, { 20u + off, M[k].hz2, M[k].ms2 } };

				run(0, 0, 3, two, 2, 300);
				for (uint32_t i = 1; i < s_n; i++) {
					uint32_t d = (uint32_t)abs(s_out[i] - s_out[i - 1]);
					if (d > worst) {
						worst = d;
						at_off = off;
					}
				}
			}
			CHECK(worst <= limit, "%u then %u Hz: a step of %u, the second %u ms in (limit %u)", M[k].hz1, M[k].hz2,
			      (unsigned)worst, (unsigned)at_off, (unsigned)limit);
			printf("volume 3, %4u Hz then %4u Hz %-15s largest step %u (limit %u)\n", M[k].hz1, M[k].hz2, "",
			       (unsigned)worst, (unsigned)limit);
		}
	}

	/* 11. FMRX_BeepCancel over FM (an RF session started): out over the edge, no cut at full level */
	{
		static const Ev_t ONE[] = { { 0, 1000, 200 } };
		uint32_t worst = 0, late = 0, limit = (uint32_t)ceil(12000.0 * 2.0 * M_PI * 1000.0 / DAC_RATE) + 1u;

		for (uint32_t t = 20; t < 40u; t++) {
			int16_t buf[64] = { 0 };
			uint32_t stop, last = 0;

			run(0, 0, 15, ONE, 1, t);
			stop = s_n;
			FMRX_BeepCancel();
			CHECK(s_held == 0, "interrupts left held");
			while (s_n < stop + 20u * MS)
				fm_block(buf, (int)sizeof buf);
			for (uint32_t i = 1; i < s_n; i++) {
				uint32_t d = (uint32_t)abs(s_out[i] - s_out[i - 1]);
				if (d > worst)
					worst = d;
				if (s_out[i])
					last = i;
			}
			if (last + 1u > stop + BEEP_EDGE && last + 1u - stop - BEEP_EDGE > late)
				late = last + 1u - stop - BEEP_EDGE;
		}
		CHECK(worst <= limit && late == 0u, "a step of %u (limit %u), sound %u samples after the edge", (unsigned)worst,
		      (unsigned)limit, (unsigned)late);
		printf("%-44s largest step %u (limit %u), out within the edge\n", "FMRX_BeepCancel over FM", (unsigned)worst,
		       (unsigned)limit);
	}

	/* 12. the FM interrupt stops while a beep is due (FMRX_TooFast takes it off, or a stall): after BEEP_STALL_MS of
	 * main-loop passes with no sample taken, FMRX_Beeping is false again (it held VOX off until the FM radio closed);
	 * with the interrupt running the passes change nothing (test 4 too) */
	{
		static const Ev_t ONE[] = { { 0, 400, 300 } };
		unsigned ms = 0;

		run(0, 0, 10, ONE, 1, 1);
		for (; ms < 2000u && FMRX_Beeping(); ms += 10u)
			FMRX_BeepTick(10);
		CHECK(!FMRX_Beeping() && !s_fmix && ms >= BEEP_STALL_MS && ms <= BEEP_STALL_MS + 20u,
		      "still beeping after %u ms of no samples", ms);
		run(0, 0, 10, ONE, 1, 1);
		for (unsigned t = 0; t < 300u + 90u; t += 10u) {
			int16_t buf[64] = { 0 };

			while (s_n < (t + 10u) * MS)
				fm_block(buf, (int)sizeof buf);
			FMRX_BeepTick(10);
			CHECK(FMRX_Beeping(), "the beep ended at %u ms with the interrupt running", t);
			if (!FMRX_Beeping())
				break;
		}
		printf("%-44s ended after %u ms\n", "the FM interrupt stopped under a beep", ms);
	}

	/* 13. FMRX_Close (fm_mix_clear) ends END BEEP's note list too: at the next opening it went on (21 ms of a stale
	 * note ahead of the next beep) */
	{
		static const BeepNote_t EB[2] = { { 1000, 70 }, { 750, 90 } };
		uint32_t n0, loud = 0;

		s_open = s_beep = false;
		s_mode = FMRX_DAC;
		fm_mix_clear();
		CHECK(FMRX_BeepSeq(EB, 2) && s_bseq == EB, "END BEEP on the DAC");
		FMRX_Close();
		fm_mix_clear();                  /* as the real FMRX_Close */
		CHECK(!s_bseq, "the note list left after FMRX_Close");
		FMRX_BeepPrepare();
		s_fill = 0;
		n0 = s_n;
		for (int i = 0; i < 8; i++) {
			s_fill = 0;
			beep_fill();
		}
		for (uint32_t i = n0; i < s_n; i++)
			loud += s_out[i] != 0;
		CHECK(loud == 0u, "%u samples of the old list at the next opening", (unsigned)loud);
		printf("%-44s %u samples of it\n", "END BEEP's list after FMRX_Close", (unsigned)loud);
		FMRX_BeepCancel();
		s_open = s_beep = false;
	}

	listen_check();
	if (s_fail) {
		printf("fmmix_host: %d FAILED\n", s_fail);
		return 1;
	}
	printf("fmmix_host: all passed\n");
	return 0;
}
