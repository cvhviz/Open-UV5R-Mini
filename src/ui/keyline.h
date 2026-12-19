/* Open-UV5R-Mini (personal build): the keys on a screen's bottom line, as FM RADIO's: each key in an accent badge with
 * its word after it in DIM, the last of several at the right edge. For the system's screens only: it is not in the app
 * interface (module/modules.def), so an app or a module draws its own (WEATHER, TASKS).
 *
 *   "=SEEK|A/B RDS"      a key of one sign may have its word straight after it
 *   "MENU USE|EXIT BACK" a key, a space, its word; '|' between
 *   "|EXIT BACK"         a '|' first: one key, at the right
 *   ""                   the line cleared
 * '_' in a key is a space ("ANY_KEY"). The line is 11 rows from y - 1 (the badges are 9 high from y). */
#ifndef UI_KEYLINE_H
#define UI_KEYLINE_H

#include <stdint.h>

void UI_KeyLine(const char *s, uint8_t y);
void UI_KeyLineIn(const char *s, uint8_t y, uint16_t bg, uint8_t x0, uint8_t x1);   /* between x0 and x1, on bg */

#endif
