/* Open-UV5R-Mini: ST7735S 128x128 RGB565 LCD. */
#ifndef DRIVER_ST7735S_H
#define DRIVER_ST7735S_H

#include <stdbool.h>
#include <stdint.h>

#define LCD_WIDTH  128
#define LCD_HEIGHT 128

#define RGB565(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))

void ST7735S_Init(void);
void ST7735S_SetBacklight(bool on);
/* While on, ST7735S_Init leaves the backlight off (power-on starts the LCD up to three times: one light, with the
 * picture, instead of 2-3 flashes; Sean, 2026-11-27). */
void ST7735S_KeepDark(bool on);
void ST7735S_Wake(bool shown);      /* awake again without the wait: false, then 120 ms later true */
void ST7735S_Sleep(bool on);       /* panel off and asleep / awake again (blocks 120 ms) */
/* Whether the panel shows its picture (DISPON), and switching that alone, at once: its memory and drawing go on. The
 * backlight's driver hides the picture while the light is off (driver/backlight.c, Bandit 1.24). The system's only */
bool ST7735S_Shown(void);
void ST7735S_Show(bool on);
/* The last box filled, but for single pixels (a badge's corners): ISLAND centers a badge's text in it (ui/island_text.c) */
typedef struct { uint8_t x, y, w, h; } LcdBox_t;
extern LcdBox_t gLcdBox;
void ST7735S_FillRect(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint16_t color);
void ST7735S_SetWindow(uint8_t x, uint8_t y, uint8_t w, uint8_t h);
void ST7735S_PushPixel(uint16_t color);
void ST7735S_PushRow(const uint16_t *c, unsigned n);   /* n of them, for a row that is ready (not in the core) */
void ST7735S_End(void);            /* after the pixels of a window: send what is left, CS high */
bool ST7735S_HardwareSpi(void);    /* SPI1 with DMA is in use (else bit-banged) */
#if !CORE_BUILD
/* The system's, not in the core: called after each block sent to the panel (512 bytes at most, a third of a
 * millisecond), from whatever draws, so never in an interrupt. The key beep's feed while a screen is drawn
 * (fmrx.c); 0 = nothing. */
extern void (*gLcdAfter)(void);
#endif

#endif
