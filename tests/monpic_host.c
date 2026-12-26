/* The remote picture (src/app/monpic.c): draws like the screens do, keeps the truth beside it, and prints both the
 * lines the radio would send and what the page must show (tests/monpic_host.py). */
#include <stdio.h>
#include "app/monpic.h"

static uint16_t lcd[128][128];
static uint32_t s_seed = 1;

/* its own numbers, the same on every C library: tests/monpic_host.py checks the lines byte for byte */
static int rnd(void)
{
	s_seed = s_seed * 1103515245u + 12345u;
	return (int)(s_seed >> 16 & 0x7FFFu);
}
static const uint16_t COL[11] = { 0, 0x18C4, 0xFFFF, 0x6B8F, 0x2987, 0x2C1F, 0x7E5F, 0x06EA, 0xF945, 0xFE40, 0x1234 };

static void fill(int x, int y, int w, int h, uint16_t c)
{
	PIC_Fill((uint8_t)x, (uint8_t)y, (uint8_t)w, (uint8_t)h, c);
	for (int j = y; j < y + h; j++)
		for (int i = x; i < x + w; i++)
			lcd[j][i] = c;
}

static void glyph(int x, int y, int scale, uint16_t fg, uint16_t bg)
{
	PIC_Window((uint8_t)x, (uint8_t)y, (uint8_t)(6 * scale), (uint8_t)(8 * scale));
	for (int j = 0; j < 8 * scale; j++)
		for (int i = 0; i < 6 * scale; i++) {
			uint16_t c = rnd() & 1 ? fg : bg;
			PIC_Push(c);
			lcd[y + j][x + i] = c;
		}
}

static bool small;
static void send(void)
{
	char b[128];
	PIC_PaletteLine(b);
	puts(b);
	while (PIC_Dirty()) {
		unsigned tiles = 24;
		while (tiles && PIC_TileLine(b, 126, &tiles, small))
			puts(b);
	}
}

int main(void)
{
	PIC_Start();
	send();
	for (int frame = 0; frame < 20; frame++) {
		if (frame % 5 == 0)
			fill(0, 0, 128, 128, 0);
		fill(0, 0, 128, 11, COL[1]);
		for (int n = 0; n < 120; n++) {
			int s = 1 + rnd() % 2, row = 1 + rnd() % 7;
			/* one ink a row of 16 pixels, so no tile needs a fifth colour */
			glyph(rnd() % (128 - 6 * s), row * 16 + (s == 1 ? rnd() % 9 : 0), s, COL[2 + (row + frame / 5) % 9], 0);
		}
		small = frame & 1;                   /* both ways of sending two-colour tiles */
		send();
		if (frame == 7) {                    /* the same again: nothing to send */
			fill(0, 0, 128, 11, COL[1]);
			send();
		}
	}
	puts("want");
	for (int y = 0; y < 128; y++) {
		for (int x = 0; x < 128; x++)
			printf("%04X", lcd[y][x]);
		puts("");
	}
	return 0;
}
