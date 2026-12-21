/* The key beep on the MCU's DAC: the real beep code of src/platform/jl_sdk/fmrx.c (tests/beep_host.py cuts it out
 * into beep.inc) over a model of the DAC's ring, 1024 samples played at 48 000 a second, and of the main loop: one
 * FMRX_BeepTick a pass, told how long the pass before took, and the LCD's driver calling gLcdAfter after each block
 * while a pass draws. Time is counted in samples. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define DAC_RATE   48000
#define FMRX_DAC   1u
#define AUDIO_FM   1u
#define AUDIO_BEEP 2u
#define RING       1024u
#define MS         48u                   /* samples a millisecond */

static uint8_t  s_ring[RING];            /* 1 = a sample of the tone */
static uint32_t s_head, s_fill;
static uint32_t s_now;                   /* samples since the test began */
static uint32_t s_queued, s_heard, s_lost, s_hole, s_first, s_last_out;
static uint32_t s_dry;                   /* samples of time the ring was empty with the amp on */
static bool     s_stuck;                 /* the DAC takes nothing */
static bool     s_amp, s_amp_ever, s_started;
static uint32_t s_amp_off_at, s_queued_at_off, s_in_ring_at_off;
static bool     s_open, s_beep;
static uint32_t s_want;                  /* tone samples asked for since reset_all */
static uint32_t s_snap;                  /* s_bleft when the model last looked */
static int      s_fail;

#define DAC_SWN (RING - s_fill)
void (*gLcdAfter)(void);

static void dac_put(const int16_t *d, uint32_t n);
static void IO_Amp(uint8_t who, bool on);
static bool FMRX_Open(uint32_t khz, uint32_t mode) { (void)khz; (void)mode; s_open = true; return true; }
static void FMRX_Close(void) { s_open = false; s_beep = false; }
static bool bt_on(void) { return false; }
static void FMRX_PcmPump(void) { }

#include "beep.inc"

static uint32_t in_ring(void)
{
	uint32_t n = 0;

	for (uint32_t i = 0; i < s_fill; i++)
		n += s_ring[(s_head + i) % RING];
	return n;
}

static void IO_Amp(uint8_t who, bool on)
{
	if (who != AUDIO_BEEP)
		return;
	if (s_amp && !on) {
		s_amp_off_at = s_now;
		s_queued_at_off = s_queued;
		s_in_ring_at_off = in_ring();
	}
	s_amp = on;
	s_amp_ever = s_amp_ever || on;
}

/* the tone's samples come first in a block: beep_fill has taken them off s_bleft before it hands the block over */
static void dac_put(const int16_t *d, uint32_t n)
{
	uint32_t tone = s_snap - s_bleft;

	(void)d;
	s_snap = s_bleft;
	for (uint32_t i = 0; i < n && s_fill < RING; i++) {
		s_ring[(s_head + s_fill) % RING] = i < tone;
		s_fill++;
	}
	s_queued += tone < n ? tone : n;
}

static void play(uint32_t n)
{
	while (n--) {
		s_now++;
		if (s_stuck)
			continue;
		if (!s_fill) {
			if (s_amp)
				s_dry++;
			if (s_started && s_heard + s_lost < s_want)
				s_hole++;                /* the ring ran empty in the middle of the tone */
			continue;
		}
		if (s_ring[s_head]) {
			if (!s_started)
				s_first = s_now;
			s_started = true;
			s_last_out = s_now;
			if (s_amp)
				s_heard++;
			else
				s_lost++;
		}
		s_head = (s_head + 1u) % RING;
		s_fill--;
	}
}

static uint16_t s_told = 2;              /* the length of the pass before, as gAppTickMs */

static void reset_all(void)
{
	FMRX_BeepCancel();
	gLcdAfter = 0;
	s_open = s_beep = false;
	s_pcm_on = false;
	s_head = s_fill = s_now = 0;
	s_queued = s_heard = s_lost = s_hole = s_first = s_last_out = 0;
	s_stuck = false;
	s_amp = s_amp_ever = s_started = false;
	s_amp_off_at = s_queued_at_off = s_in_ring_at_off = 0;
	s_want = 0;
	s_snap = 0;
	FMRX_BeepPrepare();                  /* the ring full of silence, as the radio keeps it */
	for (int i = 0; i < 20; i++) {
		play(2u * MS);
		FMRX_BeepTick(2);
	}
	s_now = 0;
	s_dry = 0;
	s_told = 2;
}

/* the work of a pass: lcd = a screen is drawn (a block to the panel every third of a millisecond) */
static void work(uint32_t ms, bool lcd)
{
	for (uint32_t left = ms * MS; left; ) {
		uint32_t k = left < 16u ? left : 16u;

		play(k);
		left -= k;
		if (lcd && gLcdAfter)
			gLcdAfter();
	}
}

/* one pass of the main loop. FMRX_BeepTick comes before the keys and the drawing, as in APP_Tick; late = after them
 * (not how app.c has it: the amp's hold must not depend on where in the pass it is called) */
static void pass(uint32_t ms, bool lcd, bool late, void (*key)(void))
{
	if (!late)
		FMRX_BeepTick(s_told);
	if (key)
		key();
	work(ms, lcd);
	if (late)
		FMRX_BeepTick(s_told);
	s_told = (uint16_t)(ms > 250u ? 250u : ms);
}

static void snap(void) { s_snap = s_bleft; }
static void key_beep(void) { if (!FMRX_Beep(1000, 40)) s_fail++; s_want += 40u * MS; snap(); }

#define CHECK(c, ...) do { if (!(c)) { s_fail++; printf("FAIL %s: ", name); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void run_until_off(uint32_t limit_ms)
{
	for (uint32_t i = 0; i < limit_ms / 2u && (s_amp || FMRX_Beeping()); i++)
		pass(2, false, false, 0);
}

/* a key beep, the key's own pass `ms` long, 2 ms passes after it */
static void key_case(uint32_t ms, bool lcd, bool late)
{
	char name[64];

	snprintf(name, sizeof name, "key pass %u ms%s%s", (unsigned)ms, lcd ? " drawing" : " not drawing", late ? ", tick last" : "");
	reset_all();
	pass(ms, lcd, late, key_beep);
	run_until_off(600);
	CHECK(s_amp_ever, "the amp never came on");
	CHECK(!s_amp && !FMRX_Beeping(), "the amp is still on %u ms after the key", (unsigned)(s_now / MS));
	CHECK(s_queued_at_off == 1920u, "%u of 1920 samples were in when the amp went off", (unsigned)s_queued_at_off);
	CHECK(s_in_ring_at_off == 0u, "%u samples of the tone were still in the ring when the amp went off", (unsigned)s_in_ring_at_off);
	CHECK(s_heard == 1920u && s_lost == 0u, "heard %u of 1920 samples (%u played with the amp off)", (unsigned)s_heard, (unsigned)s_lost);
	CHECK(s_amp_off_at >= s_last_out, "the amp went off before the last sample was played");
	/* the amp goes off in FMRX_BeepTick: 30 ms of silence behind the tone, or the first tick after the key's pass */
	{
		uint32_t from = s_last_out > ms * MS ? s_last_out : ms * MS;

		CHECK(s_amp_off_at <= from + 40u * MS, "the amp stayed on %u ms after the tone and the key's pass",
		      (unsigned)((s_amp_off_at - from) / MS));
	}
	/* the ring is kept full of silence (21 ms) in front of the tone. A pass that blocks without drawing feeds
	 * nothing: the tone waits for the next tick, late but whole */
	CHECK(s_first <= (lcd ? 22u : ms + 22u) * MS, "the tone began %u ms after the key", (unsigned)(s_first / MS));
	if (lcd) {
		/* the LCD's driver feeds the silence behind the tone too and turns the amp off when it is in: the ring is
		 * never empty under the amp, and the amp does not wait for the end of a long pass */
		CHECK(s_dry == 0u, "the ring was empty with the amp on for %u ms", (unsigned)(s_dry / MS));
		CHECK(s_amp_off_at <= s_last_out + 24u * MS, "the amp stayed on %u ms after the tone's last sample",
		      (unsigned)((s_amp_off_at - s_last_out) / MS));
		CHECK(s_hole == 0u, "a hole of %u samples in the tone", (unsigned)s_hole);
		CHECK(s_last_out - s_first == 1919u, "the tone took %u samples to play, not 1920", (unsigned)(s_last_out - s_first + 1u));
		work(2, true);
		CHECK(gLcdAfter == 0, "the LCD's hook is still set with the amp off");
	}
	printf("%-44s heard %4u of 1920, hole %4u, first at %2u ms, amp off %3u ms after the key\n", name, (unsigned)s_heard,
	       (unsigned)s_hole, (unsigned)(s_first / MS), (unsigned)(s_amp_off_at / MS));
}

static void tone2_start(void) { if (!FMRX_Tone2(697, 1209, 500)) s_fail++; s_want += 500u * MS; snap(); }

int main(void)
{
	static const uint16_t LEN[] = { 2, 30, 70, 150, 250 };
	const char *name;

	for (unsigned late = 0; late < 2u; late++)
		for (unsigned lcd = 0; lcd < 2u; lcd++)
			for (unsigned i = 0; i < sizeof LEN / sizeof LEN[0]; i++)
				key_case(LEN[i], lcd, late);

	/* several slow passes in a row, not drawing: every sample still heard */
	name = "three 120 ms passes";
	reset_all();
	pass(120, false, false, key_beep);
	pass(120, false, false, 0);
	pass(120, false, false, 0);
	run_until_off(600);
	CHECK(!s_amp && s_heard == 1920u && s_lost == 0u && s_in_ring_at_off == 0u, "heard %u, lost %u, in the ring %u",
	      (unsigned)s_heard, (unsigned)s_lost, (unsigned)s_in_ring_at_off);

	/* a pass that draws for 250 ms after the tone and its tail are in: nothing goes on being counted or held */
	name = "long draw, then a second beep";
	reset_all();
	pass(250, true, false, key_beep);
	CHECK(!s_amp && !FMRX_Beeping() && s_dry == 0u, "the amp is on at the end of the draw (%u ms dry)", (unsigned)(s_dry / MS));
	pass(250, true, false, key_beep);
	run_until_off(600);
	CHECK(!s_amp && s_heard == 3840u && s_lost == 0u && s_dry == 0u, "heard %u of 3840, lost %u, dry %u", (unsigned)s_heard,
	      (unsigned)s_lost, (unsigned)s_dry);

	/* a sent tone of 2 s over passes of 250 ms that do not draw: the guard counts only time with nothing going in */
	name = "long tone, slow passes";
	reset_all();
	FMRX_Tone2(697, 1209, 2000);
	s_want += 2000u * MS;
	snap();
	for (int i = 0; i < 7; i++) {
		pass(250, false, false, 0);
		CHECK(s_amp && FMRX_Beeping(), "the tone was ended in pass %d", i);
	}
	run_until_off(3000);                 /* a pass that does not draw puts one ring in: the rest goes in now */
	CHECK(!s_amp && s_queued == 2000u * MS, "%u of %u samples went in", (unsigned)s_queued, (unsigned)(2000u * MS));

	/* the DAC stops taking samples: the amp, FMRX_Beeping (VOX, SCOPE VIEW) are let go after 300 ms, not held for good */
	for (unsigned slow = 0; slow < 2u; slow++) {
		name = slow ? "DAC stuck, 100 ms passes" : "DAC stuck, 2 ms passes";
		reset_all();
		pass(2, false, false, key_beep);
		s_stuck = true;
		{
			uint32_t at = s_now;

			for (int i = 0; i < 1000 && (s_amp || FMRX_Beeping()); i++)
				pass(slow ? 100 : 2, slow, false, 0);
			CHECK(!s_amp && !FMRX_Beeping(), "the amp is held for good");
			CHECK(s_now - at >= 290u * MS && s_now - at <= 420u * MS, "the beep was ended after %u ms", (unsigned)((s_now - at) / MS));
			work(2, true);
			CHECK(gLcdAfter == 0, "the LCD's hook is still set");
		}
		/* the DAC runs again: the next beep is whole */
		s_stuck = false;
		for (int i = 0; i < 20; i++)
			pass(2, false, false, 0);
		s_want = 0;
		s_queued = s_heard = s_lost = 0;
		s_started = false;
		pass(30, true, false, key_beep);
		run_until_off(600);
		CHECK(!s_amp && s_heard == 1920u && s_lost == 0u, "the beep after: heard %u of 1920", (unsigned)s_heard);
	}

	/* a sent tone heard locally, ended softly (FMRX_Tone2 with ms 0) after 100 ms */
	name = "Tone2 soft end";
	reset_all();
	pass(2, false, false, tone2_start);
	for (int i = 0; i < 50; i++)
		pass(2, false, false, 0);
	CHECK(s_amp && FMRX_Beeping(), "the amp is off in the middle of the tone");
	{
		uint32_t at = s_now, q = s_queued;

		FMRX_Tone2(0, 0, 0);
		snap();
		s_want = q;                      /* what is in the ring is still to be heard */
		run_until_off(600);
		CHECK(!s_amp && !FMRX_Beeping(), "the tone never ended");
		CHECK(s_queued == q, "tone went in after its end");
		CHECK(s_heard == q && s_lost == 0u && s_in_ring_at_off == 0u, "heard %u of %u, %u still in the ring at the amp's end",
		      (unsigned)s_heard, (unsigned)q, (unsigned)s_in_ring_at_off);
		CHECK(s_amp_off_at - at >= 21u * MS && s_amp_off_at - at <= 40u * MS, "the amp went off %u ms after the end",
		      (unsigned)((s_amp_off_at - at) / MS));
	}
	/* silence with the amp kept on (between the codes of a PTT-ID), then the soft end */
	name = "Tone2 silence";
	reset_all();
	CHECK(FMRX_Tone2(0, 0, 500), "refused");
	snap();
	for (int i = 0; i < 100; i++)
		pass(2, false, false, 0);
	CHECK(s_amp && FMRX_Beeping(), "the amp did not stay on");
	FMRX_Tone2(0, 0, 0);
	snap();
	run_until_off(600);
	CHECK(!s_amp && !FMRX_Beeping(), "never ended");
	/* FMRX_Tone2(.., 0) with nothing playing does not turn anything on */
	name = "Tone2 end, nothing playing";
	FMRX_Tone2(0, 0, 0);
	pass(2, false, false, 0);
	CHECK(!s_amp && !FMRX_Beeping(), "the amp came on");

	/* the CW sidetone's end and RADIO_BeepCancel: off at once, nothing more goes in, the next beep is whole */
	name = "cancel";
	reset_all();
	pass(2, false, false, key_beep);
	pass(2, false, false, 0);
	FMRX_BeepCancel();
	snap();
	CHECK(!s_amp && !FMRX_Beeping(), "the amp is on after the cancel");
	{
		uint32_t q = s_queued;

		for (int i = 0; i < 40; i++)
			pass(2, true, false, 0);
		CHECK(s_queued == q, "tone went in after the cancel");
		CHECK(!s_amp && !FMRX_Beeping(), "the amp came back on");
		s_want = 0;
		s_queued = s_heard = s_lost = 0;
		s_started = false;
		pass(70, true, false, key_beep);
		run_until_off(600);
		CHECK(!s_amp && s_heard == 1920u && s_lost == 0u, "the beep after a cancel: heard %u of 1920", (unsigned)s_heard);
	}

	/* an app's sound takes the DAC over in the middle of a beep's tail: the beep's say on the amp ends, no tone goes in */
	name = "app sound";
	reset_all();
	pass(2, false, false, key_beep);
	s_pcm_on = true;
	s_bleft = 0;                         /* as FMRX_PcmStart */
	snap();
	for (int i = 0; i < 40; i++)
		pass(2, true, false, 0);
	CHECK(!FMRX_Beeping() && !s_amp, "the beep's hold did not end under an app's sound");
	CHECK(FMRX_Beep(1000, 40) && !s_amp && !s_bleft, "a key beep started over an app's sound");

	printf(s_fail ? "%d FAILED\n" : "beep_host: all passed\n", s_fail);
	return s_fail ? 1 : 0;
}
