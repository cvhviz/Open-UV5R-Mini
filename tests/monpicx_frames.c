/* The rich picture's frames ("!pic s x2", src/app/monpic.c PIC_Frames) on a link slower than the screen moves: a name
 * of smooth letters scrolls a pixel every 40 ms in a band 104 x 20 (as island.c ROLL_STEP), a meter changes every
 * tick, and twice the whole screen is drawn again (a menu, then the main screen). Ticks of 10 ms: the screen draws,
 * then lines go while the link has room (RATE bytes a ms; a line arrives when its last byte is out). Prints, for
 * tests/monpicx_frames.mjs:
 *   @d N HASH MS     the screen at draw N (N mod 256; FNV-1a of its pixels, high byte first), the time it was drawn
 *   #t MS            when the next line arrives
 *   ~Sx...           a picture line as the link carries it (S the sequence digit)
 *   #gap             the next line is lost on the way
 *   @stream 1 x2     the radio's answer that it sends every tile again (to "pic s 1 x2" after a gap)
 *   @end HASH        the screen after the last line
 *   #stat ...        holds and breaks (PIC_RichHoldsMax, PIC_RichBreaks)
 * Arguments: RATE (bytes a ms), MAX (characters after "~S": 241 the cable, 113 Bluetooth), frames (1) or the plain
 * rich lines (0), gap (1: at 12 s a row of tiles in new colors, and the line with their palette lost), moves (1: "!pic
 * s x3", the name's band moved first by PIC_Scroll as ui/island.c roll does). Checks here: the palette's tables agree
 * with the pixels after every tick, also while tiles are held, the shadow is what was drawn after every tick (moves),
 * and the shadow is the truth at the end. tests/monpic_host.py builds and runs it.
 * "fuzz SEED COLORS RATE MAX [FRAMES [MOVES [EVERY]]]": made-up draws; with MOVES also rectangles moved left by 1-9
 * pixels (PIC_Scroll, then drawn again: the moved pixels and new ones, now and then others changed too), x2 <-> x3,
 * every tile again, and the 16 KB lost and given back ("@stream 1 x3" and a fresh start). EVERY: the made-up draws
 * on one tick in EVERY only, with the name of the main run scrolling meanwhile (so frames end often).
 * "starve", "merge", "after" and "meet" RATE MAX ...: one case each, described where it is. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "app/monpic.h"
#include "ui/theme.h"

static uint16_t lcd[128][128];
static uint8_t  frame[128 * 128];
static unsigned wx, wy, ww, wpos, s_seq;
static int      fails;
static double   s_now, s_free;           /* ms: now, and when the link has sent all it was given */
static double   s_rate;
static unsigned s_breaks;
static unsigned s_max, s_gap_at;
static double   s_ask;                   /* when the radio hears "pic s 1 x2" after the gap; 0: not yet */
static bool     s_moves;                 /* x3 */
static const char *s_answer = "@stream 1 x2";

static void ok(int cond, const char *what)
{
	if (!cond) {
		fprintf(stderr, "FAIL %s\n", what);
		fails++;
	}
}

static uint16_t rgb(unsigned r, unsigned g, unsigned b) { return (uint16_t)((r >> 3) << 11 | (g >> 2) << 5 | b >> 3); }

/* as driver/st7735s.c: the picture is told only while someone watches */
static void window(unsigned x, unsigned y, unsigned w, unsigned h)
{
	if (gPicOn)
		PIC_Window((uint8_t)x, (uint8_t)y, (uint8_t)w, (uint8_t)h);
	wx = x; wy = y; ww = w; wpos = 0;
}

static void push(uint16_t c)
{
	if (gPicOn)
		PIC_Push(c);
	lcd[wy + wpos / ww][wx + wpos % ww] = c;
	wpos++;
}

static void fill(unsigned x, unsigned y, unsigned w, unsigned h, uint16_t c)
{
	if (gPicOn)
		PIC_Fill((uint8_t)x, (uint8_t)y, (uint8_t)w, (uint8_t)h, c);
	for (unsigned j = y; j < y + h; j++)
		for (unsigned i = x; i < x + w; i++)
			lcd[j][i] = c;
}

static bool s_snap;                      /* fuzz: over 255 colors, so the screen to show is the rich picture's own */

static uint32_t truth(void)
{
	uint32_t h = 2166136261u;
	for (unsigned y = 0; y < 128u; y++)
		for (unsigned x = 0; x < 128u; x++) {
			uint16_t c = s_snap ? PIC_RichPixel((uint8_t)x, (uint8_t)y) : lcd[y][x];
			h = (h ^ (c >> 8)) * 16777619u;
			h = (h ^ (c & 255u)) * 16777619u;
		}
	return h;
}

#define BG    rgb(8, 12, 24)
#define CARD  rgb(30, 40, 70)
#define INK   rgb(240, 240, 255)

/* the name at o pixels on: letters 12 wide, 4-bit coverage as Island's smooth letters (ink[v] = THEME_Mix). With
 * moves, a pixel on is moved first, as ui/island.c roll and band do */
static void band(unsigned o)
{
	if (s_moves && gPicOn)
		(void)PIC_Scroll(12, 33, 104, 20, 1);
	window(12, 33, 104, 20);
	for (unsigned y = 0; y < 20u; y++)
		for (unsigned x = 0; x < 104u; x++) {
			unsigned u = (x + o) % 12u, l = (x + o) / 12u, v = 0;
			if (y >= 3u && y < 17u && u >= 2u && u < 10u)
				v = (y * 5u + u * 3u + l * 7u) % 16u;
			push(THEME_Mix(CARD, INK, v, 15));
		}
}

static void meter(unsigned w)
{
	fill(8, 100, w, 6, rgb(0, 220, 90));
	fill(8 + w, 100, 112 - w, 6, rgb(40, 50, 60));
}

static void main_screen(unsigned o, unsigned m)
{
	fill(0, 0, 128, 128, BG);
	fill(0, 0, 128, 12, rgb(20, 30, 50));
	fill(6, 28, 116, 30, CARD);
	band(o);
	meter(m);
}

static void menu(void)
{
	for (unsigned r = 0; r < 8u; r++) {
		fill(0, r * 16u, 128, 16, r == 2u ? rgb(30, 110, 200) : rgb(10 + r * 4u, 12, 30));
		window(8, r * 16u + 4u, 60, 8);
		for (unsigned k = 0; k < 480u; k++)
			push(THEME_Mix(rgb(10, 12, 30), INK, (k * 7u + r) % 16u, 15));
	}
}

/* the lines the link takes in this tick: built now, each arrives when its last byte is out */
static void link_tick(void)
{
	char b[260];

	while (s_free < s_now + 10.0) {
		unsigned d = PIC_RichDraws(), defs = PIC_RichDefs(), len;
		uint32_t h = truth();
		bool any = PIC_RichLine(b, s_max);
		if (PIC_RichDraws() != d)
			printf("@d %u %08X %.0f\n", PIC_RichDraws(), h, s_now);
		if (!any)
			break;
		len = (unsigned)strlen(b);
		ok(len <= s_max, "a line fits");
		if (s_free < s_now)
			s_free = s_now;
		s_free += (len + 4u) / s_rate;
		if (s_gap_at && s_now >= s_gap_at && PIC_RichDefs() != defs) {   /* the first with a palette record */
			puts("#gap");
			s_gap_at = 0;
			s_ask = -1.0;
		} else if (s_ask < 0.0)          /* the page sees the gap when this line comes, and asks 30 ms later */
			s_ask = s_free + 30.0;
		if (PIC_RichBreaks() != s_breaks) {
			s_breaks = PIC_RichBreaks();
			puts("#again");              /* the frame took in more and starts again from the top */
		}
		printf("#t %.0f\n~%X%s\n", s_free, s_seq++ & 15u, b);
	}
	if (s_ask > 0.0 && s_now >= s_ask) { /* the lines made before go out first (MON_Line), then the answer */
		PIC_All();
		if (s_free < s_now)
			s_free = s_now;
		s_free += 18.0 / s_rate;
		printf("#t %.0f\n%s\n", s_free, s_answer);
		s_ask = 0.0;
	}
}

/* the screen drawn again whole (APP_MonRedraw after a fresh start) */
static void redraw_all(void)
{
	window(0, 0, 128, 128);
	for (unsigned y = 0; y < 128u; y++)
		for (unsigned x = 0; x < 128u; x++)
			push(lcd[y][x]);
}

/* the shadow is what was drawn (not while colors snap: then the shadow has the nearest) */
static void shadow_check(const char *what)
{
	if (s_snap || !gPicOn)
		return;
	for (unsigned y = 0; y < 128u; y++)
		for (unsigned x = 0; x < 128u; x++)
			if (PIC_RichPixel((uint8_t)x, (uint8_t)y) != lcd[y][x]) {
				fprintf(stderr, "%s: the shadow differs at %u,%u\n", what, x, y);
				fails++;
				return;
			}
}

static uint32_t rnd(uint32_t *seed) { *seed = *seed * 1103515245u + 12345u; return *seed >> 8; }

/* fuzz with moves: a rectangle moved left (PIC_Scroll) and drawn again whole: the moved pixels and d new columns; now
 * and then some other pixels of it changed too (the redraw is not only a move). Colors as fuzz's */
static void fuzz_move(uint32_t *seed, unsigned colors)
{
	unsigned x = rnd(seed) % 120u, y = rnd(seed) % 124u, w = 2u + rnd(seed) % 100u, h = 1u + rnd(seed) % 24u, d, c;
	static uint16_t row[128];
	bool noise = !(rnd(seed) % 5u);

	if (x + w > 128u) w = 128u - x;
	if (y + h > 128u) h = 128u - y;
	if (w < 2u)
		return;
	d = 1u + rnd(seed) % (w - 1u < 9u ? w - 1u : 9u);
	c = rnd(seed) % colors;
	if (gPicOn)
		(void)PIC_Scroll((uint8_t)x, (uint8_t)y, (uint8_t)w, (uint8_t)h, (uint8_t)d);
	window(x, y, w, h);
	for (unsigned j = y; j < y + h; j++) {
		for (unsigned i = 0; i < w; i++)
			row[i] = i + d < w ? lcd[j][x + i + d] : (uint16_t)(((c + rnd(seed) % 24u) % colors) * 2654435761u >> 16);
		if (noise && !(rnd(seed) % 3u))
			row[rnd(seed) % w] = (uint16_t)((rnd(seed) % colors) * 2654435761u >> 16);
		for (unsigned i = 0; i < w; i++)
			push(row[i]);
	}
}

/* fuzz with moves, now and then: x2 <-> x3 (a fresh start: every tile again), every tile again, or the 16 KB lost for a
 * while and given back. Each as monitor.c answers "pic s 1 x3": the lines made before go first, then the answer */
static unsigned s_lost;                  /* ticks the 16 KB are someone else's */
static void fuzz_mode(uint32_t *seed)
{
	unsigned k = rnd(seed) % 1200u;

	if (s_lost) {
		if (--s_lost)
			return;
		PIC_StartRich(frame);            /* given back: the next keep-alive starts it fresh */
		PIC_Frames(true);
		PIC_Moves(s_moves);
		redraw_all();
	} else if (k == 0u) {
		PIC_ScratchLost();
		s_lost = 1u + rnd(seed) % 50u;
		return;
	} else if (k == 1u) {
		s_moves = !s_moves;
		PIC_Moves(s_moves);
		PIC_All();
	} else if (k == 2u)
		PIC_All();
	else
		return;
	if (s_free < s_now)
		s_free = s_now;
	s_free += 18.0 / s_rate;
	printf("#t %.0f\n%s\n", s_free, s_moves ? "@stream 1 x3" : "@stream 1 x2");
}

/* fuzz: windows and fills of any size in few or many colors (over 255 on the screen: snapped ones, indices given new
 * colors), tiles drawn back as they were, at random times between the lines */
static void fuzz(uint32_t *seed, unsigned colors)
{
	unsigned k = 0, n;
	*seed = *seed * 1103515245u + 12345u;
	n = *seed >> 16 & 7u;
	while (k++ < n) {
		unsigned x, y, w, h, c;
		*seed = *seed * 1103515245u + 12345u;
		x = *seed >> 9 & 127u; y = *seed >> 16 & 127u;
		*seed = *seed * 1103515245u + 12345u;
		w = 1u + (*seed >> 9 & 31u); h = 1u + (*seed >> 16 & 15u);
		if (x + w > 128u) w = 128u - x;
		if (y + h > 128u) h = 128u - y;
		*seed = *seed * 1103515245u + 12345u;
		c = (*seed >> 8) % colors;
		if (s_moves && !(*seed >> 26 & 3u)) {
			fuzz_move(seed, colors);
			continue;
		}
		if (*seed >> 30 & 1u)
			fill(x, y, w, h, (uint16_t)(c * 2654435761u >> 16));
		else {
			window(x, y, w, h);
			for (unsigned j = 0; j < w * h; j++) {
				*seed = *seed * 1103515245u + 12345u;
				push((uint16_t)(((c + (*seed >> 20) % 24u) % colors) * 2654435761u >> 16));
			}
		}
		if (getenv("FUZZ_EACH") && !PIC_RichCheck()) {
			fprintf(stderr, "op %u: %s %u,%u %ux%u\n", k, *seed >> 30 & 1u ? "fill" : "window", x, y, w, h);
			exit(3);
		}
	}
}

/* a line's tile records, counted in sent[] by tile; its ends of frames in *ends */
static void count_tiles(const char *s, unsigned *sent, unsigned *ends)
{
	uint8_t b[200];
	unsigned n = 0, acc = 0, nb = 0;

	for (; *s && n < sizeof b; s++) {
		char c = *s;
		unsigned v = c >= 'A' && c <= 'Z' ? (unsigned)(c - 'A') : c >= 'a' && c <= 'z' ? (unsigned)(c - 'a' + 26)
		           : c >= '0' && c <= '9' ? (unsigned)(c - '0' + 52) : c == '+' ? 62u : 63u;
		acc = acc << 6 | v;
		nb += 6;
		if (nb >= 8) {
			nb -= 8;
			b[n++] = (uint8_t)(acc >> nb);
		}
	}
	for (unsigned i = 0; i + 1u < n;) {
		unsigned k = b[i], c = k + 1u;
		if (k == 0x80) { i += 4; continue; }
		if (k == 0x81) { (*ends)++; i += 2; continue; }
		if (k == 0x82) { i += 6; continue; }
		sent[b[i + 1]]++;
		i += k == 0x10 ? 66u : k == 0x11 ? 36u : 2u + c + 8u * (c < 2u ? 0u : c < 3u ? 1u : c < 5u ? 2u : c < 9u ? 3u : 4u);
	}
}

/* starve RATE MAX TOP MS: rows TOP to 127 in many colors drawn again every MS ms for 20 s (a waterfall), frames on.
 * Every tile goes out again and again, the bottom too: a frame that breaks goes on round the screen from where it
 * was, not from its top (a busy top never starves the bottom, as the plain rich lines' round robin) */
static int starve(char **argv)
{
	static unsigned sent[256];
	unsigned ends = 0, top = (unsigned)atoi(argv[4]), every = (unsigned)atoi(argv[5]), least = ~0u;
	char b[260];

	s_rate = atof(argv[2]);
	s_max = (unsigned)atoi(argv[3]);
	PIC_StartRich(frame);
	PIC_Frames(true);
	for (unsigned ms = 0, sh = 0; ms < 20000u; ms += 10u) {
		if (!(ms % every)) {
			PIC_Window(0, (uint8_t)top, 128, (uint8_t)(128u - top));
			for (unsigned y = top; y < 128u; y++)
				for (unsigned x = 0; x < 128u; x++) {
					unsigned v = (x * 7u + (y + sh) * 13u) % 200u;
					PIC_Push((uint16_t)((v & 31u) << 11 | (v >> 2 & 63u) << 5 | (v & 31u)));
				}
			sh++;
		}
		while (s_free <= ms && PIC_RichLine(b, s_max)) {
			count_tiles(b + 1, sent, &ends);   /* after the "x" */
			s_free = (s_free > ms ? s_free : ms) + (strlen(b) + 4u) / s_rate;
		}
	}
	for (unsigned t = (top >> 3) * 16u; t < 256u; t++)
		if (sent[t] < least)
			least = sent[t];
	printf("starve %s %s rows %u-127 every %u ms: each moving tile sent %u times at least, %u ends, %u breaks\n",
	       argv[2], argv[3], top, every, least, ends, PIC_RichBreaks());
	ok(least >= 3u, "every tile of a screen that keeps moving goes out, the bottom too");
	return fails != 0;
}

/* merge RATE MAX: moves while a slow first frame is on its way, more than 16, so they add up (PIC_RichMovesMerged): a
 * band of stripes 3 pixels wide in 7 colors scrolls on a plain screen, its new column the same as the one before it
 * (the last stripe goes on), so the moves alone change the tiles (no tile goes after most of them); every 100 steps
 * it starts again, a step that is no move at all */
static void stripes(unsigned k)
{
	if (gPicOn)
		(void)PIC_Scroll(8, 40, 64, 8, 1);
	window(8, 40, 64, 8);
	for (unsigned y = 0; y < 8u; y++)
		for (unsigned x = 0; x < 64u; x++) {
			unsigned j = (x + k % 100u < 63u ? x + k % 100u : 63u) / 3u % 7u;
			push(rgb(40 * j, 255 - 30 * j, 128));
		}
}

static int merge_run(char **argv)
{
	unsigned k = 0;

	s_rate = atof(argv[2]);
	s_max = (unsigned)atoi(argv[3]);
	PIC_StartRich(frame);
	PIC_Frames(true);
	s_moves = true;
	PIC_Moves(true);
	s_answer = "@stream 1 x3";
	memset(lcd, 0, sizeof lcd);
	fill(0, 0, 128, 128, BG);
	stripes(0);
	for (unsigned tick = 0; tick < 1500u; tick++, s_now += 10.0) {
		if (!(tick % 4u) && (tick < 1000u || tick % 400u < 40u))   /* still after 10 s, but for a few steps */
			stripes(++k);
		shadow_check("merge");
		link_tick();
		if (!PIC_RichCheck()) {
			ok(0, "merge: the palette's tables agree with the pixels");
			break;
		}
	}
	for (unsigned n = 0; n < 900u && PIC_Dirty(); n++, s_now += 10.0)
		link_tick();
	ok(PIC_RichMovesMerged() > 0u, "merge: moves added up");
	printf("@end %08X\n#stat holds %u breaks %u moves %u kept %u lost %u merged %u\n", truth(), PIC_RichHoldsMax(),
	       PIC_RichBreaks(), PIC_RichMoved(), PIC_RichMovesKept(), PIC_RichMovesLost(), PIC_RichMovesMerged());
	return fails != 0;
}

/* the lines until nothing is left to send, then the end */
static int drain_end(const char *what)
{
	for (unsigned n = 0; n < 9000u && PIC_Dirty(); n++, s_now += 10.0)
		link_tick();
	for (unsigned k = 0; k < 8u; k++, s_now += 10.0)
		link_tick();
	shadow_check(what);
	printf("@end %08X\n#stat holds %u breaks %u moves %u kept %u lost %u merged %u\n", truth(), PIC_RichHoldsMax(),
	       PIC_RichBreaks(), PIC_RichMoved(), PIC_RichMovesKept(), PIC_RichMovesLost(), PIC_RichMovesMerged());
	return fails != 0;
}

static void moves_start(void)
{
	PIC_StartRich(frame);
	PIC_Frames(true);
	s_moves = true;
	PIC_Moves(true);
	s_answer = "@stream 1 x3";
	memset(lcd, 0, sizeof lcd);
	printf("@d 0 %08X 0\n", truth());
}

/* after RATE MAX: a move whose pixels do not change a tile of the open frame not sent yet, but bring it a column the
 * remote has otherwise (PIC_Scroll's after table, tile_done). Tile 1 all one color X; a slow frame opens with tile 0 in
 * 64 new colors (its colors alone take lines) and one pixel of tile 1's top row. While tile 0 goes, tile 2's first
 * column (rows 1-7) becomes X, then rows 1-7 of tiles 1-2 move left by 1: tile 1's pixels stay X, but the remote's
 * tile 1 gets tile 2's first column as the remote has it, black. Tile 1 must go again after its frame. */
static int after_run(char **argv)
{
	const uint16_t X = rgb(200, 120, 40);
	uint16_t row[16];

	s_rate = atof(argv[2]);
	s_max = (unsigned)atoi(argv[3]);
	moves_start();
	fill(8, 0, 8, 8, X);
	for (unsigned n = 0; n < 2000u && PIC_Dirty(); n++, s_now += 10.0)
		link_tick();
	window(0, 0, 8, 8);
	for (unsigned k = 0; k < 64u; k++)
		push(rgb(4u * k, 255u - 4u * k, 3u * k + 7u));
	window(8, 0, 1, 1);
	push(rgb(10, 250, 10));
	for (unsigned defs = PIC_RichDefs(), n = 0; n < 2000u && PIC_RichDefs() == defs; n++) {
		s_now += 10.0;
		link_tick();                     /* until the frame is open: tile 0's colors go, tile 1 waits */
	}
	window(16, 1, 1, 7);
	for (unsigned k = 0; k < 7u; k++)
		push(X);
	ok(PIC_Scroll(8, 1, 16, 7, 1), "after: the move is taken");
	window(8, 1, 16, 7);
	for (unsigned j = 1; j < 8u; j++) {
		for (unsigned i = 0; i < 16u; i++)
			row[i] = i + 1u < 16u ? lcd[j][8u + i + 1u] : 0u;
		for (unsigned i = 0; i < 16u; i++)
			push(row[i]);
	}
	shadow_check("after");
	return drain_end("after");
}

/* meet RATE MAX: two rectangles that share tiles (columns 40-71) move by turns while a slow first frame is on its way,
 * so 16 moves wait and none may add to an older one of its rectangle: the other one moved after it in the same tiles
 * (PIC_RichMovesKept). Each is drawn again whole as it moved, with a new column of stripes 3 pixels wide in 7 colors, so
 * the remote's picture has to follow the moves in their order */
static void meet_step(unsigned k)
{
	unsigned x = k & 1u ? 40u : 8u, j = k / 3u % 7u;
	uint16_t row[64];

	if (gPicOn)
		(void)PIC_Scroll((uint8_t)x, 40, 64, 8, 1);
	window(x, 40, 64, 8);
	for (unsigned y = 40; y < 48u; y++) {
		for (unsigned i = 0; i < 64u; i++)
			row[i] = i + 1u < 64u ? lcd[y][x + i + 1u] : rgb(40 * j, 255 - 30 * j, 100u + 20u * (y & 3u));
		for (unsigned i = 0; i < 64u; i++)
			push(row[i]);
	}
}

static int meet_run(char **argv)
{
	unsigned k = 0;

	s_rate = atof(argv[2]);
	s_max = (unsigned)atoi(argv[3]);
	moves_start();
	fill(0, 0, 128, 128, BG);
	for (unsigned tick = 0; tick < 1500u; tick++, s_now += 10.0) {
		if (!(tick % 4u) && tick < 1000u)
			meet_step(k++);
		shadow_check("meet");
		link_tick();
		if (!PIC_RichCheck()) {
			ok(0, "meet: the palette's tables agree with the pixels");
			break;
		}
	}
	ok(PIC_RichMovesKept() > 0u, "meet: a move that may not add to an older one is drawn as before");
	return drain_end("meet");
}

int main(int argc, char **argv)
{
	uint32_t seed = 11;
	unsigned o = 0, m = 40;

	if (argc > 5 && !strcmp(argv[1], "starve"))
		return starve(argv);
	if (argc > 3 && !strcmp(argv[1], "merge"))
		return merge_run(argv);
	if (argc > 3 && !strcmp(argv[1], "after"))
		return after_run(argv);
	if (argc > 3 && !strcmp(argv[1], "meet"))
		return meet_run(argv);

	if (argc > 1 && !strcmp(argv[1], "fuzz")) {   /* fuzz SEED COLORS RATE MAX [FRAMES [MOVES]] */
		seed = (uint32_t)atoi(argv[2]);
		unsigned colors = (unsigned)atoi(argv[3]);
		bool moves = argc > 7 && atoi(argv[7]);
		unsigned every = argc > 8 ? (unsigned)atoi(argv[8]) : 1u, o = 0;
		s_rate = atof(argv[4]);
		s_max = (unsigned)atoi(argv[5]);
		s_snap = colors > 255u;
		PIC_StartRich(frame);
		PIC_Frames(argc < 7 || atoi(argv[6]));
		s_moves = moves;
		PIC_Moves(moves);
		s_answer = moves ? "@stream 1 x3" : "@stream 1 x2";
		memset(lcd, 0, sizeof lcd);
		printf("@d 0 %08X 0\n", truth());   /* the screen before any draw: frame 0 if the first tick draws nothing */
		for (unsigned tick = 0; tick < 1500u; tick++, s_now += 10.0) {
			if (moves)
				fuzz_mode(&seed);
			if (every > 1u && !(tick % 4u))
				band(++o);
			if (!(tick % (every ? every : 1u)))
				fuzz(&seed, colors);
			if (moves)
				shadow_check("fuzz");
			link_tick();
			if (!PIC_RichCheck()) {
				ok(0, "fuzz: the palette's tables agree with the pixels");
				break;
			}
		}
		while (s_lost) {
			s_now += 10.0;
			fuzz_mode(&seed);
		}
		for (unsigned k = 0; k < 9000u && PIC_Dirty(); k++, s_now += 10.0)
			link_tick();
		printf("@end %08X\n#stat holds %u breaks %u moves %u kept %u lost %u merged %u\n", truth(),
		       PIC_RichHoldsMax(), PIC_RichBreaks(), PIC_RichMoved(), PIC_RichMovesKept(), PIC_RichMovesLost(),
		       PIC_RichMovesMerged());
		return fails != 0;
	}

	s_rate = argc > 1 ? atof(argv[1]) : 11.0;
	s_max = argc > 2 ? (unsigned)atoi(argv[2]) : 241u;
	PIC_StartRich(frame);
	PIC_Frames(argc > 3 ? atoi(argv[3]) != 0 : true);
	s_gap_at = argc > 4 && atoi(argv[4]) ? 12000u : 0u;
	s_moves = argc > 5 && atoi(argv[5]);
	PIC_Moves(s_moves);
	s_answer = s_moves ? "@stream 1 x3" : "@stream 1 x2";
	memset(lcd, 0, sizeof lcd);
	main_screen(o, m);
	for (unsigned tick = 0; tick < 3000u; tick++, s_now += 10.0) {
		if (tick == 900u)
			menu();
		else if (tick == 1100u)
			main_screen(o, m);
		else if (s_gap_at && tick * 10u == s_gap_at)   /* new colors at the top: the lost line has their palette */
			for (unsigned k = 0; k < 16u; k++)
				fill(k * 8u, 12, 8, 8, rgb(250, 60 + k * 12u, k * 8u));
		else if (tick < 900u || tick > 1100u) {
			if (!(tick % 4u))
				band(++o);
			seed = seed * 1103515245u + 12345u;
			m = (m + (seed >> 16) % 9u + 108u) % 112u;   /* a few pixels up or down */
			meter(m);
		}
		if (s_moves)
			shadow_check("the name");
		link_tick();
		if (!PIC_RichCheck()) {
			ok(0, "the palette's tables agree with the pixels, the held tiles' too");
			break;
		}
	}
	for (unsigned k = 0; k < 400u && PIC_Dirty(); k++, s_now += 10.0)   /* the screen stands still: the rest goes */
		link_tick();
	for (unsigned k = 0; k < 8u; k++, s_now += 10.0)
		link_tick();
	ok(!PIC_Dirty(), "everything went out");
	for (unsigned y = 0; y < 128u; y++)
		for (unsigned x = 0; x < 128u; x++)
			if (PIC_RichPixel((uint8_t)x, (uint8_t)y) != lcd[y][x]) {
				ok(0, "the shadow is the truth");
				y = x = 128u;
			}
	printf("@end %08X\n#stat holds %u breaks %u moves %u kept %u lost %u merged %u\n", truth(), PIC_RichHoldsMax(),
	       PIC_RichBreaks(), PIC_RichMoved(), PIC_RichMovesKept(), PIC_RichMovesLost(), PIC_RichMovesMerged());
	return fails != 0;
}
