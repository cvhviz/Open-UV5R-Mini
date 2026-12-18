/* Open-UV5R-Mini: frequency copy, the radio part (fcopy.c): a nearby radio's frequency from the BK4819's frequency
 * counter, then its sub-audio tone, then listening there. The COPY screen (app.c) shows it. */
#ifndef RADIO_FCOPY_H
#define RADIO_FCOPY_H

#include <stdbool.h>
#include <stdint.h>

typedef enum { FCOPY_OFF, FCOPY_SEEK, FCOPY_TONE, FCOPY_LISTEN } FcopyState_t;
enum { FCOPY_UHF, FCOPY_VHF, FCOPY_350, FCOPY_BANDS };   /* the order # steps them, as stock */

void         FCOPY_Begin(uint8_t band);  /* the receiver taken (RADIO_ProbeBegin), looking on band */
void         FCOPY_Again(void);          /* looking again, the same band */
void         FCOPY_End(void);            /* the receiver back to the VFO (RADIO_ProbeEnd) */
void         FCOPY_Tick(uint16_t ms);    /* every tick; acts every 100 ms */
void         FCOPY_ToneDone(void);       /* no more looking for a tone: listening */
void         FCOPY_SetBand(uint8_t band);   /* and looking again there */
FcopyState_t FCOPY_State(void);
uint8_t      FCOPY_Band(void);
uint8_t      FCOPY_BandOf(uint32_t f);   /* the band a frequency (10 Hz) is looked for on */
const char  *FCOPY_BandName(uint8_t band);
uint32_t     FCOPY_Freq(void);           /* 10 Hz, 0 = none yet */
uint16_t     FCOPY_Tone(void);           /* radio/tones.h, 0 = none */
uint16_t     FCOPY_Rssi(void);           /* raw (as RADIO_Rssi), once found */
bool         FCOPY_Heard(void);          /* listening, the audio open */

#endif
