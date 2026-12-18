/* Open-UV5R-Mini: the COPY screen (FREQ COPY and TONE SCAN, app.c): three step tags, the frequency large in a tinted
 * panel with its band tag and a bar under it, the tone (or SAVE TO) panel, a status line and the keys as caps. */
#ifndef UI_SCREEN_COPY_H
#define UI_SCREEN_COPY_H

#include <stdbool.h>
#include <stdint.h>

enum { COPY_WAIT, COPY_NOW, COPY_DONE };  /* a step tag */

typedef struct {
	const char *title, *right;           /* the title bar */
	const char *step[3];                 /* the step tags' text */
	uint8_t     step_st[3];              /* COPY_WAIT, COPY_NOW, COPY_DONE */
	const char *freq;                    /* "146.52000", or 0: SEEKING */
	const char *band;                    /* the tag at the panel's right, or 0 */
	int8_t      sweep;                   /* >= 0: the bar sweeps, at this step; -1: it shows lit segments */
	uint8_t     lit;                     /* lit segments of UI_COPY_SEGS */
	const char *label, *tag, *value, *unit;   /* the lower panel: its label, a tag, the value (twice the font) */
	uint16_t    tag_color, value_color;
	const char *status;
	uint16_t    status_color;
	const char *k1, *l1, *k2, *l2;       /* the keys: "[k1] l1  [k2] l2" */
} UiCopy_t;

#define UI_COPY_SEGS 42

/* full: everything; else only the parts that changed since the last call */
void UI_CopyDraw(const UiCopy_t *v, bool full);

#endif
