/* Open-UV5R-Mini: 16 KB of RAM for one job at a time: the cable update mode's loader (core), a patch or a module being
 * received and checked (app/updater.c), the sub-GHz capture, what big apps keep while open. */
#ifndef APP_SCRATCH_H
#define APP_SCRATCH_H

#include <stdint.h>

#define SCRATCH_LEN 0x4000u
extern uint8_t gScratch[SCRATCH_LEN];
uint8_t *SCRATCH_Get(uint32_t *len);     /* for the apps */
/* Personal build: for programming's 4 KB sector (CHIRP, the power-on picture, the fonts: app/program.c). The app that
 * has the scratch RAM is closed first (a background one ended); none has it after. */
uint8_t *SCRATCH_ForProgram(void);
/* For the remote's rich picture (app/monpic.h), only while nobody has the scratch RAM: no app, no update, no sector
 * being written; else 0. Whoever takes it later calls PIC_ScratchLost() first (SCRATCH_Get, SCRATCH_ForProgram,
 * app/updater.c). */
uint8_t *SCRATCH_ForPicture(void);

#endif
