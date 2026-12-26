/* Open-UV5R-Mini: the picture on the LCD, for the remote control. See app/monpic.h. */
#include "app/monpic.h"
#if SCREEN_PICTURE

#define TILES 256u
#define COLORS 16u

bool gPicOn;

#if defined(__PI32V2__)
/* Outside .bss, in the low RAM (firmware.ld .lowram), not cleared at start: s_ram below holds either picture's tables,
 * PIC_Start or PIC_StartRich fills its own part before gPicOn is set, and nothing reads or writes them while it is
 * false. */
#define PIC_RAM __attribute__((section(".lowram.pic")))
#else
#define PIC_RAM
#endif
/* One shadow at a time: the old one (4 of 16 colors a tile) or the rich one's tables (its pixels are in the 16 KB the
 * caller gave, PIC_StartRich). Each start fills its own part before it is used. */
#define RICH_REC 180u                    /* record bytes in one rich line: 240 base64 characters */
#define SNAPS 64u                        /* snapped colors remembered, so one drawn again is not searched for again */
#define POOL 2176u                       /* frames: bytes for tiles kept as their frame has them (hold[]) */
static union {
	struct {
		uint8_t  bits[TILES][16];
		uint16_t pal[TILES];             /* four bits for each of the pixel values 0-3 */
		uint32_t sent[TILES];            /* checksum of each tile as sent; 0 = send it whatever it is */
	} o;
	struct {
		uint16_t col[256];               /* RGB565 of each palette index 1-255; 0 is not a color */
		uint16_t uses[256];              /* pixels of each index on the screen; 0: free to take a new color */
		uint8_t  hash[512];              /* color to index, open addressing; 0 = empty */
		uint32_t sum[TILES];             /* checksum of each tile's colors as sent; 0 = send it */
		uint8_t  known[32];              /* bit i: the remote has index i's color */
		uint8_t  slot[256];              /* while a tile is encoded: index to its place in list[] */
		uint8_t  list[64];               /* the tile's indices, first seen first */
		uint8_t  seen[32];               /* bit i: index i is in list[] */
		uint8_t  rec[RICH_REC];          /* the line's records before base64 */
		uint16_t snapc[SNAPS];           /* colors that had to snap lately, and the index each became */
		uint8_t  snapi[SNAPS];
		uint8_t  snapn, snapw;           /* entries in use; the one to write next */
		uint8_t  pend[TILES / 8u];       /* frames: bit t: tile t is in the frame on its way and not sent yet */
		uint8_t  held[TILES / 8u];       /* bit t: and its pixels as the frame has them are in hold[] */
		uint8_t  one[64];                /* a held tile's indices again, 8 a row, while it is encoded */
		/* the held tiles one after another, each "t n list bits": n (1-16) indices first seen first, then 0, 1, 2
		 * or 4 bits a pixel into the list (n 1, 2, 3-4, 5-16; 0, 8, 16 or 32 bytes, pixel k at bit bpp * k, low
		 * bits first); n 0: 64 indices as they are. n | 0x80: gone (sent), its room taken back by hold_room */
		uint8_t  hold[POOL];
	} x;
} s_ram __attribute__((aligned(4))) PIC_RAM;
_Static_assert(sizeof s_ram.x <= sizeof s_ram.o, "the rich picture's tables fit in the old shadow's place");
#define s_bits s_ram.o.bits
#define s_pal  s_ram.o.pal
#define s_sent s_ram.o.sent
#define s_x    s_ram.x
static uint8_t  s_dirty[TILES / 8u];
static uint8_t  s_next;                  /* the tile to look at next, so a busy top doesn't keep the bottom waiting */
static uint16_t s_color[COLORS];         /* RGB565 */
static uint8_t  s_n, s_n_sent;           /* colours in use */
static uint16_t s_last;                  /* the last colour looked up, and its number */
static uint8_t  s_last_i;
static uint8_t  s_wx, s_wy, s_ww, s_wh, s_cx, s_cy;
static uint8_t *s_px;                    /* rich: one byte a pixel, y * 128 + x, a palette index; 0 = rich is off */
static bool     s_rich;
static uint16_t s_gn;                    /* rich: the next free palette index, 2-256 */
static uint8_t  s_free;                  /* rich: where the search for a free index goes on */
static uint16_t s_nfree;                 /* rich: indices below s_gn that no pixel has */
static bool     s_snap;                  /* rich: the last color looked up has no index of its own */
static uint16_t s_xlast;                 /* rich: the last color looked up, and its index */
static uint8_t  s_xlast_i;
/* Frames ("!pic s x2", app/monitor.c): a draw is what changes between two lines made (the main loop draws, then
 * MON_Pump makes lines). The tiles dirty when no frame is on its way become the next frame, sent top to bottom; a tile
 * of it that is drawn again before it went out is first kept as the frame has it (hold[]), so what the remote has when
 * the frame's end goes out is the screen at that draw. A tile that cannot be kept (hold[] full) breaks the frame: at
 * the next line it takes in every tile changed since and ends at that draw. */
static bool     s_frames;                /* frame ends asked for */
static bool     s_open;                  /* a frame is on its way: its tiles are in pend[] */
static bool     s_drew;                  /* a pixel changed since the last line was made */
static bool     s_owe;                   /* the frame's end did not fit in its line: first in the next one */
static bool     s_broke;                 /* a tile of the open frame changed and could not be kept */
static bool     s_any;                   /* the open frame sent a tile (one that sent nothing needs no end) */
static uint8_t  s_draws, s_fno;          /* draws that changed a pixel, the low 8 bits; the open frame's */
static uint16_t s_nhold;                 /* tiles held (all 256 can be) */
static uint16_t s_hold_n;                /* bytes of hold[] in use, gone ones too */
static uint16_t s_npend;                 /* tiles in pend[] */
/* Moves ("!pic s x3", PIC_Moves): a rectangle whose pixels go left (a name that scrolls, PIC_Scroll) moves in the
 * shadow at once and in the remote's picture by a record "82 x y w h d", so only the tiles whose pixels are not just
 * moved go out (2.6 a step of a scrolling name instead of 43). A record goes out only between frames, after the end of
 * the one on its way and before the next one's first tile, so a frame never has half a move. Until it goes it waits in
 * s_mv[]. The remote's picture "after" is what it will have once the open frame has ended and the moves waiting are
 * done. s_stale[t] bit c: column c of tile t may differ there from the shadow (set when the shadow's pixel changes,
 * cleared for the frame's tiles when it opens: it sends them as they are then; a move moves the bits with the pixels).
 * A tile a move changes whose bits are then all clear is as the shadow has it after, and its checksum is known: in
 * s_x.sum[] for a tile not in the open frame, in s_aft[] for one that goes out in it (into s_x.sum[] once it has gone
 * out, tile_done). Any other is sent again. By columns, not tiles: the name's newest column is stale while a slow frame
 * is on its way, and moving with the name it spoils a pixel a step, not a tile. */
#define MOVES  16u                       /* moves waiting at most; then one adds to the last of its rectangle */
#define AFTERS 96u                       /* tiles of the open frame that a move waiting changes (two names) */
static uint8_t  s_mv[MOVES][5];          /* x y w h d, the oldest first */
static uint8_t  s_aft_t[AFTERS];         /* such a tile, and its checksum after the moves */
static uint32_t s_aft_s[AFTERS];
static uint8_t  s_stale[TILES];          /* bit c: column c of the tile may differ after (only with moves on) */
static uint8_t  s_mvn, s_aftn;           /* in use */
static bool     s_moves;                 /* moves asked for (x3) */
static bool     s_mvend;                 /* a move went out after the last end of frame: the next end is due */
#ifdef PIC_TEST
static unsigned s_breaks, s_holds_max, s_defs, s_moved, s_mv_kept, s_mv_lost, s_mv_merged;
#endif

static bool bit(const uint8_t *m, unsigned t) { return m[t >> 3] >> (t & 7u) & 1u; }
static void frame_reset(bool release);

static uint32_t apart(uint16_t a, uint16_t b)
{
	int r = (a >> 11) - (b >> 11), g = ((a >> 5) & 63) - ((b >> 5) & 63), l = (a & 31) - (b & 31);
	return (uint32_t)(4 * r * r + g * g + 4 * l * l);
}

static uint8_t color_no(uint16_t c)
{
	uint8_t best = 0;

	if (c == s_last)
		return s_last_i;
	for (uint8_t i = 0; i < s_n; i++)
		if (s_color[i] == c) {
			best = i;
			goto found;
		}
	if (s_n < COLORS) {
		s_color[s_n] = c;
		best = s_n++;
	} else {
		uint32_t d = apart(s_color[0], c), e;
		for (uint8_t i = 1; i < s_n; i++)
			if ((e = apart(s_color[i], c)) < d) {
				d = e;
				best = i;
			}
	}
found:
	s_last = c;
	s_last_i = best;
	return best;
}

static uint8_t pal(uint8_t t, uint8_t v) { return (uint8_t)(s_pal[t] >> (4u * v) & 15u); }

/* is pixel value v in the tile at all, leaving byte skip's bits mask out? */
static bool has(const uint8_t *b, uint8_t v, unsigned skip, uint8_t mask)
{
	for (unsigned i = 0; i < 16u; i++) {
		uint8_t x = (uint8_t)(b[i] ^ (v * 0x55u));    /* 00 where it is v */
		if (i == skip)
			x |= mask;
		if (~(x | x >> 1) & 0x55u)
			return true;
	}
	return false;
}

static void pixel(uint8_t x, uint8_t y, uint8_t c)
{
	uint8_t t, *b, sh, v;

	if (x > 127u || y > 127u)
		return;
	t = (uint8_t)((y >> 3) * 16u + (x >> 3));
	b = &s_bits[t][(y & 7u) * 2u + ((x >> 2) & 1u)];
	sh = (uint8_t)((x & 3u) * 2u);
	if (pal(t, *b >> sh & 3u) == c)
		return;
	for (v = 0; v < 4u && pal(t, v) != c; v++)
		;
	if (v == 4u) {                       /* a value none of the tile's pixels has now becomes this colour */
		for (v = 0; v < 4u && has(s_bits[t], v, (unsigned)(b - s_bits[t]), (uint8_t)(3u << sh)); v++)
			;
		if (v < 4u)
			s_pal[t] = (uint16_t)((s_pal[t] & ~(15u << (4u * v))) | (unsigned)c << (4u * v));
		else {                           /* a fifth colour: the nearest */
			v = 0;
			for (uint8_t i = 1; i < 4u; i++)
				if (apart(s_color[pal(t, i)], s_color[c]) < apart(s_color[pal(t, v)], s_color[c]))
					v = i;
		}
	}
	*b = (uint8_t)((*b & ~(3u << sh)) | (unsigned)v << sh);
	s_dirty[t >> 3] |= (uint8_t)(1u << (t & 7u));
}

void PIC_All(void)
{
	if (s_rich) {
		frame_reset(true);               /* frames: every tile is the next frame */
		for (unsigned i = 0; i < sizeof s_dirty; i++)
			s_dirty[i] = 0xFF;
		for (unsigned t = 0; t < TILES; t++)
			s_stale[t] = 0xFF;
		for (unsigned t = 0; t < TILES; t++)
			s_x.sum[t] = 0;
		for (unsigned i = 0; i < sizeof s_x.known; i++)
			s_x.known[i] = 0;
		s_next = 0;
		return;
	}
	for (unsigned i = 0; i < sizeof s_dirty; i++)
		s_dirty[i] = 0xFF;
	for (unsigned t = 0; t < TILES; t++)
		s_sent[t] = 0;
	s_n_sent = 0;
	s_next = 0;
}

void PIC_Start(void)
{
	s_rich = false;
	s_px = 0;
	s_frames = s_moves = false;
	frame_reset(false);
	for (unsigned t = 0; t < TILES; t++) {
		s_pal[t] = 0;
		for (unsigned i = 0; i < 16u; i++)
			s_bits[t][i] = 0;
	}
	s_color[0] = s_last = 0;
	s_last_i = 0;
	s_n = 1;
	s_ww = s_wh = 0;
	PIC_All();
	gPicOn = true;
}

void PIC_Stop(void)
{
	gPicOn = false;
	s_rich = false;
	s_px = 0;
	s_frames = s_moves = false;
	frame_reset(false);
}

static uint8_t look(uint16_t c);

/* n pixels of the rich picture no longer have index o: o may be free now */
static void rich_drop(uint8_t o, unsigned n)
{
	s_x.uses[o] = (uint16_t)(s_x.uses[o] - n);
	if (!s_x.uses[o]) {
		if (!s_nfree++)
			s_x.snapn = s_x.snapw = 0;   /* the colors that had to snap may get an index of their own now */
		if (s_snap) {
			s_snap = false;
			s_xlast = s_x.col[s_xlast_i];
		}
	}
}

static void rich_add(uint8_t i, unsigned n)
{
	if (!s_x.uses[i])
		s_nfree--;
	s_x.uses[i] = (uint16_t)(s_x.uses[i] + n);
}

/* n pixels of the rich picture change from index o to index i: o may be free now */
static void rich_count(uint8_t o, uint8_t i, unsigned n)
{
	rich_drop(o, n);
	rich_add(i, n);
}

static unsigned hold_bpp(unsigned n) { return n < 2u ? 0u : n < 3u ? 1u : n < 5u ? 2u : 4u; }

static unsigned hold_size(unsigned n) { n &= 0x7Fu; return n ? 2u + n + 8u * hold_bpp(n) : 66u; }

/* room for need bytes at the end of hold[], the gone tiles' room taken back if it has to be */
static bool hold_room(unsigned need)
{
	unsigned r = 0, w = 0;

	if (s_hold_n + need <= POOL)
		return true;
	while (r < s_hold_n) {
		unsigned k = hold_size(s_x.hold[r + 1u]);
		if (!(s_x.hold[r + 1u] & 0x80u)) {           /* the copy can write over hold[r + 1] */
			for (unsigned j = 0; j < k; j++)
				s_x.hold[w + j] = s_x.hold[r + j];
			w += k;
		}
		r += k;
	}
	s_hold_n = (uint16_t)w;
	return s_hold_n + need <= POOL;
}

/* frames: tile t is about to change. One of the open frame not sent yet is kept as it is first, its indices counted
 * as in use (so none of them gets another color while it waits) */
static void rich_hold(unsigned t)
{
	const uint8_t *p = &s_px[(t >> 4) * 1024u + (t & 15u) * 8u];
	uint8_t list[16], cnt[16], *h;
	unsigned n = 0, bpp;

	if (!bit(s_x.pend, t) || bit(s_x.held, t) || s_broke)
		return;
	for (unsigned k = 0; k < 64u && n <= 16u; k++) {
		uint8_t i = p[(k >> 3) * 128u + (k & 7u)];
		unsigned v = 0;
		while (v < n && list[v] != i)
			v++;
		if (v == n) {
			if (n == 16u) {
				n = 17u;                 /* more than a list keeps: the indices as they are */
				break;
			}
			list[n] = i;
			cnt[n++] = 0;
		}
		cnt[v]++;
	}
	if (n > 16u)
		n = 0;
	if (!hold_room(hold_size(n))) {
		s_broke = true;
		return;
	}
	h = &s_x.hold[s_hold_n];
	h[0] = (uint8_t)t;
	h[1] = (uint8_t)n;
	if (!n) {
		for (unsigned k = 0; k < 64u; k++) {
			h[2u + k] = p[(k >> 3) * 128u + (k & 7u)];
			rich_add(h[2u + k], 1u);
		}
	} else {
		uint8_t *b = h + 2u + n;
		bpp = hold_bpp(n);
		for (unsigned v = 0; v < n; v++) {
			h[2u + v] = list[v];
			rich_add(list[v], cnt[v]);
		}
		for (unsigned k = 0; k < 8u * bpp; k++)
			b[k] = 0;
		for (unsigned k = 0; bpp && k < 64u; k++) {
			uint8_t i = p[(k >> 3) * 128u + (k & 7u)];
			unsigned v = 0;
			while (list[v] != i)
				v++;
			b[bpp * k >> 3] = (uint8_t)(b[bpp * k >> 3] | v << (bpp * k & 7u));
		}
	}
	s_hold_n = (uint16_t)(s_hold_n + hold_size(n));
	s_nhold++;
	s_x.held[t >> 3] |= (uint8_t)(1u << (t & 7u));
#ifdef PIC_TEST
	if (s_nhold > s_holds_max)
		s_holds_max = s_nhold;
#endif
}

/* the held tile at hold[at]: its indices into one[] (8 a row) */
static void hold_px(unsigned at)
{
	const uint8_t *h = &s_x.hold[at];
	unsigned n = h[1] & 0x7Fu, bpp = hold_bpp(n);

	for (unsigned k = 0; k < 64u; k++)
		s_x.one[k] = !n ? h[2u + k] : h[2u + (bpp ? (h[2u + n + (bpp * k >> 3)] >> (bpp * k & 7u)) & ((1u << bpp) - 1u) : 0u)];
}

/* where tile t is held; POOL: nowhere. That would be held[] and hold[] out of step, which no path makes: its held
 * bit goes and the frame ends at a later draw (s_broke), rather than a walk past the pool */
static unsigned hold_of(unsigned t)
{
	for (unsigned at = 0; at < s_hold_n; at += hold_size(s_x.hold[at + 1u]))
		if (s_x.hold[at] == t && !(s_x.hold[at + 1u] & 0x80u))
			return at;
	s_x.held[t >> 3] = (uint8_t)(s_x.held[t >> 3] & ~(1u << (t & 7u)));
	s_broke = true;
	return POOL;
}

/* the held tile at hold[at] is gone: its pixels no longer count */
static void hold_drop(unsigned at)
{
	unsigned t = s_x.hold[at];

	hold_px(at);
	for (unsigned k = 0; k < 64u; k++)
		rich_drop(s_x.one[k], 1u);
	s_x.held[t >> 3] = (uint8_t)(s_x.held[t >> 3] & ~(1u << (t & 7u)));
	s_x.hold[at + 1u] |= 0x80u;
	if (!--s_nhold)
		s_hold_n = 0;
}

/* the moves waiting will not go out: the tiles they changed go again, whatever the remote has there */
static void moves_drop(void)
{
	for (unsigned k = 0; k < s_mvn; k++) {
		const uint8_t *m = s_mv[k];
		for (unsigned ty = m[1] >> 3; ty <= (m[1] + m[3] - 1u) >> 3; ty++)
			for (unsigned tx = m[0] >> 3; tx <= (m[0] + m[2] - 1u) >> 3; tx++) {   /* all of it: moves add up */
				unsigned t = ty * 16u + tx;
				s_x.sum[t] = 0;
				s_dirty[t >> 3] |= (uint8_t)(1u << (t & 7u));
			}
	}
#ifdef PIC_TEST
	s_mv_lost += s_mvn;
#endif
	s_mvn = s_aftn = 0;
}

/* no frame on its way; release: the holds' pixels stop counting (the rich tables are in use), and the moves waiting
 * are dropped, their tiles to send */
static void frame_reset(bool release)
{
	for (unsigned at = 0; release && s_nhold && at < s_hold_n; at += hold_size(s_x.hold[at + 1u]))
		if (!(s_x.hold[at + 1u] & 0x80u))
			hold_drop(at);
	if (release)
		moves_drop();
	s_mvn = s_aftn = 0;
	s_nhold = 0;
	s_hold_n = 0;
	s_npend = 0;
	s_open = s_owe = s_broke = s_any = s_mvend = false;
}

/* a pixel of the rich picture changes to index i: its tile is to send */
static void rich_set(uint8_t *p, uint8_t i, unsigned x, unsigned y)
{
	unsigned t = (y >> 3) * 16u + (x >> 3);

	if (s_open)
		rich_hold(t);
	rich_count(*p, i, 1u);
	*p = i;
	s_dirty[t >> 3] |= (uint8_t)(1u << (t & 7u));
	if (s_moves)
		s_stale[t] |= (uint8_t)(1u << (x & 7u));
	s_drew = true;
}

/* the rectangle x..x1-1, y..y1-1 becomes index i: by runs of one old index, each counted once */
static void rich_fill(unsigned x, unsigned y, unsigned x1, unsigned y1, uint8_t i)
{
	for (unsigned j = y; j < y1; j++) {
		uint8_t *row = &s_px[j << 7];
		unsigned k = x, a, t;

		while (k < x1) {
			uint8_t o = row[k];
			if (o == i) {
				k++;
				continue;
			}
			for (a = k; k < x1 && row[k] == o; k++)
				;
			for (t = (j >> 3) * 16u + (a >> 3); t <= (j >> 3) * 16u + ((k - 1u) >> 3); t++) {
				if (s_open)
					rich_hold(t);            /* before its pixels change */
				s_dirty[t >> 3] |= (uint8_t)(1u << (t & 7u));
				if (s_moves) {               /* its columns in the run */
					unsigned c0 = (t & 15u) * 8u, lo = a > c0 ? a - c0 : 0u, hi = k - c0 < 8u ? k - c0 : 8u;
					s_stale[t] |= (uint8_t)((0xFFu << lo) & (0xFFu >> (8u - hi)));
				}
			}
			for (t = a; t < k; t++)
				row[t] = i;
			rich_count(o, i, k - a);
			s_drew = true;
		}
	}
}

void PIC_Window(uint8_t x, uint8_t y, uint8_t w, uint8_t h)
{
	s_wx = x;
	s_wy = y;
	s_ww = w;
	s_wh = h;
	s_cx = s_cy = 0;
}

void PIC_Push(uint16_t color)
{
	if (s_cy >= s_wh)
		return;
	if (s_rich) {
		unsigned x = (unsigned)s_wx + s_cx, y = (unsigned)s_wy + s_cy;
		if (x < 128u && y < 128u) {
			uint8_t i = look(color), *p = &s_px[y << 7 | x];
			if (*p != i)
				rich_set(p, i, x, y);
		}
		if (++s_cx >= s_ww) {
			s_cx = 0;
			s_cy++;
		}
		return;
	}
	pixel((uint8_t)(s_wx + s_cx), (uint8_t)(s_wy + s_cy), color_no(color));
	if (++s_cx >= s_ww) {
		s_cx = 0;
		s_cy++;
	}
}

void PIC_Fill(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint16_t color)
{
	if (s_rich) {
		uint8_t i = look(color);
		rich_fill(x, y, (unsigned)x + w < 128u ? (unsigned)x + w : 128u, (unsigned)y + h < 128u ? (unsigned)y + h : 128u, i);
		return;
	}
	uint8_t c = color_no(color);
	unsigned x1 = (unsigned)x + w < 128u ? (unsigned)x + w : 128u, y1 = (unsigned)y + h < 128u ? (unsigned)y + h : 128u;

	for (unsigned ty = y & ~7u; ty < y1; ty += 8u)
		for (unsigned tx = x & ~7u; tx < x1; tx += 8u) {
			unsigned ax = tx > x ? tx : x, bx = tx + 8u < x1 ? tx + 8u : x1;
			unsigned ay = ty > y ? ty : y, by = ty + 8u < y1 ? ty + 8u : y1;
			unsigned t = ty * 2u + (tx >> 3);

			if (bx - ax == 8u && by - ay == 8u) {    /* a whole tile */
				for (unsigned i = 0; i < 16u; i++)
					s_bits[t][i] = 0;
				s_pal[t] = (uint16_t)(c * 0x1111u);
				s_dirty[t >> 3] |= (uint8_t)(1u << (t & 7u));
				continue;
			}
			for (unsigned j = ay; j < by; j++)
				for (unsigned i = ax; i < bx; i++)
					pixel((uint8_t)i, (uint8_t)j, c);
		}
}

bool PIC_Dirty(void)
{
	if (s_owe || s_mvn || s_mvend)       /* frames: the end of one is still to go, or a move or its end */
		return true;
	for (unsigned i = 0; i < sizeof s_dirty; i++)
		if (s_dirty[i])
			return true;
	return false;
}

static char *hexd(char *o, unsigned v, unsigned n)
{
	while (n--)
		*o++ = "0123456789ABCDEF"[v >> (4u * n) & 15u];
	return o;
}

bool PIC_NewColors(void) { return !s_rich && s_n != s_n_sent; }

void PIC_PaletteLine(char *o)
{
	s_n_sent = s_n;
	*o++ = 'p';
	for (unsigned i = 0; i < s_n; i++)
		o = hexd(o, s_color[i], 4);
	*o = 0;
}

static char *b64(char *o, const uint8_t *b, unsigned n)
{
	static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

	for (unsigned i = 0; i < n; i += 3u) {
		uint32_t v = (uint32_t)b[i] << 16 | (i + 1u < n ? (uint32_t)b[i + 1u] << 8 : 0u) | (i + 2u < n ? b[i + 2u] : 0u);
		*o++ = B64[v >> 18 & 63u];
		*o++ = B64[v >> 12 & 63u];
		if (i + 1u < n)
			*o++ = B64[v >> 6 & 63u];
		if (i + 2u < n)
			*o++ = B64[v & 63u];
	}
	return o;
}

/* the tile as one bit a pixel when it has two colours; false: more */
static bool two(unsigned t, uint8_t *c0, uint8_t *c1, uint8_t out[8])
{
	uint8_t a = pal((uint8_t)t, s_bits[t][0] & 3u), z = a;

	for (unsigned i = 0; i < 64u; i++) {
		uint8_t c = pal((uint8_t)t, s_bits[t][i / 4u] >> (i % 4u * 2u) & 3u);
		if (!(i & 7u))
			out[i >> 3] = 0;
		if (c == a)
			continue;
		if (z == a)
			z = c;
		else if (c != z)
			return false;
		out[i >> 3] |= (uint8_t)(1u << (i & 7u));
	}
	*c0 = a;
	*c1 = z;
	return true;
}

static uint32_t tile_sum(unsigned t)
{
	uint32_t h = 2166136261u ^ s_pal[t];

	for (unsigned i = 0; i < 16u; i++)
		h = (h ^ s_bits[t][i]) * 16777619u;
	return h ? h : 1u;
}

bool PIC_TileLine(char *o, unsigned max, unsigned *tiles, bool small)
{
	char *start = o;

	*o++ = 't';
	for (unsigned k = 0; k < TILES && *tiles && (unsigned)(o - start) + 30u <= max; k++) {
		unsigned t = s_next;
		const uint8_t *b = s_bits[t];
		uint8_t first, second, one[8];
		uint32_t sum;

		s_next++;                            /* 0 after 255 */
		if (!(s_dirty[t >> 3] >> (t & 7u) & 1u))
			continue;
		s_dirty[t >> 3] = (uint8_t)(s_dirty[t >> 3] & ~(1u << (t & 7u)));
		sum = tile_sum(t);
		if (s_sent[t] == sum)
			continue;
		s_sent[t] = sum;
		*o++ = ' ';
		o = hexd(o, t, 2);
		if (two(t, &first, &second, one)) {
			if (first == second) {
				o = hexd(o, first, 1);
				continue;
			}
			if (small) {
				(*tiles)--;
				o = hexd(hexd(o, second, 1), first, 1);
				o = b64(o, one, 8);
				continue;
			}
		}
		(*tiles)--;
		o = hexd(o, s_pal[t], 4);
		o = b64(o, b, 16);
	}
	*o = 0;
	return o - start > 1;
}

/* ------------------------------------------------------------------------------------------- the rich picture
 * "!pic s x" (app/monpic.h): every pixel as a palette index, up to 255 true colors. */
static unsigned slot_of(uint16_t c) { return (unsigned)((uint32_t)c * 40503u >> 7) & 511u; }

static void hash_put(uint16_t c, uint8_t i)
{
	unsigned h = slot_of(c);

	while (s_x.hash[h])
		h = (h + 1u) & 511u;
	s_x.hash[h] = i;
}

/* a color leaves the table: the entries after it in its run move up (deletion for linear probing) */
static void hash_drop(uint16_t c, uint8_t i)
{
	unsigned h = slot_of(c), j;

	while (s_x.hash[h] != i)
		h = (h + 1u) & 511u;
	s_x.hash[h] = 0;
	for (j = (h + 1u) & 511u; s_x.hash[j]; j = (j + 1u) & 511u) {
		unsigned home = slot_of(s_x.col[s_x.hash[j]]);
		if (((j - home) & 511u) >= ((j - h) & 511u)) {   /* its home is at or before the hole: it may move there */
			s_x.hash[h] = s_x.hash[j];
			s_x.hash[j] = 0;
			h = j;
		}
	}
}

#ifdef PIC_TEST
static unsigned s_snaps, s_scans;
unsigned PIC_RichSnaps(void) { return s_snaps; }
unsigned PIC_RichScans(void) { return s_scans; }
#endif

/* color to palette index. A new color takes the next index; with all 255 taken, one no pixel has any more (its old
 * color has left the screen). The remote turns indices into colors as each tile comes, so an index may be given
 * another color: it is defined again before its next use (known[]). Tiles are compared by their colors, not their
 * indices (rich_sum). No index free: the nearest color there is. */
static uint8_t look(uint16_t c)
{
	unsigned h, k;

	if (c == s_xlast)
		return s_xlast_i;
	for (h = slot_of(c); (k = s_x.hash[h]) != 0; h = (h + 1u) & 511u)
		if (s_x.col[k] == c) {
			s_snap = false;
			goto found;
		}
	if (s_gn < 256u) {
		k = s_gn++;
		s_nfree++;                       /* no pixel has it yet */
	} else {
		for (k = s_nfree ? 0u : 255u; k < 255u; k++) {   /* from where the last search ended: the next free one */
			s_free = (uint8_t)(s_free % 255u + 1u);
			if (!s_x.uses[s_free])
				break;
		}
		if (k == 255u) {                 /* none: the nearest, remembered until an index is free again (rich_count) */
			for (h = 0; h < s_x.snapn && s_x.snapc[h] != c; h++)
				;
			if (h < s_x.snapn)
				k = s_x.snapi[h];
			else {
				uint32_t d = apart(s_x.col[1], c), e;
				k = 1;
				for (unsigned i = 2; i < 256u; i++)
					if ((e = apart(s_x.col[i], c)) < d) {
						d = e;
						k = i;
					}
				s_x.snapc[s_x.snapw] = c;
				s_x.snapi[s_x.snapw] = (uint8_t)k;
				s_x.snapw = (uint8_t)((s_x.snapw + 1u) % SNAPS);
				if (s_x.snapn < SNAPS)
					s_x.snapn++;
#ifdef PIC_TEST
				s_scans++;
#endif
			}
			s_snap = true;
#ifdef PIC_TEST
			s_snaps++;
#endif
			goto found;
		}
		k = s_free;
		hash_drop(s_x.col[k], (uint8_t)k);
		for (h = slot_of(c); s_x.hash[h]; h = (h + 1u) & 511u)
			;
	}
	s_x.col[k] = c;
	s_x.hash[h] = (uint8_t)k;
	s_x.known[k >> 3] = (uint8_t)(s_x.known[k >> 3] & ~(1u << (k & 7u)));
	s_snap = false;
found:
	s_xlast = c;
	s_xlast_i = (uint8_t)k;
	return (uint8_t)k;
}

void PIC_StartRich(uint8_t *frame)
{
	s_px = frame;
	for (unsigned k = 0; k < 128u * 128u; k++)
		frame[k] = 1;
	for (unsigned i = 0; i < sizeof s_x.hash; i++)
		s_x.hash[i] = 0;
	for (unsigned i = 0; i < 256u; i++)
		s_x.uses[i] = 0;
	s_x.col[1] = 0;                        /* black */
	s_x.uses[1] = 128u * 128u;
	hash_put(0, 1);
	s_gn = 2;
	s_free = 0;
	s_nfree = 0;
	s_xlast = 0;
	s_xlast_i = 1;
	s_snap = false;
	s_x.snapn = s_x.snapw = 0;
	s_ww = s_wh = 0;
	s_frames = s_moves = false;
	frame_reset(false);
	for (unsigned i = 0; i < sizeof s_x.pend; i++)
		s_x.pend[i] = s_x.held[i] = 0;
	s_rich = true;
	PIC_All();
	gPicOn = true;
}

bool PIC_Rich(void) { return s_rich; }

void PIC_Frames(bool on)
{
	if (!s_rich || s_frames == on)
		return;
	frame_reset(true);
	s_frames = on;
	s_moves = false;
}

bool PIC_FramesOn(void) { return s_rich && s_frames; }

void PIC_ScratchLost(void)
{
	if (s_rich) {
		s_rich = false;
		s_px = 0;
		gPicOn = false;
		s_frames = s_moves = false;
		frame_reset(false);
	}
}

/* a tile's pixels: its first, and the bytes from one row to the next */
static const uint8_t *tile_px(unsigned t, unsigned *w)
{
	if (s_open && bit(s_x.held, t)) {    /* as its frame has it */
		unsigned at = hold_of(t);
		if (at < POOL) {
			hold_px(at);
			*w = 8u;
			return s_x.one;
		}
	}
	*w = 128u;
	return &s_px[(t >> 4) * 1024u + (t & 15u) * 8u];
}

/* of the tile's colors, as an index may have had another color when it was sent */
static uint32_t rich_sum(const uint8_t *p, unsigned w)
{
	uint32_t h = 2166136261u;

	for (unsigned r = 0; r < 8u; r++, p += w)
		for (unsigned x = 0; x < 8u; x++)
			h = (h ^ s_x.col[p[x]]) * 16777619u;
	return h ? h : 1u;
}

/* the tile's indices into list[] (first seen first) and slot[]; their count */
static unsigned rich_list(const uint8_t *p, unsigned w)
{
	unsigned n = 0;

	for (unsigned i = 0; i < sizeof s_x.seen; i++)
		s_x.seen[i] = 0;
	for (unsigned r = 0; r < 8u; r++, p += w)
		for (unsigned x = 0; x < 8u; x++) {
			uint8_t i = p[x];
			if (!(s_x.seen[i >> 3] >> (i & 7u) & 1u)) {
				s_x.seen[i >> 3] |= (uint8_t)(1u << (i & 7u));
				s_x.slot[i] = (uint8_t)n;
				s_x.list[n++] = i;
			}
		}
	return n;
}

static bool known(uint8_t i) { return s_x.known[i >> 3] >> (i & 7u) & 1u; }

/* palette records for the list's unknown indices, at most room bytes of them; the bytes written */
static unsigned rich_defs(uint8_t *o, unsigned n, unsigned room)
{
	unsigned w = 0;

	for (unsigned k = 0; k < n && w + 4u <= room; k++) {
		uint8_t i = s_x.list[k];
		if (known(i))
			continue;
		o[w++] = 0x80;
		o[w++] = i;
		o[w++] = (uint8_t)(s_x.col[i] >> 8);
		o[w++] = (uint8_t)s_x.col[i];
		s_x.known[i >> 3] |= (uint8_t)(1u << (i & 7u));
#ifdef PIC_TEST
		s_defs++;
#endif
	}
	return w;
}

/* bits a pixel for n colors; 8: the raw record */
static unsigned rich_bpp(unsigned n) { return n < 2u ? 0u : n < 3u ? 1u : n < 5u ? 2u : n < 9u ? 3u : n < 17u ? 4u : 8u; }

static unsigned rich_size(unsigned n) { return n <= 16u ? 2u + n + 8u * rich_bpp(n) : 66u; }

/* the tile record (rich_size bytes) */
static void rich_tile(uint8_t *o, unsigned t, const uint8_t *p, unsigned w, unsigned n)
{
	unsigned bpp = rich_bpp(n);
	uint8_t *d;

	if (n > 16u) {
		*o++ = 0x10;
		*o++ = (uint8_t)t;
		for (unsigned r = 0; r < 8u; r++, p += w)
			for (unsigned x = 0; x < 8u; x++)
				*o++ = p[x];
		return;
	}
	*o++ = (uint8_t)(n - 1u);
	*o++ = (uint8_t)t;
	for (unsigned k = 0; k < n; k++)
		*o++ = s_x.list[k];
	d = o;
	for (unsigned k = 0; k < 8u * bpp; k++)
		d[k] = 0;
	for (unsigned r = 0; r < 8u; r++, p += w) {
		uint32_t b = 0;
		for (unsigned x = 0; x < 8u; x++) {
			unsigned v = s_x.slot[p[x]];
			if (bpp == 1u)
				d[r] |= (uint8_t)(v << x);
			else if (bpp == 2u)
				d[2u * r + (x >> 2)] |= (uint8_t)(v << 2u * (x & 3u));
			else if (bpp == 3u)
				b |= (uint32_t)v << 3u * x;
			else if (bpp == 4u)
				d[4u * r + (x >> 1)] |= (uint8_t)(v << 4u * (x & 1u));
		}
		if (bpp == 3u) {
			d[3u * r] = (uint8_t)b;
			d[3u * r + 1u] = (uint8_t)(b >> 8);
			d[3u * r + 2u] = (uint8_t)(b >> 16);
		}
	}
}

/* frames: the dirty tiles are the next frame, from the top; false: none */
static bool frame_open(void)
{
	unsigned n = 0, low = TILES;

	for (unsigned t = 0; t < TILES; t++)
		if (bit(s_dirty, t)) {
			n++;
			if (low == TILES)
				low = t;
		}
	if (!n)
		return false;
	for (unsigned i = 0; i < sizeof s_x.pend; i++)
		s_x.pend[i] = s_dirty[i];
	for (unsigned t = 0; t < TILES; t++)
		if (bit(s_dirty, t))
			s_stale[t] = 0;              /* the remote gets it as it is now */
	s_npend = (uint16_t)n;
	s_open = true;
	s_any = s_mvend;                     /* a move went out before it: its end is due even if no tile is */
	s_mvend = false;
	s_fno = s_draws;
	s_next = (uint8_t)low;
	return true;
}

/* frames: a tile of the open frame changed and could not be kept. The frame now ends at this draw: the holds go (the
 * screen is newer than them) and every tile changed since it began is in it. It goes on from s_next, round the screen:
 * from the top again, a screen that keeps moving more than one sweep takes never sent its bottom */
static void frame_again(void)
{
	frame_reset(true);
	s_npend = 0;
	for (unsigned t = 0; t < TILES; t++) {
		if (bit(s_dirty, t))
			s_x.pend[t >> 3] |= (uint8_t)(1u << (t & 7u));
		if (bit(s_x.pend, t)) {
			s_npend++;
			s_stale[t] = 0;              /* it goes as it is now (no holds) */
		}
	}
	s_open = s_npend != 0;
	s_any = true;                        /* tiles of it may have gone out already */
	s_fno = s_draws;
#ifdef PIC_TEST
	s_breaks++;
#endif
}

/* the tile went out (or did not need to): it is no longer dirty, unless only its held copy did */
static void tile_done(unsigned t)
{
	if (s_frames) {
		bool after = false;
		s_x.pend[t >> 3] = (uint8_t)(s_x.pend[t >> 3] & ~(1u << (t & 7u)));
		s_npend--;
		for (unsigned a = 0; a < s_aftn; a++)
			if (s_aft_t[a] == t) {       /* a move waiting changes it: what the remote will have after it */
				s_x.sum[t] = s_aft_s[a];
				s_aftn--;
				s_aft_t[a] = s_aft_t[s_aftn];
				s_aft_s[a] = s_aft_s[s_aftn];
				after = true;            /* and it is looked at again in the next frame */
				break;
			}
		if (bit(s_x.held, t)) {
			unsigned at = hold_of(t);
			if (at < POOL)
				hold_drop(at);
			return;
		}
		if (after)
			return;
	}
	s_dirty[t >> 3] = (uint8_t)(s_dirty[t >> 3] & ~(1u << (t & 7u)));
}

/* frames: the open frame's last tile went out. Its end "81 N" if it sent anything; *o: where it goes, room: bytes left */
static void frame_close(uint8_t *rec, unsigned *o, unsigned room)
{
	s_open = false;
	if (!s_any)
		return;
	if (room - *o >= 2u) {
		rec[(*o)++] = 0x81;
		rec[(*o)++] = s_fno;
	} else
		s_owe = true;
}

/* frames: the moves waiting, as many as room has; false: some are still to go */
static bool moves_out(uint8_t *rec, unsigned *o, unsigned room)
{
	unsigned k = 0;

	for (; k < s_mvn && room - *o >= 6u; k++) {
		rec[(*o)++] = 0x82;
		for (unsigned i = 0; i < 5u; i++)
			rec[(*o)++] = s_mv[k][i];
		s_mvend = true;
#ifdef PIC_TEST
		s_moved++;
#endif
	}
	for (unsigned j = k; j < s_mvn; j++)
		for (unsigned i = 0; i < 5u; i++)
			s_mv[j - k][i] = s_mv[j][i];
	s_mvn = (uint8_t)(s_mvn - k);
	return !s_mvn;
}

static uint32_t live_sum(unsigned t) { return rich_sum(&s_px[(t >> 4) * 1024u + (t & 15u) * 8u], 128u); }

/* frames: tile t of the remote's picture will have the colors whose checksum is sum (0: not known, it is sent again)
 * once the open frame has ended and the moves waiting are done */
static void remote_will(unsigned t, uint32_t sum)
{
	if (s_open && bit(s_x.pend, t)) {    /* it goes out in the frame first: then it has sum (tile_done) */
		unsigned k = 0;
		while (k < s_aftn && s_aft_t[k] != t)
			k++;
		if (k == s_aftn) {               /* room checked by the caller */
			s_aft_t[k] = (uint8_t)t;
			s_aftn++;
		}
		s_aft_s[k] = sum;
	} else {
		s_x.sum[t] = sum;
		if (!sum)
			s_dirty[t >> 3] |= (uint8_t)(1u << (t & 7u));
	}
}

static bool tiles_meet(const uint8_t *m, unsigned tx0, unsigned tx1, unsigned ty0, unsigned ty1)
{
	return (unsigned)m[0] >> 3 <= tx1 && ((unsigned)m[0] + m[2] - 1u) >> 3 >= tx0 && (unsigned)m[1] >> 3 <= ty1
	       && ((unsigned)m[1] + m[3] - 1u) >> 3 >= ty0;
}

bool PIC_Scroll(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint8_t d)
{
	uint8_t col[128];
	unsigned tx0 = x >> 3, tx1, txd, ty0 = y >> 3, ty1, need = 0, at = s_mvn, edge = 128u, x1 = (unsigned)x + w;
	bool any = false;

	if (!s_rich || !s_frames || !s_moves || s_broke || !h || !d || d >= w || x1 > 128u || (unsigned)y + h > 128u)
		return false;
	tx1 = (x1 - 1u) >> 3;
	txd = (x1 - d - 1u) >> 3;            /* the last tile column a pixel moves into */
	ty1 = ((unsigned)y + h - 1u) >> 3;
	if (s_mvn == MOVES) {
		/* none left: added to the last move of the same rectangle, if no move after it meets it. The two make one
		 * of their sum, which is the two after each other except in its last columns (the one's last d stay, the
		 * other moves them): those are stale (edge) */
		for (unsigned k = s_mvn; k-- > 0;) {
			const uint8_t *m = s_mv[k];
			if (m[0] == x && m[1] == y && m[2] == w && m[3] == h) {
				if ((unsigned)m[4] + d < w)
					at = k;
				break;
			}
			if (tiles_meet(m, tx0, tx1, ty0, ty1))
				break;
		}
		if (at == s_mvn) {               /* drawn as before: the tiles it changes go */
#ifdef PIC_TEST
			s_mv_kept++;
#endif
			return false;
		}
		edge = x1 - s_mv[at][4] - d;
	}
	for (unsigned ty = ty0; ty <= ty1; ty++)
		for (unsigned tx = tx0; tx <= (edge < 128u ? tx1 : txd); tx++) {
			unsigned t = ty * 16u + tx, a = 0;
			while (a < s_aftn && s_aft_t[a] != t)
				a++;
			need += s_open && bit(s_x.pend, t) && a == s_aftn;
		}
	if (s_aftn + need > AFTERS) {
#ifdef PIC_TEST
		s_mv_kept++;
#endif
		return false;
	}
	for (unsigned j = y; j < (unsigned)y + h; j++) {
		uint8_t *row = &s_px[j << 7];
		for (unsigned i = x; i < x1 - d; i++) {
			uint8_t o = row[i], n = row[i + d];
			if (o == n)
				continue;
			if (s_open)
				rich_hold((j >> 3) * 16u + (i >> 3));   /* a tile of the open frame is kept as it has it */
			rich_count(o, n, 1u);
			row[i] = n;
			any = true;
		}
	}
	if (any)
		s_drew = true;
	for (unsigned ty = ty0; ty <= ty1; ty++) {
		/* the stale columns move with the pixels; a tile the rectangle has only some rows of keeps its own too */
		bool part = (unsigned)y > ty * 8u || (unsigned)y + h < ty * 8u + 8u;
		for (unsigned i = x; i < x1; i++)
			col[i] = (uint8_t)(s_stale[ty * 16u + (i >> 3)] >> (i & 7u) & 1u);
		for (unsigned i = x; i < x1 - d; i++)
			col[i] = (uint8_t)(col[i + d] | (part ? s_stale[ty * 16u + (i >> 3)] >> (i & 7u) & 1u : 0u));
		for (unsigned i = edge; i < x1; i++)
			col[i] = 1;
		for (unsigned i = x; i < x1; i++) {
			uint8_t *m = &s_stale[ty * 16u + (i >> 3)];
			*m = (uint8_t)((*m & ~(1u << (i & 7u))) | (unsigned)col[i] << (i & 7u));
		}
		for (unsigned tx = tx0; tx <= tx1; tx++) {   /* what the remote will have of each tile it changed */
			unsigned t = ty * 16u + tx;
			if (tx <= txd || tx >= edge >> 3)
				remote_will(t, s_stale[t] ? 0u : live_sum(t));
		}
	}
	if (at < s_mvn) {
		s_mv[at][4] = (uint8_t)(s_mv[at][4] + d);
#ifdef PIC_TEST
		s_mv_merged++;
#endif
	} else {
		s_mv[s_mvn][0] = x;
		s_mv[s_mvn][1] = y;
		s_mv[s_mvn][2] = w;
		s_mv[s_mvn][3] = h;
		s_mv[s_mvn][4] = d;
		s_mvn++;
	}
	return true;
}

void PIC_Moves(bool on)
{
	if (!on && s_mvn)
		moves_drop();
	if (on && !s_moves)                  /* what the remote has is not known by columns yet: each tile sent again first */
		for (unsigned t = 0; t < TILES; t++)
			s_stale[t] = 0xFF;
	s_moves = on && s_rich && s_frames;
}

bool PIC_MovesOn(void) { return s_rich && s_frames && s_moves; }

bool PIC_RichLine(char *out, unsigned max)
{
	uint8_t *rec = s_x.rec;
	unsigned room = max > 1u ? (max - 1u) * 3u / 4u : 0u, o = 0, skipped = 0;
	int first_skip = -1;

	if (!s_rich)
		return false;
	if (room > RICH_REC)
		room = RICH_REC;
	if (s_drew) {                        /* a draw since the last line: the main loop drew, then came here */
		s_drew = false;
		s_draws++;
	}
	if (s_frames) {
		if (s_broke)
			frame_again();
		if (s_owe && room >= 2u) {
			s_owe = false;
			rec[o++] = 0x81;
			rec[o++] = s_fno;
		}
	}
	for (unsigned k = 0; k < TILES && room - o >= 3u; k++) {
		unsigned t, n, need, w;
		const uint8_t *p;
		uint32_t sum;

		if (s_frames && !s_open) {
			if (s_owe || !moves_out(rec, &o, room))
				break;                   /* the moves waiting go first, the next frame after them */
			if (!frame_open()) {
				if (s_mvend && room - o >= 2u) {   /* moves alone: the screen is this draw now */
					rec[o++] = 0x81;
					rec[o++] = s_draws;
					s_mvend = false;
				}
				break;
			}
		}
		t = s_next;
		s_next++;                            /* 0 after 255 */
		if (!bit(s_frames ? s_x.pend : s_dirty, t))
			continue;
		p = tile_px(t, &w);
		sum = rich_sum(p, w);
		if (s_x.sum[t] == sum) {
			tile_done(t);
			if (s_frames && !s_npend)
				frame_close(rec, &o, room);
			continue;
		}
		n = rich_list(p, w);
		need = rich_size(n);
		for (unsigned i = 0; i < n; i++)
			need += known(s_x.list[i]) ? 0u : 4u;
		if (need > room - o) {
			if (!o) {                        /* the tile alone needs more than a line: its colors now, it next time */
				o = rich_defs(rec, n, room);
				s_next = (uint8_t)t;
				break;
			}
			if (s_frames) {                  /* in order, top to bottom: it goes first next time */
				s_next = (uint8_t)t;
				break;
			}
			if (skipped++ < 8u) {
				if (first_skip < 0)
					first_skip = (int)t;
				continue;
			}
			break;
		}
		o += rich_defs(rec + o, n, room - o);
		rich_tile(rec + o, t, p, w, n);
		o += rich_size(n);
		s_x.sum[t] = sum;
		tile_done(t);
		if (s_frames) {
			s_any = true;
			if (!s_npend)
				frame_close(rec, &o, room);
		}
	}
	if (first_skip >= 0)
		s_next = (uint8_t)first_skip;    /* a tile that did not fit goes first next time */
	if (!o)
		return false;
	*out++ = 'x';
	out = b64(out, rec, o);
	*out = 0;
	return true;
}

#ifdef PIC_TEST
uint16_t PIC_RichPixel(uint8_t x, uint8_t y) { return s_px ? s_x.col[s_px[(unsigned)y << 7 | x]] : 0; }
/* the tables agree with the pixels: every index's pixel count, and each color in use found at its own index */
bool PIC_RichCheck(void)
{
	static uint16_t n[256];
	unsigned nfree = 0;

	if (!s_px)
		return true;
	if (s_aftn && !s_open)               /* a move's tile left after its frame */
		return false;
	for (unsigned a = 0; a < s_aftn; a++)
		if (!bit(s_x.pend, s_aft_t[a]))
			return false;
	if (s_mvn && !s_frames)
		return false;
	for (unsigned i = 0; i < 256u; i++)
		n[i] = 0;
	for (unsigned k = 0; k < 128u * 128u; k++)
		n[s_px[k]]++;
	for (unsigned at = 0; at < s_hold_n; at += hold_size(s_x.hold[at + 1u])) {   /* a held tile's pixels count too */
		if (s_x.hold[at + 1u] & 0x80u)
			continue;
		hold_px(at);
		for (unsigned j = 0; j < 64u; j++)
			n[s_x.one[j]]++;
	}
	for (unsigned i = 0; i < 256u; i++) {
		unsigned h;
		if (n[i] != s_x.uses[i] || (i == 0 && n[0]) || (n[i] && i >= s_gn))
			return false;
		if (!i || i >= s_gn)
			continue;
		nfree += !n[i];
		for (h = slot_of(s_x.col[i]); s_x.hash[h] && s_x.hash[h] != i; h = (h + 1u) & 511u)
			;
		if (s_x.hash[h] != i)
			return false;
	}
	return nfree == s_nfree;
}

unsigned PIC_RichBreaks(void) { return s_breaks; }
unsigned PIC_RichDraws(void) { return s_draws; }
unsigned PIC_RichDefs(void) { return s_defs; }
unsigned PIC_RichHoldsMax(void) { return s_holds_max; }
unsigned PIC_RichMoved(void) { return s_moved; }
unsigned PIC_RichMovesKept(void) { return s_mv_kept; }
unsigned PIC_RichMovesLost(void) { return s_mv_lost; }
unsigned PIC_RichMovesMerged(void) { return s_mv_merged; }

unsigned PIC_RichColors(void)
{
	unsigned n = 0;
	for (unsigned i = 1; i < 256u; i++)
		n += s_px && s_x.uses[i] != 0;
	return n;
}
#endif
#endif   /* SCREEN_PICTURE */
