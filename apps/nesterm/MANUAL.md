# NESterm user manual

NESterm turns a NES into a terminal for bulletin board systems (BBSes)
and other computers on the internet. It connects over telnet or raw TCP
through a nesp32. It shows C64 BBSes in PETSCII, in colour, at 40
columns, and ASCII and ANSI systems at 40 or 80 columns.

## What you need

- **A nesp32 on a StickS3**, plugged into controller port 2, with
  Wi-Fi set up in nesp32's Setup ([User Guide](../../docs/USER_GUIDE.md)).
- **A Bluetooth LE keyboard, paired with the nesp32.** NESterm needs
  one: everything you type to a BBS comes from it. Pair it in Setup
  (User Guide, "Pairing a Bluetooth keyboard"). The keyboard must be
  Bluetooth LE (Low Energy); the StickC Plus2 has no Bluetooth, so it
  can't run NESterm.
- **A way to run an MMC5 cartridge.** `nesterm.nes` is a mapper 5
  (MMC5) ROM with 32 KB of CHR RAM, and it uses the MMC5's extended
  attributes. It runs on:
  - an Everdrive N8 flash cartridge (tried on a reproduction N8 in a
    real NES). Some reproduction N8 cartridges may need their firmware
    updated before they run MMC5 games with CHR RAM. If NESterm shows a
    blank or scrambled screen, update the cartridge's firmware first;
  - the MiSTer with SNAC (tried);
  - the Mesen emulator, with the nesp32 bridge for development.

## Starting up

NESterm opens on its settings screen. If the nesp32 doesn't answer
quickly, the screen says why:

| Message | What to do |
|---|---|
| `NO ANSWER FROM THE NESP32` | Check that the nesp32 is plugged into port 2 and powered on. |
| `THE NESP32 NEEDS AN UPDATE` | Its firmware is too old for NESterm: install the latest firmware. |
| `NESTERM NEEDS A BLUETOOTH KEYBOARD` | Pair a keyboard in Setup. Start goes on without one, which is enough to look at a BBS's art, but not to type. |

## The settings screen

Up and Down choose a line, Left and Right change its value (shown
between `<` and `>`), and Enter (or A) does an action. Open the
settings screen from the terminal with **Ctrl and Escape**, or
**Select** on the controller. A connection stays up while it's open.

| Setting | What it does |
|---|---|
| **Host** | The name or address of the BBS or computer to call. |
| **Port** | Its TCP port: 23 for most telnet systems, but many BBSes use another. |
| **Protocol** | **Telnet** for most BBSes and Unix logins. **Raw TCP** for systems that don't speak telnet, such as a C64 BBS behind a Wi-Fi modem: use it if the first screen shows stray characters. |
| **Terminal** | **PETSCII/40** for C64 BBSes, in colour. **ASCII/40** and **ASCII/80** for plain text. **ANSI/80** for PC-style BBSes and Unix systems, in one colour. Changing it clears the screen. |
| **Speed** | **Maximum** shows text as fast as it comes. **300**, **1200** or **2400** baud slow it to a modem's pace, for animations and art made to be watched as they draw. |
| **Echo** | **On** shows what you type, for a system that doesn't send it back itself. Leave it **Off** for BBSes, which do. |
| **Enter** | **CR** suits BBSes and telnet logins. **CR and LF** is for raw TCP to line-based services, such as SMTP or IRC. PETSCII always sends RETURN. |

Host, Port and Protocol take effect on the next connection. The other
settings take effect at once.

| Action | What it does |
|---|---|
| **Connect** | Calls the host, starting on a clear screen. While connected, **Hang up** and **Back to the terminal** take its place. |
| **Save to the phone book** | Keeps the host, port, protocol and terminal as an entry, kept when the power is off. |
| A phone book entry | Enter calls it. Delete takes it out of the book. The book holds 6 entries. |

A new nesp32's phone book has two C64 BBSes in it, both telnet and
PETSCII/40: `theoldnet.com:6400` and `8bitatari.com:23`. They are
only a start: take them out like any entry, and they don't come back.
A nesp32 that has already kept NESterm's settings keeps its own book,
and these are not added to it.

## Keys in the terminal

**PETSCII** sends what a C64's keyboard would:

| Key | Sends |
|---|---|
| Enter | RETURN |
| Backspace, Delete | DEL (C64's delete); Insert is INST |
| Arrows | the cursor keys |
| Home; Shift and Home | HOME; CLR (clear the screen) |
| Escape | RUN/STOP |
| F1 to F8 | the C64's F1 to F8 |
| Alt and a key | the Commodore key and that key (the graphic on the front of a C64's key) |
| Ctrl and 1 to 8; Alt and 1 to 8 | the 16 colours, as on a C64 |
| Ctrl and 9; Ctrl and 0 | RVS ON; RVS OFF |

**ASCII and ANSI** send what xterm and Linux's console send:

| Key | Sends |
|---|---|
| Backspace | DEL (`$7F`); Ctrl and H sends BS (`$08`) for a system that wants that |
| Delete | DEL in ASCII; `ESC [3~` in ANSI |
| Ctrl and a letter | its control character |
| Arrows, Home, Insert, Page Up and Down, F1 to F4 | VT100's sequences (ANSI only) |

## How PETSCII is drawn on a NES

A C64's screen is 40 columns of 8-pixel characters, 320 pixels wide.
The NES's screen is 256 pixels: 32 tiles of 8 by 8. NESterm fits 40
columns into it this way:

- **Characters 6 pixels wide.** Both of the C64's character sets,
  letters and graphics, are redrawn at 6 by 8. 40 columns of them are
  240 pixels, 30 tiles, with 25 rows below.
- **Tiles drawn as the text comes.** Four characters share three tiles,
  so no tile holds a single character, and the tiles can't come from a
  fixed font in ROM. The nesp32 keeps the terminal's screen and tells
  the console which characters each tile holds. The console draws them
  from its font into CHR RAM, a few groups a frame. The MMC5's 32 KB of
  CHR RAM gives every one of the screen's 750 places a tile of its own,
  so even the busiest art fits.
- **Colour chosen per screen.** The NES background has four palettes of
  three colours (plus black), where a C64 has 16 colours for any
  character. For each screen, the nesp32 picks the four palettes that
  show the most of its colours. The MMC5's extended attributes let
  every 8 by 8 tile take its own palette, where a NES normally has one
  per 16 by 16 square. The C64's colours are matched to the NES colours
  that look nearest, measured against a C64 in the VICE emulator.
- **A sprite layer for the rest.** Where a tile needs colours its
  palette doesn't have, a sprite of the same shape is laid over it, in
  one of four sprite palettes: 12 colours more. A NES shows 8 sprites a
  line, so each text row has up to 7 (the cursor is the 8th), 63 on the
  screen.

On a set of 15 complex C64 pictures, about 98% of lit pixels show in
their own colour (measured on the computer, with Mesen's NES palette).
At a Speed setting, NESterm chooses a picture's colours before it is
drawn, so they don't change as it comes. Colours can still change as art
scrolls past the bottom of the screen, or when a BBS itself sends
slowly.

## 80 columns

ASCII/80 and ANSI/80 use a font 3 pixels wide (the PC's CP437 set, line
drawing and all): 80 columns are 240 pixels. It's small but readable,
and ANSI art comes out well. These modes are in one colour: ANSI's
colours show as light or dark.
