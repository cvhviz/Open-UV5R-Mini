/* Open-UV5R-Mini: TASK MANAGER (MENU, SYSTEM): RAM, storage, what is running and the apps in the radio. */
#ifndef APP_TASKMAN_H
#define APP_TASKMAN_H

#include "app/apps.h"

extern const AppDef_t APP_TASKS;         /* the module's (module/modules.def TASKMAN) */
const AppDef_t *TASKS_Chosen(void);      /* the app picked when it closed, once, or 0 */
void TASKS_Go(const AppDef_t *a);        /* the module: this one is picked */
#define TASKS_MEM_N 7u
/* the module: RAM used (variables, buffers, Bluetooth), stack used and its size, CPU %, flags (1 dual watch, 2 VOX, 4 FM radio
 * on, 8 FM radio in the system) */
void TASKS_Mem(uint32_t v[TASKS_MEM_N]);
unsigned TASKS_StackLeft(void);         /* the least of the main stack left since power-on, bytes */
void TASKS_PaintStack(void);             /* at power-on: so the most stack ever used can be seen */
extern uint8_t gCpuLoad;                 /* percent of the time the main loop is at work (main.c) */

#endif
