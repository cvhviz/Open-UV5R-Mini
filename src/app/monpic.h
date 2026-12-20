/* Open-UV5R-Mini: the picture on the LCD, for the remote control ("!pic", app/monitor.h; Sean, 2026-11-28). The panel
 * can't be read back, so while someone watches, everything drawn (driver/st7735s.c) is also kept here: 8x8 tiles of
 * four colours each out of 16, 4.6 KB. A fifth colour in one tile becomes the nearest of its four. A tile drawn again
 * just as it was is not sent again (1 KB of checksums). On the radio the tiles, their colors and the checksums
 * (5.6 KB) are in the low RAM at 0x12800 (firmware.ld .lowram), not in .bss. Pure C (tests/monpic_host.py). */
#ifndef APP_MONPIC_H
#define APP_MONPIC_H

#include <stdbool.h>
#include <stdint.h>

extern bool gPicOn;                      /* someone watches */

void PIC_Start(void);                    /* all black; the caller has the screen drawn again */
void PIC_Stop(void);
void PIC_Window(uint8_t x, uint8_t y, uint8_t w, uint8_t h);
void PIC_Push(uint16_t color);           /* the next pixel of the window */
void PIC_Fill(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint16_t color);

void PIC_All(void);                      /* send every tile again */
bool PIC_Dirty(void);
bool PIC_NewColors(void);                /* the palette grew since the last PIC_PaletteLine */
/* "p" and the palette as 4 hex digits (RGB565) each */
void PIC_PaletteLine(char *out);
/* "t" and up to *tiles changed tiles, each " II C" without spaces: tile number (2 hex), one colour (1 hex) when all
 * its pixels are that; else 4 hex (colours of pixel values 3 2 1 0) and 22 base64 characters (16 bytes: rows of two
 * bytes, two bits a pixel, the left pixel in the low bits). Fits max bytes; counts *tiles down; false: none changed.
 * small: a tile of two colours as 2 hex (colours of 1 and 0) and 11 base64 characters (8 rows, one bit a pixel, the
 * left one in the low bit). */
bool PIC_TileLine(char *out, unsigned max, unsigned *tiles, bool small);

#endif
