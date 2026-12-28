/* Open-UV5R-Mini: what the radio hears, to the phone (the Remote page) over the Bluetooth link or the cable, while the page
 * asks for it ("!audio 1", app/monitor.c). Sean, 2026-12-03: "send audio picked up from wire i added as a stream over bt to my
 * phone ... and when a digital mode is active it sends only the voice frames ... but also send analog audio frames too".
 *
 *   analog   the receive-audio wire (driver/wire.h, 24 kHz), on the main screen while the squelch is open and no mode of an app
 *            runs: the wire is ours only then, an app or a mode that wants it gets it (AUDIO_Release)
 *            A radio without the wire (Island edition, 2026-12-24): the same sound, read inside the processor from the DAC's
 *            right output, let go of meanwhile (FMRX_OutFree). Key beeps take it back while they play, and are sent too
 *            Since Bandit 1.15 also in WEATHER and SDR, which hear with the same receiver and never take the wire
 *   station  broadcast FM (FM RADIO, SDR in WFM, the main screen on a station; since Bandit 1.15): it is played by the processor's own
 *            receiver, which has the DAC, so its samples are taken where they go there (FMRX_Listen). By cable: Bluetooth ends with it
 *   digital  the voice a mode app decodes and plays (FMRX_PcmPut, 8 kHz): only the voice, as only that is played
 *
 * Both go out at 6 kHz as IMA ADPCM, 4 bits a sample: 120 samples (20 ms) in a line "%", a counter digit, 4 characters of the
 * decoder's state at its start (the predictor, 16 bits, and the step index, 8), then 80 characters, six bits each as '0' + v
 * (0x30-0x6F), little end first; 50 lines a second, about 4.4 KB/s. By cable also at 8 kHz ("!audio 1 8", since Bandit 1.14): the
 * same line with "&" at its start, 15 ms each, 67 a second, 5.9 of the cable's 11.5 KB/s. It has the voice up to 3.6 kHz.
 * Bluetooth has no room for it.
 * From 24 kHz to either goes through a filter since 1.14 (audiolink.c tap). Before, it was the mean of four samples: 3.4 dB less at
 * 2.9 kHz, and what is above 3 kHz came back folded into the voice, at 3.5 kHz only 5 dB weaker (the user, 2026-12-26: muffled).
 * Each line decodes by itself: a lost one is a gap. The page (web/lib/audio.js) decodes and plays it.
 * IMA ADPCM is the public Intel/DVI algorithm; the code is ours. */
#ifndef APP_AUDIOLINK_H
#define APP_AUDIOLINK_H

#include <stdbool.h>
#include <stdint.h>

#define AUDIO_RATE     6000u
#define AUDIO_RATE_FAST 8000u            /* by cable, for a program that asks */
#define AUDIO_FRAME    120u              /* samples a line, at either rate */
#define AUDIO_LINE     (6u + AUDIO_FRAME / 2u * 4u / 3u)   /* "%" or "&", the counter, the state, 80 characters */

void AUDIO_Start(void);                  /* for the apps too: at 6 kHz, or on as it is */
void AUDIO_StartAt(bool fast);           /* fast: 8 kHz. On already at the other rate: it starts again */
void AUDIO_Stop(void);
bool AUDIO_On(void);
bool AUDIO_Fast(void);                   /* on, at 8 kHz */
bool AUDIO_FromOut(void);                /* on, and the sound is read from the DAC's output, as this radio has no wire */
void AUDIO_Pcm8k(const int16_t *x, uint32_t n);   /* a mode's decoded voice (from FMRX_PcmPut) */
void AUDIO_Tick(bool may_wire);          /* the main loop: the wire for analog, or a station's sound, when what is open is the system's */
void AUDIO_Release(void);                /* an app or a mode is about to take the wire */
bool AUDIO_Line(char *out);              /* the next line (AUDIO_LINE characters and a 0), or false */
unsigned AUDIO_Waits(void);              /* how many lines wait; from 12 on the oldest is lost */

/* HEAR (Bandit 1.25, SYS_FEATURE_HEAR): the received sound for an app, as Listen has it. 24 000 samples a second, 32 at a
 * time, to the app's tap in Timer 1's interrupt (driver/wire.h): from the wire on a radio that has one (WIRE_Start, the
 * wire's rest a little below 0), else from the DAC's right output, let go of while the app hears (FMRX_OutFree, as Listen
 * does it; WIRE_StartOut, the rest near (402 - 512) * 16 and a quarter of the wire's swing). A key beep takes the output back
 * while it plays and the output is let go of again at the next tick, so a beep is heard by the tap too.
 *   start   tap: HEAR_WIRE or HEAR_OUT, where it comes from; 0 refused: no app is running, another app hears, the converter
 *           is somebody else's (an app's WIRE_Start, the pins' stream), the DAC is the FM radio's or an app's sound's, or this
 *           build has no DAC code and the radio no wire. Listen (AUDIO LINK) yields to it as it does to an app that takes the
 *           wire, and goes on at the tick after stop.
 *   stop    ends it: the output is the DAC's again
 *   source  HEAR_WIRE or HEAR_OUT while this app hears, 0 not
 *   count   samples given to the tap since start
 * The tap is called in the interrupt: copy the samples and return, as io.c's tap does. It is the app's that called start: when
 * that app goes (EXIT, eviction, the power switch, a call, the sleep, the background ending) the system stops it, so a tap is
 * never called once its code may be gone. An app that stays as its side's mode (APP_Stay) keeps it: its RAM and code stay. */
#define HEAR_FEATURE_REV 1u
#define HEAR_FEATURE_MEMBERS 4u              /* start, stop, source, count */
#define HEAR_WIRE 1u
#define HEAR_OUT  2u
typedef void (*HearTap_t)(const int16_t *x, uint32_t n);
typedef struct {
	uint16_t size, rev;                  /* HEAR_FEATURE_REV */
	uint8_t  (*start)(HearTap_t tap);
	void     (*stop)(void);
	uint8_t  (*source)(void);
	uint32_t (*count)(void);
} HearFeature_t;
uint8_t  HEAR_Start(HearTap_t tap);
void     HEAR_Stop(void);
uint8_t  HEAR_Source(void);
uint32_t HEAR_Count(void);
/* the system's (app/app.c): whose code runs now (the open app, a mode being entered, the background's tick), so start and
 * stop are that app's; HEAR_Reset: that app is gone, so is its tap; HEAR_On: an app hears (Listen waits) */
void     HEAR_Running(const void *app);
const void *HEAR_Whose(void);            /* the app whose code runs now (HEAR_Running), or 0: AWAKE_Hold's too */
void     HEAR_Reset(const void *app);
bool     HEAR_On(void);

#endif
