/* Open-UV5R-Mini: channel zones, a table in the external flash. A zone is a named set of memory channels; a channel
 * can be in several. Programming writes it (app/program.c), and with saving built in so do the CHANNEL menu's ZONES
 * (ZONES_Member) and the apps (ZONES_Write through SYS_FEATURE_ZONE revision 2).
 *
 * The layout is MM9PDY's MMZ1 version 1 (written by Codeplug Studio), so one table serves both firmwares:
 *   0xC000  header, 64 bytes: "MMZ1", version 1, zone count 0-24, flags 0, 0, u16 999 (the slot count), zeros,
 *           and at 62 a CRC-16/XMODEM over bytes 0-61, the names and the bitmaps of the zones counted
 *   0xC200  16 bytes a zone: 12 of name (printable ASCII, zero padded), u16 member count, 0, 0. Of the first of the two
 *           zeros bit 0 is ours (2026-12-24): a scan of all channels leaves the zone out (ZONES_Skips). It is in the zone's
 *           own record so that it goes where the zone goes. Nobody checks these two but for the CRC: older systems of ours
 *           read the table as ever, and write 0 there when they change it
 *   0xC400  128 bytes a zone: bit n & 7 of byte n >> 3 is channel n (0-based); bits from 999 on are 0
 * The scan-set and order blocks that may follow (MMZS, MMZO) are not read. */
#ifndef APP_ZONES_H
#define APP_ZONES_H

#include <stdbool.h>
#include <stdint.h>
#include "store/settings.h"          /* SETTINGS_ENABLE_SAVE */

#define ZONES_ADDR      0xC000u
#define ZONES_NAMES     (ZONES_ADDR + 0x200u)
#define ZONES_BITS      (ZONES_ADDR + 0x400u)
#define ZONES_MAX       24u
#define ZONES_NAME_LEN  12u
#define ZONES_BITS_LEN  128u
#define ZONES_SECTOR    4096u

/* The number of zones, 0 if there is no table or it fails a check. Reads up to 3.5 KB: call at start-up and after
 * programming, and keep the answer. */
unsigned ZONES_Check(void);
/* The name of zone z (0-based, below ZONES_Check's answer). */
void ZONES_Name(unsigned z, char name[ZONES_NAME_LEN + 1u]);
/* The zones marked to be left out of a scan of all channels, a bit each. zones: ZONES_Check's answer. */
uint32_t ZONES_Skips(unsigned zones);
/* What a scan of all channels leaves out when it skips these zones (a bit each): the channels that are in zones, and only in
 * skipped ones. One that is also in another zone stays, and so does one in none. False: none is left out, and out is all 0.
 * Reads the zones' bitmaps, 3 KB at most, and nothing when no zone is skipped. */
bool ZONES_LeftOut(unsigned zones, uint32_t skips, uint8_t out[ZONES_BITS_LEN]);
/* Is channel n (0-based) in zone z? */
bool ZONES_Has(unsigned z, unsigned n);
/* The next / previous filled channel of zone z from n (wrapping; n may be -1 or outside the zone), or -1 if the zone
 * has none. */
int  ZONES_Next(unsigned z, int n, int dir);

#if SETTINGS_ENABLE_SAVE
/* Write the table from sec, the sector's 4096 bytes as they are to be. The count is sec[5] (0-24); the header's other
 * fields, each zone's member count and the CRC are filled in here, the bits from channel 999 on cleared, and of the two
 * bytes after the member count the skip mark kept. A name
 * that is empty, not printable ASCII or not zero padded refuses the write, and the flash is left as it was. Otherwise
 * the sector is erased and written with the header last, so a write cut short leaves no table rather than a wrong
 * one, then checked with ZONES_Check. sec may be STORE_Sector() (store/channels.h): the caller then calls
 * STORE_SectorDone() when this returns, whatever it returns. */
bool ZONES_Write(uint8_t *sec);
/* Put channel n in zone z or take it out (both 0-based), through STORE_Sector() and STORE_SectorDone(). True when the
 * table says so after. */
bool ZONES_Member(unsigned z, unsigned n, bool in);
#endif

#endif
