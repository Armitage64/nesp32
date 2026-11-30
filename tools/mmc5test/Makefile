# The MMC5 check: build/mmc5test.nes (512 KB, the header the EverDrive N8
# replica takes) and build/mmc5test_nes2.nes (256 KB, NES 2.0).

PYTHON ?= python3
BUILD  := build

all: $(BUILD)/mmc5test.nes $(BUILD)/mmc5test_nes2.nes

$(BUILD)/font.chr: font.py | $(BUILD)
	$(PYTHON) font.py $@

$(BUILD)/mmc5test.o: mmc5test.s $(BUILD)/font.chr | $(BUILD)
	ca65 --bin-include-dir $(BUILD) mmc5test.s -o $@

$(BUILD)/code.bin: $(BUILD)/mmc5test.o mmc5test.cfg
	ld65 -C mmc5test.cfg $< -o $@

$(BUILD)/mmc5test.nes: $(BUILD)/code.bin mk.py
	$(PYTHON) mk.py $< $@ n8

$(BUILD)/mmc5test_nes2.nes: $(BUILD)/code.bin mk.py
	$(PYTHON) mk.py $< $@ nes2

$(BUILD):
	mkdir -p $@

clean:
	rm -rf $(BUILD)

.PHONY: all clean
