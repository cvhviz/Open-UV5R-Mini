/* Open-UV5R-Mini: the receive-audio wire (docs/RX-WIRE.md), read 24 000 times a second.
 *
 * On a radio with the wire, the radio chip's audio reaches PC6 (pin 34). Timer 1 (0x1E0500, the crystal / 4; stock used the same timer
 * and interrupt 5 to sample its ADC, RE-NOTES "Sampling beside it") interrupts 24 000 times a second; each time the SAR converter's
 * result on channel 11 is taken and the next conversion started (control word 0x004A: 4 us). Every 32 samples the tap gets them, in
 * the interrupt: (reading - 512) * 16, so the wire's rest (about 470) is a little below 0. A radio without the wire gives the pin's
 * drift: nothing a decoder will find.
 *
 * ADC_Sum (the battery, VOX) pauses it for its own reading and puts the last sample in place of those missed, so the timing stays. */
#ifndef DRIVER_WIRE_H
#define DRIVER_WIRE_H

#include <stdbool.h>
#include <stdint.h>

#define WIRE_RATE  24000u
#define WIRE_BLOCK 32u

typedef void (*WireTap_t)(const int16_t *x, uint32_t n);

bool     WIRE_Start(WireTap_t tap);      /* false: it already runs for another */
/* The same, but the converter reads the DAC's right output (channel 15) and not PC6: on a radio without the wire the received sound
 * comes back onto it once the DAC lets go of it (FMRX_OutFree; app/audiolink.c). It rests near 0 and swings less than the wire. */
bool     WIRE_StartOut(WireTap_t tap);
void     WIRE_Stop(void);
/* Whether this chip holds and lets through interrupts by priority as JieLi's headers say (driver/irq.h IRQ_Mask), tried with Timer 1 for
 * a millisecond, once: bit 0 a mask of 6 holds priority 2 and lets 7 through; bit 1 priority 7 comes in the middle of a handler of
 * priority 2. Timer 1 has to be free: bt_le.c asks as Bluetooth starts */
unsigned WIRE_MaskTest(void);
unsigned WIRE_Masks(void);               /* its last answer, 0 before */
bool     WIRE_On(void);
uint32_t WIRE_Count(void);               /* samples since WIRE_Start (missed ones counted, filled in) */
uint32_t WIRE_Filled(void);              /* of those, the ones filled in: for ADC_Sum, and where the interrupt came late */
extern void (*volatile gWireAfter)(void);   /* the system's: called in the interrupt after each block (the DAC's feed, fmrx.c) */

/* driver/adc.c's */
bool     WIRE_Pause(void);               /* true: it ran (give it to WIRE_Resume) */
void     WIRE_Resume(bool was);
#endif
