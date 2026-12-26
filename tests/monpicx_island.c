/* The rich remote picture on the Island screens: tests/island_preview.c built with -DPIC_HOOK, so its stand-in LCD
 * (tests/ui_preview.c) tells src/app/monpic.c what it draws, as driver/st7735s.c does on the radio. The picture runs
 * in rich mode from the first scene to the last, one line sent every 4096 pixels drawn and the rest at each saved
 * picture. Writes to the file in PICX_OUT: the lines, then for each picture "@name HASH WRONG COLORS" (FNV-1a of the
 * shadow's pixels, high byte first; pixels of the shadow that differ from what was drawn; colors on the screen).
 * tests/monpicx_host.mjs reads it with web/lib/remote.js. THEME=0..6: the THEME app's presets (src/app/theme.c).
 * PICX_FRAMES set: with the ends of frames (PIC_Frames), the page shows whole frames. PICX_MOVES set too: with moves
 * (PIC_Moves, "!pic s x3"): ui/island.c moves a scrolling name first (PIC_Scroll); the moves made are told on stderr.
 * Exit 1 when a picture differs from what was drawn before any color had to snap (more than 255 colors at once, also
 * for a moment while one screen is drawn over another), or when the palette's tables do not agree with the pixels. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "app/monpic.h"
#include "ui/theme.h"

#ifdef THEME_DYNAMIC
uint16_t gTheme[THEME_COUNT];
uint16_t gThemeSoft;                    /* as src/ui/theme.c sets it from the theme */
static const uint16_t PRESETS[7][THEME_COUNT] = {   /* as s_presets in src/app/theme.c */
	{ THEME_DEFAULT_BG, THEME_DEFAULT_BAR, THEME_DEFAULT_TEXT, THEME_DEFAULT_DIM, THEME_DEFAULT_FAINT,
	  THEME_DEFAULT_ACCENT, THEME_DEFAULT_INFO, THEME_DEFAULT_RX, THEME_DEFAULT_TX, THEME_DEFAULT_WARN },
	{ RGB565(0, 0, 0), RGB565(48, 32, 0), RGB565(255, 176, 0), RGB565(176, 120, 0), RGB565(64, 44, 0),
	  RGB565(190, 40, 0), RGB565(255, 220, 120), RGB565(120, 255, 80), RGB565(255, 64, 32), RGB565(255, 255, 0) },
	{ RGB565(0, 12, 0), RGB565(0, 48, 0), RGB565(128, 255, 128), RGB565(64, 176, 64), RGB565(0, 64, 0),
	  RGB565(0, 160, 96), RGB565(160, 255, 200), RGB565(0, 255, 96), RGB565(255, 96, 96), RGB565(255, 255, 0) },
	{ RGB565(0, 0, 0), RGB565(40, 40, 40), RGB565(255, 255, 255), RGB565(190, 190, 190), RGB565(70, 70, 70),
	  RGB565(0, 200, 255), RGB565(0, 255, 255), RGB565(0, 255, 0), RGB565(255, 0, 0), RGB565(255, 255, 0) },
	{ RGB565(255, 255, 255), RGB565(210, 214, 224), RGB565(16, 16, 16), RGB565(96, 100, 110), RGB565(232, 232, 232),
	  RGB565(80, 170, 255), RGB565(0, 128, 160), RGB565(0, 128, 48), RGB565(192, 0, 0), RGB565(160, 96, 0) },
	{ RGB565(0, 8, 32), RGB565(0, 24, 64), RGB565(200, 232, 255), RGB565(112, 136, 176), RGB565(16, 40, 80),
	  RGB565(30, 110, 200), RGB565(128, 200, 255), RGB565(0, 240, 128), RGB565(255, 96, 96), RGB565(255, 208, 64) },
	{ RGB565(5, 2, 10), RGB565(36, 16, 62), RGB565(246, 240, 255), RGB565(188, 168, 222), RGB565(44, 15, 90),
	  RGB565(255, 43, 214), RGB565(0, 240, 255), RGB565(61, 255, 90), RGB565(255, 51, 102), RGB565(255, 232, 26) },
};
#endif

static uint8_t  s_frame[128 * 128];
static uint16_t s_lcd[128][128];         /* what the driver was told to draw */
static unsigned s_wx, s_wy, s_ww, s_wh, s_wpos, s_since;
static FILE    *s_out;
static unsigned s_snapped;               /* pictures since the first color that had to snap: some pixels may stay so */
static unsigned s_bad;

static void line(void)
{
	char b[260];
	if (PIC_RichLine(b, 241))
		fprintf(s_out, "%s\n", b);
}

static void drawn(unsigned n)
{
	s_since += n;
	while (s_since >= 4096u) {           /* the stream goes on while the screen draws */
		s_since -= 4096u;
		line();
	}
}

__attribute__((constructor)) static void start(void)
{
	const char *o = getenv("PICX_OUT");
#ifdef THEME_DYNAMIC
	const char *t = getenv("THEME");
	unsigned k = t ? (unsigned)atoi(t) : 0u;
	memcpy(gTheme, PRESETS[k < 7u ? k : 0u], sizeof gTheme);
	gThemeSoft = THEME_Mix(gTheme[THEME_INFO], gTheme[THEME_TEXT], 1, 4);
#endif
	s_out = o ? fopen(o, "w") : 0;
	if (!s_out)
		s_out = stderr;
	PIC_StartRich(s_frame);
	PIC_Frames(getenv("PICX_FRAMES") != 0);   /* the same with the ends of frames ("!pic s x2") */
	PIC_Moves(getenv("PICX_MOVES") != 0);     /* and with moves ("!pic s x3") */
}

__attribute__((destructor)) static void end(void)
{
	if (s_out != stderr)
		fclose(s_out);
	if (getenv("PICX_MOVES"))
		fprintf(stderr, "monpicx_island: %u moves\n", PIC_RichMoved());
	if (s_bad) {
		fprintf(stderr, "monpicx_island: FAIL: %u pictures differ from what was drawn\n", s_bad);
		_Exit(1);
	}
}

void PIC_HOOK_Window(uint8_t x, uint8_t y, uint8_t w, uint8_t h)
{
	PIC_Window(x, y, w, h);
	s_wx = x; s_wy = y; s_ww = w; s_wh = h; s_wpos = 0;
}

void PIC_HOOK_Push(uint16_t c)
{
	unsigned x = s_wx + (s_ww ? s_wpos % s_ww : 0u), y = s_wy + (s_ww ? s_wpos / s_ww : 0u);

	PIC_Push(c);
	if (s_wpos < s_ww * s_wh && x < 128u && y < 128u)
		s_lcd[y][x] = c;
	s_wpos++;
	drawn(1);
}

void PIC_HOOK_Fill(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint16_t c)
{
	PIC_Fill(x, y, w, h, c);
	for (unsigned j = y; j < (unsigned)y + h && j < 128u; j++)
		for (unsigned i = x; i < (unsigned)x + w && i < 128u; i++)
			s_lcd[j][i] = c;
	drawn((unsigned)w * h);
}

void PIC_HOOK_Shot(const char *path)
{
	static uint8_t seen[65536 / 8];
	const char *b = strrchr(path, '/');
	size_t n;
	unsigned wrong = 0, colors = 0;
	uint32_t h = 2166136261u;

	b = b ? b + 1 : path;
	n = strlen(b);
	if (n > 4 && !strcmp(b + n - 4, ".ppm"))
		n -= 4;
	while (PIC_Dirty())
		line();
	memset(seen, 0, sizeof seen);
	for (unsigned y = 0; y < 128u; y++)
		for (unsigned x = 0; x < 128u; x++) {
			uint16_t v = PIC_RichPixel((uint8_t)x, (uint8_t)y), c = s_lcd[y][x];
			h = (h ^ (v >> 8)) * 16777619u;
			h = (h ^ (v & 255u)) * 16777619u;
			wrong += v != c;
			if (!(seen[c >> 3] >> (c & 7u) & 1u)) {
				seen[c >> 3] |= (uint8_t)(1u << (c & 7u));
				colors++;
			}
		}
	if (!PIC_RichCheck()) {
		fprintf(stderr, "monpicx_island: %.*s: the palette's tables do not agree with the pixels\n", (int)n, b);
		s_bad++;
	}
	if (PIC_RichSnaps())
		s_snapped++;
	if (wrong && !s_snapped) {
		fprintf(stderr, "monpicx_island: %.*s: %u pixels differ from what was drawn (%u colors)\n", (int)n, b, wrong, colors);
		s_bad++;
	}
	fprintf(s_out, "@%.*s %08X %u %u%s\n", (int)n, b, h, wrong, colors, s_snapped == 1u ? " first-snap" : "");
}
