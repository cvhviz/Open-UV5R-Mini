# made by tools/mkapi.py from modules.def: do not edit
# the modules: where each is linked, its sources and its switch
MODULE_LIST :=
MODULE_SRC :=

MODULE_SRC += src/app/weather.c 
ifneq ($(ENABLE_APP_WEATHER),0)
MODULE_LIST += weather
endif
$(BUILD)/mod/weather.elf: MOD_ARGS := --defsym=APP_DEF=APP_WEATHER --defsym=APP_AT=0x01E52000 --defsym=APP_UNITS=1 --defsym=APP_RAM=0x0002A900 --defsym=APP_RAM_LEN=1536 --defsym=APP_ID=1 --defsym=APP_FLAGS=4 --defsym=APP_VER=0x010A
$(BUILD)/mod/weather.elf: $(BUILD)/src/app/weather.o
MOD_OBJ_weather := $(BUILD)/src/app/weather.o

MODULE_SRC += src/app/heard.c 
ifneq ($(ENABLE_APP_HEARD),0)
MODULE_LIST += heard
endif
$(BUILD)/mod/heard.elf: MOD_ARGS := --defsym=APP_DEF=APP_HEARD --defsym=APP_AT=0x01E52800 --defsym=APP_UNITS=1 --defsym=APP_RAM=0x0002A900 --defsym=APP_RAM_LEN=1536 --defsym=APP_ID=2 --defsym=APP_FLAGS=4 --defsym=APP_VER=0x0104
$(BUILD)/mod/heard.elf: $(BUILD)/src/app/heard.o
MOD_OBJ_heard := $(BUILD)/src/app/heard.o

MODULE_SRC += src/app/fmradio.c src/ui/screen_fm.c
ifneq ($(ENABLE_APP_FM),0)
MODULE_LIST += fmradio
endif
$(BUILD)/mod/fmradio.elf: MOD_ARGS := --defsym=APP_DEF=APP_FM --defsym=APP_AT=0x01E66000 --defsym=APP_UNITS=6 --defsym=APP_RAM=0x0002B0C0 --defsym=APP_RAM_LEN=1408 --defsym=APP_ID=0 --defsym=APP_FLAGS=0 --defsym=APP_VER=0x0212
$(BUILD)/mod/fmradio.elf: $(BUILD)/src/app/fmradio.o $(BUILD)/src/ui/screen_fm.o
MOD_OBJ_fmradio := $(BUILD)/src/app/fmradio.o $(BUILD)/src/ui/screen_fm.o

MODULE_SRC += src/app/sysinfo.c 
ifneq ($(ENABLE_APP_SYSINFO),0)
MODULE_LIST += sysinfo
endif
$(BUILD)/mod/sysinfo.elf: MOD_ARGS := --defsym=APP_DEF=APP_SYSINFO --defsym=APP_AT=0x01E53000 --defsym=APP_UNITS=1 --defsym=APP_RAM=0x0002A900 --defsym=APP_RAM_LEN=1536 --defsym=APP_ID=18 --defsym=APP_FLAGS=6 --defsym=APP_VER=0x0103
$(BUILD)/mod/sysinfo.elf: $(BUILD)/src/app/sysinfo.o
MOD_OBJ_sysinfo := $(BUILD)/src/app/sysinfo.o

MODULE_SRC += src/app/zones.c 
ifneq ($(ENABLE_APP_ZONES),0)
MODULE_LIST += zones
endif
$(BUILD)/mod/zones.elf: MOD_ARGS := --defsym=APP_DEF=APP_ZONES --defsym=APP_AT=0x01E64000 --defsym=APP_UNITS=4 --defsym=APP_RAM=0x0002A900 --defsym=APP_RAM_LEN=1536 --defsym=APP_ID=41 --defsym=APP_FLAGS=4 --defsym=APP_VER=0x020B
$(BUILD)/mod/zones.elf: $(BUILD)/src/app/zones.o
MOD_OBJ_zones := $(BUILD)/src/app/zones.o

MODULE_SRC += src/app/theme.c 
ifneq ($(ENABLE_APP_THEME),0)
MODULE_LIST += theme
endif
$(BUILD)/mod/theme.elf: MOD_ARGS := --defsym=APP_DEF=APP_THEME --defsym=APP_AT=0x01E62000 --defsym=APP_UNITS=4 --defsym=APP_RAM=0x0002A900 --defsym=APP_RAM_LEN=1536 --defsym=APP_ID=42 --defsym=APP_FLAGS=4 --defsym=APP_VER=0x0108
$(BUILD)/mod/theme.elf: $(BUILD)/src/app/theme.o
MOD_OBJ_theme := $(BUILD)/src/app/theme.o

MODULE_SRC += src/app/sdr.c 
ifneq ($(ENABLE_APP_SDR),0)
MODULE_LIST += sdr
endif
$(BUILD)/mod/sdr.elf: MOD_ARGS := --defsym=APP_DEF=APP_SDR --defsym=APP_AT=0x01E5C000 --defsym=APP_UNITS=12 --defsym=APP_RAM=0x0002A900 --defsym=APP_RAM_LEN=1536 --defsym=APP_ID=43 --defsym=APP_FLAGS=4 --defsym=APP_VER=0x010F
$(BUILD)/mod/sdr.elf: $(BUILD)/src/app/sdr.o
MOD_OBJ_sdr := $(BUILD)/src/app/sdr.o
MOD_STAMP_sdr := --shortcuts LIST,LEVEL,AUTO

MODULE_SRC += src/app/channels.c 
ifneq ($(ENABLE_APP_CHANS),0)
MODULE_LIST += channels
endif
$(BUILD)/mod/channels.elf: MOD_ARGS := --defsym=APP_DEF=APP_CHANS --defsym=APP_AT=0x01E54000 --defsym=APP_UNITS=4 --defsym=APP_RAM=0x0002A900 --defsym=APP_RAM_LEN=1536 --defsym=APP_ID=44 --defsym=APP_FLAGS=4 --defsym=APP_VER=0x0202
$(BUILD)/mod/channels.elf: $(BUILD)/src/app/channels.o
MOD_OBJ_channels := $(BUILD)/src/app/channels.o
