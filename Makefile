#---------------------------------------------------------------------------------
# Skytiller - Nintendo 3DS (devkitARM + libctru + citro2d)
#
#   make                    release build  -> build-out/skytiller.3dsx
#   make AUTOTEST=1         autotest build -> build-out/skytiller-autotest.3dsx
#   make PLATFORM_ONLY=1    only core/gfx/game/platform + main (no source/sim)
#   make PRIVATE=1          server filled in from private/server.h -> skytiller-private.3dsx
#   make TAG=-x ...         private object dir build/<variant>-x, output <name>-x
#   make clean
# Each variant has its own object dir under build/ so objects never mix.
# Build from devkitPro's MSYS2 bash (see tools/build.sh).
#---------------------------------------------------------------------------------
.SUFFIXES:

ifeq ($(strip $(DEVKITARM)),)
$(error "Please set DEVKITARM in your environment (use tools/build.sh)")
endif

TOPDIR ?= $(CURDIR)
include $(DEVKITARM)/3ds_rules

APP_TITLE       := Skytiller
APP_DESCRIPTION := 2D rocket building and space flight
APP_AUTHOR      := Skytiller
ICON            ?= assets/icon.png

OUTDIR   := build-out
ROMFS    := romfs
GFXDIR   := gfx

VARIANT  := release
OUTNAME  := skytiller
DEFS     := -DCURL_STATICLIB
SRCDIRS  := source source/core source/gfx source/game source/platform

ifeq ($(AUTOTEST),1)
VARIANT  := autotest
OUTNAME  := skytiller-autotest
DEFS     += -DAUTOTEST
endif

ifeq ($(PLATFORM_ONLY),1)
VARIANT  := $(VARIANT)-platonly
OUTNAME  := $(OUTNAME)-platonly
DEFS     += -DPLATFORM_ONLY
else
SRCDIRS  += source/sim source/render source/ui source/net
endif

# PRIVATE=1: server address + join code from private/server.h built in (never published)
ifeq ($(PRIVATE),1)
VARIANT  := $(VARIANT)-private
OUTNAME  := $(OUTNAME)-private
DEFS     += -DBAKED_SERVER -I$(CURDIR)/private
endif

# TAG=name gives a private object dir + output name (parallel agents never share objects)
VARIANT  := $(VARIANT)$(TAG)
OUTNAME  := $(OUTNAME)$(TAG)
BUILD    := build/$(VARIANT)

#---------------------------------------------------------------------------------
ARCH     := -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft

CFLAGS   := -g -O2 -mword-relocations -ffunction-sections $(ARCH) \
            -Wall -Wextra -Wdouble-promotion -std=gnu11 \
            -D__3DS__ $(DEFS) \
            -I$(CURDIR)/source -isystem $(CTRULIB)/include -isystem $(PORTLIBS)/include

LDFLAGS  := -specs=3dsx.specs -g $(ARCH) -Wl,-Map,$(BUILD)/$(OUTNAME).map
LIBS     := -lcitro2d -lcitro3d -lcurl -lmbedtls -lmbedx509 -lmbedcrypto -lz -lctru -lm
LIBPATHS := -L$(CTRULIB)/lib -L$(PORTLIBS)/lib

#---------------------------------------------------------------------------------
CFILES   := $(foreach d,$(SRCDIRS),$(wildcard $(d)/*.c))
OFILES   := $(patsubst %.c,$(BUILD)/%.o,$(CFILES)) $(BUILD)/buildstamp.o
DEPFILES := $(OFILES:.o=.d)

T3SFILES := $(wildcard $(GFXDIR)/*.t3s)
T3XFILES := $(patsubst $(GFXDIR)/%.t3s,$(ROMFS)/gfx/%.t3x,$(T3SFILES))

ifeq ($(wildcard $(ICON)),)
$(warning icon $(ICON) missing - using libctru default icon)
SMDH_ICON := $(CTRULIB)/default_icon.png
else
SMDH_ICON := $(ICON)
endif

ELF      := $(BUILD)/$(OUTNAME).elf
SMDH     := $(BUILD)/$(OUTNAME).smdh
OUT3DSX  := $(OUTDIR)/$(OUTNAME).3dsx

.PHONY: all clean gfx FORCE

all: $(OUT3DSX)

gfx: $(T3XFILES)

#---------------------------------------------------------------------------------
$(ROMFS)/gfx/%.t3x: $(GFXDIR)/%.t3s
	@mkdir -p $(ROMFS)/gfx build/gfxh
	@echo tex3ds $(notdir $<)
	@tex3ds -i $< -H build/gfxh/$*.h -d build/gfxh/$*.d -o $@

$(BUILD)/%.o: %.c
	@mkdir -p $(dir $@)
	@echo $<
	@$(CC) -MMD -MP -MF $(BUILD)/$*.d $(CFLAGS) -c $< -o $@

# Build stamp: checked every make so the title screen shows the build time; the
# file is only rewritten (and the game relinked) when the minute changes.
$(BUILD)/buildstamp.c: FORCE
	@mkdir -p $(BUILD)
	@echo 'const char g_build_stamp[] = "$(shell date +%Y-%m-%d\ %H:%M) $(VARIANT)";' > $@.tmp
	@if cmp -s $@.tmp $@; then rm -f $@.tmp; else mv -f $@.tmp $@; fi

$(BUILD)/buildstamp.o: $(BUILD)/buildstamp.c
	@$(CC) $(CFLAGS) -c $< -o $@

$(ELF): $(OFILES)
	@echo linking $(notdir $@)
	@$(CC) $(LDFLAGS) $(OFILES) $(LIBPATHS) $(LIBS) -o $@

$(SMDH): $(SMDH_ICON) Makefile
	@mkdir -p $(BUILD)
	@smdhtool --create "$(APP_TITLE)" "$(APP_DESCRIPTION)" "$(APP_AUTHOR)" $(SMDH_ICON) $@

$(OUT3DSX): $(ELF) $(SMDH) $(T3XFILES) $(wildcard $(ROMFS)/snd/*.wav)
	@mkdir -p $(OUTDIR) $(ROMFS)
	@3dsxtool $(ELF) $@ --smdh=$(SMDH) --romfs=$(ROMFS)
	@echo built ... $@

FORCE:

clean:
	@echo clean ...
	@rm -rf build $(ROMFS)/gfx $(OUTDIR)

-include $(DEPFILES)
-include $(wildcard build/gfxh/*.d)
