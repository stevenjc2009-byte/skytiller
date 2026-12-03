# Skytiller server. `make` builds ./skytiller-server from only what it needs:
# source/net (buffers, link, relay: not the game side net_craft / net_sync) and server/*.c. No sim, no 3DS code.
# Run from the server/ directory, or point SRC at the project's source/ directory.
SRC ?= ../source
CFLAGS ?= -O2
CFLAGS += -std=gnu99 -Wall -Wextra -Wdouble-promotion -I$(SRC) -I.
LDLIBS += $(if $(findstring Windows,$(OS)),-lws2_32,)

NETSRC := $(SRC)/net/net_buf.c $(wildcard $(SRC)/net/net_link*.c $(SRC)/net/net_relay*.c)
OBJ := main.o store.o selftest.o $(NETSRC:$(SRC)/net/%.c=nl_%.o)

skytiller-server: $(OBJ)
	$(CC) $(CFLAGS) -o $@ $(OBJ) $(LDFLAGS) $(LDLIBS)

nl_%.o: $(SRC)/net/%.c
	$(CC) $(CFLAGS) -c -o $@ $<

%.o: %.c
	$(CC) $(CFLAGS) -c -o $@ $<

main.o selftest.o: net_kit.h store.h selftest.h
store.o: store.h

check: skytiller-server
	./skytiller-server --selftest

clean:
	rm -f *.o skytiller-server skytiller-server.exe

.PHONY: check clean
