/* A signal's strength as a color, in one place for every bar and number that shows one (personal build, 2026-12-25): a range
 * from red, weak, over yellow to green, strong, and no hard steps in it. Until 1.11 it was the other way round (green under S9,
 * red from S9+20, as the scale of many S-meters), so the best signals looked like a fault, in the color of transmitting. Loudness
 * keeps green to red, as red is too much there: the microphone, the wave and the FM sound.
 * The colors are handed in, as the system and the modules have theirs from different places (ui/theme.h). */
#ifndef UI_LEVEL_H
#define UI_LEVEL_H

#include <stdint.h>

#define LEVEL_WEAK (-122)                /* all red up to here, S4 */
#define LEVEL_GOOD (-93)                 /* all green from here, S9 on VHF and UHF; yellow half way, S6 */

static inline uint16_t LEVEL_Blend(uint16_t a, uint16_t b, int k, int n)
{
	int r = a >> 11, g = a >> 5 & 63, l = a & 31;

	r += ((b >> 11) - r) * k / n;
	g += ((b >> 5 & 63) - g) * k / n;
	l += ((b & 31) - l) * k / n;
	return (uint16_t)(r << 11 | g << 5 | l);
}

/* p of n: 0 or less red, n or more green */
static inline uint16_t LEVEL_Range(int p, int n, uint16_t red, uint16_t yellow, uint16_t green)
{
	p = p < 0 ? 0 : p > n ? n : p;
	return 2 * p < n ? LEVEL_Blend(red, yellow, 2 * p, n) : LEVEL_Blend(yellow, green, 2 * p - n, n);
}

static inline uint16_t LEVEL_Color(int dbm, uint16_t red, uint16_t yellow, uint16_t green)
{
	return LEVEL_Range(dbm - LEVEL_WEAK, LEVEL_GOOD - LEVEL_WEAK, red, yellow, green);
}

#endif
