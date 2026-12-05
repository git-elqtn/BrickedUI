###########################################################

ifeq (,$(PLATFORM))
PLATFORM=$(UNION_PLATFORM)
endif

ifeq (,$(PLATFORM))
	$(error please specify PLATFORM, eg. PLATFORM=trimui make)
endif

ifeq (,$(CROSS_COMPILE))
	$(error missing CROSS_COMPILE for this toolchain)
endif

###########################################################

include ../../$(PLATFORM)/platform/makefile.env
SDL?=SDL

###########################################################

TARGET = nextui
INCDIR = -I. -I../common/ -I../../$(PLATFORM)/platform/
SOURCE = $(TARGET).c brickedui_theme.c ../common/scaler.c ../common/utils.c ../common/config.c ../common/api.c ../../$(PLATFORM)/platform/platform.c

CC = $(CROSS_COMPILE)gcc
CFLAGS  += $(OPT)
CFLAGS  += $(INCDIR) -DPLATFORM=\"$(PLATFORM)\" -std=gnu99
LDFLAGS	 += -lmsettings

# Option 3: Unified Single-Process (nextui + minarch) + Pause-in-RAM Quick Resume
ifneq (,$(filter $(PLATFORM),tg5040 tg5050 h700 my355 desktop))
INCDIR += -I../minarch/ -I../minarch/libretro-common/include/
CFLAGS += -I../minarch/ -I../minarch/libretro-common/include/ -DBRICKED_EMBEDDED_MINARCH
SOURCE += ../minarch/minarch.c ../minarch/ma_cheats.c ../minarch/ma_rewind.c ../minarch/ma_audio.c ../minarch/ma_input.c \
          ../minarch/ma_options.c ../minarch/ma_frontend_opts.c ../minarch/ma_saves.c ../minarch/ma_video.c ../minarch/ma_core.c \
          ../minarch/ma_game.c ../minarch/ma_environment.c ../minarch/ma_config.c ../minarch/ma_menu.c ../minarch/ma_runframe.c \
          ../common/notification.c ../common/http.c ../common/ra_badges.c ../common/ra_offline.c ../common/ra_sync.c \
          ../common/ra_event_queue.c ../minarch/ra_integration.c ../minarch/chd_reader.c
LDFLAGS += -lsamplerate -llz4 -lrcheevos -lchdr -lcrypto
CFLAGS += -DRC_CLIENT_SUPPORTS_HASH -DHAS_CHEEVOS -DHAS_CHDR
ifeq ($(PLATFORM), desktop)
ifeq ($(UNAME_S),Linux)
CFLAGS += `pkg-config --cflags libzip`
LDFLAGS += `pkg-config --libs libzip` -lz
else
LDFLAGS += -lzip -lz
endif
LDFLAGS += -Wl,-rpath,'$$ORIGIN'
else
LDFLAGS += -L../minarch/libretro-common -lsrm -lzip -lz -lasound
CFLAGS += -DHAS_SRM
endif
endif

BUILD_DATE!=date +%Y.%m.%d
BUILD_HASH!=cat ../../hash.txt
CFLAGS += -DBUILD_DATE=\"${BUILD_DATE}\" -DBUILD_HASH=\"${BUILD_HASH}\"

PRODUCT= build/$(PLATFORM)/$(TARGET).elf

all: $(PREFIX_LOCAL)/include/msettings.h
	mkdir -p build/$(PLATFORM)
	$(CC) $(SOURCE) -o $(PRODUCT) $(CFLAGS) $(LDFLAGS)
clean:
	rm -f $(PRODUCT)

$(PREFIX_LOCAL)/include/msettings.h:
	cd ../../$(PLATFORM)/libmsettings && make
