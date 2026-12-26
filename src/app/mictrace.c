/* Open-UV5R-Mini: the microphone's level while sending. See app/mictrace.h. */
#include "app/mictrace.h"
#include "app/apps.h"
#include "app/audiolink.h"
#include "app/monitor.h"
#include "driver/bk4819.h"
#include "driver/system.h"
#if MON_ENABLE

#define EVERY_MS 20u
#define SAMPLES  (1000u / EVERY_MS)
static const uint16_t OVER[3] = { 16384u, 28672u, 32767u };

typedef struct { uint32_t n, over[3]; uint16_t least, most; } Sum_t;
static MicSecond_t s_sec[MIC_SECONDS], s_whole;
static uint8_t  s_first, s_n, s_tx;      /* the oldest second kept, how many wait; the transmission */
static uint8_t  s_second;
static bool     s_on, s_whole_waits;     /* sending */
static Sum_t    s_now, s_all;
static uint16_t s_v[SAMPLES];
static uint8_t  s_vn;
static uint32_t s_begin, s_next;         /* SYSTEM_Ms: of this second, of the next sample */

static void sum_new(Sum_t *s)
{
	s->n = s->over[0] = s->over[1] = s->over[2] = 0;
	s->least = 0xFFFFu;
	s->most = 0;
}

static void sum_add(Sum_t *s, uint16_t v)
{
	s->n++;
	for (unsigned i = 0; i < 3u; i++)
		s->over[i] += v > OVER[i];
	s->least = v < s->least ? v : s->least;
	s->most = v > s->most ? v : s->most;
}

static uint16_t middle(uint16_t *v, unsigned n)   /* sorts them */
{
	for (unsigned i = 1; i < n; i++) {
		uint16_t x = v[i];
		unsigned k = i;

		for (; k && v[k - 1u] > x; k--)
			v[k] = v[k - 1u];
		v[k] = x;
	}
	return n ? v[n / 2u] : 0;
}

static void say(MicSecond_t *m, const Sum_t *s, uint8_t second)
{
	m->ms = gAppsUptimeMs;
	m->n = (uint16_t)(s->n > 0xFFFFu ? 0xFFFFu : s->n);
	m->least = s->least;
	m->most = s->most;
	for (unsigned i = 0; i < 3u; i++)
		m->over[i] = (uint8_t)(s->over[i] * 100u / s->n);
	m->reg7d = BK4819_ReadRegister(BK4819_REG_7D);
	m->tx = s_tx;
	m->second = second;
}

static void second_end(void)
{
	MicSecond_t *m;

	if (s_vn >= SAMPLES / 5u) {          /* the last one may be short, but not under 0.2 s */
		if (s_n == MIC_SECONDS)
			s_first = (uint8_t)((s_first + 1u) % MIC_SECONDS);
		else
			s_n++;
		m = &s_sec[(s_first + s_n - 1u) % MIC_SECONDS];
		say(m, &s_now, ++s_second);
		m->middle = middle(s_v, s_vn);
	}
	sum_new(&s_now);
	s_vn = 0;
}

bool MICTRACE_Wanted(void) { return AUDIO_On() || MON_LiveOn(); }

void MICTRACE_Tick(bool tx, bool voice, uint16_t level)
{
	uint32_t ms;

	if (!tx && !s_on)
		return;
	ms = SYSTEM_Ms();
	if (tx && !s_on && MICTRACE_Wanted()) {
		s_on = true;
		s_whole_waits = false;
		s_first = s_n = s_second = 0;
		s_tx++;
		s_vn = 0;
		sum_new(&s_now);
		sum_new(&s_all);
		s_begin = s_next = ms;
	}
	if (!s_on)
		return;
	if (tx && voice) {
		sum_add(&s_now, level);
		sum_add(&s_all, level);
		if ((int32_t)(ms - s_next) >= 0 && s_vn < SAMPLES) {
			s_v[s_vn++] = level;
			s_next = ms + EVERY_MS;
		}
	}
	if (tx && ms - s_begin < 1000u)
		return;
	second_end();
	s_begin = ms;
	if (tx)
		return;
	s_on = false;
	if (s_n) {
		for (unsigned i = 0; i < s_n; i++)   /* the middle one of the seconds' */
			s_v[i] = s_sec[(s_first + i) % MIC_SECONDS].middle;
		say(&s_whole, &s_all, 0);
		s_whole.middle = middle(s_v, s_n);
		s_whole_waits = true;
	}
}

const MicSecond_t *MICTRACE_Next(void)
{
	return s_on ? 0 : s_n ? &s_sec[s_first] : s_whole_waits ? &s_whole : 0;
}

void MICTRACE_Sent(void)
{
	if (s_n) {
		s_first = (uint8_t)((s_first + 1u) % MIC_SECONDS);
		s_n--;
	} else
		s_whole_waits = false;
}
#else
bool MICTRACE_Wanted(void) { return false; }
void MICTRACE_Tick(bool tx, bool voice, uint16_t level) { (void)tx; (void)voice; (void)level; }
const MicSecond_t *MICTRACE_Next(void) { return 0; }
void MICTRACE_Sent(void) {}
#endif
