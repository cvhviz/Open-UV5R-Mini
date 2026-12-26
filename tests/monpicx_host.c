/* The rich remote picture ("!pic s x", src/app/monpic.c): drawn as the screens do, with the truth kept beside it, then
 * sent as the stream sends it. Prints the lines, and after each scene "=name" and 128 rows of what the page must show
 * (tests/monpicx_host.mjs reads them with web/lib/remote.js). Checks here: the shadow equals the truth, lines fit and
 * nothing is sent for a tile drawn back as it was. tests/monpic_host.py builds and runs it.
 *
 * Scenes:
 *  text      Island's smooth letters: all 16 steps of THEME_Mix(bg, fg, v, 15) in one tile, on several backgrounds,
 *            and badge corners of 17 steps; drawn a part at a time with lines sent in between
 *  icons     a gradient with a new color every row, and a tile of 64 colors (the raw record)
 *  again     the same band and text drawn again: no line at all
 *  many      more than 255 colors on the screen: the palette is compacted, then colors snap to the nearest
 *  clean     the whole screen drawn again in fewer colors: exact again
 *  edges     windows partly off the screen and pushes past a window's end
 *  drop      a line lost on the way, then every tile again (the page's answer to a gap)
 *  old       the 16 KB taken back (PIC_ScratchLost), the old picture started: the page goes back to the old lines
 *  back      and the rich picture again
 *  reuse     all 255 indices in use, one given a new color on the same pixels: sent again (tiles are compared by
 *            their colors, not their indices)
 *  unsnap    a color that snapped while no index was free is exact when drawn again after one is
 *  resnap    no index free: colors that snap, drawn again with others looked up in between, snap the same and are
 *            not searched for again (the snap cache)
 */
#include <stdio.h>
#include <string.h>
#include "app/monpic.h"
#include "ui/theme.h"

static uint16_t lcd[128][128];
static uint8_t  frame[128 * 128];
static int      fails;
static unsigned s_lines, s_bytes, s_longest;
static uint32_t s_seed = 7;

static int rnd(void)
{
	s_seed = s_seed * 1103515245u + 12345u;
	return (int)(s_seed >> 16 & 0x7FFFu);
}

static void ok(int cond, const char *what)
{
	if (!cond) {
		fprintf(stderr, "FAIL %s\n", what);
		fails++;
	}
}

static uint16_t rgb(unsigned r, unsigned g, unsigned b) { return (uint16_t)((r >> 3) << 11 | (g >> 2) << 5 | b >> 3); }

/* the driver's calls (driver/st7735s.c), with the truth beside them */
static unsigned wx, wy, ww, wh, wpos;

static void window(unsigned x, unsigned y, unsigned w, unsigned h)
{
	PIC_Window((uint8_t)x, (uint8_t)y, (uint8_t)w, (uint8_t)h);
	wx = x; wy = y; ww = w; wh = h; wpos = 0;
}

static void push(uint16_t c)
{
	unsigned x = wx + wpos % ww, y = wy + wpos / ww;

	PIC_Push(c);
	if (wpos < ww * wh && x < 128u && y < 128u)
		lcd[y][x] = c;
	wpos++;
}

static void fill(unsigned x, unsigned y, unsigned w, unsigned h, uint16_t c)
{
	PIC_Fill((uint8_t)x, (uint8_t)y, (uint8_t)w, (uint8_t)h, c);
	window(x, y, w, h);                  /* the driver sets the window after the fill and pushes nothing PIC sees */
	for (unsigned j = y; j < y + h && j < 128u; j++)
		for (unsigned i = x; i < x + w && i < 128u; i++)
			lcd[j][i] = c;
}

/* the stream: lines until none is left, at most n of them (0: all) */
static unsigned send(unsigned n)
{
	char b[260];
	unsigned sent = 0;

	while ((!n || sent < n) && PIC_RichLine(b, 241)) {
		unsigned len = (unsigned)strlen(b);
		ok(len <= 241u, "a line fits the 241 characters after ~S");
		ok((len - 1u) % 4u != 1u, "base64 never ends one character into a group");
		if (len > s_longest)
			s_longest = len;
		s_lines++;
		s_bytes += len + 4u;             /* ~S and CR LF */
		puts(b);
		sent++;
	}
	return sent;
}

static unsigned wrong(void)
{
	unsigned n = 0;
	for (unsigned y = 0; y < 128u; y++)
		for (unsigned x = 0; x < 128u; x++)
			n += PIC_RichPixel((uint8_t)x, (uint8_t)y) != lcd[y][x];
	return n;
}

/* the scene's end: what the page must show. exact: the shadow must be the truth */
static void scene(const char *name, int exact)
{
	unsigned bad = wrong();
	char what[80];

	send(0);
	snprintf(what, sizeof what, "%s: the palette's tables agree with the pixels", name);
	ok(PIC_RichCheck(), what);
	snprintf(what, sizeof what, "%s: the shadow is the truth (%u pixels differ)", name, bad);
	if (exact)
		ok(bad == 0, what);
	fprintf(stderr, "%-6s %u pixels differ from the truth, %u colors in the palette\n", name, bad, PIC_RichColors());
	printf("=%s\n", name);
	for (unsigned y = 0; y < 128u; y++) {
		for (unsigned x = 0; x < 128u; x++)
			printf("%04X", PIC_RichPixel((uint8_t)x, (uint8_t)y));
		puts("");
	}
}

/* a letter as Island draws one: 4-bit coverage, ink[v] = THEME_Mix(bg, fg, v, 15) */
static void letter(unsigned x, unsigned y, unsigned w, unsigned h, uint16_t fg, uint16_t bg)
{
	window(x, y, w, h);
	for (unsigned j = 0; j < h; j++)
		for (unsigned i = 0; i < w; i++)
			push(THEME_Mix(bg, fg, (unsigned)rnd() % 16u, 15));
}

/* a badge with rounded corners of 17 steps over what is under it */
static void badge(unsigned x, unsigned y, unsigned w, unsigned h, uint16_t c, uint16_t under)
{
	window(x, y, w, h);
	for (unsigned j = 0; j < h; j++)
		for (unsigned i = 0; i < w; i++) {
			unsigned dx = i < 4u ? 4u - i : i >= w - 4u ? i - (w - 5u) : 0u, dy = j < 4u ? 4u - j : j >= h - 4u ? j - (h - 5u) : 0u;
			unsigned d = dx * dx + dy * dy, k = d >= 16u ? 0u : 16u - d;
			push(THEME_Mix(under, c, dx && dy ? k : 16u, 16));
		}
}

int main(void)
{
	const uint16_t bg = THEME_DEFAULT_BG, bar = THEME_DEFAULT_BAR, text = THEME_DEFAULT_TEXT, acc = THEME_DEFAULT_ACCENT;

	PIC_StartRich(frame);
	ok(PIC_Rich(), "PIC_StartRich: the rich picture is on");
	send(0);

	/* text */
	fill(0, 0, 128, 128, bg);
	fill(0, 0, 128, 12, bar);
	send(3);
	for (unsigned k = 0; k < 6u; k++) {
		letter(4u + 20u * k, 2, 8, 8, text, bar);
		send(1);
	}
	badge(8, 20, 50, 20, acc, bg);
	letter(14, 26, 30, 9, rgb(255, 255, 255), acc);
	badge(70, 20, 50, 20, THEME_DEFAULT_RX, bg);
	letter(76, 26, 30, 9, rgb(0, 0, 0), THEME_DEFAULT_RX);
	send(2);
	for (unsigned k = 0; k < 4u; k++)            /* the big digits, 16 steps on the background */
		letter(6u + 30u * k, 50, 24, 32, text, bg);
	scene("text", 1);

	/* icons */
	window(10, 90, 16, 16);
	for (unsigned j = 0; j < 16u; j++)
		for (unsigned i = 0; i < 16u; i++)
			push(rgb(40 + 12 * j, 60 + 8 * j, 200 - 6 * j));
	window(40, 88, 8, 8);
	for (unsigned k = 0; k < 64u; k++)
		push(rgb(4 * k, 255 - 4 * k, 128 + 2 * (k & 31)));
	scene("icons", 1);

	/* again: the same pixels, drawn again */
	{
		static uint16_t keep[128][128];
		memcpy(keep, lcd, sizeof keep);
		fill(0, 0, 128, 12, bar);
		window(0, 0, 128, 12);
		for (unsigned j = 0; j < 12u; j++)
			for (unsigned i = 0; i < 128u; i++)
				push(keep[j][i]);
		window(0, 40, 128, 60);
		for (unsigned j = 40; j < 100u; j++)
			for (unsigned i = 0; i < 128u; i++)
				push(keep[j][i]);
		ok(send(0) == 0, "again: a band and its text drawn as they were send nothing");
		scene("again", 1);
	}

	/* many: 400 colors, 4 a tile */
	for (unsigned t = 0; t < 100u; t++) {
		window((t % 16u) * 8u, 16u + (t / 16u) * 8u, 8, 8);
		for (unsigned k = 0; k < 64u; k++) {
			unsigned c = t * 4u + k % 4u;
			push(rgb(c * 37u & 255u, c * 11u & 255u, c * 3u & 255u));
		}
		if (t % 10u == 9u)
			send(2);
	}
	ok(PIC_RichColors() <= 255u, "many: at most 255 indices");
	ok(wrong() > 0u, "many: some colors snapped");
	scene("many", 0);

	/* clean: the screen again in few colors; the full fill lets the palette be compacted at once */
	fill(0, 0, 128, 128, bg);
	fill(0, 0, 128, 12, bar);
	letter(10, 20, 100, 30, text, bg);
	letter(10, 60, 100, 30, acc, bg);
	scene("clean", 1);

	/* edges */
	letter(120, 120, 16, 16, rgb(255, 0, 0), bg);    /* a window past both edges */
	window(60, 100, 4, 2);                           /* pushes past its end change nothing */
	for (unsigned k = 0; k < 20u; k++)
		push(k < 8u ? rgb(0, 255, 0) : rgb(255, 0, 255));
	fill(124, 0, 10, 10, rgb(0, 0, 255));           /* a fill past the edge */
	scene("edges", 1);

	/* drop: a line lost on the way (the page sees the gap and asks for every tile) */
	letter(20, 100, 40, 20, rgb(255, 255, 0), bg);
	{
		char b[260];
		if (PIC_RichLine(b, 241))
			printf("#drop %s\n", b);
	}
	PIC_All();
	scene("drop", 1);

	/* old: the 16 KB are someone else's (an app took them); the stream starts the old picture */
	PIC_ScratchLost();
	ok(!PIC_Rich() && !gPicOn, "PIC_ScratchLost: the picture is off");
	PIC_Start();
	{
		char b[260];
		unsigned tiles;
		for (unsigned j = 0; j < 128u; j += 16u)
			fill(0, j, 128, 16, j & 16u ? rgb(0, 0, 0) : rgb(255, 255, 255));
		PIC_PaletteLine(b);
		puts(b);
		do {
			tiles = 256;
		} while (PIC_TileLine(b, 126, &tiles, true) && puts(b) >= 0);
		printf("=old\n");
		for (unsigned y = 0; y < 128u; y++) {
			for (unsigned x = 0; x < 128u; x++)
				printf("%04X", lcd[y][x]);
			puts("");
		}
	}

	/* back: the rich picture once more, the screen drawn again */
	PIC_StartRich(frame);
	fill(0, 0, 128, 128, bg);
	letter(0, 0, 128, 128, text, bg);
	scene("back", 1);

	/* reuse: all 255 indices in use; a tile's only color leaves it and a new color takes its index, on the same
	 * pixels. Its index bytes are as sent, its colors are not: it must be sent again */
	PIC_StartRich(frame);
	for (unsigned t = 0; t < 254u; t++)
		fill((t & 15u) * 8u, (t >> 4) * 8u, 8, 8, (uint16_t)(0x0841u * (t % 31u + 1u) + (t / 31u)));
	fill(112, 120, 16, 8, 0);
	send(0);
	ok(PIC_RichColors() == 255u, "reuse: all 255 indices in use");
	fill(0, 0, 8, 8, 0);                 /* tile 0's color is gone, no line in between */
	fill(0, 0, 8, 8, rgb(255, 0, 0));    /* and a new color takes its index */
	scene("reuse", 1);

	/* unsnap: a new color drawn over tile 2's only one snaps while no index is free; its last pixel frees one, and
	 * the same color drawn there again (no other color looked up in between) is exact */
	window(16, 0, 8, 8);
	for (unsigned k = 0; k < 64u; k++)
		push(rgb(1, 255, 1));
	ok(wrong() == 64u, "unsnap: no index free, the pixels snap");
	window(16, 0, 8, 8);
	for (unsigned k = 0; k < 64u; k++)
		push(rgb(1, 255, 1));
	scene("unsnap", 1);

	/* resnap: still no index free; three new colors in turn on half of tile 4 (its own color keeps the other half) */
	{
		const uint16_t c3[3] = { rgb(7, 99, 201), rgb(201, 7, 99), rgb(99, 201, 7) };
		unsigned s0 = PIC_RichScans(), s1, bad;

		window(32, 0, 4, 8);
		for (unsigned k = 0; k < 32u; k++)
			push(c3[k % 3u]);
		s1 = PIC_RichScans();
		bad = wrong();
		ok(s1 - s0 == 3u && bad > 0u, "resnap: each new color searched for once, and snapped");
		window(32, 0, 4, 8);
		for (unsigned k = 0; k < 32u; k++)
			push(c3[k % 3u]);
		ok(PIC_RichScans() == s1, "resnap: drawn again, none searched for again");
		ok(wrong() == bad, "resnap: and they snap as before");
		scene("resnap", 0);
	}

	/* THEME_Mix for the page's mix(): b a n result */
	for (unsigned k = 0; k < 16u; k++) {
		uint16_t b = (uint16_t)rnd(), a = (uint16_t)(rnd() * 3);
		printf("~mix %04X %04X %u %04X\n", b, a, k, THEME_Mix(b, a, k, 15));
	}
	fprintf(stderr, "%u lines, %u bytes on the wire, longest %u characters\n", s_lines, s_bytes, s_longest);
	if (fails)
		fprintf(stderr, "FAIL: %d\n", fails);
	return fails != 0;
}
