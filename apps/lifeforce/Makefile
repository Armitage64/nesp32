# Life Force build.
#
#   make            build/lifeforce.nes, the original, made from the
#                   converted source, and build/lifeforce_net.nes, the
#                   netplay ROM: the game on an MMC3 with PRG RAM
#                   (net/cart.inc), for two consoles and two nesp32s; and
#                   build/lifeforce_net_slow.nes, the same with the game's
#                   own sprite pass where the netplay has a faster one
#                   (net/sprites.inc), for the tests to hold the two alike;
#                   and build/lifeforce_net_debug.nes, the netplay ROM with
#                   NET_DEBUG, for trying the stages on hardware: Select in
#                   the pause ends the stage (net/net.inc, net_debug_pause),
#                   and the players can't die
#   make debug      that one alone
#   make verify     check it against the ROM's SHA-512
#   make test       the simulation's tests (pytest, py65)
#   make trace      tools/entries.txt again, from the game run in Mesen
#                   (tools/trace.py; some minutes)
#   make patches    write patches/ again from the sources in build/src
#   make bps        dist/lifeforce_net.bps again, the netplay ROM as a
#                   patch to the game, which players apply to their own
#   make clean
#
# The game is not here. There is no disassembly of it to start from, so
# tools/convert.py makes one: ca65 source in build/gen, every byte of it
# from baserom.nes, which whoever builds has to put here, with the names
# and comments of tools/game.map. The source is copied to build/src, and
# patches/ puts the netplay's lines into the copy, each under .ifdef
# NETPLAY, so lifeforce.nes stays the original, byte for byte.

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
ROM := $(BUILD)/lifeforce.nes
NET_ROM := $(BUILD)/lifeforce_net.nes
SLOW_ROM := $(BUILD)/lifeforce_net_slow.nes
DEBUG_ROM := $(BUILD)/lifeforce_net_debug.nes
# The netplay ROM as a patch to the US release, for players who build
# nothing: kept in the repository, as it holds none of the game
# (tools/gen_patch.py refuses one that would).
DIST := dist
GEN_PATCH := $(NESP32)/tools/gen_patch.py
# Life Force (USA), with its iNES header.
SHA512_ORIGINAL := 0bdfc5c0a0d4a117e82086f249d63b2520f9fc5258072ce35d87d90933630574a21801807c4970c51228cb1b82c487f5fa11a63075879090b69666f04ce9f98b
BASEROM ?= baserom.nes
GEN := $(BUILD)/gen
SRC := $(BUILD)/src
CONVERTED := $(BUILD)/converted.stamp
UPSTREAM := $(BUILD)/upstream.stamp
PATCHED := $(patsubst patches/%.patch,%,$(wildcard patches/*.patch))
NAMES := header lifeforce
SOURCES := $(NAMES:%=$(SRC)/%.asm)
OBJECTS := $(NAMES:%=$(BUILD)/orig/%.o)
NET_OBJECTS := $(NAMES:%=$(BUILD)/net/%.o)
SLOW_OBJECTS := $(NAMES:%=$(BUILD)/slow/%.o)
DEBUG_OBJECTS := $(NAMES:%=$(BUILD)/debug/%.o)
NET_SOURCES := $(wildcard net/*.inc) $(BUILD)/link.inc $(BUILD)/font.chr $(NESP_LIB) $(NESP)
NET_INCLUDES := -I net -I $(BUILD) -I $(NESP_BUILD) -I $(NESP32)/nes/lib

.PHONY: all verify test trace patches bps probe-roms debug clean FORCE

all: $(ROM) $(NET_ROM) $(SLOW_ROM) $(DEBUG_ROM)

debug: $(DEBUG_ROM)

.SECONDARY:

$(BUILD) $(BUILD)/orig $(BUILD)/net $(BUILD)/slow $(BUILD)/debug:
	mkdir -p $@

$(CONVERTED): tools/convert.py tools/game.map tools/entries.txt $(BASEROM) | $(BUILD)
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

# The menu's letters (net/menu.inc): the title has only those of its own lines.
$(BUILD)/font.chr: tools/font.py | $(BUILD)
	$(PYTHON) tools/font.py $@

# nesp32's own Makefile knows what of it is out of date.
$(NESP): FORCE | $(BUILD)
	$(MAKE) -s -C $(NESP32) BUILD=$(NESP_BUILD) proto host
	@test -f $@ || touch $@

# The session's line, in CPU cycles a bit (PEER's RATE): the netplay ROM
# asks its nesp32 for it once a session has begun. 21 is the link's own.
NET_RATE ?= 14

# The library's serial routines: the receiver that gives up by counting,
# since every exchange is made in an NMI, and both routines on the one page
# net/lifeforce_net.cfg has for them; and the session's pair at NET_RATE,
# on pages of their own.
$(BUILD)/link.inc: $(NESP_LIB) $(NESP) Makefile
	$(PYTHON) $(NESP32)/nes/lib/gen_link.py $(NESP_BUILD) $@ --timeout --pack \
		--short-period=$(NET_RATE) $(LINK_OPTIONS)

$(BUILD)/orig/%.o: $(SRC)/%.asm | $(BUILD)/orig
	ca65 --debug-info -o $@ $<

$(BUILD)/net/%.o: $(SRC)/%.asm $(NET_SOURCES) | $(BUILD)/net
	ca65 -D NETPLAY --debug-info $(NET_INCLUDES) --bin-include-dir $(BUILD) -o $@ $<

$(BUILD)/slow/%.o: $(SRC)/%.asm $(NET_SOURCES) | $(BUILD)/slow
	ca65 -D NETPLAY -D NET_SLOW --debug-info $(NET_INCLUDES) --bin-include-dir $(BUILD) -o $@ $<

$(BUILD)/debug/%.o: $(SRC)/%.asm $(NET_SOURCES) | $(BUILD)/debug
	ca65 -D NETPLAY -D NET_DEBUG --debug-info $(NET_INCLUDES) --bin-include-dir $(BUILD) -o $@ $<

$(ROM): $(OBJECTS) lifeforce.cfg
	ld65 -C lifeforce.cfg --dbgfile $(BUILD)/lifeforce.dbg -o $@ $(OBJECTS)

$(NET_ROM): $(NET_OBJECTS) net/lifeforce_net.cfg
	ld65 -C net/lifeforce_net.cfg --dbgfile $(BUILD)/lifeforce_net.dbg \
		-m $(BUILD)/lifeforce_net.map -o $@ $(NET_OBJECTS)

$(DEBUG_ROM): $(DEBUG_OBJECTS) net/lifeforce_net.cfg
	ld65 -C net/lifeforce_net.cfg --dbgfile $(BUILD)/lifeforce_net_debug.dbg \
		-o $@ $(DEBUG_OBJECTS)

$(SLOW_ROM): $(SLOW_OBJECTS) net/lifeforce_net.cfg
	ld65 -C net/lifeforce_net.cfg --dbgfile $(BUILD)/lifeforce_net_slow.dbg \
		-o $@ $(SLOW_OBJECTS)

# For the probes alone (probes/fast.sh): the netplay ROM and the _slow one
# with a session's exchange's cycles burned at each controller read, and no
# menu, for the frames that stand still with each pass to be counted on the
# same game, tick by tick, in Mesen.
PROBE_CYCLES ?= 2549
PROBE_ROMS := $(BUILD)/probe/net_fast.nes $(BUILD)/probe/net_slow.nes $(BUILD)/probe/net_debug.nes

probe-roms: $(PROBE_ROMS)

$(BUILD)/probe/fast/%.o: $(SRC)/%.asm $(NET_SOURCES)
	mkdir -p $(dir $@)
	ca65 -D NETPLAY -D NET_PROBE_CYCLES=$(PROBE_CYCLES) --debug-info $(NET_INCLUDES) \
		--bin-include-dir $(BUILD) -o $@ $<

$(BUILD)/probe/slow/%.o: $(SRC)/%.asm $(NET_SOURCES)
	mkdir -p $(dir $@)
	ca65 -D NETPLAY -D NET_SLOW -D NET_PROBE_CYCLES=$(PROBE_CYCLES) --debug-info \
		$(NET_INCLUDES) --bin-include-dir $(BUILD) -o $@ $<

$(BUILD)/probe/debug/%.o: $(SRC)/%.asm $(NET_SOURCES)
	mkdir -p $(dir $@)
	ca65 -D NETPLAY -D NET_DEBUG -D NET_PROBE_CYCLES=$(PROBE_CYCLES) --debug-info \
		$(NET_INCLUDES) --bin-include-dir $(BUILD) -o $@ $<

# The debug build for the probes: no player dies, and Select in the pause
# ends the stage (PROBE_SKIP).
$(BUILD)/probe/net_debug.nes: $(NAMES:%=$(BUILD)/probe/debug/%.o) net/lifeforce_net.cfg
	ld65 -C net/lifeforce_net.cfg --dbgfile $(@:.nes=.dbg) -o $@ $(NAMES:%=$(BUILD)/probe/debug/%.o)

$(BUILD)/probe/net_fast.nes: $(NAMES:%=$(BUILD)/probe/fast/%.o) net/lifeforce_net.cfg
	ld65 -C net/lifeforce_net.cfg --dbgfile $(@:.nes=.dbg) -o $@ $(NAMES:%=$(BUILD)/probe/fast/%.o)

$(BUILD)/probe/net_slow.nes: $(NAMES:%=$(BUILD)/probe/slow/%.o) net/lifeforce_net.cfg
	ld65 -C net/lifeforce_net.cfg --dbgfile $(@:.nes=.dbg) -o $@ $(NAMES:%=$(BUILD)/probe/slow/%.o)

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
	$(PYTHON) $(GEN_PATCH) $(ROM) $(NET_ROM) $(DIST)/lifeforce_net.bps

trace: $(BASEROM)
	$(PYTHON) tools/trace.py $(BASEROM) tools/entries.txt

# What a source in build/src has that the converted one has not.
PATCH_OF = diff -U0 --label a/src/$(1).asm --label b/src/$(1).asm \
	$(GEN)/$(1).asm $(SRC)/$(1).asm

patches: $(UPSTREAM)
	mkdir -p patches
	$(foreach name,header lifeforce,$(call PATCH_OF,$(name)) > patches/$(name).patch; test $$? -le 1;)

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
