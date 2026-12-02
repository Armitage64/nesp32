; Netplay: the memory it uses, and the numbers it is made of. cart.inc
; includes it, ahead of the rest of the netplay.
;
; The game uses its 2 KB and clears it at the reset (but the stack's page),
; so the netplay's memory is the 8 KB of PRG RAM at $6000 that the MMC5 has
; (net/cart.inc): net/ticks.inc's from $6000, the session's from NET_RAM,
; the menu's from MENU_RAM. The reset does not clear it, which is what
; lets a session be asked for across one (net_boot). On an EverDrive N8 it
; is kept on the card over power-off (the header says battery): nothing
; here counts on what it held before the reset sets it. Only what the
; link's serial routines count cycles by has to be zero page: bytes the
; game was never seen to read (PLAN.md, "Memory").

.ifndef NET_RAM_INC
NET_RAM_INC = 1

; Controller port 2 is the line to the nesp32 (nesp32's docs/PROTOCOL.md):
; it drives D0 and reads OUT0, which rests at mark.
OUT0_MARK       = $01
APU_STATUS_DMC  = $10           ; in $4015: a sample has bytes still to fetch

; The netplay's code is in bank 8, called through FAR_CALL by the index
; of its entry in the table at the bank's start (net/session.inc).
NET_CODE_BANK   = 8
NET_DIFFER      = 0             ; the games differ: the RAM to the nesp32, and the session given up
NET_EXCHANGE    = 2             ; after the NMI's writes to the PPU: the exchange
NET_MENU        = 4             ; an NMI of the menu's
NET_BEGIN       = 6             ; from the reset: the session begins (net_title)
NET_DROP        = 8             ; the session given up
NET_EARLY       = 10            ; in the race's sprite-0 wait: the exchange's request made
NET_CATCH       = 14            ; the race's read, after a late NMI's exchange was not heard
NET_SEND        = 12            ; a late race NMI's end: the request sent, its reply not waited for

; A button press is used net_delay ticks after the frame it was read in.
; It is the time the press has to cross to the other console. Each console
; keeps its own, and changes it as its nesp32 advises (net/session.inc).
NET_DELAY       = 2             ; with no advice to begin with
NET_DELAY_MAX   = 5             ; the most the rings have room for
; The least: the nesp32's advice below it is taken as this. The build with
; DELAY_MIN=3 (make delay3) holds the race at 3, so that a late NMI's
; exchange can be left out without the next stalling (net_race_end).
.ifndef NET_DELAY_MIN
NET_DELAY_MIN   = 1
.endif
.assert NET_DELAY_MIN <= NET_DELAY_MAX, error
TUNE_AT         = $40           ; the report goes with the buttons after this, one tick in 128
RING            = 8             ; ticks of buttons the console keeps, each way
PER_FRAME       = 2             ; ticks of buttons an exchange can carry
SILENT_FRAMES   = 240           ; NMIs in a row with no tick before the session is given up
CHECK_TICK      = $FF           ; one tick in 256 carries the digest, not buttons
CHECK_AT        = CHECK_TICK - 8    ; the digest is taken at this tick
.assert NET_DELAY_MAX + 2 < CHECK_TICK - CHECK_AT, error
DUMP_PIECE      = 64            ; the RAM to the nesp32 in pieces of this many bytes
DUMP_TRIES      = 3
DUMP_FIRST_TRIES = 2 * NESP_PEER_RATE_QUIET_MS / 12

.assert RING & (RING - 1) = 0, error, "RING must be a power of two"
.assert NET_DELAY_MAX + PER_FRAME < RING, error

; The link's library (nesp32's nes/lib/nesp.inc).
NESP_RX_MASK    = $1F           ; the longest reply payload: 32 bytes
NESP_TX_MAX     = DUMP_PIECE + 2    ; the longest request: a piece of the RAM (net_differ)
NESP_TIMEOUT    = 1             ; passes of 4.15 ms waited for a reply
NESP_NMI_ONLY   = 1             ; every exchange is made in an NMI
NESP_OWN_MEMORY = 1
NESP_CRC_TABLE  = 1
NESP_SHORT_FRAMES = 1           ; a session's exchange is a short one
NESP_SHORT_MAKE = 1             ; made in the sprite-0 wait, sent after the split

; Zero page the game was never seen to read (PLAN.md, "Memory"). It may
; write them; the link uses them only within an exchange, and the menu,
; nesp_ptr, only while the game waits for it.
nesp_rx_data    = $89
nesp_tx_data    = $9A
nesp_rx_end     = $9B
nesp_tries      = $AC
nesp_ptr        = $FE           ; and $FF

NET_RAM         = $6100
net_local       = NET_RAM       ; RING: this console's buttons, by tick
net_remote      = NET_RAM + 8   ; RING: the other's
net_mode        = NET_RAM + 16  ; 01 in a session
net_role        = NET_RAM + 17  ; 00 this console is player 1, 01 player 2
net_delay       = NET_RAM + 18  ; ticks from a press being read to its use
net_tick        = NET_RAM + 19  ; the next tick to take
net_read        = NET_RAM + 20  ; first tick this console has no buttons for
net_acked       = NET_RAM + 21  ; first of this console's ticks the nesp32 lacks
net_have        = NET_RAM + 22  ; first of the other's ticks not here yet
net_stalled     = NET_RAM + 23  ; $80: this NMI has no buttons for its tick
net_silent      = NET_RAM + 24  ; NMIs in a row that were not ticks
net_pad         = NET_RAM + 25  ; the controller as it was last read (net_read_pad)
net_menu        = NET_RAM + 26  ; bit 7: the NMI is the menu's; bit 6 too: its first
net_want        = NET_RAM + 27  ; the delay the nesp32 advises
net_late        = NET_RAM + 28  ; NMIs that waited for the other's buttons, since the last report
net_margin      = NET_RAM + 29  ; the fewest ticks of them held at a tick, since then
net_tune        = NET_RAM + 30  ; not 00: this NMI's exchange carries the report
net_check       = NET_RAM + 31  ; the digest, from when it was taken to when it is sent
net_temp        = NET_RAM + 32
net_pads        = NET_RAM + 33  ; 2: player 1's and player 2's buttons for this tick
net_exchanged   = NET_RAM + 35  ; not 00: this NMI has made its exchange
nesp_seq        = NET_RAM + 36
nesp_tx_len     = NET_RAM + 37
nesp_count      = NET_RAM + 38
nesp_index      = NET_RAM + 39
nesp_crc_hi     = NET_RAM + 40
nesp_crc_lo     = NET_RAM + 41
nesp_status     = NET_RAM + 42
nesp_attention  = NET_RAM + 43
nesp_rng        = NET_RAM + 44  ; 2
nesp_rx         = NET_RAM + 46
nesp_tx         = nesp_rx + NESP_RX_MASK + 1 + 7
NET_RAM_END     = nesp_tx + NESP_TX_MAX + 7
net_dumped      = NET_RAM_END       ; pieces of the RAM sent (net_differ)
net_lags        = NET_RAM_END + 1   ; NMIs that found the game at work (a count, for the tests)
net_stalls      = NET_RAM_END + 2   ; NMIs that stalled (a count, for the tests)
net_join        = NET_RAM_END + 3   ; ticks of the initials screen left with player 2's Start held
NET_JOIN_TICKS  = 8             ; as long as a player holds it to join
; A session's line at its own rate (net_rate, net/session.inc).
nesp_fast       = NET_RAM_END + 4   ; bit 7: a session's exchanges at its own rate
net_rate_ask    = NET_RAM_END + 5   ; not 00: ask for it this many NMIs of the session on, less one
net_rate_tries  = NET_RAM_END + 6   ; times it has been asked for in this session
net_rate_misses = NET_RAM_END + 7   ; exchanges in a row that had no reply, at it
NET_RATE_TRIES  = 3
NET_RATE_MISSES = 30            ; half a second: and the line is the link's again
NET_RATE_WAIT   = 46            ; and asked for again after 3/4 of a second

.assert NET_RAM_END + 8 <= MENU_RAM, error
.assert >nesp_tx = >(nesp_tx + NESP_TX_MAX + 6), error, "nesp_tx on one page"
NET_MENU_ON     = $80           ; in net_menu
NET_MENU_FIRST  = $C0
NET_STALL       = $80           ; in net_stalled

; The menu's memory, from here on (net/menu.inc).
MENU_RAM        = NET_RAM + $100

; The order to start a session, which is carried through the reset
; (net_start_session, net_title): the mark, the role, the delay, a check.
net_boot        = NET_RAM + $E00
NET_BOOT_MARK   = $4E
NET_BOOT_CHECK  = $B1

.endif
