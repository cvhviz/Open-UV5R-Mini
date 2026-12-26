/* Open-UV5R-Mini: what FM RADIO's screens (ui/screen_fm.c), a part of that app, use of the system. */
#ifndef UI_SCREEN_FM_H
#define UI_SCREEN_FM_H

#include <stdbool.h>
#include <stdint.h>

/* SYS_Feature(SYS_FEATURE_FM, FM_FEATURE_REV): for the firmware's own FM RADIO only, and changed with it. */
#define FM_FEATURE_REV 1u
typedef struct {
	uint16_t size, rev;
	const uint16_t *theme, *soft;        /* gTheme, gThemeSoft (ui/theme.h) */
	volatile uint8_t *rds_at;            /* gRdsAt (radio/rds.h) */
	const uint8_t (*font)[5];            /* gFont5x7 */
	const uint8_t *(*cols)(bool bars);   /* APP_ScopeCols */
	void     (*keys)(const char *s, uint8_t y, uint16_t bg, uint8_t x0, uint8_t x1);   /* UI_KeyLineIn */
	void     (*unit)(uint8_t x, uint8_t y, uint16_t bg);   /* ISL_Unit and the next ones: ui/island.h */
	void     (*roll)(const char *s, uint8_t x, uint8_t y, uint8_t w, uint16_t fg, uint16_t bg, uint8_t scale, uint32_t ms, bool full);
	uint8_t  (*tag)(uint8_t x, uint8_t y, uint8_t h, const char *s, uint16_t fill, uint16_t fg, uint16_t bg);
	uint8_t  (*tag_w)(uint8_t h, const char *s);
	bool     (*name_ready)(void);        /* UFONT_Ready and the next ones: ui/userfont.h */
	uint8_t  (*name_w)(void);
	uint8_t  (*name_h)(void);
	uint8_t  (*name_print)(const char *s, uint8_t x, uint8_t y, uint16_t fg, uint16_t bg, uint8_t max_chars);
	const uint8_t *(*sys_glyph)(unsigned c, uint8_t *w, uint8_t *h);
} FmFeature_t;

#endif
