# R.C. Pro-Am II build.
#
#   make            build/rcproam2.nes, the original, made from the
#                   converted source, and build/rcproam2_net.nes, the
#                   netplay ROM, on an MMC5 (net/cart.inc)
#   make verify     check the original against the ROM's SHA-512
#   make test       the simulation's tests (needs requirements-dev.txt)
#   make trace      tools/entries.txt again, from the game run on the
#                   simulated console (tools/trace.py)
#   make bench      the race's dropped frames, the original against a
#                   session, for each race (tools/bench.py)
#   make profile    where a race's frames go, routine by routine
#                   (tools/profile.py)
#   make patches    write patches/ again from the sources in build/src
#   make bps        dist/rcproam2_net.bps again, the netplay ROM as a
#                   patch to the game, which players apply to their own
#   make clean
#
# The game is not here. There is no disassembly of it to start from, so
# tools/convert.py makes one: ca65 source in build/gen, every byte of it
# from baserom.nes, which whoever builds has to put here, with the names
# and comments of tools/game.map. The game has no CHR ROM (its 8 KB of CHR
# is RAM). The source is copied to build/src, and patches/ puts the
# netplay's lines into the copy. Everything they add is under .ifdef
# NETPLAY, so rcproam2.nes stays the original, byte for byte, and
# `make verify` says so.

PYTHON ?= $(if $(wildcard ../../.venv/bin/python),../../.venv/bin/python,python3)
BUILD ?= build
# The netplay ROM's link is nesp32's, at the top of this repository (two
# directories up). From it come the link's library for the console and the
# numbers the two ends share; its link and services are built for this
# computer, for the tests to run the ROM against. The original ROM needs
# none of it.
NESP32 ?= ../..
NESP_BUILD ?= $(abspath $(BUILD))/nesp
export NESP32 NESP_BUILD
NESP := $(NESP_BUILD)/nesp.stamp
NESP_LIB := $(NESP32)/nes/lib/nesp.inc $(NESP32)/nes/lib/gen_link.py
ROM := $(BUILD)/rcproam2.nes
NET_ROM := $(BUILD)/rcproam2_net.nes
# The netplay ROM as a patch to the US release, for players who build
# nothing: kept in the repository, as it holds none of the game
# (tools/gen_patch.py refuses one that would).
DIST := dist
GEN_PATCH := $(NESP32)/tools/gen_patch.py
# R.C. Pro-Am II (USA), with its iNES header.
SHA512_ORIGINAL := d032c13d7162312033a76eb2015c1101ec3ba713976ae16d72cc611c40ca10c43c5032ba7584047539a907ec727d0dfe1db884a5d69e23d506c306aa55eed379
BASEROM ?= baserom.nes
GEN := $(BUILD)/gen
SRC := $(BUILD)/src
CONVERTED := $(BUILD)/converted.stamp
UPSTREAM := $(BUILD)/upstream.stamp
PATCHED := $(patsubst patches/%.patch,%,$(wildcard patches/*.patch))
NAMES := header rcproam2
SOURCES := $(NAMES:%=$(SRC)/%.asm)
OBJECTS := $(NAMES:%=$(BUILD)/orig/%.o)
NET_OBJECTS := $(NAMES:%=$(BUILD)/net/%.o)
NET_SOURCES := $(wildcard net/*.inc) $(BUILD)/link.inc $(BUILD)/font.chr $(BUILD)/fast_gen.inc $(NESP_LIB) $(NESP)
NET_INCLUDES := -I net -I $(BUILD) -I $(NESP_BUILD) -I $(NESP32)/nes/lib

.PHONY: all verify test trace bench profile patches bps clean FORCE

all: $(ROM) $(NET_ROM)

.SECONDARY:

$(BUILD) $(BUILD)/orig $(BUILD)/net:
	mkdir -p $@

$(CONVERTED): tools/convert.py tools/game.map $(wildcard tools/entries.txt) $(BASEROM) | $(BUILD)
	rm -rf $(GEN) $(BUILD)/convert
	$(PYTHON) tools/convert.py $(BASEROM) $(BUILD)/convert
	mv $(BUILD)/convert/src $(GEN)
	rmdir $(BUILD)/convert
	touch $@

# The converted sources, copied and patched. A patch that has changed
# makes them again.
$(UPSTREAM): $(CONVERTED) $(PATCHED:%=patches/%.patch)
	rm -rf $(SRC)
	cp -R $(GEN) $(SRC)
	for name in $(PATCHED); do patch -s -p1 -d $(BUILD) < patches/$$name.patch || exit 1; done
	touch $@

$(SOURCES): $(UPSTREAM) ;

$(BASEROM):
	@echo "no $(BASEROM): the game is built from the ROM"; exit 1

# nesp32's own Makefile knows what of it is out of date.
$(NESP): FORCE | $(BUILD)
	$(MAKE) -s -C $(NESP32) BUILD=$(NESP_BUILD) proto host
	@test -f $@ || touch $@

# The session's line, in CPU cycles a bit (PEER's RATE): the netplay ROM
# asks its nesp32 for it once a session has begun. 21 is the link's own;
# 14 is what Rescue Rangers runs at, tried on hardware there.
NET_RATE ?= 14

# The library's serial routines: the receiver that gives up by counting,
# since every exchange is made in an NMI, and both routines on the one page
# net/rcproam2_net.cfg has for them; and the session's pair at NET_RATE.
$(BUILD)/link.inc: $(NESP_LIB) $(NESP) Makefile
	$(PYTHON) $(NESP32)/nes/lib/gen_link.py $(NESP_BUILD) $@ --timeout --pack \
		--short-period=$(NET_RATE) $(LINK_OPTIONS)

$(BUILD)/orig/%.o: $(SRC)/%.asm | $(BUILD)/orig
	ca65 --debug-info -o $@ $<

# What net/fast.inc's quicker routines take from the player's ROM: the
# cars' pictures as code, and the routines the far calls go to.
$(BUILD)/fast_gen.inc: tools/fast_gen.py $(BASEROM) | $(BUILD)
	$(PYTHON) tools/fast_gen.py $(BASEROM) $@

# The menu's letters (net/menu.inc): the title has none in the CHR RAM.
$(BUILD)/font.chr: tools/font.py | $(BUILD)
	$(PYTHON) tools/font.py $@

$(BUILD)/net/%.o: $(SRC)/%.asm $(NET_SOURCES) | $(BUILD)/net
	ca65 -D NETPLAY --debug-info --bin-include-dir $(BUILD) $(NET_INCLUDES) -o $@ $<

$(NET_ROM): $(NET_OBJECTS) net/rcproam2_net.cfg
	ld65 -C net/rcproam2_net.cfg --dbgfile $(BUILD)/rcproam2_net.dbg \
		-m $(BUILD)/rcproam2_net.map -o $@ $(NET_OBJECTS)

# The netplay ROM with a dump of both consoles' RAM on Select and Start in
# the shop (NET_SHOP_DUMP), for looking at a shop on hardware.
DEBUG_ROM := $(BUILD)/rcproam2_net_debug.nes
DEBUG_OBJECTS := $(NAMES:%=$(BUILD)/netdebug/%.o)
.PHONY: debug
debug: $(DEBUG_ROM)
$(BUILD)/netdebug:
	mkdir -p $@
$(BUILD)/netdebug/%.o: $(SRC)/%.asm $(NET_SOURCES) | $(BUILD)/netdebug
	ca65 -D NETPLAY -D NET_SHOP_DUMP --debug-info --bin-include-dir $(BUILD) $(NET_INCLUDES) -o $@ $<
$(DEBUG_ROM): $(DEBUG_OBJECTS) net/rcproam2_net.cfg
	ld65 -C net/rcproam2_net.cfg --dbgfile $(BUILD)/rcproam2_net_debug.dbg \
		-m $(BUILD)/rcproam2_net_debug.map -o $@ $(DEBUG_OBJECTS)

# Where a session's race loses its frames, in Mesen as one plays it:
# probes/measure.lua with the netplay ROM's addresses, to run in a Script
# Window beside nesp32.lua.
MEASURE_LUA := $(BUILD)/rcproam2_measure.lua
.PHONY: measure
measure: $(MEASURE_LUA)
$(MEASURE_LUA): $(NET_ROM) probes/measure.lua tools/measure.py
	$(PYTHON) tools/measure.py $(BUILD)/rcproam2_net.dbg probes/measure.lua $@

$(ROM): $(OBJECTS) rcproam2.cfg
	ld65 -C rcproam2.cfg --dbgfile $(BUILD)/rcproam2.dbg -o $@ $(OBJECTS)

verify: $(ROM)
	@test "$$(shasum -a 512 $(ROM) | cut -d' ' -f1)" = "$(SHA512_ORIGINAL)" \
		&& echo "$(ROM) matches the original" \
		|| { echo "$(ROM) differs from the original"; exit 1; }

# On every core if this Python has pytest-xdist (conftest.py at the top of
# nesp32 starts the longest first).
XDIST = $(shell $(PYTHON) -c 'import xdist' 2>/dev/null \
	&& printf '%s' '-n auto --dist load --maxschedchunk 1')

test:
	$(PYTHON) -m pytest $(XDIST) -q tests

# From the original as built, once it is known to be the game: the patch
# is for the US release and no other.
bps: verify $(NET_ROM)
	mkdir -p $(DIST)
	$(PYTHON) $(GEN_PATCH) $(ROM) $(NET_ROM) $(DIST)/rcproam2_net.bps

trace: $(BASEROM)
	$(PYTHON) tools/trace.py $(BASEROM) tools/entries.txt

# The race's dropped frames, the original against a session, race by race:
# make bench BENCH_OPTIONS="--races 1,16,32 --frames 1500"
bench: $(ROM) $(NET_ROM) $(NESP)
	$(PYTHON) tools/bench.py $(ROM) $(BUILD)/rcproam2.dbg $(NET_ROM) $(BUILD)/rcproam2_net.dbg $(BENCH_OPTIONS)

# Where a race's frames go, routine by routine, player 1's console in a
# session (tools/profile.py):
# make profile PROFILE_OPTIONS="--race 20 --frames 600 --each"
profile: $(ROM) $(NET_ROM) $(NESP)
	$(PYTHON) tools/profile.py $(ROM) $(BUILD)/rcproam2.dbg $(NET_ROM) $(BUILD)/rcproam2_net.dbg $(PROFILE_OPTIONS)

# What a source in build/src has that the converted one has not.
PATCH_OF = diff -U0 --label a/src/$(1).asm --label b/src/$(1).asm \
	$(GEN)/$(1).asm $(SRC)/$(1).asm

patches: $(UPSTREAM)
	mkdir -p patches
	$(foreach name,header rcproam2,$(call PATCH_OF,$(name)) > patches/$(name).patch; test $$? -le 1;)

# Not while build/src has changes that patches/ has not.
clean:
	@if [ -f $(UPSTREAM) ] && [ -d $(GEN) ]; then \
		for name in $(PATCHED); do \
			$(call PATCH_OF,$$name) | cmp -s - patches/$$name.patch || { \
				echo "$(SRC)/$$name.asm has changes that patches/ has not:" \
					"make patches, or delete $(BUILD) yourself"; exit 1; }; \
		done; fi
	rm -rf $(BUILD)

FORCE:
