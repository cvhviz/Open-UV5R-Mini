/* Open-UV5R-Mini: what TASK MANAGER (app/taskman.c, a module of the main flash since 1.0.19) needs of the system: the stack
 * painted at power-on, the memory used, the app picked. It moved out so that a whole system fits the patch stage. */
#include "app/taskman.h"
#include "app/bcast.h"
#include "driver/crash.h"
#include "store/settings.h"
#include "driver/system.h"

uint8_t gCpuLoad;

#define STACK_TOP 0xD910u                /* start.S */
#define STACK_LOW 0xC000u                /* Bluetooth's RAM is below (firmware.ld) */
#define PAINT     0x5AC35AC3u

#ifdef SPLIT_IMAGE
extern char __data_start[], __bss_end[], __ram2_end[], __btram_bss_end[];
#define SPAN(a, b) ((uint32_t)((uintptr_t)(b) - (uintptr_t)(a)))

unsigned TASKS_StackLeft(void)
{
	const uint32_t *p = (const uint32_t *)STACK_LOW;

	while ((uintptr_t)p < STACK_TOP && *p == PAINT)
		p++;
	return (unsigned)((uintptr_t)p - STACK_LOW);
}

void TASKS_PaintStack(void)
{
	uint32_t here;

	CRASH_StackLeft((uint16_t)TASKS_StackLeft());   /* the run before this one's, if the RAM kept it: CRASH_Init says whether */
	for (volatile uint32_t *p = (volatile uint32_t *)STACK_LOW; (uintptr_t)p < (uintptr_t)&here - 256u; p++)
		*p = PAINT;
}

void TASKS_Mem(uint32_t v[TASKS_MEM_N])
{
	v[0] = SPAN(__data_start, __bss_end);
	v[1] = SPAN(0x22000u, __ram2_end);
	v[2] = SPAN(0x3000u, __btram_bss_end);
	v[3] = STACK_TOP - STACK_LOW - TASKS_StackLeft();
	v[4] = STACK_TOP - STACK_LOW;
	v[5] = gCpuLoad;
	v[6] = (gStock.raw[SET_DUAL_WATCH] ? 1u : 0u) | (gStock.raw[0x3A] == 1u ? 2u : 0u)
#if APP_FM_ENABLE
	       | (BCAST_On() ? 4u : 0u) | 8u
#endif
	       | (SYSTEM_RestBad() ? 16u : gSystemNap || gSystemRest ? 32u : 0u)   /* the CPU between two passes (driver/system.h) */
	    ;
}
#else
void TASKS_PaintStack(void) {}
unsigned TASKS_StackLeft(void) { return 0; }
void TASKS_Mem(uint32_t v[TASKS_MEM_N]) { for (unsigned i = 0; i < TASKS_MEM_N; i++) v[i] = 0; }
#endif

static const AppDef_t *s_go;
void TASKS_Go(const AppDef_t *a) { s_go = a; }
const AppDef_t *TASKS_Chosen(void) { const AppDef_t *a = s_go; s_go = 0; return a; }
