/* Open-UV5R-Mini: Morse code, our own (radio/morse.h). */
#include "radio/morse.h"

uint8_t  gMorseSource = MORSE_SRC_CARRIER;
uint16_t gMorseToneLevel = 40;

/* letters A-Z and digits 0-9, then the punctuation pairs */
static const uint8_t LETTER[26] = {
	0x05, 0x18, 0x1A, 0x0C, 0x02, 0x12, 0x0E, 0x10, 0x04, 0x17, 0x0D, 0x14, 0x07,   /* A-M */
	0x06, 0x0F, 0x16, 0x1D, 0x0A, 0x08, 0x03, 0x09, 0x11, 0x0B, 0x19, 0x1B, 0x1C,   /* N-Z */
};
static const uint8_t DIGIT[10] = { 0x3F, 0x2F, 0x27, 0x23, 0x21, 0x20, 0x30, 0x38, 0x3C, 0x3E };
static const struct { char c; uint8_t code; } PUNCT[] = {
	{ '.', 0x55 }, { ',', 0x73 }, { '?', 0x4C }, { '/', 0x32 }, { '=', 0x31 }, { '+', 0x2A }, { '-', 0x61 },
	{ '@', 0x5A }, { '\'', 0x5E }, { '!', 0x6B }, { ':', 0x78 }, { '(', 0x36 }, { ')', 0x6D }, { '"', 0x52 },
};
#define NPUNCT (sizeof PUNCT / sizeof PUNCT[0])

uint8_t MORSE_Code(char c)
{
	if (c >= 'a' && c <= 'z')
		c = (char)(c - 32);
	if (c >= 'A' && c <= 'Z')
		return LETTER[c - 'A'];
	if (c >= '0' && c <= '9')
		return DIGIT[c - '0'];
	for (unsigned i = 0; i < NPUNCT; i++)
		if (PUNCT[i].c == c)
			return PUNCT[i].code;
	return 0;
}

uint8_t MORSE_Len(uint8_t code)
{
	uint8_t n = 0;
	while (code > 1u) {
		code >>= 1;
		n++;
	}
	return n;
}

char MORSE_Char(uint8_t code)
{
	for (int i = 0; i < 26; i++)
		if (LETTER[i] == code)
			return (char)('A' + i);
	for (int i = 0; i < 10; i++)
		if (DIGIT[i] == code)
			return (char)('0' + i);
	for (unsigned i = 0; i < NPUNCT; i++)
		if (PUNCT[i].code == code)
			return PUNCT[i].c;
	return 0;
}

/* ------------------------------------------------------------------------------------------- sender */
void MORSE_SendStart(MorseSend_t *s, const char *text, uint8_t wpm, uint16_t lead_ms)
{
	s->text = text;
	s->dot = MORSE_DotMs(wpm);
	s->left = lead_ms;
	s->ch = s->el = 0;
	s->on = false;
	s->done = false;
}

/* text moves along, so a message can be longer than ch counts. Apps hold MorseSend_t and read ch (CW BEACON shows it):
 * the struct stays as it is. */
static void next_char(MorseSend_t *s)
{
	s->text++;
	s->ch++;
}

MorseEvent_t MORSE_SendTick(MorseSend_t *s, uint16_t ms)
{
	uint8_t c, n;
	bool dash;

	if (s->done)
		return MORSE_NONE;
	if (s->left > ms) {
		s->left = (uint16_t)(s->left - ms);
		return MORSE_NONE;
	}
	s->left = 0;
	if (s->on) {                         /* an element ends: one dot of gap, three after a character */
		s->on = false;
		c = MORSE_Code(*s->text);
		if (++s->el >= MORSE_Len(c)) {
			s->el = 0;
			next_char(s);
			s->left = (uint16_t)(3u * s->dot);
		} else
			s->left = s->dot;
		return MORSE_OFF;
	}
	if (!*s->text) {
		s->done = true;
		return MORSE_DONE;
	}
	c = MORSE_Code(*s->text);
	if (!c) {                            /* a space (or no code): seven dots in all, three already */
		next_char(s);
		s->left = (uint16_t)(4u * s->dot);
		return MORSE_NONE;
	}
	n = MORSE_Len(c);
	dash = (c >> (n - 1u - s->el)) & 1u;
	s->on = true;
	s->left = (uint16_t)((dash ? 3u : 1u) * s->dot);
	return MORSE_ON;
}

/* ------------------------------------------------------------------------------------------- decoder */
#define DOT_MIN   25u                    /* 48 WPM */
#define DOT_MAX   250u                   /* 4.8 WPM */
#define HELD_MS   1500u
#define DEBOUNCE_MS 15u

void MORSE_DecReset(MorseDec_t *d)
{
	d->on_ms = d->off_ms = 0;
	d->dot = 80;                         /* 15 WPM to start with */
	d->dash = 240;
	d->hn = d->hpos = d->n = 0;
	d->key = d->held = false;
	d->spaced = true;
	d->same = 0;
}

static void clamp(MorseDec_t *d)
{
	if (d->dot < DOT_MIN)
		d->dot = DOT_MIN;
	if (d->dot > DOT_MAX)
		d->dot = DOT_MAX;
	if (d->dash < 2u * d->dot)
		d->dash = (uint16_t)(3u * d->dot);
}

/* the dot and dash lengths from the last elements: sorted, split where the next is most times longer (at least
 * 1.8 times); all alike: the side of the old split they fall on decides whether they are dots or dashes */
static void learn(MorseDec_t *d)
{
	uint16_t v[MORSE_HIST];
	uint32_t sum = 0, lo = 0;
	unsigned n = d->hn, cut = 0, best = 0;

	for (unsigned i = 0; i < n; i++) {
		uint16_t x = d->hist[i];
		unsigned j = i;
		while (j && v[j - 1] > x) {
			v[j] = v[j - 1];
			j--;
		}
		v[j] = x;
		sum += x;
	}
	for (unsigned i = 1; i < n; i++) {
		unsigned r = v[i - 1] ? 100u * v[i] / v[i - 1] : 0;   /* the ratio, in hundredths */
		if (r >= 180u && r > best) {
			best = r;
			cut = i;
		}
	}
	if (cut) {
		for (unsigned i = 0; i < cut; i++)
			lo += v[i];
		d->dot = (uint16_t)(lo / cut);
		d->dash = (uint16_t)((sum - lo) / (n - cut));
	} else if (n) {
		uint16_t m = (uint16_t)(sum / n);
		if (m < (d->dot + d->dash) / 2u) {
			d->dot = m;
			d->dash = (uint16_t)(3u * m);
		} else {
			d->dash = m;
			d->dot = (uint16_t)(m / 3u);
		}
	}
	clamp(d);
}

static char letter(MorseDec_t *d)
{
	uint16_t thr = (uint16_t)((d->dot + d->dash) / 2u);
	uint8_t code = 1;
	char c;

	if (d->n > 7u)
		return '*';
	for (unsigned i = 0; i < d->n; i++)
		code = (uint8_t)(code << 1 | (d->el[i] >= thr ? 1u : 0u));
	c = MORSE_Char(code);
	return c ? c : '*';
}

static uint16_t add(uint16_t a, uint16_t b) { return a > 60000u ? a : (uint16_t)(a + b); }

char MORSE_DecTick(MorseDec_t *d, bool key, uint16_t ms)
{
	char out = 0;

	if (key != d->key) {
		d->same = add(d->same, ms);
		if (d->same >= DEBOUNCE_MS) {        /* changed for 15 ms: an edge */
			d->same = 0;
			d->key = key;
			if (!key) {                      /* an element ends */
				if (!d->held) {
					d->hist[d->hpos] = d->on_ms;
					d->hpos = (uint8_t)((d->hpos + 1u) % MORSE_HIST);
					if (d->hn < MORSE_HIST)
						d->hn++;
					if (d->n < 8u)
						d->el[d->n] = d->on_ms;
					d->n++;
					learn(d);
				}
				d->held = false;
				d->off_ms = 0;
			} else
				d->on_ms = 0;
		}
	} else
		d->same = 0;

	if (d->key) {
		d->on_ms = add(d->on_ms, ms);
		if (d->on_ms > HELD_MS && !d->held) {    /* a carrier, not Morse */
			d->held = true;
			d->n = 0;
		}
		return 0;
	}
	d->off_ms = add(d->off_ms, ms);
	if (d->n && d->off_ms >= 2u * d->dot) {      /* a character gap (three dots; two splits the difference) */
		out = letter(d);
		d->n = 0;
		d->spaced = false;
	} else if (!d->n && !d->spaced && d->off_ms >= 5u * d->dot) {   /* a word gap (seven dots) */
		out = ' ';
		d->spaced = true;
	}
	return out;
}

uint8_t MORSE_DecWpm(const MorseDec_t *d)
{
	return (uint8_t)(1200u / (d->dot ? d->dot : 1u));
}
