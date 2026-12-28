/* The FM heap's reset keeps apps' blocks (platform/jl_sdk/fm_glue.c FMGLUE_HeapReset, APP_Malloc). Only the heap part of
 * fm_glue.c is taken, so the rest needs no hardware:
 *   gcc -std=c11 -Isrc -o build/heap_host tests/heap_host.c && build/heap_host */
#include <stdio.h>
#include <string.h>
#define FMGLUE_HEAP_ONLY 1
#include "../src/platform/jl_sdk/fm_glue.c"

volatile FmrxCrumb_t gFmCrumb;
void (*gFmTrace)(uint32_t step, uint32_t glue);

static int fails;
#define CHECK(c, what) do { if (c) printf("ok    %s\n", what); else { printf("FAIL  %s\n", what); fails++; } } while (0)

int main(void)
{
	uint8_t *lib1 = malloc(3000), *app1 = APP_Malloc(10240), *lib2 = malloc(500), *app2 = APP_Malloc(4096);

	CHECK(lib1 && app1 && lib2 && app2, "four blocks");
	memset(app1, 0xA1, 10240);
	memset(app2, 0xA2, 4096);
	FMGLUE_HeapReset();                      /* the DAC opens again */
	uint8_t *d1 = malloc(2000), *d2 = malloc(2000), *d3 = malloc(3000);
	CHECK(d1 && d2 && d3, "the libraries get room again");
	memset(d1, 0x11, 2000);
	memset(d2, 0x22, 2000);
	memset(d3, 0x33, 3000);
	int ok = 1;
	for (unsigned i = 0; i < 10240u; i++)
		ok &= app1[i] == 0xA1;
	for (unsigned i = 0; i < 4096u; i++)
		ok &= app2[i] == 0xA2;
	CHECK(ok, "the app's blocks are as they were");
	CHECK(!(d1 < app1 + 10240 && app1 < d1 + 2000) && !(d3 < app2 + 4096 && app2 < d3 + 3000), "nothing given out over them");
	free(app1);
	free(app2);
	FMGLUE_HeapReset();
	CHECK(gFmHeapUsed == 0, "all free after the app gives them back and a reset");
	CHECK(malloc(HEAP_SIZE - 64u) != 0, "one block of nearly all of it again");

	/* what apps leave behind: the system gives it back (app.c app_leave, APP_BackgroundEnd) */
	FMGLUE_HeapReset();
	uint8_t *a1 = APP_Malloc(6000), *a2 = APP_Malloc(6000);   /* an app that goes on in the background */
	FMGLUE_AppBlocks(2, 3);
	uint8_t *b1 = APP_Malloc(4000), *b2 = APP_Malloc(4000);   /* the next app, which never frees */
	CHECK(a1 && a2 && b1 && b2, "two apps' blocks");
	memset(a1, 0x5A, 6000);
	FMGLUE_AppBlocks(2, 0);                  /* the open app ends */
	ok = 1;
	for (unsigned i = 0; i < 6000u; i++)
		ok &= a1[i] == 0x5A;
	CHECK(ok, "the background's stay");
	CHECK(APP_Malloc(8000) != 0, "the open app's 8 KB are one piece again");
	FMGLUE_AppBlocks(2, 0);
	FMGLUE_AppBlocks(3, 0);                  /* the background ends */
	CHECK(gFmHeapUsed == 0 && malloc(HEAP_SIZE - 64u) != 0, "all of it in one piece after both");
	FMGLUE_HeapReset();
	CHECK(APP_Malloc((size_t)-1) == 0 && APP_Malloc((size_t)-7) == 0, "a huge size: refused, not rounded round to nothing");
	CHECK(calloc((size_t)-1 / 2u, 4) == 0, "calloc whose product wraps: refused");
	printf(fails ? "heap_host: %d FAILED\n" : "heap_host: all passed\n", fails);
	return fails != 0;
}
