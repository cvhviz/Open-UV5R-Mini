/* Open-UV5R-Mini: channel zones. See store/zones.h. */
#include "store/zones.h"
#include "store/channels.h"
#ifndef CHANNELS_HOST_TEST
#include "driver/extflash.h"
#else                                    /* tests/zones_host.py: the flash is the test's */
static void (*s_read)(uint32_t, uint8_t *, uint32_t);
void zones_host_read(void (*read)(uint32_t, uint8_t *, uint32_t)) { s_read = read; }
void EXTFLASH_Read(uint32_t addr, uint8_t *buf, uint32_t len) { s_read(addr, buf, len); }
#if SETTINGS_ENABLE_SAVE
static int (*s_erase)(uint32_t);
static int (*s_prog)(uint32_t, const uint8_t *, uint32_t);
void zones_host_write(int (*erase)(uint32_t), int (*prog)(uint32_t, const uint8_t *, uint32_t))
{
	s_erase = erase;
	s_prog = prog;
}
int EXTFLASH_Erase4K(uint32_t addr) { return s_erase(addr); }
int EXTFLASH_Program(uint32_t addr, const uint8_t *buf, uint32_t len) { return s_prog(addr, buf, len); }
#endif
#endif

static uint16_t crc16(uint16_t crc, const uint8_t *p, unsigned n)
{
	while (n--) {
		crc ^= (uint16_t)(*p++ << 8);
		for (int i = 0; i < 8; i++)
			crc = (crc & 0x8000u) ? (uint16_t)((crc << 1) ^ 0x1021u) : (uint16_t)(crc << 1);
	}
	return crc;
}

static bool name_good(const uint8_t *p)
{
	unsigned n = 0;

	while (n < ZONES_NAME_LEN && p[n] >= 0x20 && p[n] <= 0x7E)
		n++;
	if (!n)
		return false;
	for (unsigned i = n; i < ZONES_NAME_LEN; i++)
		if (p[i])
			return false;
	return true;
}

unsigned ZONES_Check(void)
{
	uint8_t b[64];
	uint16_t crc, want;
	unsigned count;

	EXTFLASH_Read(ZONES_ADDR, b, sizeof b);
	count = b[5];
	if (b[0] != 'M' || b[1] != 'M' || b[2] != 'Z' || b[3] != '1' || b[4] != 1 || count > ZONES_MAX || b[6]
	    || (unsigned)(b[8] | b[9] << 8) != CHANNEL_COUNT)
		return 0;
	want = (uint16_t)(b[62] | b[63] << 8);
	crc = crc16(0, b, 62);
	for (unsigned z = 0; z < count; z++) {
		EXTFLASH_Read(ZONES_NAMES + 16u * z, b, 16);
		if (!name_good(b))
			return 0;
		crc = crc16(crc, b, 16);
	}
	for (unsigned z = 0; z < count; z++)
		for (unsigned at = 0; at < ZONES_BITS_LEN; at += sizeof b) {
			EXTFLASH_Read(ZONES_BITS + ZONES_BITS_LEN * z + at, b, sizeof b);
			/* the second half ends in channel 999's bit, which there is no channel for, and 3 spare bytes */
			if (at && ((b[124 - 64] & 0x80) || b[125 - 64] || b[126 - 64] || b[127 - 64]))
				return 0;
			crc = crc16(crc, b, sizeof b);
		}
	return crc == want ? count : 0;
}

void ZONES_Name(unsigned z, char name[ZONES_NAME_LEN + 1u])
{
	EXTFLASH_Read(ZONES_NAMES + 16u * z, (uint8_t *)name, ZONES_NAME_LEN);
	name[ZONES_NAME_LEN] = 0;
}

#define SKIP_AT 14u                      /* in a zone's 16 bytes; bit 0 */

uint32_t ZONES_Skips(unsigned zones)
{
	uint32_t skips = 0;

	for (unsigned z = 0; z < zones; z++) {
		uint8_t b;

		EXTFLASH_Read(ZONES_NAMES + 16u * z + SKIP_AT, &b, 1);
		skips |= (uint32_t)(b & 1u) << z;
	}
	return skips;
}

bool ZONES_LeftOut(unsigned zones, uint32_t skips, uint8_t out[ZONES_BITS_LEN])
{
	uint8_t any = 0;

	for (unsigned i = 0; i < ZONES_BITS_LEN; i++)
		out[i] = 0;
	if (!skips)
		return false;
	for (unsigned other = 0; other < 2u; other++)   /* the skipped ones' channels, then without the other zones' */
		for (unsigned z = 0; z < zones; z++) {
			uint8_t b[64];

			if ((skips >> z & 1u) == other)
				continue;
			for (unsigned at = 0; at < ZONES_BITS_LEN; at += sizeof b) {
				EXTFLASH_Read(ZONES_BITS + ZONES_BITS_LEN * z + at, b, sizeof b);
				for (unsigned i = 0; i < sizeof b; i++)
					out[at + i] = other ? out[at + i] & (uint8_t)~b[i] : out[at + i] | b[i];
			}
		}
	for (unsigned i = 0; i < ZONES_BITS_LEN; i++)
		any |= out[i];
	return any != 0;
}

bool ZONES_Has(unsigned z, unsigned n)
{
	uint8_t b;

	if (z >= ZONES_MAX || n >= CHANNEL_COUNT)
		return false;
	EXTFLASH_Read(ZONES_BITS + ZONES_BITS_LEN * z + (n >> 3), &b, 1);
	return (b >> (n & 7u)) & 1u;
}

#if SETTINGS_ENABLE_SAVE
bool ZONES_Write(uint8_t *sec)
{
	unsigned count = sec[5];
	uint16_t crc;

	if (count > ZONES_MAX)
		return false;
	sec[0] = 'M'; sec[1] = 'M'; sec[2] = 'Z'; sec[3] = '1';
	sec[4] = 1;
	sec[6] = 0;
	sec[7] = 0;
	sec[8] = (uint8_t)CHANNEL_COUNT;
	sec[9] = (uint8_t)(CHANNEL_COUNT >> 8);
	for (unsigned z = 0; z < count; z++) {
		uint8_t *nm = sec + (ZONES_NAMES - ZONES_ADDR) + 16u * z;
		uint8_t *bits = sec + (ZONES_BITS - ZONES_ADDR) + ZONES_BITS_LEN * z;
		unsigned members = 0;

		if (!name_good(nm))
			return false;
		bits[124] &= 0x7Fu;              /* channel 999 and on: there are none */
		bits[125] = bits[126] = bits[127] = 0;
		for (unsigned n = 0; n < CHANNEL_COUNT; n++)
			members += (bits[n >> 3] >> (n & 7u)) & 1u;
		nm[12] = (uint8_t)members;
		nm[13] = (uint8_t)(members >> 8);
		nm[SKIP_AT] &= 1u;
		nm[15] = 0;
	}
	crc = crc16(0, sec, 62);
	crc = crc16(crc, sec + (ZONES_NAMES - ZONES_ADDR), 16u * count);
	crc = crc16(crc, sec + (ZONES_BITS - ZONES_ADDR), ZONES_BITS_LEN * count);
	sec[62] = (uint8_t)crc;
	sec[63] = (uint8_t)(crc >> 8);
	if (EXTFLASH_Erase4K(ZONES_ADDR) || EXTFLASH_Program(ZONES_ADDR + 64u, sec + 64, ZONES_SECTOR - 64u)
	    || EXTFLASH_Program(ZONES_ADDR, sec, 64u))
		return false;
	return ZONES_Check() == count;
}

bool ZONES_Member(unsigned z, unsigned n, bool in)
{
	uint8_t *sec, *b;
	bool ok;

	if (n >= CHANNEL_COUNT || z >= ZONES_Check())
		return false;
	if (ZONES_Has(z, n) == in)
		return true;
	sec = STORE_Sector();                /* no return from here to STORE_SectorDone() */
	EXTFLASH_Read(ZONES_ADDR, sec, ZONES_SECTOR);
	b = sec + (ZONES_BITS - ZONES_ADDR) + ZONES_BITS_LEN * z + (n >> 3);
	*b = (uint8_t)(in ? *b | 1u << (n & 7u) : *b & ~(1u << (n & 7u)));
	ok = ZONES_Write(sec);
	STORE_SectorDone();
	return ok && ZONES_Has(z, n) == in;
}
#endif

int ZONES_Next(unsigned z, int n, int dir)
{
	if (n < 0 && dir < 0)
		n = 0;                           /* "before the first": down starts at the last */
	for (unsigned k = 1; k <= CHANNEL_COUNT; k++) {
		int m = (n + dir * (int)k) % (int)CHANNEL_COUNT;
		if (m < 0)
			m += (int)CHANNEL_COUNT;
		if (ZONES_Has(z, (unsigned)m) && CHANNEL_Filled((uint16_t)m))
			return m;
	}
	return -1;
}
