/* Open-UV5R-Mini: what the microphone's level register reads while the radio sends (REG_64), for a look from outside: the meter's
 * scale is a guess (app.c voice_steps), and this measures it. It changes nothing. Kept only while the sound or the main screen's
 * data goes out (app/audiolink.h, app/live.h), and only of a voice: not of a tone, the tail or an app's transmission.
 *
 * The main loop does not touch the link while the radio sends (app.c APP_Tick), so nothing can go out then, by cable or by
 * Bluetooth: the seconds wait here, the last MIC_SECONDS of them, and go out right after (live.h ~LTM). */
#ifndef APP_MICTRACE_H
#define APP_MICTRACE_H

#include <stdbool.h>
#include <stdint.h>

#define MIC_SECONDS 24u
typedef struct {
	uint32_t ms;                         /* gAppsUptimeMs at its end */
	uint16_t n, least, middle, most;     /* how many readings, one a pass of the main loop; the middle is of one every 20 ms */
	uint16_t reg7d;                      /* REG_7D as read back: the gain in its low bits */
	uint8_t  over[3];                    /* % of the readings over 1/2 and 7/8 of 15 bits, which the meter takes, and with bit 15 set */
	uint8_t  tx, second;                 /* which transmission, counting up; its second from 1, 0: the whole of it */
} MicSecond_t;

bool MICTRACE_Wanted(void);
void MICTRACE_Tick(bool tx, bool voice, uint16_t level);   /* every pass; level: REG_64, read when voice */
const MicSecond_t *MICTRACE_Next(void);   /* the next to send, 0 none (also while sending) */
void MICTRACE_Sent(void);

#endif
