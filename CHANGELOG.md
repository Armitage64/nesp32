# Changelog

## Unreleased

## 0.5.0 — 2026-12-06

### Games
- R.C. Pro-Am II online added: two players racing, each on their own console, through whole games to the game over. Needs a flash cartridge or emulator with the MMC5. Requires firmware 0.4.0; with the next firmware it can catch up after a slow frame. It saves a crash dump to the nesp32 when the consoles desync (#119)
- Chip 'n Dale Rescue Rangers online co-op added, optimized for a steadier framerate and at the faster link speed (firmware 0.3.0 or newer; it also plays at the slower one with 0.2.0). It saves a crash dump to the nesp32 when the consoles desync, for the website's log page, with firmware 0.4.0 (#114)
- Contra saves a crash dump to the nesp32 when the consoles desync, for collecting later on the website's log page. Requires firmware 0.4.0 (#112)
- Bugfix for a desync after a network outage of a few seconds at a delay of 4 or 5, in every online game: Bubble Bobble, Contra, Dr. Mario, Jackal, Rescue Rangers, River City Ransom, Tecmo Super Bowl, Tetris and TMNT II (#117)

### Cartridge
- Jukebox: search Zophar's Domain for a game's music from the console, and play its tracks. Requires firmware 0.5.0 (#116)

### Firmware
- The jukebox plays a game's NSF music from Zophar's Domain, fetched when asked for and not kept (#116)
- Bugfix for generic ESP32-S3 boards: some sent the console phantom presses of the nesp32's button A, which kept restarting the throughput test (#113)

### Protocol
- PEER WIDE: a session's short TICKS replies with room for two ticks, so a game can catch up after a late frame. Requires firmware 0.5.0 (#119)
- JUKE SEARCH, OPEN and BACK: a ROM can search Zophar's Domain, open a game of the results and list its tracks. Requires firmware 0.5.0 (#116)

### Other
- Mesen bridge: PEER sessions now save a crash dump when the consoles desync, as a real NESP32 does, and the NESP32's own log lines go in the bridge's log (#119)
- Two Mesens can play an online session against each other on one computer, paced like real consoles, for testing (tools/mesen_pair.py) (#119)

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
