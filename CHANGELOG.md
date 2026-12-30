# Changelog

## Unreleased

### Firmware
- Built with ESP-IDF 6 instead of 5.5.5: 6.1.1 for the StickS3 and the generic ESP32-S3, 6.0.3 for the StickC Plus2 (#92, #17)
- HTTPS servers are checked against Mozilla's current list of root certificates, kept with the firmware, instead of ESP-IDF's, which still trusted roots Mozilla has removed: an https address now verifies as it would in Firefox, and a server that still relies on one of those older roots is refused (#96)

## 0.6.0 — 2026-12-27

### Apps
- Initial NESterm release: a terminal emulator with 40 col full color PETSCII graphics and 80 col ANSI over Telnet and SSH. Ships on its own cartridge ROM using the MMC5 mapper (Note: if using an Everdrive N8 clone, you may need a 3rd party firmware update) (#125)

### Games
- Life Force online co-op added, optimized for frame rate, with the status bar's split moved to the MMC3's scanline IRQ. Use with firmware >= 0.5.0 (#121)
- Contra now supports the Konami code (entered by Host). Both users must have the update (#122)

### Firmware
- NESterm supports added (#125)
- Bluetooth keyboard reconnect speed improved from 10s to .5s (#124)
- Jukebox now supports MP3 files copied to the nesp32's `tracks` folder (#129)
- Bugfix for USB drive file copy being damaged or missing (#128)

## 0.5.0 — 2026-12-06

### Games
- R.C. Pro-Am II online VS added with heavy optimization for frame rate. Requires a flash cart or emulator that supports MMC5 mapper. Use with firmware >= 0.5.0 (#119)
- Chip 'n Dale Rescue Rangers online co-op added, with heavy optimization for frame rate (#114)
- Contra updated to save a crash dump to the nesp32 when the consoles desync for later collection and analysis (#112)
- Bugfix for desync after a network outage of a few seconds in every online game (#117)

### Cartridge
- Jukebox: search feature added for Zophar's Domain - play any NES game's music without having to download it first. Requires firmware 0.5.0 (#116)

### Firmware
- Bugfix for generic ESP32-S3 boards that triggered phantom button presses (#113)

### Protocol
- PEER WIDE: a session's short TICKS replies with room for two ticks, so a game can catch up after a late frame. Requires firmware 0.5.0 (#119)
- JUKE SEARCH, OPEN and BACK: a ROM can search Zophar's Domain, open a game of the results and list its tracks. Requires firmware 0.5.0 (#116)

### Other
- Mesen bridge: PEER sessions now save a crash dump when the consoles desync, as a real NESP32 does, and the NESP32's own log lines go in the bridge's log (#119)
- Two Mesen instances can play an online session against each other on one computer, paced like real consoles, for testing (tools/mesen_pair.py) (#119)

## 0.4.0 — 2026-11-26

### Games
- Tecmo Super Bowl online VS added: the entire game with whole sesons, player 2's saved game gets replaced by player 1's when the two differ. Optimized for improved framerate. Requires firmware 0.4.0 (#106)
- River City Ransom online co-op added, optimized to run faster than the original's two-player local game (#76)
- Bubble Bobble bugfixes to prevent game desyncs (#82)

### Cartridge
- Weather: you can now search for a location anywhere in the world, not just US zip codes. Requires firmware 0.4.0 (#101)
- Cartridge menu now tells you when new firmware and/or ROM file are available for update (#80)
- Bugfix for throughput test and jukebox's highest bitrates (#98)

### Firmware
- When consoles desync, a crash dump is saved to ESP32 non-volatile storage and can be collected later on the website (#106)
- The LCD screen indicates when a new firmware update is available (#79)
- Implemented game save copy from one console to another for Techmo Super Bowl (#106)
- NESP32 logo displayed on Stick LCD screen at boot (#75)

### Other
- Mesen emulator support for NESP32 added for local testing and development (#74) with PEER support (#102)
- Mesen lua script starts and stops the NESP32 bridge automatically (#100)
- Mesen bridge now stores NESP32 saved settings like bluetooth keyboard, radar's airport, and weather's location (#103)
- firmware/deploy.sh no longer fails silently when ESP-IDF is missing (#93)

## 0.3.0 — 2026-11-08

### Cartridge
- Setup, Weather, NESpedia, Radar, and Jukebox reduced to 16 KB ROMs, freeing up four banks for new programs (#5, #61, #62)

### Firmware
- Support for PAL consoles (#72)
- Support for generic ESP32-S3 boards wired with a non-inverting resistor network. The online update tool now provides multiple options (#70)
- Use faster link speed when a game requests it, reducing CPU overhead (#15)
- Bugfix for short requests that still passed validation check

### Games
- Bubble Bobble online co-op added (#64)
- Jackal online co-op added with optimizations and faster link speed (#66, #15)
- TMNT II and Contra run at faster link speed (#15, #67)

## 0.2.0 — 2026-11-04

Roll-up of features and bugfixes since the Retro Bits video went live.

### Firmware
- Firmware and cartridge release versioning implemented (#35, #7)
- Wi-Fi connection handling improvements (#47)
- Bluetooth keyboard support on StickS3 (#26, #34)
- Online games use room codes with UDP hole punch (#14)
- Support Family Basic V3 (#53, #54)

### Cartridge
- Setup: SSID and WiFi password entry using Bluetooth keyboard (#55)
- All: Bluetooth keyboard control for all apps and menus (#34)
- All: Unified button mapping and tooltips across apps, quit to main menu (#21)
- NESradio: additional stations added (#16)
- Bluesky: an account's posts (#4)
- All: Select quits back to menu (#34)

### Games
- Family BASIC V3 using the Bluetooth keyboard with save and load to flash storage (#54)
- TMNT II: The Arcade Game, online co-op (#22)
- Dr. Mario, Tetris and Contra BPS patches (#56)

### Other
- Added sample code snippets for developers (#43)

## 0.1.0

Everything before numbered releases. Every build said 0.1.0.
