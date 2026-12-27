# nesp32 build.
#
#   make            everything below
#   make proto      build/nesp_proto.h, .inc and .py from proto/nesp.toml
#   make host       build/libnesp_host: the firmware's link and services for
#                   this computer, which the tests load
#   make rom        build/setup.nes: the setup ROM, from apps/setup
#   make cart       build/nesp32.nes: the setup ROM and the seven other
#                   programs on one cartridge, with a menu. It builds them
#                   from apps/, and NES Radar's from the nes-radar submodule
#                   in third_party.
#   make nesterm    build/nesterm.nes: NESterm, the terminal, from
#                   apps/nesterm. Not on the cartridge: it is an MMC5.
#   make web        build/web: the product page, and under flash/ the page
#                   that flashes a nesp32 from a browser, with the firmware
#                   as firmware/deploy.sh build left it. It builds the
#                   cartridge and NESterm and puts them there, on the ROMs
#                   page, to be downloaded. The web
#                   site itself has the latest release's (docs/RELEASING.md).
#                   make web-serve serves it at http://localhost:8032
#   make roms       roms/: the ROMs that are not on the cartridge, each game
#                   whose BPS patch the web site has (PATCHES in
#                   tools/gen_web.py), built by its app from the player's
#                   own copy of the game, apps/<app>/baserom.nes, where it
#                   needs one. Some: make roms GAMES="contra drmario"
#   make test       tests/, on every core
#   make test-apps  each program's and sample's own tests; test-all, both
#
# The Stick's firmware itself is built with ESP-IDF, from firmware/.

PYTHON ?= $(if $(wildcard .venv/bin/python),.venv/bin/python,python3)
BUILD ?= build
CC ?= cc
CFLAGS ?= -std=c11 -O2 -g -Wall -Wextra -Werror -Wconversion -Wshadow -fPIC

UNAME := $(shell uname -s)
HOST_LIB := $(BUILD)/libnesp_host.$(if $(filter Darwin,$(UNAME)),dylib,so)
PROTO := $(BUILD)/nesp_proto.h $(BUILD)/nesp_proto.inc $(BUILD)/nesp_proto.py
CORE := firmware/components/nesp_core
SERVICES := firmware/components/nesp_services
HOST_SOURCES := $(CORE)/nesp_core.c $(wildcard $(SERVICES)/*.c) host/nesp_host.c
MINIMP3 := third_party/minimp3
HOST_HEADERS := $(CORE)/include/nesp_core.h $(wildcard $(SERVICES)/include/*.h) \
	$(MINIMP3)/minimp3.h

ROM := $(BUILD)/setup.nes

.PHONY: all proto host ssh-try rom timeout-rom verify cart verify-cart nesterm web web-serve roms test test-apps test-all clean FORCE

all: proto host rom

$(BUILD):
	mkdir -p $@

# gen_proto.py rewrites only the files whose contents changed, so what is
# built from them depends on each, and on a stamp for the three.
$(BUILD)/proto.stamp: proto/nesp.toml tools/gen_proto.py | $(BUILD)
	$(PYTHON) tools/gen_proto.py $(BUILD)
	touch $@

$(PROTO): $(BUILD)/proto.stamp ;

proto: $(PROTO)

# The version, from VERSION and the commit (tools/version.py), looked at on
# every build and rewritten only if what it says changed.
VERSION_H := $(BUILD)/nesp_version.h
VERSION_INC := $(BUILD)/nesp_version.inc

$(VERSION_H): FORCE | $(BUILD)
	$(PYTHON) tools/version.py header $@

$(VERSION_INC): FORCE | $(BUILD)
	$(PYTHON) tools/version.py inc $@

$(HOST_LIB): $(HOST_SOURCES) $(HOST_HEADERS) $(BUILD)/nesp_proto.h $(VERSION_H)
	$(CC) $(CFLAGS) -shared -I $(BUILD) -I $(CORE)/include -I $(SERVICES)/include \
		-I $(MINIMP3) -o $@ $(HOST_SOURCES) -lm

host: $(HOST_LIB)

# NESterm's SSH client (firmware/components/nesp_ssh) on this computer, with
# the wolfSSL and wolfSSH the firmware has and its settings, for
# tests/test_ssh.py: build/ssh_try. Their code is built without warnings,
# ours with all of them.
# _DEFAULT_SOURCE: Linux's headers hide strcasecmp and others from -std=c11.
WOLFSSL := third_party/wolfssl
WOLFSSH := third_party/wolfssh
SSH_DIR := firmware/components/nesp_ssh
WOLF_NAMES := aes asn coding curve25519 dh ecc ed25519 error fe_low_mem fe_operations \
	ge_low_mem ge_operations hash hmac kdf logging md5 memory random rsa sha sha256 sha512 \
	signature sp_int wc_encrypt wc_port wolfmath
WOLF_SOURCES := $(addprefix $(WOLFSSL)/wolfcrypt/src/,$(addsuffix .c,$(WOLF_NAMES))) \
	$(addprefix $(WOLFSSH)/src/,internal.c io.c log.c ossh.c port.c ssh.c)
WOLF_DEFINES := -DWOLFSSL_USER_SETTINGS -DNO_FILESYSTEM -DNO_WOLFSSH_SERVER -DWOLFSSH_TERM \
	-DWOLFSSH_KEYBOARD_INTERACTIVE -DNO_TERMIOS
WOLF_INCLUDES := -isystem $(CURDIR)/firmware/components/wolfssl/include \
	-isystem $(CURDIR)/$(WOLFSSL) -isystem $(CURDIR)/$(WOLFSSH)
SSH_TRY := $(BUILD)/ssh_try
SSH_OBJECTS := $(abspath $(BUILD))/ssh

$(SSH_TRY): host/ssh_try.c $(SSH_DIR)/nesp_ssh.c $(SSH_DIR)/include/nesp_ssh.h \
		firmware/components/wolfssl/include/user_settings.h \
		firmware/components/wolfssh/nesp_wolfssh_port.h | $(BUILD)
	@test -f $(WOLFSSH)/src/ssh.c || { echo "git submodule update --init" \
		"third_party/wolfssl third_party/wolfssh first"; exit 1; }
	rm -rf $(SSH_OBJECTS) && mkdir -p $(SSH_OBJECTS)
	cd $(SSH_OBJECTS) && $(CC) -std=c11 -O1 -w -D_DEFAULT_SOURCE $(WOLF_DEFINES) -DHAVE_SYS_IOCTL_H \
		$(WOLF_INCLUDES) -include $(CURDIR)/firmware/components/wolfssh/nesp_wolfssh_port.h \
		-c $(addprefix $(CURDIR)/,$(WOLF_SOURCES))
	cd $(SSH_OBJECTS) && $(CC) $(CFLAGS) -D_DEFAULT_SOURCE $(WOLF_DEFINES) $(WOLF_INCLUDES) \
		-I $(CURDIR)/$(SSH_DIR)/include -c $(CURDIR)/$(SSH_DIR)/nesp_ssh.c \
		$(CURDIR)/host/ssh_try.c
	$(CC) -o $@ $(SSH_OBJECTS)/*.o -lm

ssh-try: $(SSH_TRY)

# --- the setup ROM --------------------------------------------------------------

# Built by its own Makefile in apps/setup, into this build directory and
# against this tree: the tests of the link are run on it, and it is one of
# the cartridge's programs. That Makefile knows what of it is out of date.
SETUP ?= apps/setup
TIMEOUT_ROM := $(BUILD)/setup_timeout.nes
SETUP_MAKE = $(MAKE) -s -C $(SETUP) BUILD=$(abspath $(BUILD)) NESP32=$(CURDIR) \
	NESP_BUILD=$(abspath $(BUILD))

$(ROM): FORCE $(PROTO)
	$(SETUP_MAKE) $(abspath $@)

rom: $(ROM)

$(TIMEOUT_ROM): FORCE $(PROTO)
	$(SETUP_MAKE) $(abspath $@)

timeout-rom: $(TIMEOUT_ROM)

verify: $(ROM)
	$(SETUP_MAKE) verify

# --- the cartridge --------------------------------------------------------------

# The other seven programs, each built by its own Makefile in apps/ as the
# setup ROM is, into this build directory and against this tree. BUILD
# is given to each by name: one given to this make would otherwise be
# theirs too.
JUKEBOX ?= apps/jukebox
WIKI ?= apps/wiki
THROUGHPUT ?= apps/throughput
RADAR ?= apps/nes-radar
NPR ?= apps/npr
WEATHER ?= apps/weather
BLUESKY ?= apps/bluesky

CART := $(BUILD)/nesp32.nes
CART_SIZE := 393232   # 16-byte header + 256 KB PRG + 128 KB CHR
CART_BUILD := $(BUILD)/cart
PARTS := $(abspath $(CART_BUILD))
JUKEBOX_ROM := $(PARTS)/jukebox/jukebox_link.nes
WIKI_ROM := $(PARTS)/wiki/nespedia_link.nes
THROUGHPUT_ROM := $(PARTS)/throughput/linktest.nes
RADAR_ROM := $(PARTS)/radar/nes_radar_cart.nes
NPR_ROM := $(PARTS)/npr/npr.nes
WEATHER_ROM := $(PARTS)/weather/weather.nes
BLUESKY_ROM := $(PARTS)/bluesky/bluesky.nes
CART_ROMS := $(JUKEBOX_ROM) $(WIKI_ROM) $(THROUGHPUT_ROM) $(RADAR_ROM) $(NPR_ROM) \
	$(WEATHER_ROM) $(BLUESKY_ROM)
CART_ARGS := --jukebox $(JUKEBOX_ROM) --wiki $(WIKI_ROM) \
	--throughput $(THROUGHPUT_ROM) --radar $(RADAR_ROM) --npr $(NPR_ROM) \
	--weather $(WEATHER_ROM) --bluesky $(BLUESKY_ROM) --setup $(ROM)
PART = $(MAKE) -s -C $(1) BUILD=$(@D) NESP32=$(CURDIR) NESP_BUILD=$(abspath $(BUILD)) $@

# Each of their Makefiles knows what of its ROM is out of date.
$(JUKEBOX_ROM): FORCE $(PROTO) $(HOST_LIB)
	$(call PART,$(JUKEBOX))

$(WIKI_ROM): FORCE $(PROTO) $(HOST_LIB)
	$(call PART,$(WIKI))

$(THROUGHPUT_ROM): FORCE $(PROTO) $(HOST_LIB)
	$(call PART,$(THROUGHPUT))

$(NPR_ROM): FORCE $(PROTO) $(HOST_LIB)
	$(call PART,$(NPR))

$(WEATHER_ROM): FORCE $(PROTO) $(HOST_LIB)
	$(call PART,$(WEATHER))

$(BLUESKY_ROM): FORCE $(PROTO) $(HOST_LIB)
	$(call PART,$(BLUESKY))

# NES Radar is not an NROM: it has two pages of tiles, and is built to ask
# the cartridge's mapper for the one it wants. It has to know where they
# are, which gen_cart.py says.
$(RADAR_ROM): FORCE $(PROTO) $(HOST_LIB) nes/cart/gen_cart.py
	$(call PART,$(RADAR)) CART_CHR=$$($(PYTHON) nes/cart/gen_cart.py page radar)

# gen_cart.py rewrites only the files whose contents changed.
CART_TABLES := $(CART_BUILD)/chr.bin $(CART_BUILD)/screen.bin $(CART_BUILD)/menu.inc

$(CART_BUILD)/tables.stamp: nes/cart/gen_cart.py $(SETUP)/tools/gen_screen.py nes/lib/logo.py nes/lib/badge.py $(CART_ROMS) $(ROM)
	$(PYTHON) nes/cart/gen_cart.py tables $(CART_BUILD) $(CART_ARGS)
	touch $@

$(CART_TABLES): $(CART_BUILD)/tables.stamp ;

# The menu's link to the nesp32, for the Bluetooth keyboard: nesp32's own.
$(CART_BUILD)/link.inc: nes/lib/gen_link.py $(PROTO) | $(CART_BUILD)/tables.stamp
	$(PYTHON) nes/lib/gen_link.py $(BUILD) $@

$(CART_BUILD)/menu.o: nes/cart/menu.s nes/cart/update.inc $(CART_TABLES) $(CART_BUILD)/link.inc \
		nes/lib/nesp.inc nes/lib/badge.inc $(PROTO) $(VERSION_INC)
	ca65 -g -I $(CART_BUILD) -I $(BUILD) -I nes/cart -I nes/lib --bin-include-dir $(CART_BUILD) -o $@ $<

$(CART_BUILD)/menu.prg: $(CART_BUILD)/menu.o nes/cart/menu.cfg
	ld65 -C nes/cart/menu.cfg -o $@ -Ln $(CART_BUILD)/menu.labels \
		--dbgfile $(CART_BUILD)/menu.dbg -m $(CART_BUILD)/menu.map $<

$(CART): $(CART_BUILD)/menu.prg $(CART_BUILD)/chr.bin nes/cart/gen_cart.py $(CART_ROMS) $(ROM)
	$(PYTHON) nes/cart/gen_cart.py rom $@ --menu $(CART_BUILD)/menu.prg \
		--chr $(CART_BUILD)/chr.bin $(CART_ARGS)

cart: $(CART)

verify-cart: $(CART)
	test "$$(wc -c < $(CART) | tr -d ' ')" = "$(strip $(CART_SIZE))"
	printf 'NES\032\020\020\020\010' | cmp -n 8 - $(CART)

# --- NESterm ----------------------------------------------------------------

# Built by its own Makefile, as the cartridge's programs are, into
# build/nesterm/, and copied to build/nesterm.nes beside the cartridge: the
# ROM a release attaches and the web site's ROMs page offers.
NESTERM_APP ?= apps/nesterm
NESTERM := $(BUILD)/nesterm.nes
NESTERM_BUILD := $(abspath $(BUILD))/nesterm
NESTERM_PART := $(NESTERM_BUILD)/nesterm.nes

$(NESTERM): FORCE $(PROTO) $(HOST_LIB)
	$(MAKE) -s -C $(NESTERM_APP) BUILD=$(NESTERM_BUILD) NESP32=$(CURDIR) \
		NESP_BUILD=$(abspath $(BUILD)) $(NESTERM_PART)
	cmp -s $(NESTERM_PART) $@ || cp $(NESTERM_PART) $@

nesterm: $(NESTERM)

web: $(CART) $(NESTERM)
	$(PYTHON) tools/gen_web.py $(BUILD)/web $(CART) $(NESTERM)

web-serve: web
	$(PYTHON) -m http.server -d $(BUILD)/web -b localhost 8032

# --- the games not on the cartridge -------------------------------------------

ROMS ?= roms

roms:
	$(PYTHON) tools/build_roms.py $(ROMS) $(GAMES)

FORCE:

# On every core: tests/conftest.py builds once and the workers share it.
# The longest tests go first, one to each worker, from their times the
# last run (conftest.py, at the top), so the run does not wait on one.
# A Python without pytest-xdist runs them one at a time.
XDIST = $(shell $(PYTHON) -c 'import xdist' 2>/dev/null \
	&& printf '%s' '-n auto --dist load --maxschedchunk 1')

test:
	$(PYTHON) -m pytest $(XDIST)

# Each program's and sample's own tests, one after the other, each on every
# core. They cannot share one pytest: each has its own conftest.py and
# helpers of the same names. Each worker builds the host library and the
# ROMs for itself, into its own directory: a few seconds. All of them, or
# some: make test-apps APPS="jackal contra"
APP_TESTS := $(if $(APPS),$(addsuffix /tests,$(addprefix apps/,$(APPS))),\
	$(wildcard apps/*/tests samplecode/*/tests))

test-apps:
	@failed=""; for dir in $(APP_TESTS); do \
		echo "== $$dir"; \
		$(PYTHON) -m pytest -q $(XDIST) $$dir; status=$$?; \
		[ $$status = 0 ] || [ $$status = 5 ] || failed="$$failed $$dir"; \
	done; \
	[ -z "$$failed" ] || { echo "failed:$$failed"; exit 1; }

test-all: test test-apps

clean:
	rm -rf $(BUILD)
