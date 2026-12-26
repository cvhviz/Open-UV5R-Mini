/* made by tools/mkapi.py from modules.def: do not edit */
#ifndef MODULE_MODULES_H
#define MODULE_MODULES_H

#define API_MAJOR 1u
#define API_COUNT 212u
enum {
	MOD_WEATHER = 1,
	MOD_HEARD = 2,
	MOD_FMRADIO = 0,
	MOD_SYSINFO = 18,
	MOD_ZONES = 41,
	MOD_THEME = 42,
	MOD_SDR = 43,
	MOD_CHANS = 44,
};
/* one of this build's own apps (module/loader.c MODULES_Firmware: never deleted from the menu) */
#define MOD_OF_BUILD(id) ((id) == 0u || (id) == 1u || (id) == 2u || (id) == 18u || (id) == 41u || (id) == 42u || (id) == 43u || (id) == 44u)
#define MOD_RAM        0x0002A900u   /* the modules' RAM: the shared area, then each one's own */
#define MOD_RAM_SHARED 0x600u
#define MOD_RAM_END    0x0002BDC0u

#endif
