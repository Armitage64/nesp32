"""The netplay's lines in the game's source: build/src made from build/gen
with them, for `make patches` to write patches/ from.

    net_edits.py [BUILD]

patches/ are diffs with no lines of context, which apply by line number
alone, so a change to tools/game.map or tools/entries.txt that moves the
converted source's lines puts them in the wrong place. This finds each
place by what it replaces instead, wherever it has moved to (README.md,
"Building"). Each of the netplay's lines is under .ifdef NETPLAY (or
NET_FAST, the faster routines', which the _slow build leaves out), the
same length as what it replaces, or a label alone: none of the game
moves, and the original still verifies.
"""
import sys

root = sys.argv[1] if len(sys.argv) > 1 else "build"
p = root + "/src/lifeforce.asm"
s = open(root + "/gen/lifeforce.asm").read()


def rep(old, new):
    global s
    assert s.count(old) == 1, old
    s = s.replace(old, new)


def net(old, new, note=""):
    """old, in NETPLAY as new."""
    rep(old, ".ifdef NETPLAY\n" + new + ".else\n" + old + ".endif\n")


rep('.include "ram.inc"\n',
    '.include "ram.inc"\n.ifdef NETPLAY\n'
    '.ifndef NET_SLOW\n'
    'NET_FAST = 1 ; the sprite pass is net/sprites.inc\'s\n'
    '.endif\n'
    '.include "cart.inc" ; the MMC3, and FREE_7_3F3B\'s code (net/cart.inc)\n.endif\n')
# The bank switch.
net('''    lda BANK_NUMBERS,y
    sta $FFD0,y
    rts
''', '''    jmp net_set_bank    ; on the netplay ROM's MMC3 (net/cart.inc); the same length, so nothing moves
    .byte $FF,$FF,$FF,$FF
''')
# The lag's bank back.
rep('''    jsr SET_BANK_Y
L7_E7FD:''', '''.ifdef NETPLAY
    jsr net_lag_leave   ; the same, and a switch broken into begun again (net/cart.inc)
.else
    jsr SET_BANK_Y
.endif
L7_E7FD:''')
# The reset vector.
net('''    .addr NMI, RESET, L7_E7D1
''', '''    .addr NMI, net_cart_start, L7_E7D1 ; the MMC3 set up first (net/cart.inc)
''')
# The reset: the line to the nesp32 at mark, and into a session if one was asked for.
net('''    jsr APU_INIT
    jsr L7_E65A
''', '''    jsr net_reset       ; APU_INIT's, then OUT0 to mark and into a session if one was asked for (net/net.inc)
    jsr L7_E65A
''')
# The main loop: no stir of RANDOM by the idle time.
net('''    lda TICK_COUNT
    clc
    adc RANDOM
    sta RANDOM
    jmp MAIN_LOOP
''', '''    jmp MAIN_LOOP       ; RANDOM is stirred once a tick instead (net_read_input, net/net.inc)
    .byte $FF,$FF,$FF,$FF,$FF,$FF,$FF
''')
# The NMI's gate: the menu, a lag, or a tick stalled.
net('''    ldy WORK_BUSY
    bne NMI_LAG
''', '''    jmp net_nmi_gate    ; the menu's, a lag, a stalled tick's or a tick (net/net.inc)
    .byte $FF
''')
# The controllers: the exchange.
net('''    jsr CTRL_READ
''', '''    jsr net_nmi_read    ; the same, or both consoles' buttons in a session; with none, no work (net/net.inc)
''')
# The sprite pass: the netplay's, faster, but in the _slow build.
rep('''    ldy #$03
    jsr SET_BANK
    jmp L7_F676
''', '''    ldy #$03
    jsr SET_BANK
.ifdef NET_FAST
    jmp net_sprites     ; the same, faster, from the PRG RAM (net/sprites.inc)
.else
    jmp L7_F676
.endif
''')
# The background's map: the netplay's, faster, but in the _slow build.
rep('''L7_E3B8:
    .assert * = $E3B8, error
    sty $00
    clc
''', '''L7_E3B8:
    .assert * = $E3B8, error
.ifdef NET_FAST
    jmp net_playfield   ; the same, faster, from the PRG RAM (net/playfield.inc)
.else
    sty $00
    clc
.endif
''')
# The title's Start on 2 PLAYERS: the menu.
net('''    lda #$03
    jmp L7_EE17
''', '''    jmp net_title_start ; 2 PLAYERS goes to the netplay menu first (net/net.inc)
    .byte $FF,$FF
''')
open(p, "w").write(s)

h = root + "/src/header.asm"
open(h, "w").write('''.segment "HEADER"
.ifdef NETPLAY
; The netplay ROM is on an MMC3, for the 8 KB of PRG RAM at $6000 that its
; code runs from, with twice the game's PRG ROM for the room (net/cart.inc).
; It has an NES 2.0 header, which the MiSTer's core asks for: mapper 4 with
; no submapper, 8 KB of PRG RAM with no battery, 8 KB of CHR RAM as the
; game's own board has, and NTSC timing. The MMC3 sets the mirroring.
    .byte $4E,$45,$53,$1A
    .byte $10                   ; 16 banks of 16 KB of PRG ROM
    .byte $00                   ; no CHR ROM
    .byte $40                   ; mapper 4 (MMC3), low bits
    .byte $08                   ; NES console, NES 2.0 header
    .byte $00                   ; mapper high bits and submapper
    .byte $00                   ; PRG and CHR ROM size high bits
    .byte $07                   ; PRG RAM: 64 << 7 bytes
    .byte $07                   ; CHR RAM: 64 << 7 bytes
    .byte $00                   ; NTSC
    .byte $00,$00,$00
.else
''' + open(root + "/gen/header.asm").read().split("\n", 1)[1] + '''.endif
''')
