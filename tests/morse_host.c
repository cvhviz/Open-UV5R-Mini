/* Open-UV5R-Mini: PC test of src/radio/morse.c (tests/morse_host.py): the code table, the sender's timing and the
 * decoder, fed by the sender at 5-40 words a minute in 10 ms ticks, with jitter, a voice carrier and a kerchunk. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "radio/morse.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: " __VA_ARGS__); printf("\n"); fails++; } } while (0)

static const char *PAT[] = {
	"A.-", "B-...", "C-.-.", "D-..", "E.", "F..-.", "G--.", "H....", "I..", "J.---", "K-.-", "L.-..", "M--",
	"N-.", "O---", "P.--.", "Q--.-", "R.-.", "S...", "T-", "U..-", "V...-", "W.--", "X-..-", "Y-.--", "Z--..",
	"0-----", "1.----", "2..---", "3...--", "4....-", "5.....", "6-....", "7--...", "8---..", "9----.",
	"..-.-.-", ",--..--", "?..--..", "/-..-.", "=-...-", "+.-.-.", "--....-", "@.--.-.", "'.----.",
	"!-.-.--", ":---...", "(-.--.", ")-.--.-", "\".-..-.",
};

static void table(void)
{
	for (size_t i = 0; i < sizeof PAT / sizeof PAT[0]; i++) {
		char c = PAT[i][0];
		const char *p = PAT[i] + 1;
		uint8_t code = MORSE_Code(c), want = 1;
		for (const char *q = p; *q; q++)
			want = (uint8_t)(want << 1 | (*q == '-'));
		CHECK(code == want, "code of %c: %02X, want %02X", c, code, want);
		CHECK(MORSE_Len(code) == strlen(p), "length of %c", c);
		CHECK(MORSE_Char(code) == c, "char of %c: %c", c, MORSE_Char(code));
	}
	CHECK(MORSE_Code('a') == MORSE_Code('A'), "lower case");
	CHECK(MORSE_Code(' ') == 0 && MORSE_Code('#') == 0, "no code");
}

/* the sender's key, sampled every 10 ms (jitter: each element's length off by up to +-j %) */
static int keyline(const char *text, int wpm, int jitter, unsigned char *key, int max)
{
	MorseSend_t s;
	int n = 0;
	bool on = false;
	MORSE_SendStart(&s, text, (uint8_t)wpm, 0);
	for (;;) {
		MorseEvent_t e = MORSE_SendTick(&s, 10);
		if (e == MORSE_DONE)
			break;
		if (e == MORSE_ON || e == MORSE_OFF) {
			on = e == MORSE_ON;
			if (jitter)
				s.left = (uint16_t)(s.left * (100 + (rand() % (2 * jitter + 1)) - jitter) / 100);
		}
		if (n < max)
			key[n++] = on;
	}
	return n;
}

static void decode(const unsigned char *key, int n, int tail_ms, char *out, int max, MorseDec_t *d)
{
	int o = (int)strlen(out);
	for (int i = 0; i < n + tail_ms / 10; i++) {
		char c = MORSE_DecTick(d, i < n ? key[i] : 0, 10);
		if (c && o < max - 1)
			out[o++] = c;
	}
	out[o] = 0;
}

static unsigned char K[200000];

static void speeds(void)
{
	static const int WPM[] = { 5, 8, 10, 12, 15, 18, 20, 25, 30, 35, 40 };
	const char *text = "VVV TEST DE N0CALL 73";
	for (int j = 0; j <= 10; j += 10)
		for (size_t i = 0; i < sizeof WPM / sizeof WPM[0]; i++) {
			MorseDec_t d;
			char out[128] = "";
			int n = keyline(text, WPM[i], j, K, (int)sizeof K);
			MORSE_DecReset(&d);
			decode(K, n, 3000, out, sizeof out, &d);
			size_t l = strlen(out);
			while (l && out[l - 1] == ' ')
				out[--l] = 0;
			/* far from 15 WPM the first word can come out wrong while it learns the speed: the rest must not */
			const char *want = "TEST DE N0CALL 73";
			size_t wl = strlen(want);
			bool ok = l >= wl && !strcmp(out + l - wl, want) && (WPM[i] < 10 || WPM[i] > 20 || !strcmp(out, text));
			CHECK(ok, "%d WPM jitter %d%%: \"%s\"", WPM[i], j, out);
			int w = MORSE_DecWpm(&d);
			CHECK(w >= WPM[i] * 7 / 10 && w <= WPM[i] * 13 / 10 + 1, "%d WPM learned as %d", WPM[i], w);
			if (ok)
				printf("ok   %2d WPM jitter %2d%%: learned %d WPM\n", WPM[i], j, w);
		}
}

static void carrier(void)
{
	MorseDec_t d;
	char out[64] = "";
	int n;

	/* a voice call: 5 s of carrier, then Morse at 20 WPM: only the Morse */
	MORSE_DecReset(&d);
	memset(K, 1, 500);
	decode(K, 500, 1000, out, sizeof out, &d);
	CHECK(out[0] == 0 || !strcmp(out, " "), "a carrier decoded as \"%s\"", out);
	out[0] = 0;
	n = keyline("CQ", 20, 0, K, (int)sizeof K);
	decode(K, n, 1000, out, sizeof out, &d);
	CHECK(!strcmp(out, "CQ ") || !strcmp(out, "CQ"), "after a carrier: \"%s\"", out);

	/* one tick of noise inside a dash and outside: debounced away */
	MORSE_DecReset(&d);
	out[0] = 0;
	n = keyline("TEST", 15, 0, K, (int)sizeof K);
	K[n / 3] = !K[n / 3];
	K[n + 5] = 1;
	decode(K, n + 10, 1000, out, sizeof out, &d);
	CHECK(!strncmp(out, "TEST", 4), "with one-tick glitches: \"%s\"", out);
	printf("ok   carrier and glitches\n");
}

static void sender(void)
{
	MorseSend_t s;
	int on = 0, total = 0;
	/* PARIS = 50 dots with its word gap; at 12 WPM a dot is 100 ms */
	MORSE_SendStart(&s, "PARIS ", 12, 0);
	for (;;) {
		MorseEvent_t e = MORSE_SendTick(&s, 10);
		if (e == MORSE_DONE)
			break;
		if (s.on)
			on += 10;
		total += 10;
	}
	CHECK(on == 2200, "PARIS on time %d ms, want 2200", on);
	CHECK(total >= 4900 && total <= 5010, "PARIS total %d ms, want 5000", total);
	printf("ok   sender timing (PARIS: %d ms on, %d ms in all)\n", on, total);
}

/* a text longer than ch counts still ends, after each character once */
static void long_text(void)
{
	static char text[601];
	MorseSend_t s;
	int on = 0, done = 0;

	memset(text, 'E', sizeof text - 1);
	MORSE_SendStart(&s, text, 40, 0);
	for (int i = 0; i < 100000 && !done; i++) {
		MorseEvent_t e = MORSE_SendTick(&s, 30);
		on += e == MORSE_ON;
		done = e == MORSE_DONE;
	}
	CHECK(done && on == 600, "600 characters: done %d, %d elements", done, on);
	CHECK(sizeof(void *) != 4 || sizeof s == 12, "MorseSend_t: apps hold it");
}

int main(void)
{
	long_text();
	srand(1);
	table();
	sender();
	speeds();
	carrier();
	printf(fails ? "%d FAILED\n" : "ALL OK\n", fails);
	return fails != 0;
}
