/* Open-UV5R-Mini, Island edition: the ISLAND screens, the only look of this edition.
 * The layout is after WaveX Mini's (wavexradio.com/uv5rmini): one side on a card, the other in the footer. The code, icons and letters are not from there. Colors are THEME's.
 *
 *   main     y 0-14    lock, warning and lamp signs, the radio's name, the signal or F / Bluetooth, battery
 *            y 15-112  the card: channel and name, the frequency, badges, shift and tones with the power, the signal
 *                      bar as the classic screen's (SCOPE VIEW: its panel), the level in S units and dBm
 *            y 113-127 the footer: the other side, green while it is heard; a note, DTMF, the transmit time-out or a
 *                      scan takes its place while it lasts
 *   list     the menu's pages: a title, five rows, a line of help or the value being changed
 *   battery  a ring, the percentage, the voltage and the state
 *
 * Every screen is made of full-width bands. A band is put together a pixel row at a time from its parts and sent once,
 * so nothing is cleared first and nothing flickers, and it is sent only when something in it changed. */
#ifndef UI_ISLAND_H
#define UI_ISLAND_H

#include <stdbool.h>
#include <stdint.h>
#include "ui/screen_main.h"
#include "ui/screen_menu.h"

enum { UI_STYLE_CLASSIC, UI_STYLE_ISLAND };
#ifndef UI_STYLE_DEFAULT
#define UI_STYLE_DEFAULT UI_STYLE_ISLAND
#endif
#define gUiStyle UI_STYLE_DEFAULT        /* fixed: CLASSIC, the look of the personal build, is for the PC previews and old tests only */

#define ISL_LIST_ROWS 5

/* TEXT (DISPLAY/SOUND, Bandit 1.19): the letters smoothed as they are kept, or with firm edges. On letters 8 pixels high most of an
 * edge is gray, which reads as soft; SHARP leaves a faint pixel out and fills one that is nearly full. Letters only, not the icons.
 * SMOOTH is the first since Bandit 1.23 (the user, 2026-12-28: not the sharper text); 1.19 to 1.22 had SHARP first */
extern uint8_t gTextSharp;               /* 0 SMOOTH */
unsigned ISL_Edge(unsigned cov);         /* what is drawn of a letter's pixel, 0-15, for the coverage that is kept */

void ISL_MainDraw(const UiMain_t *v, bool full);
void ISL_MenuDraw(const UiMenuSys_t *m, bool full);
/* UI_PrintString in the ISLAND letters, on the same 6 x 8 cells: what every other screen and the apps print with */
uint8_t ISL_PrintString(const char *str, uint8_t x, uint8_t y, uint16_t fg, uint16_t bg, uint8_t scale);

/* A badge for the screens that are not made of bands, in the main screen's look: h high from y, the letters in the middle
 * by their own widths. 13 high and more has the main screen's letters, less the bold ones, 7 high. The x after it */
#define ISL_TIGHT 0x80u                  /* with h: 2 pixels beside the letters in place of 3 */
uint8_t ISL_Tag(uint8_t x, uint8_t y, uint8_t h, const char *s, uint16_t fill, uint16_t fg, uint16_t bg);
uint8_t ISL_TagWidth(uint8_t h, const char *s);

/* A key as a button: 11 high from y and a darker row under it, black letters on fill. The x after it */
uint8_t ISL_Key(uint8_t x, uint8_t y, const char *s, uint16_t fill, uint16_t bg);
/* The small letters by their own widths, not in cells: capitals only, 8 rows from y, x to x + w - 1 drawn over */
void ISL_Text(uint8_t x, uint8_t y, uint8_t w, const char *s, uint16_t fg, uint16_t bg, bool right);
unsigned ISL_TextWidth(const char *s);
/* The keys of a page that is read (the key help, ABOUT, SYSTEM INFO) in a frame at the bottom of the screen, apart from
 * what the page says: "UP/DN MORE|EXIT BACK", '|' first for one at the right, and '\n' for another row. Its first row:
 * 112 for one row of keys, 14 less for each more */
uint8_t ISL_KeyBar(const char *keys);
/* One such row without the frame: 12 rows from y, x0 to x1 - 1, on bg. The bottom line of the lists and the other screens */
void ISL_KeyRow(const char *keys, uint8_t y, uint16_t bg, uint8_t x0, uint8_t x1);

/* "MHz" over a large frequency's small digits, which start at x: 11 rows from y, the letters from x to x + 19 */
void ISL_Unit(uint8_t x, uint8_t y, uint16_t bg);

/* A line that scrolls, a pixel at a time in ISL_PrintString's letters: s in the window x, w wide and 8 * scale high (scale
 * 1 or 2). Call it every tick with the time; it draws only when it moved, or with full. One such line at a time. */
void ISL_Roll(const char *s, uint8_t x, uint8_t y, uint8_t w, uint16_t fg, uint16_t bg, uint8_t scale, uint32_t ms, bool full);
/* A name on the main screen is on its way: what takes the CPU a while waits (app.c spec_tick) */
bool ISL_Rolling(void);

/* The badge of every screen and app (ThemeFeature_t's tag): in CLASSIC 9 high from y with the corners cut, in ISLAND 11
 * high from the row over y. The x after it, without a gap */
uint8_t UI_Tag(uint8_t x, uint8_t y, const char *s, uint16_t fill, uint16_t fg, uint16_t bg);
uint8_t UI_TagWidth(const char *s);
/* The bottom line's keys as the system's (ThemeFeature_t's keys): "MENU USE|EXIT BACK" */
void UI_Keys(const char *keys);

/* The top bar of a list again, if what is in it changed (battery, F, a call). */
/* The battery's page: percent (under 0: no reading) as a ring, its voltage, and a word for its state in that color. */
/* The whole screen at power-on: BAND in blue, IT in white, and under it what Bandit is built on, on black whatever the theme says (app.c splash). */
void ISL_LogoDraw(void);
void ISL_BatteryDraw(int percent, unsigned mv, const char *state, uint16_t c, bool full);
void ISL_BarRefresh(void);
void ISL_BarHide(void);                  /* another screen is drawn: no bar to refresh */

#endif
