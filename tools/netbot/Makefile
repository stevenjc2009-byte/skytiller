# netbot + test server, built with the host gcc (Windows or Linux). Objects go to ../../build/n6/obj
# (shared by both). Run from tools/netbot:   make -j4 all      make NB_SAN=1 all   (trap-on-error UBSan build)
#   make          -> ../../build/n6/netbot.exe and ../../build/n6/skytiller-server.exe
CC := gcc
SRC := ../../source
SRV := ../../server
OUT := ../../build/n6
OBJ := $(OUT)/obj
SAN :=
ifeq ($(NB_SAN),1)
SAN := -fsanitize=undefined -fsanitize-undefined-trap-on-error -fstack-protector-all
OBJ := $(OUT)/obj-san
EXE := -san
endif
CFLAGS ?= -O1
CFLAGS += -std=gnu99 -Wall -Wextra -Wdouble-promotion -I$(SRC) -I$(SRV) $(SAN)
ifneq ($(shell grep -c "int uid, int pad" $(SRC)/sim/blueprint.h),0)
CFLAGS += -DNB_PAD_API
endif
ifeq ($(OS),Windows_NT)
LIBS := -lws2_32 -lwinmm -lpsapi -lm
EXT := .exe
else
LIBS := -lm
EXT :=
endif

SIMSRC := $(wildcard $(SRC)/core/*.c) $(wildcard $(SRC)/sim/*.c) $(wildcard $(SRC)/net/*.c)
BOTSRC := $(wildcard *.c)
RELAY  := net_buf net_link net_link_rx net_relay net_relay_join net_relay_msg net_relay_rate net_relay_save net_relay_warp net_relay_late net_relay_check net_relay_race net_relay_mark
SRVSRC := $(SRV)/main.c $(SRV)/store.c $(SRV)/selftest.c $(RELAY:%=$(SRC)/net/%.c)

SIMOBJ := $(foreach f,$(SIMSRC),$(OBJ)/$(subst /,_,$(patsubst %.c,%.o,$(subst ../,,$(f)))))
BOTOBJ := $(foreach f,$(BOTSRC),$(OBJ)/nb_$(patsubst %.c,%.o,$(f)))
SRVOBJ := $(foreach f,$(SRVSRC),$(OBJ)/sv_$(subst /,_,$(patsubst %.c,%.o,$(subst ../,,$(f)))))

all: $(OUT)/netbot$(EXE)$(BV)$(EXT) $(OUT)/skytiller-server$(EXE)$(SV)$(EXT)

$(OUT)/netbot$(EXE)$(BV)$(EXT): $(BOTOBJ) $(SIMOBJ)
	$(CC) $(CFLAGS) -o $@ $^ $(LIBS)

$(OUT)/skytiller-server$(EXE)$(SV)$(EXT): $(SRVOBJ)
	$(CC) $(CFLAGS) -o $@ $^ $(LIBS)

$(OBJ):
	mkdir -p $(OBJ)

define rule_sim
$(OBJ)/$(subst /,_,$(patsubst %.c,%.o,$(subst ../,,$(1)))): $(1) | $(OBJ)
	$(CC) $(CFLAGS) -c -o $$@ $$<
endef
define rule_bot
$(OBJ)/nb_$(patsubst %.c,%.o,$(1)): $(1) $(wildcard *.h) | $(OBJ)
	$(CC) $(CFLAGS) -c -o $$@ $$<
endef
define rule_srv
$(OBJ)/sv_$(subst /,_,$(patsubst %.c,%.o,$(subst ../,,$(1)))): $(1) $(wildcard $(SRV)/*.h) | $(OBJ)
	$(CC) $(CFLAGS) -c -o $$@ $$<
endef
$(foreach f,$(SIMSRC),$(eval $(call rule_sim,$(f))))
$(foreach f,$(BOTSRC),$(eval $(call rule_bot,$(f))))
$(foreach f,$(SRVSRC),$(eval $(call rule_srv,$(f))))

.PHONY: all
