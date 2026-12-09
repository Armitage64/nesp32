; Netplay: the memory it uses. Contra's (apps/contra/net/ram.inc), placed
; for Life Force.

.ifndef NET_RAM_INC
NET_RAM_INC = 1

; Controller port 2 is the line to the nesp32 (nesp32's docs/PROTOCOL.md):
; it drives D0 and reads OUT0 (JOY1's bit 0), which rests at mark.
OUT0_MARK       = $01

; A button press is used net_delay ticks after the frame it was read in.
; It is the time the press has to cross to the other console. Each console
; keeps its own, and changes it as its nesp32 advises (net/net.inc).
NET_DELAY       = 2             ; with no advice to begin with
NET_DELAY_MAX   = 5             ; the most the rings have room for
; A console's report to its nesp32, and the advice back, go with the
; exchange for one tick in 128: the one after this place in its buttons.
TUNE_AT         = $40
RING            = 8             ; ticks of buttons the console keeps, each way
PER_FRAME       = 2             ; ticks of buttons an exchange can carry
; NMIs in a row with no tick before the console gives the session up.
SILENT_FRAMES   = 240
; One tick in 256 carries no buttons. In their place each console sends a
; digest of its game, and a console whose own differs from the other's
; gives the session up: the two are no longer playing the same game.
CHECK_TICK      = $FF
; The digest is taken at the start of this tick, on both consoles alike,
; and kept until each comes to send it: a few ticks later, by its delay.
CHECK_AT        = CHECK_TICK - 8
.assert NET_DELAY_MAX < CHECK_TICK - CHECK_AT, error
.assert NET_DELAY_MAX + 1 < RING - 1, error, "the store of the other's buttons keeps one place of the ring back"
; When the two differ, this console's RAM goes to its nesp32 for its log
; first (net_differ), in pieces of this many bytes, each but the first
; asked up to DUMP_TRIES times.
DUMP_PIECE      = 64
DUMP_TRIES      = 4

.assert RING & (RING - 1) = 0, error, "RING must be a power of two"
.assert RING = 8, error, "the session's rings are laid out for 8 ticks"
.assert NET_DELAY_MAX + PER_FRAME < RING, error

; The link's library (nesp32's nes/lib/nesp.inc).
NESP_RX_MASK    = $1F           ; the longest reply payload: 32 bytes
NESP_TX_MAX     = DUMP_PIECE + 2    ; the longest request: a piece of the RAM (net_differ)
NESP_TIMEOUT    = 1             ; passes of 4.15 ms waited for a reply
NESP_NMI_ONLY   = 1             ; every exchange is made in an NMI
NESP_OWN_MEMORY = 1
NESP_CRC_TABLE  = 1
NESP_SHORT_FRAMES = 1           ; a session's exchange is a short one

; Zero page. The game uses all of it but $F0, $F3-$F4 and $F7-$F8 (the
; probe's trace, tools/trace.py: the pad arrays' places past player 2's,
; it seems), and the library needs six bytes. The sixth is $07, the
; game's scratch, which its own controller read leaves the last of port
; 2's reads in: the exchange is made in its place, and a session leaves it
; the same on both consoles after.
nesp_rx_end     = $F0
nesp_ptr        = $F3           ; and $F4
nesp_rx_data    = $F7
nesp_tx_data    = $F8
nesp_tries      = $07

; The PRG RAM ($6000-$7FFF): what the reset copies there from bank 8 up to
; $7C00 (net/cart.inc), then the netplay's memory, which the reset clears,
; then the request (on a page of its own) and, at the end, the order to
; start a session, which a reset keeps.
NET_IMAGE_END   = $7C00
NET_RAM         = $7C00
net_local       = NET_RAM       ; RING: this console's buttons, by tick
net_remote      = NET_RAM + 8   ; RING: the other's
net_mode        = NET_RAM + 16  ; 01 in a session
net_role        = NET_RAM + 17  ; 00 this console is player 1, 01 player 2
net_delay       = NET_RAM + 18  ; ticks from a press being read to its use
net_tick        = NET_RAM + 19  ; the tick the next NMI may take
net_read        = NET_RAM + 20  ; first tick this console has no buttons for
net_acked       = NET_RAM + 21  ; first of this console's ticks the nesp32 lacks
net_have        = NET_RAM + 22  ; first of the other's ticks not here yet
net_stalled     = NET_RAM + 23  ; 01: the last NMI had no buttons for its tick
net_silent      = NET_RAM + 24  ; NMIs in a row that were not ticks
net_pad         = NET_RAM + 25  ; the controller as it was last read
net_menu        = NET_RAM + 26  ; not 00: the NMI is the menu's (01 its first)
net_want        = NET_RAM + 27  ; the delay the nesp32 advises
net_late        = NET_RAM + 28  ; NMIs that waited for the other's buttons, since the last report
net_margin      = NET_RAM + 29  ; the fewest ticks of them held at a tick, since then
net_tune        = NET_RAM + 30  ; not 00: this NMI's exchange carries the report
net_check       = NET_RAM + 31  ; the digest, from when it was taken to when it is sent
nesp_seq        = NET_RAM + 32
nesp_tx_len     = NET_RAM + 33
nesp_count      = NET_RAM + 34
nesp_index      = NET_RAM + 35
nesp_crc_hi     = NET_RAM + 36
nesp_crc_lo     = NET_RAM + 37
nesp_status     = NET_RAM + 38
nesp_attention  = NET_RAM + 39
nesp_rng        = NET_RAM + 40  ; 2
net_temp        = NET_RAM + 42
net_dumped      = NET_RAM + 43  ; pieces of the RAM sent (net_differ)
nesp_fast       = NET_RAM + 44  ; bit 7: a session's exchanges at its own rate
net_rate_ask    = NET_RAM + 45  ; not 00: ask for it this many NMIs of the session on, less one
net_rate_tries  = NET_RAM + 46  ; times it has been asked for in this session
net_rate_misses = NET_RAM + 47  ; exchanges in a row that had no reply, at it
net_start       = NET_RAM + 48  ; 01: a session's first tick at the title presses Start
net_shift       = NET_RAM + 49  ; the controller's bits as they are read
net_flip        = NET_RAM + 50  ; the sprites' page as the split needs it (FLIP_TILES, FLIP_EXACT: net/split.inc)
net_ways        = NET_RAM + 51  ; the split's way this frame (WAYS_GAME and the rest: net/split.inc)
net_chr_mode    = NET_RAM + 52  ; the CHR banks' mode bit: $80 with the halves swapped
net_check_form  = NET_RAM + 53  ; the sprite pass's check of its tiles as it stands (net_flip_set)
net_frame_exact = NET_RAM + 54  ; 01: this frame's IRQ counts its lines right (net/split.inc)
nesp_rx         = NET_RAM + 55  ; NESP_RX_MASK + 1 + 7
NET_RAM_END     = nesp_rx + NESP_RX_MASK + 1 + 7
.assert NET_RAM_END <= NET_RAM + $100, error, "netplay's memory runs past its page"
NET_RATE_TRIES  = 3
NET_RATE_MISSES = 30            ; half a second: and the line is the link's again
NET_RATE_WAIT   = 46            ; and asked for again after 3/4 of a second, once the nesp32
                                ; has gone back to the link's (PEER_RATE_QUIET_MS)

; The request: on one page, as the serial routines read it.
nesp_tx         = $7D00
.assert >nesp_tx = >(nesp_tx + NESP_TX_MAX + 7 - 1), error, "nesp_tx crosses a page"

; The menu's memory, while it has the console (net/menu.inc), and the page
; of its sprites for the OAM's DMA.
MENU_RAM        = $7D80
MENU_RAM_END    = $7E00
MENU_OAM        = $7E00
.assert nesp_tx + NESP_TX_MAX + 7 <= MENU_RAM, error, "the request runs into the menu's memory"
NET_MENU_ON     = $80           ; in net_menu: the NMI is the menu's
NET_MENU_FIRST  = $C0           ; and this is its first
NET_MENU_BANK   = 9             ; the game's number for the menu's bank

; Outside what the reset clears: the order to start a session, which is
; carried through one (net_start_session, net_reset).
net_boot        = $7FF0         ; the mark, the role, the delay, a check
net_code        = net_boot + 4  ; the host's CODE_LIVES as the session began, sent at CODE_TICK
CODE_LIVES      = $07EF         ; the game's: the Konami code entered on the title, 30 lives a game
CODE_TICK       = $00           ; the tick whose player 1's byte is CODE_LIVES, not buttons
NET_BOOT_MARK   = $4E
NET_BOOT_CHECK  = $B1

.endif
