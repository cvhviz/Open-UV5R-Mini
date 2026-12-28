/* Open-UV5R-Mini: FM broadcast receiver. See platform/jl_sdk/fmrx.h. */
#include "app/audiolink.h"
#include "platform/jl_sdk/fmrx.h"
#include "app/apps.h"
#include "bsp/ac695n.h"
#include "driver/crash.h"
#include "driver/io.h"
#include "driver/irq.h"
#include "driver/system.h"
#include "driver/uart.h"
#include "driver/wire.h"
#include "radio/radio.h"
#include "radio/rds.h"

static void ls(const char *s);
static void ld(uint32_t v);
static void lend(void);

/* ---- JieLi's FM library (no header ships with it; how each is called is from the library's code and from the
 * stock app's calls to the same library) */
extern void          fm_inside_mem_init(void);
extern void          fm_inside_io_ctrl(int cmd, ...);
extern void          fm_inside_on(void);
extern void          fm_inside_off(void);
extern unsigned char fm_inside_freq_set(unsigned khz);    /* stock: its 10 kHz value times 10 */
extern int           fm_inside_rssi_read(void);
extern int           fm_inside_st_read(void);

/* ---- JieLi's DAC driver */
struct audio_dac_hdl;
struct audio_dac_trim { int16_t left, right, rear_left, rear_right; };
extern int  audio_dac_init(struct audio_dac_hdl *dac, const void *pd);
extern int  audio_dac_do_trim(struct audio_dac_hdl *dac, struct audio_dac_trim *t, uint8_t fast);
extern int  audio_dac_set_trim_value(struct audio_dac_hdl *dac, struct audio_dac_trim *t);
extern int  audio_dac_set_buff(struct audio_dac_hdl *dac, int16_t *buf, int len);
extern int  audio_dac_set_sample_rate(struct audio_dac_hdl *dac, int rate);
extern int  audio_dac_start(struct audio_dac_hdl *dac);
extern int  audio_dac_stop(struct audio_dac_hdl *dac);
extern int  audio_dac_close(struct audio_dac_hdl *dac);
extern int  audio_dac_ch_analog_gain_set(struct audio_dac_hdl *dac, uint8_t ch, uint8_t gain);
extern int  audio_dac_ch_digital_gain_set(struct audio_dac_hdl *dac, uint8_t ch, uint32_t gain);

extern void FMGLUE_HeapReset(void);
#if BT_LE_ENABLE
#include "platform/jl_sdk/bt_le.h"
static bool bt_on(void) { return BTLE_IsOn(); }
#else
static bool bt_on(void) { return false; }
#endif
extern uint8_t fm_adc_dat[4096];        /* JieLi's FM sample buffer (section .fm_mem, in our .ram2: not cleared) */
extern uint32_t gFmHeapPeak, gFmAsserts, gFmResets, gFmAdcCalls, gFmAdcTimeouts;

/* DAC registers (JieLi's public br23.h: JL_AUDIO at 0x1E2F00, every field a 32-bit slot) */
#define DAC_CON REG32(0x001E2F00u)
#define DAC_ADR REG32(0x001E2F04u)
#define DAC_LEN REG32(0x001E2F08u)
#define DAC_SWP REG32(0x001E2F14u)
#define DAC_SWN REG32(0x001E2F18u)

/* stock's DAC board settings (struct dac_platform_data: two callbacks, then a bit-field word):
 * output 1 (right only), LDO level 2, LDO bias 3, LPF bias 8, LDO load 2, VCMO on */
static const uint32_t DAC_PD[3] = { 0, 0, 0x00068321u };

#define DAC_RATE     48000
#define DAC_POINTS   1024u               /* mono samples in the DAC's ring: 21 ms */
#define FM_RATE      37500u           /* 32 frames every 847-853 us (counted on the radio, 2026-11-26) */
#define STEP_Q16     ((uint32_t)((FM_RATE * 65536ull) / DAC_RATE))   /* 0.78125 */

/* JieLi's audio_dac_hdl is 280 bytes in build/sdk/media.a (SDK commit fdc018d): audio_dac_init clears exactly that
 * (memset(dac, 0, 280), the library's own sizeof). 512 leaves 232 spare. When build/sdk changes, disassemble
 * audio_dac_init again and read the memset length. */
static uint32_t s_dac_hdl[128] __attribute__((aligned(8)));
static int16_t  s_dac_buf[DAC_POINTS] __attribute__((section(".ram2.dac"), aligned(8)));
static struct audio_dac_trim s_trim;
static bool     s_trimmed, s_open;
static uint8_t  s_vol = 10;
static int32_t  s_prev;
static uint32_t s_phase;

/* ------------------------------------------------------------------------------------------- timing */
/* Timer 3 (JieLi's JL_TIMER3, 0x1E0700: CON, CNT, PRD) counting the 24 MHz crystal, wrapping every 65536 counts
 * (2.7 ms): CON bit 0 = count, bit 3 = crystal clock, bit 14 = clear pending (SDK handshake_timer.c). Sean's twelfth
 * try (2026-11-25): FM played (hiss) but keys and the power switch went dead, so how much time the FM interrupt
 * takes is measured, not guessed. */
#define T3_CON REG32(0x001E0700u)
#define T3_CNT REG32(0x001E0704u)
#define T3_PRD REG32(0x001E0708u)
static volatile uint32_t s_per_sum, s_per_n;
static uint16_t s_per_last;
static bool     s_per_ok;
static uint32_t s_loop_base;             /* ticks for the test loop with interrupts off */

static void timer_start(void)
{
	T3_CON = 1u << 14;
	T3_CNT = 0;
	T3_PRD = 0xFFFFu;
	T3_CON = 1u << 0 | 1u << 3;
	s_per_ok = false;
	s_per_sum = s_per_n = 0;
}

static inline uint16_t t_now(void) { return (uint16_t)T3_CNT; }
#define T3_TICKS_PER_MS 2686u            /* measured on Sean's radio against the PC clock (2026-11-26) */

/* ------------------------------------------------------------------------------------------- cable log */
/* Everything the FM start finds goes out on the cable UART (CHIRP's, 115200 baud, set up at power-on by
 * program.c), so it can be read on the PC (K1 cable) instead of from photos of the screen (Sean, 2026-11-25). */
static char s_lb[96];
static unsigned s_ln;
static bool s_log_always;                /* crash lines go out even with DEBUGGING off */

static void lc(char c)
{
	if (s_ln < sizeof s_lb)
		s_lb[s_ln++] = c;
}

static void ls(const char *s)
{
	while (*s)
		lc(*s++);
}

static void lh(uint32_t v)
{
	for (int i = 7; i >= 0; i--) {
		uint32_t d = (v >> (4 * i)) & 0xFu;
		lc((char)(d < 10u ? '0' + d : 'A' + d - 10u));
	}
}

static void ld(uint32_t v)
{
	char t[11];
	int n = 0;

	do {
		t[n++] = (char)('0' + v % 10u);
		v /= 10u;
	} while (v);
	while (n)
		lc(t[--n]);
}

static void lend(void)
{
	lc('\r');
	lc('\n');
	if ((FM_BRINGUP && DEBUG_ON) || s_log_always)
		UART_Send((const uint8_t *)s_lb, s_ln);
	s_ln = 0;
}

static void lreg(const char *name, uint32_t addr)
{
	ls(name);
	lc('=');
	lh(*(volatile uint32_t *)(uintptr_t)addr);
	lc(' ');
}

static void log_regs(const char *when)
{
	ls("FMLOG REGS ");
	ls(when);
	lend();
	lreg("SYSDIV", 0x1E0008u); lreg("CON0", 0x1E000Cu); lreg("CON1", 0x1E0010u); lreg("CON2", 0x1E0014u); lend();
	lreg("CON3", 0x1E0018u); lreg("PLL", 0x1E0040u); lreg("PLL1", 0x1E0044u); lreg("PLL2", 0x1E0048u); lend();
	for (uint32_t a = 0x1F1700u; a < 0x1F1720u; a += 16u) {
		lreg("F", a); lreg("", a + 4u); lreg("", a + 8u); lreg("", a + 12u);
		lend();
	}
	for (uint32_t a = 0x1E1900u; a < 0x1E1980u; a += 16u) {
		lreg("A", a); lreg("", a + 4u); lreg("", a + 8u); lreg("", a + 12u);
		lend();
	}
	lreg("WL1800", 0x1F1800u); lreg("IPCON5", 0x10F114u); lreg("IPMASK", 0x10F1A8u); lend();
}

__attribute__((noinline)) static uint32_t test_loop(void)    /* about 0.3 ms at 96 MHz with nothing else */
{
	uint16_t t0 = t_now();

	for (volatile uint32_t i = 0; i < 4000u; i++)
		;
	return (uint16_t)(t_now() - t0);
}
static volatile FmrxStats_t s_st;
static volatile uint16_t s_peak_hold __attribute__((section(".ram2.fmpeak")));   /* FMRX_AudioPeak; .bss is full */
static uint32_t s_mode;
volatile FmrxCrumb_t gFmCrumb __attribute__((section(".ram2.crumb")));

void (*gFmTrace)(uint32_t step, uint32_t glue);
void (*gFmBeat)(void);
void (*gFmExc)(uint32_t vec, uint32_t pc, uint32_t rets);
void (*gFmStall)(uint32_t main_pc, uint32_t irqs, uint32_t delays);
static uint32_t s_stall_d, s_stall_n;
static uint32_t s_chk_sum, s_chk_n;
static uint16_t s_chk_last;
static volatile bool s_too_fast, s_in_on;
static uint32_t s_g_sum, s_h_sum, s_gh_n;
static uint16_t s_out_last;
uint32_t gFmP_us, gFmG_us, gFmH_us;
uint32_t gFmLoop48, gFmLoopFast;

static uint32_t s_irq_at_crumb;
static void crumb(uint32_t step)
{
	gFmCrumb.step = step;
	__asm__ volatile("csync");
	ls("FMLOG step ");
	ld(step);
	ls(" irqs ");
	ld(gFmCrumb.irqs);
	ls(" delays ");
	ld(gFmDelays);
	ls(" adc ");
	ld(gFmAdcCalls);
	lend();
	(void)s_irq_at_crumb;
	if (gFmTrace)
		gFmTrace(step, gFmCrumb.glue);
}

static void exc_log(uint32_t n, uint32_t pc, uint32_t rs);
/* an exception while FM runs: note where (screen and cable), show it about 4 s, then let the watchdog restart the
 * radio (it used to keep the watchdog fed for ever, so Sean had to power-cycle it) */
#ifdef __PI32V2__
#define EXC_HANDLER(n)                                                                  \
	static IRQ_HANDLER void exc##n(void)                                                \
	{                                                                                   \
		uint32_t pc, rs;                                                                \
		__asm__ volatile("%0 = reti" : "=r"(pc));                                       \
		__asm__ volatile("%0 = rets" : "=r"(rs));                                       \
		gFmCrumb.exc = (n) + 1u;                                                        \
		gFmCrumb.exc_pc = pc;                                                           \
		gFmCrumb.exc_rets = rs;                                                         \
		CRASH_Note((n), pc, rs);             /* the next start shows it (driver/crash.h) */ \
		exc_log((n), pc, rs);                                                           \
		if (gFmExc)                                                                     \
			gFmExc((n), pc, rs);                                                        \
		for (unsigned i = 0; gFmExc && i < 40u; i++)                                    \
			SYSTEM_DelayMs(100);                 /* the screen shows it about 4 s */     \
		for (;;)                                 /* then the watchdog restarts the radio */ \
			;                                                                           \
	}
#else
#define EXC_HANDLER(n) static void exc##n(void) { gFmCrumb.exc = (n) + 1u; }
#endif
EXC_HANDLER(0)
EXC_HANDLER(1)
EXC_HANDLER(2)

#define DAC ((struct audio_dac_hdl *)s_dac_hdl)

/* write n mono samples into the DAC's ring, as JieLi's DAC-as-IO demo does: SWN is the room left, SWP where to
 * write; writing SWN hands the samples over */
__attribute__((section(".ramfunc.fm"))) static void dac_put(const int16_t *d, uint32_t n)
{
	if (!(s_mode & FMRX_DAC)) {          /* receiver alone: the DAC's buffer address is not ours (Sean's eighth try,
	                                      * 2026-11-25: an exception writing through it, EXC 1 at 0x02001610) */
		s_st.dac_drop += n;
		return;
	}
	while (n) {
		uint32_t room = DAC_SWN & 0xFFFFu, swp = DAC_SWP & 0xFFFFu, len = DAC_LEN & 0xFFFFu, k;
		int16_t *w;

		if (!len || swp >= len)
			break;
		if (swp + room > len)
			room = len - swp;
		k = n < room ? n : room;
		if (!k)
			break;
		w = (int16_t *)(uintptr_t)DAC_ADR + swp;
		for (uint32_t i = 0; i < k; i++)
			w[i] = d[i];
		DAC_SWN = k;
		__asm__ volatile("csync");
		d += k;
		n -= k;
		s_st.dac_out += k;
	}
	s_st.dac_drop += n;
}

static void ls(const char *s);
static void ld(uint32_t v);
static void lh(uint32_t v);
static void lend(void);
static void exc_log(uint32_t n, uint32_t pc, uint32_t rs)
{
	s_log_always = true;
	ls("FMLOG EXC ");
	ld(n);
	ls(" pc ");
	lh(pc);
	ls(" rets ");
	lh(rs);
	ls(" irqs ");
	ld(gFmCrumb.irqs);
	lend();
}

static uint32_t s_isr_log = 99;
static void stall_log(uint32_t pc)
{
	ls("FMLOG stall main ");
	lh(pc);
	ls(" irqs ");
	ld(gFmCrumb.irqs);
	ls(" P ");
	ld(gFmP_us);
	ls(" G ");
	ld(gFmG_us);
	ls(" H ");
	ld(gFmH_us);
	ls(" hf ");
	lh(REG32(0x001F1714u));
	lend();
}

__attribute__((section(".ramfunc.fm"), noinline)) static int32_t fm_mix(int32_t y);   /* a beep over the station */
static bool s_fmix;                      /* fm_mix wanted (the key beeps' section) */
static void fm_mix_clear(void);

/* The station's sound for app/audiolink.c (FMRX_Listen): pairs of the 48 kHz samples, a quarter as large. Its filter takes what they
 * leave above its own rate */
static void (*volatile s_lis)(const int16_t *x, uint32_t n);
static int16_t  s_lis_blk[32];
static int32_t  s_lis_was;
static uint8_t  s_lis_n;                 /* samples so far, two for each of the block's */

__attribute__((section(".ramfunc.fm"))) static void lis_put(int32_t y)
{
	void (*f)(const int16_t *, uint32_t) = s_lis;

	if (!(s_lis_n++ & 1u)) {
		s_lis_was = y;
		return;
	}
	s_lis_blk[(s_lis_n >> 1) - 1u] = (int16_t)((s_lis_was + y) >> 3);
	if (s_lis_n == 64u) {
		s_lis_n = 0;
		if (f)
			f(s_lis_blk, 32);
	}
}

/* After a retune the demodulator settles for a moment, and what it gives then is a high whistle (heard on the UV-5R Mini when the
 * station is changed; the UV-32's FM chip mutes itself). So the station's sound is silent for HUSH_MS after FMRX_Tune and comes
 * back over FADE_MS; a beep is mixed in after it and is not held back. Counted in samples at the DAC's rate. */
#define HUSH_MS 120u
#define FADE_MS 30u
static volatile uint16_t s_hush, s_fade;
static void hush(void) { s_fade = 0; s_hush = (uint16_t)(HUSH_MS * DAC_RATE / 1000u); }

/* Called by JieLi's FM interrupt with the demodulated audio: len bytes of interleaved 16-bit left/right at 41.7 kHz
 * (32 frames). Mono, volume, and 41.7 -> 48 kHz by straight-line interpolation; a beep mixed in (fm_mix), then one
 * clamp. */
__attribute__((section(".ramfunc.fm"))) void fm_sample_output_handler(int16_t *buf, int len)
{
	int16_t out[48];
	uint32_t n = 0, frames = (uint32_t)len / 4u;
	int32_t vol = (int32_t)s_vol * (int32_t)s_vol;          /* 0..225: about a square law, like a volume knob */
	uint16_t peak = 0;

	s_st.irqs++;
	gFmCrumb.irqs++;
	if (s_isr_log < 3u) {                /* the first calls after the FM block restart, on the cable */
		uint32_t pc = 0;
#ifdef __PI32V2__
		__asm__ volatile("%0 = reti" : "=r"(pc));
#endif
		s_isr_log++;
		ls("FMLOG isr ");
		ld(s_isr_log);
		ls(" main ");
		lh(pc);
		ls(" hf ");
		lh(REG32(0x001F1714u));
		ls(" len ");
		ld((uint32_t)len);
		lend();
	}
	{                                    /* the safety check: 64 interrupts averaging under 600 us = stop. Timer 3
	                                      * counts about 2.69 million a second, not 24 million (counted against the
	                                      * PC clock with the cable monitor, 2026-11-26: 8192 FM interrupts in 6.94 s,
	                                      * 847 us each = 2275 ticks); the 24 MHz figure made the right rate look
	                                      * 8x too fast and this check switched FM off */
		uint16_t t = t_now();
		if (s_chk_n)
			s_chk_sum += (uint16_t)(t - s_chk_last);
		s_chk_last = t;
		if (++s_chk_n == 65u) {
			if (s_in_on || s_chk_sum < 64u * 600u * T3_TICKS_PER_MS / 1000u) {   /* in fm_inside_on: off after 64, as before */
				s_too_fast = true;
				IRQ_Free(43);            /* no more FM interrupts: the main code runs again */
				return;
			}
			s_chk_n = 0;
			s_chk_sum = 0;
		}
	}
	{
		uint32_t pc = 0;
#ifdef __PI32V2__
		__asm__ volatile("%0 = reti" : "=r"(pc));
#endif
		gFmCrumb.exc_rets = pc;          /* where the main code is (shown after a restart) */
		if (gFmDelays != s_stall_d) {
			s_stall_d = gFmDelays;
			s_stall_n = 0;
		} else if (++s_stall_n % 600u == 0u && gFmStall) {
			uint32_t n = s_per_n, gh = s_gh_n;
			gFmP_us = n ? s_per_sum / n / 24u : 0;
			gFmG_us = gh ? s_g_sum / gh / 24u : 0;
			gFmH_us = gh ? s_h_sum / gh / 24u : 0;
			s_per_sum = s_per_n = 0;
			s_g_sum = s_h_sum = s_gh_n = 0;
			stall_log(pc);
			/* no drawing from here any more: the main loop does not call the library's delay(), so this fired every
			 * 0.45 s while FM ran normally, and drawing the screen inside the interrupt can collide with the main
			 * code's own screen transfer and leave it waiting for ever (the freeze suspected 2026-11-26) */
			s_out_last = t_now();        /* the drawing is not counted */
			s_per_ok = false;
			return;
		}
		if (s_per_ok)
			s_g_sum += (uint16_t)(t_now() - s_out_last);
	}
	{
		uint16_t t = t_now();
		if (s_per_ok) {
			s_per_sum += (uint16_t)(t - s_per_last);
			s_per_n++;
		}
		s_per_last = t;
		s_per_ok = true;
	}
	s_st.frames += frames;
	for (uint32_t f = 0; f < frames; f++) {
		int32_t x = ((int32_t)buf[2 * f] + (int32_t)buf[2 * f + 1]) / 2;
		uint16_t a = (uint16_t)(x < 0 ? -x : x);
		if (a > peak)
			peak = a;
		while (s_phase < 65536u) {
			int32_t y = s_prev + (int32_t)(((int64_t)(x - s_prev) * (int32_t)s_phase) >> 16);
			if (s_lis)
				lis_put(y);
			y = y * vol / 160;
			if (s_hush) {
				y = 0;
				if (!--s_hush)
					s_fade = (uint16_t)(FADE_MS * DAC_RATE / 1000u);
			} else if (s_fade) {
				y = y * (int32_t)(FADE_MS * DAC_RATE / 1000u - s_fade) / (int32_t)(FADE_MS * DAC_RATE / 1000u);
				s_fade--;
			}
			if (s_fmix)
				y = fm_mix(y);
			if (y > 32767)
				y = 32767;
			else if (y < -32768)
				y = -32768;
			out[n++] = (int16_t)y;
			s_phase += STEP_Q16;
			if (n == sizeof out / sizeof out[0]) {
				dac_put(out, n);
				n = 0;
			}
		}
		s_phase -= 65536u;
		s_prev = x;
	}
	if (n)
		dac_put(out, n);
	s_st.peak = peak;
	if (peak > s_peak_hold)
		s_peak_hold = peak;
	{
		uint16_t t = t_now();
		s_h_sum += (uint16_t)(t - s_per_last);
		s_gh_n++;
		s_out_last = t;
	}
}

static bool dac_open(void)
{
	for (unsigned i = 0; i < sizeof s_dac_hdl / sizeof s_dac_hdl[0]; i++)
		s_dac_hdl[i] = 0;
	for (unsigned i = 0; i < DAC_POINTS; i++)
		s_dac_buf[i] = 0;
	crumb(50);
	audio_dac_init(DAC, DAC_PD);
	s_st.step = 5;
	crumb(51);
	if (!s_trimmed) {                    /* stock keeps its trim in the settings area; we trim once per power-on */
		audio_dac_do_trim(DAC, &s_trim, 0);
		s_trimmed = true;
	}
	crumb(52);
	audio_dac_set_trim_value(DAC, &s_trim);
	s_st.step = 6;
	crumb(53);
	audio_dac_set_buff(DAC, s_dac_buf, (int)sizeof s_dac_buf);
	crumb(54);
	audio_dac_set_sample_rate(DAC, DAC_RATE);
	crumb(55);
	audio_dac_start(DAC);
	crumb(56);
	audio_dac_ch_analog_gain_set(DAC, 0xF, 28);
	audio_dac_ch_digital_gain_set(DAC, 0xF, 16384);
	s_st.step = 7;
	crumb(57);
	return true;
}

/* ------------------------------------------------------------------------------------------- CPU clock */
/* JieLi's clock registers (public BR23 SDK, asm/clock_hw.h): SYS_DIV 0x1E0008 = HSB divider (bits 0-7), LSB divider
 * (8-10), flash (SFC) divider (12-14), each "value + 1"; CLK_CON2 0x1E0014 bits 0-1 = which PLL output the CPU runs
 * from (192, 137, 320, 480 MHz), bits 2-5 = its divider (1, 3, 5, 7 times 1, 2, 4, 8). Sean's radio showed SYS_DIV 0
 * and CLK_CON0 0x01C3 (CPU on the PLL) on 2026-11-24, with the FM interrupt taking nearly all the time. */
#define CLK_SYS_DIV REG32(0x001E0008u)
#define CLK_CON2    REG32(0x001E0014u)
static uint32_t s_old_div, s_old_con2;
static bool     s_fast;

uint32_t FMRX_SysMHz(void)
{
	static const uint16_t pll[4] = { 192, 137, 320, 480 };
	uint32_t c = CLK_CON2, d = (c >> 2) & 0xFu;

	return pll[c & 3u] / ((2u * (d & 3u) + 1u) << (d >> 2)) / ((CLK_SYS_DIV & 0xFFu) + 1u);
}

/* The FM clock, as stock sets it. Stock's own FM open, run in the emulator (emu/fm_trace.py, 2026-11-25), calls
 * clk_set("sys") with: CLK_CON0 0x1E000C = 0x102 (CPU on the 24 MHz crystal while switching), CLK_CON2 = 0x53 then
 * 0x63 (the 480 MHz PLL output / 4 = 120 MHz), SYS_DIV = 3, the flash clock, SYS_DIV = 0x200 (LSB / 3 = 40 MHz),
 * CLK_CON0 = 0x1C2 (back on the PLL). So stock runs FM at 120 MHz.
 * The CPU runs at the flash (SFC) clock: the flash divider (SYS_DIV bits 12-14) divides the CPU too (cable monitor,
 * 2026-11-26: with flash / 3 the core tick timer and a timed loop both showed 40 MHz, with / 2 60, with / 1 120;
 * fm_dem took 1.8 ms at / 3 and 0.4 ms at / 1, against an FM interrupt every 0.85 ms). So, as stock does (stock
 * sub_01E69A4E and its RAM routine 0x02000114), the flash divider goes to / 1 and the flash's own SPI clock is
 * slowed instead: with the cache idle and the flash controller (JL_SFC 0x1F0200) not busy, controller off, BAUD
 * 0x1F0204 = 5 (120 / 6 = 20 MHz on the SPI wires), CON bits 20-23 = 3 (stock: MHz * 30 / 1000), controller on.
 * Both values ran on Sean's radio from the cable monitor (2026-11-26). PLL_CON1 0x1E0044 bit 24 (480 MHz output on)
 * is set first in case the bootloader left it off. Runs from RAM with interrupts off, the CPU on the crystal. */
#define CLK_CON0    REG32(0x001E000Cu)
#define CLK_CON1    REG32(0x001E0010u)
#define SFC_CON     REG32(0x001F0200u)
#define SFC_BAUD    REG32(0x001F0204u)
#define DSP_CON     REG32(0x00101000u)
#define SFC_FAST_BAUD 5u
#define SFC_FAST_RDLY 5u                 /* stock's rule, MHz * 30 / 1000, at 160 MHz */
uint32_t gFmClkCon1Was;
#define PLL_CON1_   REG32(0x001E0044u)
static uint32_t s_old_sfc_con, s_old_sfc_baud;
__attribute__((section(".ramfunc.fm"), noinline)) static void clock_set(uint32_t div, uint32_t con2, uint32_t sfc_con,
                                                                       uint32_t sfc_baud)
{
	uint32_t was = IRQ_Save(), con0 = CLK_CON0;

	CLK_CON0 = (con0 & ~(7u << 6)) | 4u << 6;   /* CPU on the crystal */
	__asm__ volatile("csync");
	for (volatile uint32_t i = 0; i < 100u; i++)
		;
	CLK_CON2 = con2;
	__asm__ volatile("csync");
	while (!(DSP_CON & 0x20u))               /* flash cache idle */
		;
	while (SFC_CON & 0x80000000u)            /* flash controller not busy */
		;
	SFC_CON &= ~1u;
	SFC_BAUD = sfc_baud;
	SFC_CON = sfc_con & ~1u;
	SFC_CON |= sfc_con & 1u;
	CLK_SYS_DIV = div;
	__asm__ volatile("csync");
	for (volatile uint32_t i = 0; i < 100u; i++)
		;
	CLK_CON0 = con0;                         /* back on the PLL */
	__asm__ volatile("csync");
	for (volatile uint32_t i = 0; i < 1000u; i++)
		;
	IRQ_Restore(was);
}

static void clock_fast(void)
{
	s_old_div = CLK_SYS_DIV;
	s_old_con2 = CLK_CON2;
	s_old_sfc_con = SFC_CON;
	s_old_sfc_baud = SFC_BAUD;
	if (((CLK_CON0 >> 6) & 7u) != 7u || (s_old_div & 0xFFu) != 0u)
		return;                          /* not on the PLL as seen on the radio: leave it */
	if (!(PLL_CON1_ & 1u << 24)) {
		PLL_CON1_ |= 1u << 24;
		for (volatile uint32_t i = 0; i < 20000u; i++)
			;
	}
	/* 160 MHz: the 480 MHz PLL output / 3 (CLK_CON2 bits 2-5 = 1); LSB / 4 = 40 MHz as before. 120 MHz (/ 4) left
	 * too little: on Sean's radio (cable monitor, 2026-11-26) fm_dem took 0.645 ms and RDS 0.143 ms of each 0.85 ms
	 * FM block, and the main loop starved until the watchdog restarted the radio; at 160 MHz, 0.497 and 0.106 ms,
	 * and FM ran with about 35% left for the main loop. Stock runs FM at 120 MHz, with no RDS. */
	clock_set((s_old_div & ~(7u << 8 | 7u << 12)) | 3u << 8, (s_old_con2 & ~0x3Fu) | 3u | 1u << 2,
	          (s_old_sfc_con & ~(0xFu << 20)) | SFC_FAST_RDLY << 20, SFC_FAST_BAUD);
	s_fast = true;
}

static void clock_back(void)
{
	if (!s_fast)
		return;
	clock_set(s_old_div, s_old_con2, s_old_sfc_con, s_old_sfc_baud);
	s_fast = false;
}

void FMRX_ClockFast(void) { if (!s_fast) clock_fast(); }
bool FMRX_ClockIsFast(void) { return s_fast; }
void FMRX_ClockBack(void) { clock_back(); }

/* The real FM interrupt period, with the interrupt off: wait for its pending flag (HF_CON1 bit 7, seen set in the
 * log), clear it as JieLi's interrupt does (|= 0x40), 9 times; also counts the half-buffer bit's toggles between
 * two. 853 us wanted. */
static uint32_t pend_period_us(uint32_t *toggles)
{
	volatile uint32_t *hf = (volatile uint32_t *)0x001F1714u;
	uint32_t sum = 0, n = 0, tg = 0, half = *hf & 0x20u;
	uint16_t t0 = t_now(), tl = 0;

	*hf |= 0x40u;
	for (uint32_t guard = 0; guard < 4000000u && n < 9u; guard++) {
		uint32_t v = *hf;
		if ((v & 0x20u) != half) {
			half = v & 0x20u;
			tg++;
		}
		if (v & 0x80u) {
			uint16_t t = t_now();
			*hf |= 0x40u;
			if (n)
				sum += (uint16_t)(t - tl);
			tl = t;
			n++;
		}
		if (n == 0 && (uint16_t)(t_now() - t0) > 60000u)
			break;
	}
	if (toggles)
		*toggles = tg;
	return n > 1 ? sum / (n - 1u) / 24u : 0;
}

extern void (*gFmIsr)(void);

extern void (*gFmIsr)(void);
extern uint8_t fm_adc_dat[];

/* One register bit flipped, the FM interrupt period measured, the register put back. Logged as
 * "FMLOG bit <addr> <bit> <period_us> <toggles>". */

/* The FM block's start, in the order and with the values stock's FM open and JieLi's library write them
 * (emu/fm_trace.py, emu/fm_ours.py), for when a tried bit has stopped it. */
static const uint32_t k_fm_fir[16] = {
	0xFFF4FFFAu, 0x001EFFF9u, 0x00F30073u, 0x01A70171u, 0x00820158u, 0xFEC3FF78u, 0xFFCCFEDCu, 0x01C1010Cu,
	0xFFBB0148u, 0xFD71FE07u, 0x0152FEB5u, 0x03B6039Fu, 0xFC3600D2u, 0xFA22F8E4u, 0x0D84017Eu, 0x21F81A06u,
};
static uint32_t s_sv_adc, s_sv_adc1, s_sv_base;

static void fm_block_restart(void)
{
	REG32(0x001F1700u) = 0x4001u;
	REG32(0x001F1700u) = 0x4009u;
	REG32(0x001F170Cu) = 0x80000000u;
	for (unsigned k = 0; k < 16u; k++)
		REG32(0x001F1718u) = k_fm_fir[k];
	REG32(0x001F1708u) = s_sv_adc & ~1u;
	REG32(0x001F170Cu) = s_sv_adc1;
	REG32(0x001F1704u) = s_sv_base;
	REG32(0x001F1714u) = 0x1u;
	REG32(0x001F1714u) = 0x2001u;
	REG32(0x001F1708u) = s_sv_adc;
	REG32(0x001F1700u) = 0x4019u;
}

/* Debug (2026-11-26): the radio froze as soon as JieLi's FM interrupt (fmhw_isr) ran at 758 us, before it reached
 * fm_sample_output_handler, with no exception logged. This is the same interrupt, step for step as fmhw_isr's code
 * does it (llvm-objdump of the linked library), with a cable line before and after each step for the first calls.
 * fmhw_isr's library variables are static, so their addresses are read from its own instructions. */
extern void fm_dem(void *in, void *state, void *out);
static uint32_t s_fi_base, s_fi_dem, s_fi_out, s_fi_n;

static uint32_t imm32_at(uint32_t a)        /* a 32-bit immediate at a 2-byte aligned address */
{
	return (uint32_t)*(volatile uint16_t *)(uintptr_t)a | (uint32_t)*(volatile uint16_t *)(uintptr_t)(a + 2u) << 16;
}

__attribute__((unused)) static bool fm_isr_parse(uint32_t isr)
{
	/* fmhw_isr: +0x12 "r4 = imm" (C4 FF), +0x1C "r2 = imm" (C2 FF), +0x32 "r2 = imm" (C2 FF) */
	if (*(volatile uint16_t *)(uintptr_t)(isr + 0x12u) != 0xFFC4u ||
	    *(volatile uint16_t *)(uintptr_t)(isr + 0x1Cu) != 0xFFC2u ||
	    *(volatile uint16_t *)(uintptr_t)(isr + 0x32u) != 0xFFC2u)
		return false;
	s_fi_base = imm32_at(isr + 0x14u);
	s_fi_dem = imm32_at(isr + 0x1Eu);
	s_fi_out = imm32_at(isr + 0x34u);
	return true;
}

static void fi_log(const char *what, uint32_t a, uint32_t b)
{
	ls("FMLOG fi ");
	ld(s_fi_n);
	ls(" ");
	ls(what);
	ls(" ");
	lh(a);
	ls(" ");
	lh(b);
	lend();
}

static void canary_log(const char *when);
__attribute__((unused)) static IRQ_HANDLER void fm_isr_ours(void)
{
	uint32_t hf, st, in = 0;
	bool log = s_fi_n < 3u;

	if (log)
		fi_log("enter", REG32(0x001F1714u), 0);
	REG32(0x001F1714u) |= 0x40u;
	hf = REG32(0x001F1714u);
	st = *(volatile uint32_t *)(uintptr_t)(s_fi_base + 20u);
	if (!st) {
		if (log)
			fi_log("no state", hf, 0);
		s_fi_n++;
		return;
	}
	if (*(volatile uint8_t *)(uintptr_t)s_fi_dem == 0) {
		in = *(volatile uint32_t *)(uintptr_t)(s_fi_base + 24u) + ((~hf << 6) & 0x800u);
		if (log)
			fi_log("dem in st", in, st);
		fm_dem((void *)(uintptr_t)in, (void *)(uintptr_t)st, (void *)(uintptr_t)s_fi_out);
		if (log)
			fi_log("dem done", REG32(0x001F1714u), 0);
	} else if (log) {
		fi_log("dem skipped", *(volatile uint8_t *)(uintptr_t)s_fi_dem, 0);
	}
	if (*(volatile uint8_t *)(uintptr_t)(s_fi_base + 28u) == 0) {
		for (uint32_t i = 0; i < 128u; i++)
			((volatile uint8_t *)(uintptr_t)s_fi_out)[i] = 0;
	}
	fm_sample_output_handler((int16_t *)(uintptr_t)s_fi_out, 128);
	if (log) {
		fi_log("out done", 0, 0);
		canary_log("isr");
	}
	s_fi_n++;
}

static FmrxTap_t volatile s_tap;         /* an app that has the raw samples instead of the demodulator (FMRX_Tap) */

/* The FM interrupt we run: fmhw_isr's steps (as fm_isr_ours above, without the logging), with RDS first. RDS needs
 * the raw FM samples before fm_dem: read after it (from fm_sample_output_handler) the pilot loop never locked on
 * Sean's radio (2026-11-26, cable log: "pilot 0" on every station; fm_dem appears to work in its input buffer). */
__attribute__((section(".ramfunc.fm"))) static IRQ_HANDLER void fm_isr_rds(void)
{
	uint32_t hf, st, in;

	REG32(0x001F1714u) |= 0x40u;
	hf = REG32(0x001F1714u);
	st = *(volatile uint32_t *)(uintptr_t)(s_fi_base + 20u);
	if (!st)
		return;
	if (*(volatile uint8_t *)(uintptr_t)s_fi_dem == 0) {
		in = *(volatile uint32_t *)(uintptr_t)(s_fi_base + 24u) + ((~hf << 6) & 0x800u);
		if (s_tap) {                         /* an app has the samples: it makes the sound too */
			s_tap((const volatile int32_t *)(uintptr_t)in, 512u, (int16_t *)(uintptr_t)s_fi_out);
			fm_sample_output_handler((int16_t *)(uintptr_t)s_fi_out, 128);
			return;
		}
		RDS_FeBlock((const volatile int32_t *)(uintptr_t)in, 512u);
		fm_dem((void *)(uintptr_t)in, (void *)(uintptr_t)st, (void *)(uintptr_t)s_fi_out);
	}
	if (*(volatile uint8_t *)(uintptr_t)(s_fi_base + 28u) == 0) {
		for (uint32_t i = 0; i < 128u; i++)
			((volatile uint8_t *)(uintptr_t)s_fi_out)[i] = 0;
	}
	fm_sample_output_handler((int16_t *)(uintptr_t)s_fi_out, 128);
}

/* Restart the FM block after JieLi's fm_inside_on, the stock way. Found by a bit scan on Sean's radio
 * (2026-11-25): after fm_inside_on its buffer interrupt came every 94 us (853 thought, 768 by JieLi's 41 667 Hz
 * output rate: 32 frames a call); stopped (0x1F1700 bit 0) and started again in stock's order (fm_block_restart) it
 * came every 758 us. HF_CON1 0x1F1714 bit 13 read 1 before and 0 after. */
/* Debug monitor on the cable (2026-11-26): after fm_inside_on, with the FM interrupt off, the radio waits for
 * commands so the FM block can be tried live from the PC (tools/fmmon.py) without a new build each time. Never
 * writes flash. One command a line, numbers in hex:
 *   r A          read the word at A           w A V   write V to A        o A V / a A V   A |= V / A &= V
 *   d A N        N words from A (max 64)      p       the FM buffer interrupt's period (us) and HF_CON1
 *   k            fill the RAM after the FM buffer with a pattern;  K   count what changed since
 *   s            fill, wait for one FM buffer interrupt, count what changed (how much one block writes)
 *   f            restart the FM block in stock's order (fm_block_restart)
 *   c A [r0 r1 r2 r3]  call the function at A, print r0
 *   x            leave the monitor, carry on with the FM start */
#define FM_MONITOR FM_BRINGUP

static void canary_fill(void);
static void canary_log(const char *when);

static bool s_mon_go, s_mon_used;

static uint32_t mon_hex(const char **p)
{
	uint32_t v = 0;
	const char *s = *p;

	while (*s == ' ')
		s++;
	for (;; s++) {
		char c = *s;
		if (c >= '0' && c <= '9')
			v = v * 16u + (uint32_t)(c - '0');
		else if (c >= 'a' && c <= 'f')
			v = v * 16u + (uint32_t)(c - 'a' + 10);
		else if (c >= 'A' && c <= 'F')
			v = v * 16u + (uint32_t)(c - 'A' + 10);
		else
			break;
	}
	*p = s;
	return v;
}

static void mon_word(uint32_t a)
{
	ls("MON ");
	lh(a);
	ls(" = ");
	lh(*(volatile uint32_t *)(uintptr_t)a);
	lend();
}

static void mon_cmd(const char *s)
{
	char c = *s++;
	uint32_t a = mon_hex(&s), v = mon_hex(&s);
	volatile uint32_t *r = (volatile uint32_t *)(uintptr_t)(a & ~3u);

	switch (c) {
	case 'r':
		mon_word(a);
		break;
	case 'w':
		*r = v;
		mon_word(a);
		break;
	case 'W': {                          /* W A v0 v1 ...: up to 16 words from A (code or data for the RAM) */
		uint32_t k = 0;
		r[k++] = v;
		while (*s == ' ' && k < 16u)
			r[k++] = mon_hex(&s);
		ls("MON wrote ");
		ld(k);
		ls(" at ");
		lh(a);
		lend();
		break;
	}
	case 'o':
		*r |= v;
		mon_word(a);
		break;
	case 'a':
		*r &= v;
		mon_word(a);
		break;
	case 'd':
		if (v > 64u)
			v = 64u;
		for (uint32_t i = 0; i < v; i += 4u) {
			ls("MON ");
			lh(a + 4u * i);
			ls(":");
			for (uint32_t k = i; k < i + 4u && k < v; k++) {
				ls(" ");
				lh(r[k]);
			}
			lend();
		}
		break;
	case 'p': {
		uint32_t tg, p = pend_period_us(&tg);
		ls("MON period ");
		ld(p);
		ls(" toggles ");
		ld(tg);
		ls(" hf ");
		lh(REG32(0x001F1714u));
		ls(" con ");
		lh(REG32(0x001F1700u));
		ls(" adc ");
		lh(REG32(0x001F1708u));
		lend();
		break;
	}
	case 'k':
		canary_fill();
		ls("MON filled");
		lend();
		break;
	case 'K':
		canary_log("now");
		break;
	case 's': {
		uint32_t g = 0;
		REG32(0x001F1714u) |= 0x40u;
		canary_fill();
		while (!(REG32(0x001F1714u) & 0x80u) && ++g < 4000000u)
			;
		canary_log(g < 4000000u ? "one block" : "no irq");
		break;
	}
	case 'n': {                          /* count a FM buffer interrupts (pending bit), and the timer ticks meanwhile:
	                                      * the PC times it, so both can be checked against a real clock */
		uint32_t cnt = 0, ticks = 0, g = 0;
		uint16_t tl = t_now();
		if (!a)
			a = 1000u;
		REG32(0x001F1714u) |= 0x40u;
		while (cnt < a && g < 400000000u) {
			uint16_t t = t_now();
			ticks += (uint16_t)(t - tl);
			tl = t;
			g++;
			if (REG32(0x001F1714u) & 0x80u) {
				REG32(0x001F1714u) |= 0x40u;
				cnt++;
			}
			if ((g & 0xFFFFFu) == 0u)
				SYSTEM_WatchdogClear();
		}
		ls("MON counted ");
		ld(cnt);
		ls(" ticks ");
		ld(ticks);
		ls(" loops ");
		ld(g);
		lend();
		break;
	}
	case 'b': {                          /* b N: run JieLi's fm_dem N times on the FM buffer (PC times it) */
		uint32_t st, t0 = 0, tk = 0;
		uint16_t tl;
		if (!gFmIsr || !fm_isr_parse((uint32_t)(uintptr_t)gFmIsr)) {
			ls("MON no fmhw_isr");
			lend();
			break;
		}
		st = *(volatile uint32_t *)(uintptr_t)(s_fi_base + 20u);
		tl = t_now();
		for (uint32_t i = 0; i < a; i++) {
			uint16_t t;
			fm_dem((void *)(uintptr_t)s_sv_base, (void *)(uintptr_t)st, (void *)(uintptr_t)s_fi_out);
			t = t_now();
			tk += (uint16_t)(t - tl);
			tl = t;
			SYSTEM_WatchdogClear();
		}
		(void)t0;
		ls("MON dem ");
		ld(a);
		ls(" ticks ");
		ld(tk);
		lend();
		break;
	}
	case 'B': {                          /* B N: an empty counted loop, N times (PC times it): CPU speed */
		for (volatile uint32_t i = 0; i < a; i++)
			;
		ls("MON loop done");
		lend();
		break;
	}
	case 'g':                            /* go: leave the monitor and turn the FM interrupt on as it is now */
		s_mon_go = true;
		ls("MON go");
		lend();
		break;
	case 'f':
		fm_block_restart();
		ls("MON restarted");
		lend();
		break;
	case 'c': {
		uint32_t r2 = mon_hex(&s), r3 = mon_hex(&s);
		uint32_t (*fn)(uint32_t, uint32_t, uint32_t, uint32_t) =
			(uint32_t (*)(uint32_t, uint32_t, uint32_t, uint32_t))(uintptr_t)a;
		uint32_t r0 = 0, r1 = v;
		const char *t = s;
		(void)t;
		/* c A r0 r1 r2 r3: v is r0 here, the rest follow */
		r0 = v;
		r1 = r2;
		r2 = r3;
		r3 = mon_hex(&s);
		ls("MON ret ");
		lh(fn(r0, r1, r2, r3));
		lend();
		break;
	}
	default:
		ls("MON ? r w o a d p k K s f c x");
		lend();
		break;
	}
}

__attribute__((unused)) static void mon_loop(void)
{
	char line[96];
	uint32_t n = 0, idle = 0;

	ls("MON ready (x to go on)");
	lend();
	for (;;) {
		uint8_t b[32];
		int got = UART_Receive(b, (int)sizeof b, 100u);

		SYSTEM_WatchdogClear();
		if (got <= 0) {
			if (++idle >= 50u && !s_mon_used && !FM_DEV_AUTOSTART) {   /* nobody on the cable: on after 5 s */
				ls("MON nobody, going on");
				lend();
				return;
			}
			if (idle >= 100u) {              /* every ~10 s: still here */
				idle = 0;
				ls("MON ready");
				lend();
			}
			continue;
		}
		idle = 0;
		s_mon_used = true;
		for (int i = 0; i < got; i++) {
			char ch = (char)b[i];
			if (ch == '\r' || ch == '\n') {
				line[n] = 0;
				if (n) {
					if (line[0] == 'x') {
						ls("MON bye");
						lend();
						return;
					}
					mon_cmd(line);
					if (s_mon_go)
						return;
				}
				n = 0;
			} else if (n < sizeof line - 1u) {
				line[n++] = ch;
			}
		}
	}
}

/* Debug: does the FM block write past its 4 KB buffer? The RAM after it (to the interrupt table at 0x2BF00) is
 * unused: fill it, and later count the words that changed. Also the 64 bytes before the buffer. */
#define CAN_LO 0x00029820u
#define CAN_HI 0x0002BF00u
static void canary_fill(void)
{
	for (uint32_t a = CAN_LO; a < CAN_HI; a += 4u)
		*(volatile uint32_t *)(uintptr_t)a = 0xA5A5A5A5u;
}

static void canary_log(const char *when)
{
	uint32_t n = 0, lo = 0, hi = 0;

	for (uint32_t a = CAN_LO; a < CAN_HI; a += 4u)
		if (*(volatile uint32_t *)(uintptr_t)a != 0xA5A5A5A5u) {
			if (!n)
				lo = a;
			hi = a;
			n++;
		}
	ls("FMLOG canary ");
	ls(when);
	ls(" changed ");
	ld(n);
	ls(" from ");
	lh(lo);
	ls(" to ");
	lh(hi);
	ls(" vec43 ");
	lh(*(volatile uint32_t *)(uintptr_t)0x0002BFACu);
	lend();
}

/* After fm_inside_on: JieLi's FM interrupt is already right (one 512-sample block every 847 us, 37.5 kHz out;
 * counted against the PC clock 2026-11-26). The earlier "94 us" was timer 3 read as 24 MHz; the FM block restart
 * that "fixed" it set HF_CON1 bits 8-15 (the block length, 64-byte units; JieLi's 32) to 0 = 16 KB a block, which
 * ran over the RAM after the 4 KB buffer and the interrupt table. So: no restart; the cable monitor (a few seconds,
 * only if the PC talks to it), then the interrupt back on. */
static void rate_fix(void)
{
	uint32_t was = IRQ_Save();

	IRQ_Free(43);
	s_sv_adc = REG32(0x001F1708u);
	s_sv_adc1 = REG32(0x001F170Cu);
	s_sv_base = (uint32_t)(uintptr_t)fm_adc_dat;
#if FM_MONITOR
	timer_start();
	if (gDebug)                          /* MENU -> ABOUT can switch debugging off */
		mon_loop();
#endif
	s_too_fast = false;
	s_chk_n = s_chk_sum = 0;
	if (gFmIsr) {                        /* ours (RDS before fm_dem) if fmhw_isr's code reads as expected */
		bool ours = fm_isr_parse((uint32_t)(uintptr_t)gFmIsr);
		IRQ_Request(43, 0, ours ? fm_isr_rds : gFmIsr);
		ls(ours ? "FMLOG isr ours (rds)" : "FMLOG isr jieli (no rds)");
		lend();
	}
	IRQ_Restore(was);
	ls("FMLOG irq on, hf ");
	lh(REG32(0x001F1714u));
	lend();
}

static bool s_beep;                      /* the DAC is open for key beeps only (FMRX_Beep) */

/* DAA_CON1 bits 21 and 25: the right output's two enables, as JieLi's audio_dac_ch_mute and dac_analog_close clear them. Measured on
 * one NRF radio, 2026-12-24 (tests/soundpin_app.c 1.2, Bluetooth on): with both off the pin rests at 402 of 1023, as when it is
 * driven, and the receiver's hiss swings it 107 to 698; with bit 25 alone off it is still held; with the whole analog side closed it
 * rests at 0 and the lower half of the sound is cut off. */
#define DAA_CON1  REG32(0x001E19C4u)
#define OUT_RIGHT (1u << 21 | 1u << 25)
static bool s_out_off;                   /* the two are off now */

static void out_drive(bool on)
{
	uint32_t irq;

	if (on != s_out_off)
		return;
	irq = IRQ_Save();
	DAA_CON1 = on ? DAA_CON1 | OUT_RIGHT : DAA_CON1 & ~OUT_RIGHT;
	s_out_off = !on;
	IRQ_Restore(irq);
}

bool FMRX_Open(uint32_t khz, uint32_t mode)
{
	if (mode & FMRX_RX)
		AUDIO_Release();                 /* Listen may read the converter now, which the receiver's calibration needs */
	if (s_open && s_beep && mode != FMRX_DAC)
		FMRX_Close();                    /* the FM radio takes the DAC from the beeps */
	if (s_open)
		return true;
	gFmCrumb.magic = FMRX_CRUMB_MAGIC;
	gFmCrumb.irqs = gFmCrumb.exc = gFmCrumb.exc_pc = gFmCrumb.exc_rets = gFmCrumb.glue = 0;
	gFmCrumb.mode = mode;
	s_mode = mode;
	crumb(10);
	s_st = (FmrxStats_t){ 0 };
	s_prev = 0;
	s_phase = 0;
	s_st.sys_div = REG32(0x001E0008u);
	s_st.clk_con0 = REG32(0x001E000Cu);
	FMGLUE_HeapReset();
	for (unsigned i = 0; i < sizeof fm_adc_dat; i++)
		fm_adc_dat[i] = 0;
	if (!bt_on() && !WIRE_On())          /* Bluetooth (bt_le.c) and the receive wire keep theirs while key beeps open and close */
		IRQ_Init();
	IRQ_SetVector(0, exc0);              /* the core's exceptions go through the same table (JieLi's hwi.h) */
	IRQ_SetVector(1, exc1);
	IRQ_SetVector(2, exc2);
	s_st.step = 1;
	crumb(20);
	if ((mode & FMRX_DAC) && !dac_open())
		return false;
	if (mode & FMRX_DAC)
		IO_Amp(AUDIO_FM, true);
	s_open = true;
	if (!(mode & FMRX_RX)) {
		s_st.step = 9;
		crumb(99);
		return true;
	}
	/* The radio block's clocks, as stock's Bluetooth start-up sets them before FM is ever opened (stock
	 * sub_01E0173E: CLK_CON1 0x1E0010 &= ~0xC000, ~0xC0000, ~0x300000): Bluetooth clock (bits 14-15) from the PLL's
	 * 48 MHz, WL2ADC (18-19, the radio's ADC, which the FM receiver samples with) from the PLL's 96 MHz, bits 20-21
	 * clear (public BR23 SDK, asm/clock_hw.h). We have no Bluetooth start-up, so the FM receiver ran on whatever the
	 * bootloader left there, and the FM block's sampling may have followed the CPU clock (Sean's fourteenth try,
	 * 2026-11-25: at 120 MHz the VCO calibration never locked; at 48 the start stalled once FM ran). */
	gFmClkCon1Was = CLK_CON1;
	CLK_CON1 &= ~(3u << 14 | 3u << 18 | 3u << 20);
	/* The radio block's supply: VDC13 (P33 P3_ANA_CON6 bits 0-2, public BR23 SDK asm/power/p33.h) to 7 = 1.40 V, as
	 * stock's clock start-up does (sub_01E699A6, seen in the emulator); the bootloader leaves 3 = 1.20 V. On Sean's
	 * radio (cable monitor, 2026-11-26) a local station went from RSSI -40 to -32, its pilot from 19 to 24 dB over the
	 * noise, and the FM clicks halved. */
	P33_Write(6, (uint8_t)((P33_Read(6) & ~7u) | 7u));
	/* the faster clock only now: at 96 MHz JieLi's DAC trim did not finish (Sean's ninth try, 2026-11-25: still in
	 * dac_channel_trim after a long wait), at 48 MHz it does */
	{
		timer_start();
		uint32_t was = IRQ_Save();
		gFmLoop48 = test_loop();
		IRQ_Restore(was);
	}
	if (mode & FMRX_FAST)
		clock_fast();
	s_st.sys_div = REG32(0x001E0008u);
	timer_start();
	{
		uint32_t was = IRQ_Save();
		s_loop_base = test_loop();
		gFmLoopFast = s_loop_base;
		IRQ_Restore(was);
	}
	/* as stock's FM open: memory, then four settings (as stock passes them), then the receiver */
	crumb(60);
	fm_inside_mem_init();
	crumb(61);
	fm_inside_io_ctrl(4, -1, -67, 2, 8);
	fm_inside_io_ctrl(5, 8750, 10800, 100);
	fm_inside_io_ctrl(0, 400, 600, 2, 3);
	fm_inside_io_ctrl(1, 34, 34, 1);
	s_st.step = 8;
	crumb(70);
	IRQ_GlobalOn();
	crumb(71);
	s_too_fast = false;
	s_chk_n = s_chk_sum = 0;
	s_in_on = true;                      /* the FM interrupt starved the main code inside fm_inside_on (2026-11-26) */
	fm_inside_on();
	s_in_on = false;
	crumb(80);
	ls("FMLOG too_fast ");
	ld(s_too_fast);
	ls(" loop48 ");
	ld(gFmLoop48);
	ls(" loopfast ");
	ld(gFmLoopFast);
	ls(" con1_boot ");
	lh(gFmClkCon1Was);
	lend();
	log_regs("after fm_inside_on");
	rate_fix();
	log_regs("after rate_fix");
	if (s_too_fast) {
		FMRX_Close();
		return false;
	}
	FMRX_Tune(khz);
	if (s_too_fast) {
		FMRX_Close();
		return false;
	}
	s_st.step = 9;
	crumb(99);
	return true;
}

void FMRX_Tap(FmrxTap_t f) { s_tap = f; }

void FMRX_Close(void)
{
	s_tap = 0;
	if (!s_open)
		return;
	out_drive(true);                     /* closed and opened as ever: nobody finds an output left off */
	s_open = false;
	crumb(100);
	if (s_mode & FMRX_RX)
		fm_inside_off();
	IRQ_GlobalOff();
	if (!bt_on())                        /* Bluetooth (bt_le.c) keeps its interrupts while key beeps open and close */
		IRQ_InitKeep();                  /* the exceptions' handlers stay: closed, a crash left nothing but RESTARTED */
	crumb(101);
	if (s_mode & FMRX_DAC) {
		audio_dac_stop(DAC);
		audio_dac_close(DAC);
	}
	IO_Amp(AUDIO_FM, false);
	if (s_beep)
		IO_Amp(AUDIO_BEEP, false);
	s_beep = false;
	fm_mix_clear();                      /* no beep over the station left for the next time */
	clock_back();
	FMGLUE_HeapReset();
	s_st.step = 0;
	crumb(0);                            /* closed cleanly */
}

bool FMRX_IsOpen(void) { return s_open; }
bool FMRX_TooFast(void) { return s_too_fast; }

/* ------------------------------------------------------------------------------------------- key beeps */
/* Key beeps on the MCU's DAC, as stock makes them (ROADMAP 2.7). Until 2026-11-27 they were made with the BK4819's
 * tone generator on its transmit audio path (the UV-K5 way), and Sean heard a blip on the air at every key press while
 * the receiver was awake. The DAC opens as the FM code's DAC-only mode (FMRX_Open(0, FMRX_DAC), as the 1 kHz test
 * tone that played on the radio), with the speaker amp on only while a beep plays. Opening it (JieLi's trim, then
 * its start) took long enough that the first beep came late (Sean), so app.c opens it at power-on behind the
 * picture (FMRX_BeepPrepare) and it stays open, except while the radio sleeps (FMRX_BeepOff) or the FM radio has
 * it. */
/* The amp's hold follows the tone, not the main loop's clock. Until 2026-12-21 it was a count of milliseconds (the
 * tone's length and 25) that FMRX_BeepTick took the measured length of the last pass of the main loop off. The key
 * that starts a beep also draws its screen in that pass, and the DAC's ring was fed only once a pass: after MENU or
 * EXIT (a pass of 65 ms and more) the amp went off with nearly all of the tone not yet in the ring, and after a
 * shorter draw it cut the tone short ("the beep is not complete, it kind of mute pops", NRFB radio). Now:
 * - the hold is counted in samples of silence put into the ring behind the tone. The ring holds 1024 samples, so
 *   once more than that have gone in after the tone's last sample, that sample has been played, however long any
 *   pass took. Nothing is counted while tone is still waiting to go in;
 * - the LCD's driver calls FMRX_Pump after every block it sends (app.c's lcd_after on gLcdAfter, as the wire's
 *   interrupt feeds an app's sound), so the ring is kept fed through the draw: the tone has no hole, the silence
 *   behind it is real zeros and not an empty ring, and the amp goes off in the draw when the tail is in, not at
 *   the end of a long pass;
 * - the count stands still if the DAC stops taking samples, so FMRX_BeepTick also counts the loop's time since a
 *   block last went into the ring and ends the beep after BEEP_STALL_MS of none. Time with blocks going in is
 *   never counted, so this cannot cut a long pass or a sent tone short. */
#define BEEP_TAIL_MS 30u                 /* silence behind the tone before the amp goes off: the ring (21 ms) and some */
#define BEEP_TAIL    ((uint16_t)(BEEP_TAIL_MS * (DAC_RATE / 1000u)))
#define BEEP_STALL_MS 300u               /* the amp on and nothing taken by the DAC for this long: the beep is ended */
/* The tone (2026-12-22): a 32-step sine read with a straight line between two steps (its worst spur -56 dBc; read
 * step by step it was -28 dBc, a buzz at 6-8 kHz on 1300-1800 Hz). The phase runs on from one note to the next, so a
 * change of pitch has no step in the wave. A sound starts and ends on a raised-cosine edge of BEEP_EDGE samples, from
 * whatever level the last note left; a second tone (a DTMF pair) comes in and goes out over the same length. Each
 * note keeps its length: the edges are inside it. Until then each note started at phase 0 and stopped dead: ticks at
 * the END BEEP's note changes, on the local roger and between the codes of a PTT-ID. */
/* A sound of several notes (FMRX_BeepSeq, END BEEP) goes on to its next note here, in the same block, when a note's
 * last sample is in: each note is exactly its ms x 48 samples, whatever the main loop's pass. Until 2026-12-22 app.c
 * started each note a pass before the last one ended, so at a 10 ms pass CHIRP's 20 ms notes lasted 10 ms. Two notes
 * with a pitch go on with no dip; a rest (hz 0) is silent, the note before it fades out inside its own length. */
#define BEEP_EDGE 96u                    /* 2 ms */
static const int16_t BEEP_SIN[33] = {
	0, 2341, 4592, 6667, 8485, 9978, 11087, 11769, 12000, 11769, 11087, 9978, 8485, 6667, 4592, 2341,
	0, -2341, -4592, -6667, -8485, -9978, -11087, -11769, -12000, -11769, -11087, -9978, -8485, -6667, -4592, -2341, 0
};
static uint32_t s_bph, s_bstep, s_bleft;    /* phase, phase step a sample (2^32 = one cycle), samples of tone left */
static uint32_t s_bph2, s_bstep2;           /* a second tone mixed in (a DTMF pair heard locally) */
static uint8_t  s_bedge;                    /* the level on the edge: 0 silent, BEEP_EDGE full */
static uint8_t  s_bmix;                     /* the second tone's share: 0 none, BEEP_EDGE half */
static bool     s_bduo;                     /* the second tone wanted */
static bool     s_bquiet;                   /* silence with the amp kept on: the last pitch fades out under its edge */
static uint16_t s_bhold;                    /* the amp is on while this is not 0: the samples of silence still to
                                             * put in behind the tone, down to 1; beep_feed takes the last */
static uint16_t s_bstall;                   /* ms of the main loop since a block last went into the ring */
static const struct BeepNote *s_bseq;       /* the notes playing (FMRX_BeepSeq); 0 none */
static uint8_t  s_bseq_i, s_bseq_n;         /* the note now, how many */
static bool     s_bjoin;                    /* the next note has a pitch: no fade at this one's end */

static inline __attribute__((always_inline)) int32_t beep_sin_at(uint32_t ph)
{
	const int16_t *t = &BEEP_SIN[ph >> 27];

	return t[0] + (((t[1] - t[0]) * (int32_t)(ph >> 11 & 0xFFFFu)) >> 16);
}

__attribute__((noinline)) static int32_t beep_sin(uint32_t ph) { return beep_sin_at(ph); }

/* The next sample of the tone. One generator for both places it plays, so they come out sample for sample the same:
 * isr false, beep_fill on the DAC alone; isr true, fm_mix over a station from the FM interrupt, where no second tone
 * plays (its code is left out) and the table is read in place, not by a call into the flash. */
static inline __attribute__((always_inline)) int16_t beep_sample(bool isr)
{
#define BEEP_SIN_OF(ph) (isr ? beep_sin_at(ph) : beep_sin(ph))
	int32_t v;

	/* up while the note has more samples left than the edge is high, else down: a note ends at 0 on its last sample */
	if (!s_bquiet && (s_bleft > s_bedge || s_bjoin)) {
		if (s_bedge < BEEP_EDGE)
			s_bedge++;
	} else if (s_bedge)
		s_bedge--;
	if (!s_bedge && s_bquiet)
		return 0;
	if (!isr) {
		if (!s_bedge)
			s_bmix = s_bduo ? BEEP_EDGE : 0;     /* silent: the second tone in or out at once */
		else if (s_bduo ? s_bmix < BEEP_EDGE : s_bmix != 0)
			s_bmix = (uint8_t)(s_bduo ? s_bmix + 1u : s_bmix - 1u);
	}
	v = BEEP_SIN_OF(s_bph);
	if (!isr && s_bmix == BEEP_EDGE)
		v = (v + beep_sin(s_bph2)) >> 1;     /* the pair, half each: no divide on every sample of a DTMF */
	else if (!isr && s_bmix)
		v += (beep_sin(s_bph2) - v) * s_bmix / (int32_t)(2u * BEEP_EDGE);
	if (s_bedge < BEEP_EDGE)                 /* (1 - cos(pi * edge / BEEP_EDGE)) / 2, the cosine from the same table */
		v = v * (12000 - BEEP_SIN_OF(0x40000000u + s_bedge * (0x80000000u / BEEP_EDGE))) / 24000;
	s_bph += s_bstep;
	if (!isr)
		s_bph2 += s_bstep2;
	return (int16_t)v;
#undef BEEP_SIN_OF
}

static uint32_t beep_step(uint16_t hz)
{
	return (uint32_t)hz * 89478u + (uint32_t)hz * 485u / 1000u;   /* hz * 2^32 / 48000 */
}

/* The next note's pitch and length; the phase and the edge go on from the last one */
static void beep_note(uint16_t hz, uint16_t hz2, uint16_t ms)
{
	s_bquiet = !hz;                      /* hz 0: silence, the amp kept on (a rest, between the codes of a PTT-ID) */
	if (hz) {
		s_bstep = beep_step(hz);
		if (hz2)                         /* one pitch: a pair's second still turns while its share fades out */
			s_bstep2 = beep_step(hz2);
		s_bduo = hz2 != 0;
		if (!s_bedge)                    /* from silence: the second tone in or out at once, not over the edge */
			s_bmix = s_bduo ? BEEP_EDGE : 0;
	}
	s_bleft = (uint32_t)ms * (DAC_RATE / 1000u);
	s_bjoin = s_bseq && s_bseq_i + 1u < s_bseq_n && s_bseq[s_bseq_i + 1u].hz;
}

static void beep_fill(void)
{
	int16_t b[32];

	while ((DAC_SWN & 0xFFFFu) >= 32u) {
		for (unsigned i = 0; i < 32u; i++) {
			if (!s_bleft && s_bseq) {    /* the list's next note, or its end */
				if (++s_bseq_i < s_bseq_n)
					beep_note(s_bseq[s_bseq_i].hz, 0, s_bseq[s_bseq_i].ms);
				else
					s_bseq = 0;
			}
			if (s_bleft) {
				b[i] = beep_sample(false);
				s_bleft--;
			} else {
				b[i] = 0;
				s_bedge = 0;
				if (s_bhold > 1u)
					s_bhold--;
			}
		}
		dac_put(b, 32);
		s_bstall = 0;
	}
}

/* Feed the ring, and the amp off when the tone and its tail of silence are in: the tone has been played */
static void beep_feed(void)
{
	beep_fill();
	if (s_bhold == 1u && !s_bleft) {
		s_bhold = 0;
		IO_Amp(AUDIO_BEEP, false);
	}
}

bool FMRX_BeepPrepare(void)
{
	if (s_open)
		return s_beep;                   /* open already, for beeps or for the FM radio */
	if (!FMRX_Open(0, FMRX_DAC))
		return false;
	s_beep = true;
	s_bleft = 0;
	s_bedge = 0;
	s_bhold = 0;
	IO_Amp(AUDIO_FM, false);             /* the amp only while a beep plays */
	beep_fill();
	return true;
}

/* Not under Bluetooth: closing it turned the interrupts off and the clock back, and opening it again at 160 MHz, JieLi's
 * trim never finished (above): the radio restarted after it slept (Sean, 2026-11-30). */
void FMRX_BeepOff(void)
{
	if (s_open && s_beep && !bt_on())
		FMRX_Close();
}

/* An app's sound at 8 kHz (fmrx.h), six times over into the 48 kHz DAC, a straight line between two samples */
#define PCM_LEN 512u                         /* a power of two; 64 ms (the system is short of RAM: the app keeps more) */
static int16_t           s_pcm[PCM_LEN];
static volatile uint32_t s_pin, s_pout;
static volatile bool     s_pcm_on;
static int16_t           s_pprev;

/* From the LCD's driver after each block it sends (app.c lcd_after; main loop only, as FMRX_BeepTick): the tone and
 * the silence behind it go on into the ring while a screen is drawn, and the amp goes off there when they are in.
 * Nothing while the amp's hold is over. */
void FMRX_Pump(void)
{
	if (s_bhold && s_open && s_beep && !s_pcm_on)
		beep_feed();
}

/* seq: the notes it begins (count of them), else 0: a single tone ends the notes that played */
static bool beep_start(uint16_t hz, uint16_t hz2, uint16_t ms, const struct BeepNote *seq, uint8_t count)
{
	if (s_pcm_on)
		return true;                     /* an app's sound plays: no key beeps over it */
	if (s_open && !s_beep)
		return false;                    /* the FM radio has the DAC */
	if (!FMRX_BeepPrepare())
		return false;
	s_bseq = seq;
	s_bseq_i = 0;
	s_bseq_n = count;
	beep_note(hz, hz2, ms);
	s_bhold = BEEP_TAIL;
	s_bstall = 0;
	out_drive(true);                     /* let go of for Listen: the beep takes it (FMRX_OutFree lets go again) */
	IO_Amp(AUDIO_BEEP, true);
	beep_fill();
	return true;
}

/* Beeps over broadcast FM (2026-12-23). Until then a beep with the FM radio on was silent: beep_start gave the DAC
 * up to the station, and the BK4819 that radio.c then asks is parked. Now the FM interrupt mixes it into the station
 * (fm_sample_output_handler, fm_mix), from the same beep_sample as beep_fill and with the same edges, so a key beep
 * and a warning sound the same over a station as without one. Only FMRX_Beep's sounds play there: key beeps and the
 * warnings (battery, save failed, TIMER end, text received, errors, TX refused). END BEEP (FMRX_BeepSeq) and the sent
 * tones heard locally (FMRX_Tone2: roger, DTMF, PTT-ID) are still refused, as their sources need the BK4819; END BEEP
 * is taken as played, so RADIO_BeepSeq does not play its first note as a beep instead.
 * - The station ducks under the beep: 12 dB down over 5 ms as a note starts (the beep's own 2 ms edge inside it),
 *   held 100 ms after its last sample, so key repeats while tuning keep it down and it does not pump, then up over
 *   146 ms. With no beep and the station back up, the interrupt does not call fm_mix: one branch a sample, and the
 *   station's samples as they were before it. fm_mix is in the FM RAM code, with the generator inline in it.
 * - The beep follows the listening level: its peak is 12000 x (FM gain + 6 dB), within -18 dB and 0 dB, taken at
 *   the note's start. A warning never goes below -6 dB, so a low battery is heard at any volume. At volume 15 the
 *   ducked station (at most 46080 / 4) and the beep peak stay under the clamp; during the 5 ms down the clamp still
 *   guards, as before.
 * - A beep over one still sounding goes on from the level heard (fm_level_on): no step where a key beep and a
 *   warning meet.
 * - fm_beep, in the main loop, writes the note with interrupts held (IRQ_Save, about 2 us); the interrupt is the only
 *   one that plays it, and with the FM radio on the main loop's beep code (beep_fill, FMRX_Pump) does nothing, as
 *   s_beep is false. A stop (beep_soft_end, FMRX_BeepCancel) is held too, and fades out over the edge. FMRX_BeepTick
 *   only watches that the interrupt takes samples (fm_watch). FMRX_Close clears it. */
#define DUCK_UNITY   65536u              /* the station's gain, Q16 */
#define DUCK_DEPTH   (DUCK_UNITY - 16462u)   /* taken off it under a beep: down to -12 dB */
#define DUCK_ATTACK  204u                /* a sample, down: 5 ms */
#define DUCK_RELEASE 7u                  /* a sample, back up: 146 ms */
#define DUCK_HOLD    ((uint16_t)(100u * (DAC_RATE / 1000u)))   /* samples held down after a beep's last */
#define FM_LVL_MAX   32768u              /* the beep's level, Q15: 0 dB */
#define FM_LVL_KEY   4125u               /* -18 dB, the lowest for a key beep */
#define FM_LVL_WARN  16423u              /* -6 dB, the lowest for a warning */
#define FM_BARRIER() __asm__ volatile("" ::: "memory")   /* IRQ_Save has no memory clobber: no store moved out */
static bool     s_fmix;                  /* the FM interrupt mixes: a beep, its hold, or the station coming back up */
static uint32_t s_duck;                  /* taken off the station's gain, Q16: 0 unity, DUCK_DEPTH ducked */
static uint16_t s_dhold;                 /* samples still held down after the beep's last */
static uint16_t s_blvl;                  /* the beep's level, Q15 */
static uint16_t s_bwas, s_bwait;         /* fm_watch: s_bleft + s_dhold when it last looked, ms of passes since they
                                          * last moved. Not s_bstall: shared, the globals merge so that FMRX_PcmPump
                                          * (FM RAM code) grew 6 bytes */

/* From the FM interrupt for each sample at 48 kHz, after its volume and before its clamp */
__attribute__((section(".ramfunc.fm"), noinline)) static int32_t fm_mix(int32_t y)
{
	int32_t v = 0;

	if (s_bleft) {
		v = beep_sample(true) * (int32_t)s_blvl >> 15;
		s_bleft--;
	} else {
		s_bedge = 0;                     /* as beep_fill: the next note starts on its edge */
		if (s_dhold)
			s_dhold--;
	}
	if (s_bleft || s_dhold)
		s_duck = s_duck + DUCK_ATTACK < DUCK_DEPTH ? s_duck + DUCK_ATTACK : DUCK_DEPTH;
	else if (s_duck > DUCK_RELEASE)
		s_duck -= DUCK_RELEASE;
	else {
		s_duck = 0;
		s_fmix = false;                  /* up again: the station alone from the next sample */
	}
	return (y * (int32_t)((DUCK_UNITY - s_duck) >> 1) >> 15) + v;   /* |y| <= 46080: the product fits */
}

/* Also the notes of a list: one left playing when the DAC closed went on at its next opening (review of 2026-12-23) */
static void fm_mix_clear(void)
{
	s_fmix = false;
	s_bleft = s_dhold = s_duck = 0;
	s_bedge = 0;
	s_bseq = 0;
}

/* The FM radio plays a station: its interrupt has the DAC, and fm_mix the beeps */
static bool fm_station(void)
{
	return s_open && !s_beep && (s_mode & (FMRX_DAC | FMRX_RX)) == (FMRX_DAC | FMRX_RX);
}

/* The edge's share of the level, 0 to 24000 (beep_sample's raised cosine) */
static uint32_t fm_edge_gain(uint32_t edge)
{
	return edge >= BEEP_EDGE ? 24000u : (uint32_t)(12000 - beep_sin(0x40000000u + edge * (0x80000000u / BEEP_EDGE)));
}

/* A beep started over one still sounding goes on from the level heard now, s_blvl x its edge's share: a key beep
 * (-18 dB at a low volume) and a warning (-6 dB at least) met with a 12 dB step in one sample, up to 4500 (review of
 * 2026-12-23). Louder: the new level from the edge that sounds the same, then up over the rest of the edge as at any
 * start. Not louder at full level: the old level, at which the new note plays. Main loop, interrupts held: the
 * interrupt moves the edge; 7 steps of a binary search, about 2 us. */
static uint32_t fm_level_on(uint32_t lvl)
{
	uint32_t now, lo = 0, hi;

	if (!s_bleft || !s_bedge)
		return lvl;                      /* from silence: the new level from the start of its edge */
	now = s_blvl * fm_edge_gain(s_bedge);
	if (now > lvl * 24000u)
		return s_blvl;
	for (hi = BEEP_EDGE; lo < hi;) {     /* the highest edge at which the new level is not louder than now */
		uint32_t mid = (lo + hi + 1u) / 2u;
		if (lvl * fm_edge_gain(mid) <= now)
			lo = mid;
		else
			hi = mid - 1u;
	}
	s_bedge = (uint8_t)lo;
	return lvl;
}

/* A beep over the FM radio's station: its note and level for fm_mix */
static bool fm_beep(uint16_t hz, uint16_t ms)
{
	uint32_t lvl = (uint32_t)s_vol * s_vol * 410u;   /* 2 x vol^2 / 160 in Q15: the FM gain + 6 dB */
	uint32_t low = hz == RADIO_KEY_BEEP_HZ && ms == RADIO_KEY_BEEP_MS ? FM_LVL_KEY : FM_LVL_WARN;
	uint32_t was;

	lvl = lvl < low ? low : lvl > FM_LVL_MAX ? FM_LVL_MAX : lvl;
	was = IRQ_Save();
	FM_BARRIER();
	s_bseq = 0;
	lvl = fm_level_on(lvl);              /* before the note: it reads the one still playing */
	beep_note(hz, 0, ms);                /* the phase and the edge go on from a beep still playing */
	s_blvl = (uint16_t)lvl;
	s_dhold = DUCK_HOLD;
	s_fmix = true;
	FM_BARRIER();
	IRQ_Restore(was);
	return true;
}

/* with the FM radio on (its interrupt plays): over its station; else on the DAC, if it can open */
bool FMRX_Beep(uint16_t hz, uint16_t ms)
{
	if (fm_station())
		return fm_beep(hz, ms);
	return beep_start(hz, 0, ms, 0, 0);
}

/* The sound out over its edge from where the ring is now, the notes after it left out. A note that went on into the
 * next one (s_bjoin) holds its level to its last sample, so it gets its edge's length again to fade out in: cut to
 * fewer samples than that it ended near full level, a step of up to 9480 (END BEEP stopped in a note's last 2 ms,
 * review of 2026-12-23). Over FM (fm_mix) the interrupt plays these: held, as fm_beep. */
static void beep_soft_end(void)
{
	uint32_t was = IRQ_Save();

	FM_BARRIER();
	if (s_bjoin || s_bleft > s_bedge)
		s_bleft = s_bedge;               /* then the hold counts down as silence goes in behind what is in the ring */
	s_bseq = 0;
	s_bjoin = false;
	FM_BARRIER();
	IRQ_Restore(was);
}

bool FMRX_BeepSeq(const struct BeepNote *n, uint8_t count)
{
	if (!count) {
		if (n && n == s_bseq)
			beep_soft_end();
		return true;
	}
	if (fm_station())
		return true;                     /* refused over a station, and not as one beep either (RADIO_BeepSeq) */
	return beep_start(n->hz, 0, n->ms, n, count);
}

/* A tone sent while transmitting, heard locally: one or two pitches (both 0: silence with the amp kept on, between
 * the codes of a PTT-ID). ms 0 ends it softly: the tone fades out over its edge, and the amp stays on while the DAC's
 * ring plays out. */
bool FMRX_Tone2(uint16_t hz1, uint16_t hz2, uint16_t ms)
{
	if (!ms) {
		beep_soft_end();
		return true;
	}
	return beep_start(hz1, hz2, ms, 0, 0);
}

/* Over a station a cut at full level clicked (an RF session started with the FM radio on): out over its edge there,
 * the duck left to come back up as after any beep */
void FMRX_BeepCancel(void)
{
	if (fm_station()) {
		beep_soft_end();
		return;
	}
	s_bseq = 0;
	s_bleft = 0;
	s_bedge = 0;
	s_bhold = 0;
	IO_Amp(AUDIO_BEEP, false);
}

/* Over a station: the interrupt that plays the beep took no sample for BEEP_STALL_MS (stopped as too fast, or
 * stalled), the beep is ended, so FMRX_Beeping does not hold VOX off until the FM radio closes. As the DAC's guard,
 * with the samples left watched instead of blocks put in. */
static void fm_watch(uint16_t dt_ms)
{
	uint16_t left = (uint16_t)(s_bleft + s_dhold);

	if (!left || left != s_bwas) {
		s_bwas = left;
		s_bwait = 0;
	} else if ((s_bwait = (uint16_t)(s_bwait + dt_ms)) >= BEEP_STALL_MS) {
		uint32_t was = IRQ_Save();

		FM_BARRIER();
		fm_mix_clear();
		FM_BARRIER();
		IRQ_Restore(was);
	}
}

void FMRX_BeepTick(uint16_t dt_ms)
{
	if (s_fmix && fm_station())
		fm_watch(dt_ms);
	if (!s_beep || !s_open)
		return;
	if (s_pcm_on) {
		FMRX_PcmPump();
		if (s_bhold) {                   /* an app's sound took the DAC over: it has its own say on the amp */
			s_bhold = 0;
			IO_Amp(AUDIO_BEEP, false);
		}
		return;
	}
	if (s_bhold)
		s_bstall = (uint16_t)(s_bstall + dt_ms);     /* beep_fill sets it back with every block it puts in */
	beep_feed();
	if (s_bhold && s_bstall >= BEEP_STALL_MS)
		FMRX_BeepCancel();               /* the DAC takes nothing: not the amp, VOX and SCOPE VIEW held for good */
}

bool FMRX_OutFree(bool on)
{
	/* closed under Bluetooth (after the FM radio) it is not opened from here: JieLi's trim, at the fast clock (FMRX_BeepOff) */
	if (on && (s_pcm_on || (s_open ? !s_beep : bt_on() || !FMRX_BeepPrepare())))
		on = false;
	out_drive(!on || s_bhold);
	return on;
}

bool FMRX_Beeping(void) { return s_beep ? s_bhold != 0 : s_fmix && (s_bleft || s_dhold); }   /* FM: the beep, its hold */


/* The main loop (FMRX_BeepTick) and the wire's interrupt both pump. The interrupt must not come between the ring's test
 * and s_pout++, or between dac_put's reading of the DAC's pointer and its commit, so one that finds the main loop inside
 * leaves it to it. In .ram2 (.bss is full): FMRX_PcmStart clears it. */
static volatile bool s_pumping __attribute__((section(".ram2.pcm")));

__attribute__((section(".ramfunc.fm"))) void FMRX_PcmPump(void)
{
	int16_t b[48];

	if (!s_pcm_on || !s_open || !s_beep || s_pumping)
		return;
	s_pumping = true;
	while ((DAC_SWN & 0xFFFFu) >= 48u) {
		for (unsigned k = 0; k < 8u; k++) {          /* 8 samples in, 48 out */
			int32_t a = s_pprev, z = s_pin != s_pout ? s_pcm[s_pout++ & (PCM_LEN - 1u)] : 0;
			for (unsigned j = 0; j < 6u; j++)
				b[k * 6u + j] = (int16_t)(a + (z - a) * (int32_t)(j + 1u) / 6);
			s_pprev = (int16_t)z;
		}
		dac_put(b, 48);
	}
	s_pumping = false;
}

bool FMRX_PcmStart(void)
{
	if (s_open && !s_beep)
		return false;                        /* the FM radio has the DAC */
	if (!FMRX_BeepPrepare())
		return false;
	s_pin = s_pout = 0;
	s_pprev = 0;
	s_bseq = 0;
	s_bleft = 0;
	s_bedge = 0;                         /* the next beep after it starts on its edge */
	s_pumping = false;
	s_pcm_on = true;
	out_drive(true);
	gWireAfter = FMRX_PcmPump;           /* fed from the wire's interrupt too, while that runs */
	IO_Amp(AUDIO_PCM, true);
	FMRX_PcmPump();
	return true;
}

uint32_t FMRX_PcmPut(const int16_t *x, uint32_t n)
{
	uint32_t k = 0;

	if (!s_pcm_on)
		return 0;
	AUDIO_Pcm8k(x, n);                   /* the voice to the phone too, while AUDIO LINK is on (app/audiolink.h) */
	while (k < n && s_pin - s_pout < PCM_LEN) {
		s_pcm[s_pin & (PCM_LEN - 1u)] = x[k++];
		s_pin++;
	}
	return k;
}

uint32_t FMRX_PcmQueued(void) { return s_pin - s_pout; }

void FMRX_PcmStop(void)
{
	if (!s_pcm_on)
		return;
	s_pcm_on = false;
	gWireAfter = 0;
	s_pin = s_pout = 0;
	IO_Amp(AUDIO_PCM, false);
}

/* DAC test: a 1 kHz tone, 48 samples a cycle, at the volume set, written as the DAC takes it */
void FMRX_ToneFill(void)
{
	static const int16_t SINE[12] = { 0, 8192, 14189, 16384, 14189, 8192, 0, -8192, -14189, -16384, -14189, -8192 };
	static uint8_t ph, sub;
	int16_t b[48];
	int32_t vol = (int32_t)s_vol * (int32_t)s_vol;

	if (!s_open || (s_mode & FMRX_RX) || !(s_mode & FMRX_DAC))
		return;
	for (int k = 0; k < 12; k++) {       /* up to 576 samples (12 ms) a call */
		if ((DAC_SWN & 0xFFFFu) < 48u)
			break;
		for (int i = 0; i < 48; i++) {
			b[i] = (int16_t)(SINE[ph] * vol / 225);
			if (++sub == 4u) {           /* 12 steps of 4 samples: 48 a cycle, 1 kHz at 48 kHz */
				sub = 0;
				ph = (uint8_t)(ph + 1u == 12u ? 0u : ph + 1u);
			}
		}
		dac_put(b, 48);
	}
}

bool FMRX_Tune(uint32_t khz)
{
	if (!s_open || !(s_mode & FMRX_RX) || khz < FMRX_MIN_KHZ || khz > FMRX_MAX_KHZ)
		return false;
	hush();                              /* while it retunes, and after: the demodulator settles (above) */
	bool found = fm_inside_freq_set(khz) != 0;
	hush();

	RDS_Reset(0);                        /* a new station: decode from scratch */
	return found;
}

bool FMRX_Playing(void) { return fm_station(); }

void FMRX_Listen(void (*f)(const int16_t *x, uint32_t n))
{
	s_lis = 0;                           /* the interrupt leaves the rest alone now */
	__asm__ volatile("" ::: "memory");
	s_lis_n = 0;
	s_lis = f;
}

int FMRX_Rssi(void) { return s_open && (s_mode & FMRX_RX) ? fm_inside_rssi_read() : 0; }
bool FMRX_Stereo(void) { return s_open && (s_mode & FMRX_RX) && fm_inside_st_read() != 0; }
void FMRX_SetVolume(uint8_t v) { s_vol = v > 15 ? 15 : v; }

uint16_t FMRX_AudioPeak(void)
{
	uint16_t p = s_peak_hold;            /* a sample the interrupt adds between the two is left for the next call */

	s_peak_hold = 0;
	return p;
}

void FMRX_Stats(FmrxStats_t *s)
{
	*s = s_st;
	s->heap_peak = gFmHeapPeak;
	s->asserts = gFmAsserts + gFmResets;
	s->adc_calls = gFmAdcCalls;
	s->adc_timeouts = gFmAdcTimeouts;
	if (s_open && (s_mode & FMRX_RX)) {
		uint32_t sum = s_per_sum, n = s_per_n, t;
		s_per_sum = s_per_n = 0;
		s->irq_hz = sum ? (uint32_t)(24000000ull * n / sum) : 0;
		t = test_loop();
		s->main_pct = t ? s_loop_base * 100u / t : 0;
		ls("FMLOG run irqs ");
		ld(s->irqs);
		ls(" hz ");
		ld(s->irq_hz);
		ls(" main% ");
		ld(s->main_pct);
		ls(" out ");
		ld(s->dac_out);
		ls(" drop ");
		ld(s->dac_drop);
		ls(" peak ");
		ld(s->peak);
		lend();
		{
			const RdsInfo_t *r = RDS_Info();
			ls("FMLOG rds pi ");
			lh(r->pi);
			ls(" pilot ");
			ld(r->pilot);
			ls(" sync ");
			ld(r->sync);
			ls(" ok ");
			ld(r->blocks_ok);
			ls(" bad ");
			ld(r->blocks_bad);
			ls(" ps ");
			ls(r->ps);
			lend();
		}
	}
}
