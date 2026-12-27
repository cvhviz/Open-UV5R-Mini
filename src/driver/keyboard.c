/* Open-UV5R-Mini: keypad scan, same algorithm as the stock KEYBOARD_Poll (sub_01E46C8C).
 *
 * Rows PA6..PA9 are driven low one at a time; columns PC2..PC5 have pull-ups. Step 0 drives no row,
 * which finds the four keys wired straight to GND.
 */
#include "driver/keyboard.h"
#include "board.h"
#include "driver/gpio.h"
#include "driver/system.h"

#define ROW_MASK 0x3C0u /* PA6..PA9 */
#define COL_MASK 0x03Cu /* PC2..PC5 */
/* Wait after switching a row before reading the columns. Stock waits SYSTEM_BusDelay(5) (sub_01E3E042) per step;
 * 1 us was too short on a radio (only the top row, wired to GND, worked). */
#define KEY_SETTLE_US 20u
/* In real time outside the core: SYSTEM_DelayUs's loop runs about 4x short at 160 MHz (BLUETOOTH ON, FM RADIO), which
 * left about 7 us. The core has no SYSTEM_WaitUs and stays at the boot clock, so it keeps the loop. */
#ifdef CORE_BUILD
#define settle() SYSTEM_DelayUs(KEY_SETTLE_US)
#else
#define settle() SYSTEM_WaitUs(KEY_SETTLE_US)
#endif

static const uint16_t ROW_SET[5]   = { 0x3C0, 0x380, 0x340, 0x2C0, 0x1C0 };
static const uint16_t ROW_CLEAR[5] = { 0x000, 0x040, 0x080, 0x100, 0x200 };

static const uint8_t KEY_TABLE[5][4] = { /* [step][column PC2..PC5] */
	{  0,  3,  4,  2 },
	{  8,  7,  6,  5 },
	{ 20, 19, 18, 17 },
	{ 16, 15, 14, 13 },
	{ 12, 11, 10,  9 },
};

void KEYBOARD_Init(void)
{
	GPIO_ConfigOutput(PIN_KEY_ROW0, false);
	GPIO_ConfigOutput(PIN_KEY_ROW1, false);
	GPIO_ConfigOutput(PIN_KEY_ROW2, false);
	GPIO_ConfigOutput(PIN_KEY_ROW3, false);
	GPIO_ConfigInput(PIN_KEY_COL0, true);
	GPIO_ConfigInput(PIN_KEY_COL1, true);
	GPIO_ConfigInput(PIN_KEY_COL2, true);
	GPIO_ConfigInput(PIN_KEY_COL3, true);
	GPIO_ConfigInput(PIN_PTT, true);
	GPIO_ConfigInput(PIN_PTT2, true);
}

static int column_low(uint32_t cols)
{
	switch (cols & COL_MASK) {
	case 0x38: return 0; /* PC2 low */
	case 0x34: return 1; /* PC3 low */
	case 0x2C: return 2; /* PC4 low */
	case 0x1C: return 3; /* PC5 low */
	default:   return -1;
	}
}

KEY_Code_t KEYBOARD_Poll(void)
{
	KEY_Code_t key = KEY_INVALID;

	GPIOA->OUT &= ~ROW_MASK; /* all rows low: is anything pressed at all? */
	settle();
	if ((GPIOC->IN & COL_MASK) == COL_MASK)
		goto done;

	for (unsigned step = 0; step < 5; step++) {
		GPIOA->OUT |= ROW_SET[step];
		GPIOA->OUT &= ~ROW_CLEAR[step];
		settle();
		int col = column_low(GPIOC->IN);
		if (col >= 0) {
			key = (KEY_Code_t)KEY_TABLE[step][col];
			break;
		}
	}
done:
	GPIOA->OUT |= ROW_MASK;
	return key;
}

/* For the key test: the column bits (PC2..PC5 as 0..3, 1 = high) with scan step n's row low (n 0 = no row). */
uint8_t KEYBOARD_RawColumns(unsigned step)
{
	uint8_t c;

	GPIOA->OUT |= ROW_SET[step % 5];
	GPIOA->OUT &= ~ROW_CLEAR[step % 5];
	settle();
	c = (uint8_t)((GPIOC->IN & COL_MASK) >> 2);
	GPIOA->OUT |= ROW_MASK;
	return c;
}

#ifdef SWAP_PTT
/* The system: hardware V1.0 has the two buttons on each other's pins (issue 62). app.c says which way round they are. */
static bool s_ptt_swapped = SWAP_PTT;

void KEYBOARD_SwapPtt(bool swapped) { s_ptt_swapped = swapped; }
bool KEYBOARD_IsPttPressed(void)  { return !GPIO_CheckBit(s_ptt_swapped ? PIN_PTT2 : PIN_PTT); }
bool KEYBOARD_IsPtt2Pressed(void) { return !GPIO_CheckBit(s_ptt_swapped ? PIN_PTT : PIN_PTT2); }
#else
/* The core is built without the switches (features.mk), and its copy never swaps: the update mode stays on PA4. */
bool KEYBOARD_IsPttPressed(void)  { return !GPIO_CheckBit(PIN_PTT); }
bool KEYBOARD_IsPtt2Pressed(void) { return !GPIO_CheckBit(PIN_PTT2); }
#endif
