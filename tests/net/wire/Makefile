# Closed test network: the host-side peer behind an AF_UNIX datagram socket, and the proof that it is closed.
#   make run      build, self-test (frames in, answers out), check_closed.sh
#   make check    same, plus the sanitizer build
CC      ?= cc
CFLAGS  := -std=c99 -D_POSIX_C_SOURCE=200809L -O1 -g -Wall -Wextra -Werror -pedantic -Wno-unused-function
BUILD   := build

all: $(BUILD)/wire_peer $(BUILD)/netns_probe

$(BUILD)/wire_peer: wire_peer.c ../stack/netpeer.h
	@mkdir -p $(BUILD)/run
	$(CC) $(CFLAGS) wire_peer.c -o $@

$(BUILD)/wire_peer_san: wire_peer.c ../stack/netpeer.h
	@mkdir -p $(BUILD)/run
	$(CC) $(CFLAGS) -fsanitize=address,undefined -fno-sanitize-recover=undefined wire_peer.c -o $@

$(BUILD)/netns_probe: netns_probe.c
	@mkdir -p $(BUILD)/run
	$(CC) $(CFLAGS) netns_probe.c -o $@

run: all
	sh ./check_closed.sh

check: run $(BUILD)/wire_peer_san
	$(BUILD)/wire_peer_san --selftest $(BUILD)/run
