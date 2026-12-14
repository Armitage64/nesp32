# NESterm build.
#
#   make                         build/nesterm.nes
#   make test
#   make wide-test               build/wide_test.nes: can 80 columns be read
#   make chr-test                build/chr_test_<mapper>.nes: does a cartridge
#                                give 32 KB of CHR RAM (nes/chr_test.s)

PYTHON ?= $(if $(wildcard .venv/bin/python),.venv/bin/python,python3)
BUILD ?= build
# The nesp32's firmware is at the top of this repository (two directories
# up). From it come the link's library for the console and the numbers the
# two ends share.
NESP32 ?= ../..
NESP_BUILD ?= $(abspath $(BUILD))/nesp
export NESP32 NESP_BUILD
ROM := $(BUILD)/nesterm.nes
ROM_SIZE := 32784   # 16-byte header + 32 KB PRG, and CHR RAM
NESP := $(NESP_BUILD)/nesp.stamp
SOURCES := nes/nesterm.s

.PHONY: all verify test clean fonts chr-test wide-test FORCE

all: $(ROM)

$(BUILD):
	mkdir -p $@

# nesp32's own Makefile knows what of it is out of date.
$(NESP): FORCE | $(BUILD)
	$(MAKE) -s -C $(NESP32) BUILD=$(NESP_BUILD) proto host
	@test -f $@ || touch $@

FORCE:

NESP_LIB := $(NESP32)/nes/lib/nesp.inc $(NESP32)/nes/lib/gen_link.py

$(BUILD)/link.inc: $(NESP_LIB) $(NESP)
	$(PYTHON) $(NESP32)/nes/lib/gen_link.py $(NESP_BUILD) $@

$(BUILD)/font.bin: $(wildcard fonts/*.txt) tools/font.py | $(BUILD)
	$(PYTHON) tools/font.py $@

# The fonts drawn, to look at: build/fonts.png.
fonts: $(BUILD)/fonts.png

$(BUILD)/fonts.png: $(wildcard fonts/*.txt) tools/font.py | $(BUILD)
	$(PYTHON) tools/font.py --png $@

$(BUILD)/nesterm.o: $(SOURCES) $(NESP_LIB) $(BUILD)/link.inc $(NESP) $(BUILD)/font.bin
	ca65 -g $(if $(ROOM),-D ROOM=$(ROOM)) $(if $(WORK),-D WORK=$(WORK)) -I $(BUILD) --bin-include-dir $(BUILD) -I $(NESP_BUILD) -I nes -I $(NESP32)/nes/lib -o $@ $<

$(ROM): $(BUILD)/nesterm.o nes/nesterm.cfg
	ld65 -C nes/nesterm.cfg -o $@ -Ln $(BUILD)/nesterm.labels \
		--dbgfile $(BUILD)/nesterm.dbg -m $(BUILD)/nesterm.map $<

# The CHR RAM test, one ROM for each mapper: build/chr_test_<n>.nes.
CHR_TEST_MAPPERS := 1 4 5 28 64 69 118
CHR_TESTS := $(foreach m,$(CHR_TEST_MAPPERS),$(BUILD)/chr_test_$(m).nes)

chr-test: $(CHR_TESTS) $(BUILD)/chr_test_5v.nes $(BUILD)/chr_test_5r.nes

# MMC5's extended attributes written in the vblank (v) and while the
# screen is drawn (r).
$(BUILD)/chr_test_5v.nes: nes/chr_test.s nes/chr_test.cfg | $(BUILD)
	ca65 -D MAPPER=5 -D EXWRITE=1 -o $(BUILD)/chr_test_5v.o $<
	ld65 -C nes/chr_test.cfg -o $@ $(BUILD)/chr_test_5v.o

$(BUILD)/chr_test_5r.nes: nes/chr_test.s nes/chr_test.cfg | $(BUILD)
	ca65 -D MAPPER=5 -D EXWRITE=2 -o $(BUILD)/chr_test_5r.o $<
	ld65 -C nes/chr_test.cfg -o $@ $(BUILD)/chr_test_5r.o

$(BUILD)/chr_test_%.nes: nes/chr_test.s nes/chr_test.cfg | $(BUILD)
	ca65 -D MAPPER=$* -o $(BUILD)/chr_test_$*.o $<
	ld65 -C nes/chr_test.cfg -o $@ $(BUILD)/chr_test_$*.o

# The 80-column test: build/wide_test.nes, still screens of text 3 and 4
# pixels wide (nes/wide_test.s), and build/wide-test/*.png of them.
wide-test: $(BUILD)/wide_test.nes

$(BUILD)/wide_test.bin: tools/wide_test.py $(wildcard fonts/cp437-*.txt) | $(BUILD)
	$(PYTHON) tools/wide_test.py $@ --png $(BUILD)/wide-test

$(BUILD)/wide_test.nes: nes/wide_test.s nes/wide_test.cfg $(BUILD)/wide_test.bin
	ca65 --bin-include-dir $(BUILD) -o $(BUILD)/wide_test.o $<
	ld65 -C nes/wide_test.cfg -o $@ $(BUILD)/wide_test.o

verify: $(ROM)
	test "$$(wc -c < $(ROM) | tr -d ' ')" = "$(strip $(ROM_SIZE))" && \
		printf 'NES\032\002\000\120\010' | cmp -n 8 - $(ROM)

# On every core if this Python has pytest-xdist (conftest.py at the top of
# nesp32 starts the longest first).
XDIST = $(shell $(PYTHON) -c 'import xdist' 2>/dev/null \
	&& printf '%s' '-n auto --dist load --maxschedchunk 1')

test:
	$(PYTHON) -m pytest $(XDIST)

clean:
	rm -rf $(BUILD)
