/* Open-UV5R-Mini: stock channel memory. See store/channels.h. */
#include "store/channels.h"
#include "store/settings.h"
#include "radio/tones.h"
#if defined(__PI32V2__) && defined(APP_FM_ENABLE) && APP_FM_ENABLE
#include "radio/rds.h"
#endif
#ifndef CHANNELS_HOST_TEST
#include "driver/extflash.h"
#else
void EXTFLASH_Read(uint32_t addr, uint8_t *buf, uint32_t len);
int  EXTFLASH_Erase4K(uint32_t addr);
int  EXTFLASH_Program(uint32_t addr, const uint8_t *buf, uint32_t len);
#endif

static bool bcd32(const uint8_t *p, uint32_t *out)
{
	uint32_t v = 0;

	for (int i = 3; i >= 0; i--) {
		uint8_t hi = p[i] >> 4, lo = p[i] & 15u;
		if (hi > 9 || lo > 9)
			return false;
		v = v * 100u + hi * 10u + lo;
	}
	*out = v;
	return true;
}

static uint16_t tone(const uint8_t *p)
{
	return TONE_Normalise((uint16_t)(p[0] | p[1] << 8));
}

_Static_assert(sizeof(Channel_t) == 36, "Channel_t: apps built before have this size");

bool CHANNEL_Decode(const uint8_t rec[CHANNEL_SIZE], Channel_t *ch)
{
	int i;

	if (rec[0] == 0xFF || !bcd32(rec, &ch->rx) || ch->rx == 0)
		return false;
	if ((rec[4] & rec[5] & rec[6] & rec[7]) == 0xFF || !bcd32(rec + 4, &ch->tx))
		ch->tx = 0;
	else if (ch->tx == 0)
		ch->tx = ch->rx;                 /* 00 00 00 00 read as simplex */
	ch->rx_tone = tone(rec + 8);
	ch->tx_tone = tone(rec + 10);
	ch->low_power = (rec[14] & 3u) != 0;
	ch->ptt_id = rec[13] & 3u;
	ch->narrow = (rec[15] & 0x40u) != 0;
	ch->scan = (rec[15] & 0x04u) != 0;
	ch->has_ext = (uint8_t)(0x5Au ^ (uint8_t)(rec[16] + rec[17] + rec[18])) == rec[19];
	ch->mode = ch->has_ext ? rec[16] : 0;
	ch->mod = ch->has_ext ? rec[17] & 3u : 0;
	ch->mode_idx = ch->has_ext ? rec[17] >> 2 & 3u : 0;
	ch->step = ch->has_ext ? rec[17] >> 4 : 0;
	ch->squelch = ch->has_ext ? rec[18] & 15u : 0;
	ch->no_wfm = ch->has_ext && (rec[18] & 0x80u);
	for (i = 0; i < 12 && rec[20 + i] && rec[20 + i] != 0xFF; i++)
		ch->name[i] = (char)(rec[20 + i] >= 0x20 && rec[20 + i] < 0x7F ? rec[20 + i] : '?');
	while (i && ch->name[i - 1] == ' ')   /* CHIRP pads names with spaces: an all-space name is no name */
		i--;
	ch->name[i] = 0;
	return true;
}

bool CHANNEL_Load(uint16_t n, Channel_t *ch)
{
	uint8_t rec[CHANNEL_SIZE];

	if (n >= CHANNEL_COUNT)
		return false;
	EXTFLASH_Read((uint32_t)n * CHANNEL_SIZE, rec, sizeof rec);
	return CHANNEL_Decode(rec, ch);
}

bool CHANNEL_Filled(uint16_t n)
{
	uint8_t freq[4];
	uint32_t rx;

	if (n >= CHANNEL_COUNT)
		return false;
	EXTFLASH_Read((uint32_t)n * CHANNEL_SIZE, freq, sizeof freq);
	return freq[0] != 0xFF && bcd32(freq, &rx) && rx != 0;
}

int CHANNEL_Next(int n, int dir)
{
	for (unsigned k = 1; k <= CHANNEL_COUNT; k++) {
		int m = (n + dir * (int)k) % (int)CHANNEL_COUNT;

		if (m < 0)
			m += (int)CHANNEL_COUNT;
		if (CHANNEL_Filled((uint16_t)m))
			return m;
	}
	return -1;
}

/* ------------------------------------------------------------------------------------------- writing */
static void put_bcd32(uint8_t *p, uint32_t v)
{
	for (int i = 0; i < 4; i++) {
		uint32_t two = v % 100u;
		p[i] = (uint8_t)((two / 10u) << 4 | two % 10u);
		v /= 100u;
	}
}

void CHANNEL_Encode(uint8_t rec[CHANNEL_SIZE], const Channel_t *ch, const uint8_t old[CHANNEL_SIZE])
{
	int i;

	for (i = 0; i < (int)CHANNEL_SIZE; i++)
		rec[i] = old && old[0] != 0xFF ? old[i] : 0x00;      /* bytes we don't model are kept (signal code etc.) */
	put_bcd32(rec, ch->rx);
	if (ch->tx)
		put_bcd32(rec + 4, ch->tx);
	else
		rec[4] = rec[5] = rec[6] = rec[7] = 0xFF;            /* receive only */
	rec[8] = (uint8_t)ch->rx_tone;
	rec[9] = (uint8_t)(ch->rx_tone >> 8);
	rec[10] = (uint8_t)ch->tx_tone;
	rec[11] = (uint8_t)(ch->tx_tone >> 8);
	rec[13] = (uint8_t)((rec[13] & ~3u) | (ch->ptt_id & 3u));
	rec[14] = (uint8_t)((rec[14] & ~3u) | (ch->low_power ? 1u : 0u));
	rec[15] = (uint8_t)((rec[15] & ~0x44u) | (ch->narrow ? 0x40u : 0u) | (ch->scan ? 0x04u : 0u));
	if (ch->has_ext) {
		rec[16] = ch->mode;
		rec[17] = (uint8_t)((ch->mod & 3u) | (ch->mode_idx & 3u) << 2 | (ch->step & 15u) << 4);
		rec[18] = (uint8_t)((ch->squelch & 15u) | (ch->no_wfm ? 0x80u : 0u));
		rec[19] = (uint8_t)(0x5Au ^ (uint8_t)(rec[16] + rec[17] + rec[18]));
	}
	for (i = 0; i < 12; i++) {
		char c = ch->name[i];
		rec[20 + i] = (uint8_t)(c ? c : 0);
		if (!c) {
			for (i++; i < 12; i++)
				rec[20 + i] = 0;
			break;
		}
	}
}

#if SETTINGS_ENABLE_SAVE
/* One 4 KB sector holds 128 records. A record that only clears bits (an empty slot being filled) is programmed in
 * place; anything else reads the sector, erases it and writes it back, then reads the record back to check.
 * The sector buffer is the RDS ring's 4 KB (radio/rds.h): the main RAM region has no room for one of its own, and
 * the FM interrupt, the ring's only other writer, stores nothing from STORE_Sector() until STORE_SectorDone(). */
#define STORE_SECTOR_LEN 4096u
#if defined(__PI32V2__) && defined(APP_FM_ENABLE) && APP_FM_ENABLE
uint8_t *STORE_Sector(void) { return RDS_RingLend(); }
void STORE_SectorDone(void) { RDS_RingReturn(); }
#else                                    /* the PC tests, and builds without the FM radio: its own */
static uint8_t s_sec[STORE_SECTOR_LEN];
#ifdef CHANNELS_HOST_TEST
int gStoreSectorOut;                     /* the PC tests: 1 from STORE_Sector() until STORE_SectorDone() */
uint8_t *STORE_Sector(void) { gStoreSectorOut++; return s_sec; }
void STORE_SectorDone(void) { gStoreSectorOut--; }
#else
uint8_t *STORE_Sector(void) { return s_sec; }
void STORE_SectorDone(void) { }
#endif
#endif

/* The buffer as it was edited must be what was programmed: a difference means something else wrote it. */
static uint32_t sector_sum(const uint8_t *p)
{
	uint32_t s = 0;

	for (unsigned i = 0; i < STORE_SECTOR_LEN; i++)
		s = s * 31u + p[i];
	return s;
}

int STORE_Put(uint32_t a, const uint8_t rec[CHANNEL_SIZE])
{
	uint32_t base = a & ~0xFFFu;
	uint8_t old[CHANNEL_SIZE], back[CHANNEL_SIZE];
	bool clear_only = true;
	unsigned i;

	if ((a & 31u) || (a >= CHANNEL_COUNT * CHANNEL_SIZE && (a < STORE_LO || a >= STORE_HI)))
		return -1;
	EXTFLASH_Read(a, old, sizeof old);
	for (i = 0; i < CHANNEL_SIZE; i++)
		if ((old[i] & rec[i]) != rec[i])
			clear_only = false;
	if (clear_only) {
		if (EXTFLASH_Program(a, rec, CHANNEL_SIZE))
			return -1;
	} else {
		uint8_t *sec = STORE_Sector();
		uint32_t sum;
		bool bad;

		EXTFLASH_Read(base, sec, STORE_SECTOR_LEN);
		for (i = 0; i < CHANNEL_SIZE; i++)
			sec[a - base + i] = rec[i];
		sum = sector_sum(sec);
		bad = EXTFLASH_Erase4K(base) || EXTFLASH_Program(base, sec, STORE_SECTOR_LEN) || sector_sum(sec) != sum;
		/* From the erase to the end of the program the only copy of these records is sec in RAM: a power cut here
		 * loses them. A failed erase or program (which reads back) is tried once more from it, while it is still
		 * whole (Sean's fb6621b, Bandit 1.24). */
		if (bad && sector_sum(sec) == sum)
			bad = EXTFLASH_Erase4K(base) || EXTFLASH_Program(base, sec, STORE_SECTOR_LEN) || sector_sum(sec) != sum;
		STORE_SectorDone();
		if (bad)
			return -1;
	}
	EXTFLASH_Read(a, back, sizeof back);
	for (i = 0; i < CHANNEL_SIZE; i++)
		if (back[i] != rec[i])
			return -1;
	return 0;
}

int CHANNEL_Save(uint16_t n, const Channel_t *ch)
{
	uint8_t old[CHANNEL_SIZE], rec[CHANNEL_SIZE];

	if (n >= CHANNEL_COUNT || !ch->rx)
		return -1;
	EXTFLASH_Read((uint32_t)n * CHANNEL_SIZE, old, sizeof old);
	CHANNEL_Encode(rec, ch, old);
	return STORE_Put((uint32_t)n * CHANNEL_SIZE, rec);
}

int CHANNEL_Delete(uint16_t n)
{
	uint8_t rec[CHANNEL_SIZE];

	for (unsigned i = 0; i < CHANNEL_SIZE; i++)
		rec[i] = 0xFF;                                       /* empty, as stock and CHIRP leave it */
	return n < CHANNEL_COUNT ? STORE_Put((uint32_t)n * CHANNEL_SIZE, rec) : -1;
}
#endif
