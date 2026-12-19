/* Open-UV5R-Mini: the FM receiver's readouts for the FM RADIO app (an app module since 1.0.22, src/app/fmradio.c):
 * they use the receiver's own counters and its breadcrumbs of the last start (platform/jl_sdk/fmrx.h), which stay in
 * the system. The live counters and the slow-motion start are for bring-up (DEBUG_ON); the last start's breadcrumbs
 * show in normal use only after a crash. */
#include "app/apps.h"
#if APP_FM_ENABLE
#include "app/fmdiag.h"
#include "driver/system.h"
#include "platform/jl_sdk/fmrx.h"
#include "radio/rds.h"
#include "ui/helper.h"
#include "ui/theme.h"

static uint32_t s_last_irqs, s_last_out;

static char *put_int(char *p, int v) { return APPS_PutInt(p, v); }

static char *put_hex(char *p, uint32_t v, int digits)
{
	for (int i = digits - 1; i >= 0; i--) {
		uint32_t x = (v >> (4 * i)) & 0xFu;
		*p++ = (char)(x < 10u ? '0' + x : 'A' + x - 10u);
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

void FMDIAG_Live(char diag[3][22])
{
	FmrxStats_t st;
	char *p;
	uint32_t irqs, outs;

	if (!(FM_BRINGUP && DEBUG_ON))                       /* the live counters are for bring-up */
		return;

	FMRX_Stats(&st);
	irqs = st.irqs - s_last_irqs;
	outs = st.dac_out - s_last_out;
	s_last_irqs = st.irqs;
	s_last_out = st.dac_out;

	p = diag[0];                     /* "S9 CK0200/01C2 T0/40": ADC time-outs / calls */
	*p++ = 'S';
	*p++ = (char)('0' + st.step % 10u);
	*p++ = ' '; *p++ = 'C'; *p++ = 'K';
	p = put_hex(p, st.sys_div, 4);
	*p++ = '/';
	p = put_hex(p, st.clk_con0, 4);
	*p++ = ' '; *p++ = 'T';
	p = put_int(p, (int)(st.adc_timeouts > 99u ? 99u : st.adc_timeouts));
	*p++ = '/';
	put_int(p, (int)(st.adc_calls > 999u ? 999u : st.adc_calls));

	(void)irqs;
	p = diag[1];                     /* "IRQ/S 1302 FREE 45%": real rate, CPU left for the rest */
	copy(p, "IRQ/S ", 7);
	p = put_int(p + 6, (int)st.irq_hz);
	copy(p, " FREE ", 7);
	p = put_int(p + 6, (int)st.main_pct);
	*p++ = '%';
	*p = 0;

	p = diag[2];                     /* "OUT/S 48000 DR 0 A0" */
	copy(p, "OUT/S ", 7);
	p = put_int(p + 6, (int)outs);
	*p++ = ' '; *p++ = 'D'; *p++ = 'R'; *p++ = ' ';
	p = put_int(p, (int)(st.dac_drop > 99999u ? 99999u : st.dac_drop));
	*p++ = ' '; *p++ = 'A';
	put_int(p, (int)(st.asserts > 99u ? 99u : st.asserts));

	{                                    /* RDS on the first line: "R7B33 P S 453/0" = PI, pilot locked, block sync,
	                                      * good / bad blocks */
		const RdsInfo_t *r = RDS_Info();
		p = diag[0];
		*p++ = 'R';
		p = put_hex(p, r->pi, 4);
		*p++ = ' '; *p++ = r->pilot ? 'P' : '-'; *p++ = ' '; *p++ = r->sync ? 'S' : '-'; *p++ = ' ';
		p = put_int(p, (int)(r->blocks_ok > 99999u ? 99999u : r->blocks_ok));
		*p++ = '/';
		put_int(p, (int)(r->blocks_bad > 9999u ? 9999u : r->blocks_bad));
	}
}

/* the breadcrumbs of the last start, before this one: "LAST 57 G4 M3", "IRQS 0 EXC 0", "PC 01E0ABCD 01E0AB00" */
void FMDIAG_Last(char diag[3][22])
{
	char *p;

	if (gFmCrumb.magic != FMRX_CRUMB_MAGIC) {
		if (FM_BRINGUP && DEBUG_ON)
			copy(diag[0], "NO EARLIER TRY", 22);
		return;
	}
	if (!(FM_BRINGUP && DEBUG_ON) && !gFmCrumb.exc)      /* normal use: shown only after a crash */
		return;
	if (!(FM_BRINGUP && DEBUG_ON)) {                     /* personal build: in words; the address for a bug report */
		copy(diag[0], "FM CRASHED LAST TIME", 22);
		copy(diag[1], "AT START STEP ", 22);
		*put_int(diag[1] + 14, (int)gFmCrumb.step) = 0;
		copy(diag[2], "ADDRESS ", 22);
		put_hex(diag[2] + 8, gFmCrumb.exc_pc, 8);
		return;
	}
	p = diag[0];
	copy(p, gFmCrumb.step ? "LAST " : "LAST OK ", 9);
	while (*p)
		p++;
	p = put_int(p, (int)gFmCrumb.step);
	*p++ = ' '; *p++ = 'G';
	p = put_int(p, (int)gFmCrumb.glue);
	*p++ = ' '; *p++ = 'M';
	put_int(p, (int)gFmCrumb.mode);

	p = diag[1];
	copy(p, "IRQS ", 6);
	p = put_int(p + 5, (int)(gFmCrumb.irqs > 999999u ? 999999u : gFmCrumb.irqs));
	*p++ = ' '; *p++ = 'E'; *p++ = 'X'; *p++ = 'C'; *p++ = ' ';
	put_int(p, (int)gFmCrumb.exc);

	p = diag[2];
	*p++ = 'P'; *p++ = 'C'; *p++ = ' ';
	p = put_hex(p, gFmCrumb.exc_pc, 8);
	*p++ = ' ';
	put_hex(p, gFmCrumb.exc_rets, 8);
}

/* slow-motion start: "STEP 71 G1043" on the bottom line, then a short wait (fmrx.h gFmTrace) */
static void trace(uint32_t step, uint32_t glue)
{
	char b[22], *p = b;
	const char *q = "STEP ";

	while (*q)
		*p++ = *q++;
	p = put_int(p, (int)step);
	*p++ = ' '; *p++ = 'G';
	put_int(p, (int)glue);
	UI_PrintPadded(b, 2, 116, COLOR_WARN, COLOR_BG, 21);
	SYSTEM_DelayMs(400);
}

/* heartbeat, no wait: "A26 T0 D1968 R0ABCDE" = ADC calls, ADC time-outs, delay calls, and the low 6 hex digits of
 * where the last delay call came from (fmrx.h gFmBeat) */
static void beat(void)
{
	char b[24], *p = b;

	*p++ = 'A';
	p = put_int(p, (int)(gFmAdcCalls > 999u ? 999u : gFmAdcCalls));
	*p++ = ' '; *p++ = 'T';
	p = put_int(p, (int)(gFmAdcTimeouts > 99u ? 99u : gFmAdcTimeouts));
	*p++ = ' '; *p++ = 'D';
	p = put_int(p, (int)(gFmDelays > 99999u ? 99999u : gFmDelays));
	*p++ = ' '; *p++ = 'R';
	put_hex(p, gFmDelayFrom, 6);
	UI_PrintPadded(b, 2, 116, COLOR_WARN, COLOR_BG, 21);

	p = b;                               /* "ISR 64 CK0200/01C2": FM interrupts so far, clock registers */
	*p++ = 'I'; *p++ = 'S'; *p++ = 'R'; *p++ = ' ';
	p = put_int(p, (int)(gFmCrumb.irqs > 999999u ? 999999u : gFmCrumb.irqs));
	*p++ = ' ';                          /* "120M 00F4C000": CPU MHz, CLK_CON1 as the bootloader left it */
	p = put_int(p, (int)FMRX_SysMHz());
	*p++ = 'M'; *p++ = ' ';
	put_hex(p, gFmClkCon1Was, 8);
	UI_PrintPadded(b, 2, 106, COLOR_WARN, COLOR_BG, 21);
}

/* an exception during the start: "EXC 1 PC 01E0ABCD" and "RETS 01E0ABCD" above the heartbeat (fmrx.h gFmExc) */
static void exc_show(uint32_t vec, uint32_t pc, uint32_t rets)
{
	char b[24], *p = b;

	copy(p, "EXC ", 5);
	p += 4;
	p = put_int(p, (int)vec);
	copy(p, " PC ", 5);
	put_hex(p + 4, pc, 8);
	UI_PrintPadded(b, 2, 96, COLOR_WARN, COLOR_BG, 21);
	copy(b, "RETS ", 6);
	put_hex(b + 5, rets, 8);
	UI_PrintPadded(b, 2, 106, COLOR_WARN, COLOR_BG, 21);
}

/* the main code stalled during the start: "MAIN 01E0DE7A" and "ISR 1729 D1951", drawn from the FM interrupt (the
 * main code is not drawing then) */
static void stall_show(uint32_t main_pc, uint32_t irqs, uint32_t delays)
{
	char b[24], *p = b;

	copy(p, "MAIN ", 6);
	put_hex(p + 5, main_pc, 8);
	UI_PrintPadded(b, 2, 96, COLOR_WARN, COLOR_BG, 21);
	copy(b, "ISR ", 5);
	p = put_int(b + 4, (int)(irqs > 999999u ? 999999u : irqs));
	*p++ = ' '; *p++ = 'D';
	put_int(p, (int)(delays > 99999u ? 99999u : delays));
	UI_PrintPadded(b, 2, 106, COLOR_WARN, COLOR_BG, 21);
	p = b;                               /* clock registers: CLK_CON1, CLK_CON2 */
	copy(p, "C1 ", 4);
	p = put_hex(p + 3, *(volatile uint32_t *)0x001E0010u, 8);
	copy(p, " C2 ", 5);
	put_hex(p + 4, *(volatile uint32_t *)0x001E0014u, 5);
	UI_PrintPadded(b, 2, 66, COLOR_WARN, COLOR_BG, 21);
	p = b;                               /* PLL_CON, PLL_CON1 */
	copy(p, "PL ", 4);
	p = put_hex(p + 3, *(volatile uint32_t *)0x001E0040u, 8);
	*p++ = ' ';
	put_hex(p, *(volatile uint32_t *)0x001E0044u, 8);
	UI_PrintPadded(b, 2, 76, COLOR_WARN, COLOR_BG, 21);
	p = b;                               /* loop ticks at the boot clock / at the FM clock, and CLK_CON1 at boot */
	*p++ = 'L';
	p = put_int(p, (int)gFmLoop48);
	*p++ = '/';
	p = put_int(p, (int)gFmLoopFast);
	*p++ = ' ';
	put_hex(p, gFmClkCon1Was, 8);
	UI_PrintPadded(b, 2, 86, COLOR_WARN, COLOR_BG, 21);
	p = b;                               /* "P853 G700 H40": us between interrupts, demodulator gap, our handler */
	*p++ = 'P';
	p = put_int(p, (int)(gFmP_us > 99999u ? 99999u : gFmP_us));
	*p++ = ' '; *p++ = 'G';
	p = put_int(p, (int)(gFmG_us > 99999u ? 99999u : gFmG_us));
	*p++ = ' '; *p++ = 'H';
	put_int(p, (int)(gFmH_us > 99999u ? 99999u : gFmH_us));
	UI_PrintPadded(b, 2, 116, COLOR_WARN, COLOR_BG, 21);
}

/* FMRX_Open with the start's readouts on: the step trace and heartbeat (debugging only), an exception or a stall */
bool FMDIAG_Open(uint32_t khz, uint32_t mode)
{
	bool ok;

	gFmTrace = FM_BRINGUP && DEBUG_ON ? trace : 0;
	gFmBeat = FM_BRINGUP && DEBUG_ON ? beat : 0;
	gFmExc = exc_show;
	gFmStall = stall_show;
	trace(1, 0);
	ok = FMRX_Open(khz, mode);
	gFmTrace = 0;
	gFmBeat = 0;
	gFmExc = 0;
	gFmStall = 0;
	return ok;
}
#endif
