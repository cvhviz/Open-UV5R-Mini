/* Open-UV5R-Mini: an app reads which zone each side is in, and sets the selected side's (SYS_FEATURE_ZONE),
 * as MENU, SCAN, ZONE does. The zone list itself the app reads from the flash, and from revision 2 writes through
 * write. Implemented in app/app.c, which holds each side's zone. */
#ifndef APP_ZONE_H
#define APP_ZONE_H

#include <stdbool.h>
#include <stdint.h>

#define ZONE_FEATURE_REV 2u

typedef struct {
	uint16_t size, rev;
	/* Side 0 is A and 1 is B: 0 all channels, 1 to the table's count. 0 for a side that is neither. */
	unsigned (*get)(unsigned side);
	/* The selected side into this zone, with MENU, SCAN, ZONE's checks. false, and nothing changed, when the
	 * radio has no zones, the selected side shows a VFO, zone is past the count, or the zone has no filled
	 * channel. */
	bool     (*set)(unsigned zone);
	/* Revision 2: the zone table (store/zones.h) from sector, its 4096 bytes as they are to be at external 0xC000,
	 * with the count in sector[5]. The header's other fields, the member counts and the CRC are filled in by the
	 * system, which copies sector first and leaves it as it was. false, and the table as it was, for a count over
	 * 24, a name that is empty, not printable or not zero padded, a build without saving, or programming going on.
	 * Channels are not touched. A side in a zone past the new count is in all channels after. */
	bool     (*write)(const uint8_t *sector);
} ZoneFeature_t;

unsigned APP_Zone(unsigned side);
bool     APP_ZoneSet(unsigned zone);
bool     APP_ZoneWrite(const uint8_t *sector);

#endif
