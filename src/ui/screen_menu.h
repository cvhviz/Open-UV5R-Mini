/* Open-UV5R-Mini: the menu screen, laid out like the UV-K5 open firmware's menu.
 *
 *   y 0-10    title bar: the page ("MENU", "CHANNEL", ...) and, at the right, the selected item's number out of the
 *             total ("05/43") or the number being typed
 *   y 13-96   UI_MENU_ROWS rows: item number, name, and small text at the right (a section's number range); the
 *             selected row highlighted; hidden items' numbers in yellow
 *   y 98      rule
 *   y 100-127 the selected item's value, large if it fits (green while it is being changed), with a cursor under one
 *             character while a name is edited
 *
 * That is the layout an app gets (UiMenu_t, UI_MenuDraw). UiMenu_t and UI_MENU_ROWS stay as they are: apps built
 * against them are on radios, and UI_MenuDraw is in the app interface.
 *
 * The system's own menu (UiMenuSys_t, UI_MenuDrawSys) has more rows:
 *   a page of settings   UI_MENU_SET_ROWS rows (y 13-107), the rule at 108, the value at 109-127: large if it fits
 *                        and there is no note, else small with the note under it. Each row's small text at the right
 *                        (a setting's value, a section's number range) is drawn only if it fits beside the whole name.
 *                        The first page and the settings.
 *   a list (list = true) UI_MENU_LIST_ROWS rows (y 13-119) and no value: what a row has to say (an app's version) is
 *                        its small text at the right, and the name is cut short of it. APPS.
 *
 * Nothing here reads the radio, so the screen can be drawn on the PC (tests/ui_preview.py). */
#ifndef UI_SCREEN_MENU_H
#define UI_SCREEN_MENU_H

#include <stdbool.h>
#include <stdint.h>

#define UI_MENU_ROWS 7
/* Personal build: in a row's name, the word after MENU_BADGE is drawn as a badge (HEARD: "\x01A \x01003 PMR3") */
#define MENU_BADGE '\x01'
/* A row's text at the right as color chips: up to four of MENU_COLOR and 4 hex digits of RGB565 ("\x02F800") */
#define MENU_COLOR '\x02'

typedef struct {
	const char *title;                 /* "MENU", or the section's name */
	char        corner[8];             /* top right: "05/43", or the number being typed ("1_") */
	bool        corner_warn;           /* corner in yellow (a hidden item, or typing) */
	uint8_t     count;                 /* rows in the list */
	uint8_t     sel;                   /* selected row, 0-based */
	uint8_t     top;                   /* first row on screen */
	bool        edit;                  /* the value is being changed */
	const char *name[UI_MENU_ROWS];    /* rows top .. top + UI_MENU_ROWS - 1 */
	uint8_t     num[UI_MENU_ROWS];     /* the item number at the left; 0 = none */
	bool        hidden[UI_MENU_ROWS];  /* a hidden item: number in yellow */
	const char *right[UI_MENU_ROWS];   /* small text at the right, or 0 */
	const char *value;                 /* the selected row's value */
	const char *note;                  /* small text under it, or 0 */
	bool        warn;                  /* the value in red */
	int8_t      cursor;                /* the value's character with a cursor under it; -1 = none */
} UiMenu_t;

/* The color of a MENU_COLOR chip at s; false: there is none */
bool UI_MenuColor(const char *s, uint16_t *c);
/* The first row of an app's menu to show so that sel is on screen. */
uint8_t UI_MenuTop(uint8_t sel);
/* Draw the menu. The panel is painted over rather than cleared, and only the parts that differ from the last call are
 * drawn. With full = false what is compared is the selected row, the value and its note, the corner, and their colours.
 * Draw it whole (full = true) when the title, the row texts or the number of rows change, and after another screen has
 * drawn over the panel. */
void    UI_MenuDraw(const UiMenu_t *m, bool full);

/* The system's menu: the fields of UiMenu_t, with room for a list's rows */
#define UI_MENU_LIST_ROWS 9
#define UI_MENU_SET_ROWS  8

typedef struct {
	const char *title;
	char        corner[8];
	bool        corner_warn;
	bool        list;                       /* a list: UI_MENU_LIST_ROWS rows and no value */
	uint8_t     count, sel, top;
	bool        edit;
	const char *name[UI_MENU_LIST_ROWS];
	uint8_t     num[UI_MENU_LIST_ROWS];
	bool        hidden[UI_MENU_LIST_ROWS];
	const char *right[UI_MENU_LIST_ROWS];
	const char *value;
	const char *note;
	bool        warn;
	int8_t      cursor;
	bool        raw[UI_MENU_LIST_ROWS];     /* ISLAND (ui/island.h): the row's value is a person's own text, drawn as it is */
	bool        raw_name;                   /* and so are the names (apps) */
	uint8_t     icon[UI_MENU_LIST_ROWS];    /* the first page: ISL_S_ (ui/island_gfx.h) + 1, 0 = none */
	uint8_t     color[UI_MENU_LIST_ROWS];   /* its tile's color, as the tiles' */
	bool        app;                        /* an app's (UI_MenuDraw): badges in names, the note under the rows */
	bool        onoff[UI_MENU_LIST_ROWS];   /* the value is OFF or ON and nothing else: a switch */
} UiMenuSys_t;

/* The first row to show so that sel is on screen, on a list or a page of settings. */
uint8_t UI_MenuTopSys(uint8_t sel, bool list);
/* As UI_MenuDraw, with the system's rows. */
void    UI_MenuDrawSys(const UiMenuSys_t *m, bool full);

#endif
