/* Open-UV5R-Mini: the picture on the LCD, for the remote control ("!pic", app/monitor.h; Sean, 2026-11-28). The panel
 * can't be read back, so while someone watches, everything drawn (driver/st7735s.c) is also kept here: 8x8 tiles of
 * four colours each out of 16, 4.6 KB. A fifth colour in one tile becomes the nearest of its four. A tile drawn again
 * just as it was is not sent again (1 KB of checksums). On the radio the tiles, their colors and the checksums
 * (5.6 KB) are in the low RAM at 0x12800 (firmware.ld .lowram), not in .bss; the rich picture's tables (3.3 KB, below)
 * take the same place while it runs. Pure C (tests/monpic_host.py). */
#ifndef APP_MONPIC_H
#define APP_MONPIC_H

#include <stdbool.h>
#include <stdint.h>

#ifndef SCREEN_PICTURE
#define SCREEN_PICTURE 1                 /* features.mk ENABLE_SCREEN_PICTURE: 0 in Bandit, whose Mac app draws its own screens */
#endif

#if SCREEN_PICTURE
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

/* The rich picture ("!pic s x", app/monitor.c), for screens with more colors than the above keeps (Island's theme
 * colors and smooth letters): every pixel as one byte, an index into up to 255 true colors, in 16 KB the caller gives
 * (app/scratch.h SCRATCH_ForPicture). When all 255 are taken, a new color takes an index no pixel has any more; with
 * none free, it becomes the nearest color there is, and stays so until it is drawn again. The lines are base64 of records:
 *   80 i HI LO              index i is RGB565 HI << 8 | LO (sent before the first tile that uses it)
 *   k t i0 .. ik  bits      tile t (16 * (y >> 3) + (x >> 3)) of n = k + 1 colors (k 0-15), then 0, 1, 2, 3 or 4
 *                           bits a pixel for n 1, 2, 3-4, 5-8, 9-16: 0, 8, 16, 24 or 32 bytes, rows top to bottom,
 *                           the left pixel in the low bits (3 bits: each row a 24-bit little-endian word)
 *   10 t  64 indices        tile t, one byte a pixel (17 colors or more)
 *   11 t c0 c1  32 bytes    tile t as 4-bit steps from index c0 to c1 (THEME_Mix(c0, c1, v, 15)); not sent yet
 *   81 N                    frames only (PIC_Frames): the end of frame N (a draw, counted mod 256): every tile that
 *                           changed up to draw N went out before it, as it was at draw N
 *   82 x y w h d            moves only (PIC_Moves, "x3"): in the rectangle x..x+w-1, y..y+h-1 each pixel left of the
 *                           last d columns takes the color of the one d to its right (x + i gets x + i + d, i < w - d,
 *                           left to right); the last d columns stay. One byte each; w, h 1-128, 1 <= d < w, x + w and
 *                           y + h at most 128. Never inside a frame: after one's end ("81 N") and before the next
 *                           one's first tile, whose end comes after it (alone, if no tile changed)
 * PIC_Start leaves the rich picture; PIC_All, PIC_Dirty, PIC_Window, PIC_Push and PIC_Fill work for both. */
void PIC_StartRich(uint8_t *frame);      /* frame: 128 x 128 bytes; all black, every tile to send */
bool PIC_Rich(void);
/* Frames ("!pic s x2"): the tiles changed by one draw go out together, top to bottom, then "81 N". A tile of a frame
 * drawn again before it went out is kept as the frame had it (2 KB of them, 10 to 66 bytes a tile); one that cannot
 * be kept makes the frame end at a later draw, going on round the screen from where it was. Off (the default after
 * PIC_StartRich): the lines are those of before. */
void PIC_Frames(bool on);
bool PIC_FramesOn(void);
/* Moves ("!pic s x3", with frames): a rectangle whose pixels are about to go left by d (ui/island.c, a name that
 * scrolls) moves in the shadow and goes as a record "82" (above) between frames, and only the tiles not just moved are
 * sent. PIC_Scroll before the rectangle is drawn again: true when the shadow moved, and the caller must then draw
 * every pixel of the rectangle (they are compared with the moved ones). With 16 waiting it adds to the last one of the
 * same rectangle (one record moves by the sum). False (moves off, 16 waiting and none to add to, 96 tiles of the open
 * frame changed already, a frame that cannot keep its tiles): nothing changed, drawn as before. Off after PIC_Frames,
 * PIC_Start and PIC_StartRich. */
void PIC_Moves(bool on);
bool PIC_MovesOn(void);
bool PIC_Scroll(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint8_t d);
void PIC_ScratchLost(void);              /* the 16 KB are someone else's now: no picture until it is asked for again */
/* "x" and the base64 of whole records, at most max characters in all, and a 0; false: nothing to send */
bool PIC_RichLine(char *out, unsigned max);
#ifdef PIC_TEST
uint16_t PIC_RichPixel(uint8_t x, uint8_t y);   /* the color the rich shadow has there */
unsigned PIC_RichColors(void);                  /* palette indices some pixel has */
bool     PIC_RichCheck(void);                   /* its tables agree with its pixels */
unsigned PIC_RichSnaps(void);                   /* colors looked up that had to become the nearest one */
unsigned PIC_RichScans(void);                   /* of those, the ones searched for (not remembered) */
unsigned PIC_RichBreaks(void);                  /* frames that a tile which could not be kept made end later */
unsigned PIC_RichHoldsMax(void);                /* the most tiles held at once */
unsigned PIC_RichDraws(void);                   /* draws counted, the low 8 bits (the N of "81 N") */
unsigned PIC_RichDefs(void);                    /* palette records ("80 i HI LO") made */
unsigned PIC_RichMoved(void);                   /* move records ("82") made */
unsigned PIC_RichMovesKept(void);               /* PIC_Scroll calls drawn as before (16 waiting, no room) */
unsigned PIC_RichMovesLost(void);               /* moves dropped before they went (their tiles sent instead) */
unsigned PIC_RichMovesMerged(void);             /* PIC_Scroll calls added to a move waiting (16 waiting) */
#endif
#else                                    /* not in this build: nobody can ask, so nothing is kept and nothing is sent */
#define gPicOn false
static inline void PIC_Start(void) {}
static inline void PIC_Stop(void) {}
static inline void PIC_Window(uint8_t x, uint8_t y, uint8_t w, uint8_t h) { (void)x; (void)y; (void)w; (void)h; }
static inline void PIC_Push(uint16_t color) { (void)color; }
static inline void PIC_Fill(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint16_t color) { (void)x; (void)y; (void)w; (void)h; (void)color; }
static inline bool PIC_NewColors(void) { return false; }
static inline void PIC_PaletteLine(char *out) { *out = 0; }
static inline bool PIC_TileLine(char *out, unsigned max, unsigned *tiles, bool small) { (void)max; (void)small; *out = 0; *tiles = 0; return false; }
static inline bool PIC_Rich(void) { return false; }
static inline bool PIC_Scroll(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint8_t d) { (void)x; (void)y; (void)w; (void)h; (void)d; return false; }
static inline void PIC_ScratchLost(void) {}
static inline bool PIC_RichLine(char *out, unsigned max) { (void)max; *out = 0; return false; }
#endif

#endif
