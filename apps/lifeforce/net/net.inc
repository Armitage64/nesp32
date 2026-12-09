; Netplay: a two-player game over two consoles, each with a nesp32 on
; controller port 2 and the nesp32s joined over the network. cart.inc
; includes it. It runs from the PRG RAM, where the reset copies it.
;
; Contra's (apps/contra/net/net.inc), whose NMI Life Force's is built
; like: what is the same is said there, and what is Life Force's own here.
;
; Both consoles run the whole game. What crosses the link is the buttons:
; one byte for each tick, where a tick is one frame of the game. A console
; takes a tick only when it holds both players' buttons for it, so the two
; games see the same buttons at the same tick and stay the same. Its own
; buttons are used net_delay ticks after they were read, which is the time
; they have to reach the other console; each console keeps its own, and
; changes it as its nesp32 advises.
;
; All of the game runs in its NMI handler, and so does this. An NMI in a
; session is one of three things:
;
;   a tick    the buttons are here. The handler does all its work.
;   a stall   the other console's buttons for this tick are not here.
;             The handler has done its writes to the PPU, the picture and
;             the scroll, and the sound, and stops short of the game; it
;             still splits the screen at sprite 0 for the status bar, as
;             the game's work would have. The NMIs that follow
;             (net_nmi_stalled) write nothing to the PPU but the picture
;             and the scroll, run the sound, and try again; the one that
;             has the buttons runs the game.
;   a lag     the last NMI's work was not finished. The game's own
;             answer to that is left as it is (NMI_LAG): the sound, and
;             the work makes the split itself as it goes on.
;
; So the game's state depends on how many ticks there have been and on
; nothing else. The music is the exception: the sound engine runs in every
; NMI, and keeps the frames' time.
;
; Ticks are counted from -NET_DELAY_MAX on both consoles, and the first
; byte of the stream that the nesp32s pass on is tick 0's. The ticks before
; it have no buttons.

.segment "NETCODE"

.include "ram.inc"

.define NESP_APP "LIFE"
.ifndef NET_DEBUG
NESP_APP_VERSION = 1
.else
    NESP_APP_VERSION = $81      ; the debug build's: it joins only another (net_debug_pause)
.endif

.pushseg
.include "nesp.inc"
.popseg

.assert PER_FRAME = NESP_PEER_PER_FRAME, error
.assert NET_DELAY_MAX = NESP_PEER_DELAY_MAX, error
.assert NESP_PEER_DUMP_BYTES = $800 && DUMP_PIECE = $40, error, "net_differ's pieces"

MODE_TITLE      = 1             ; and the buttons' bits are net/menu.inc's

; From the reset, in place of its APU_INIT, once it has cleared the
; memory: OUT0 to mark, and into a session if net_start_session asked for
; one.
net_reset:
    jsr APU_INIT
    lda #OUT0_MARK
    sta JOY1
    lda #$00
    sta nesp_fast               ; the link's rate, until a session asks for its own
    sta net_rate_ask
    sta net_rate_tries
    sta net_rate_misses
    lda net_boot
    cmp #NET_BOOT_MARK
    bne @exit
    lda net_boot+1
    eor net_boot+2
    eor #NET_BOOT_CHECK
    cmp net_boot+3
    bne @exit
    lda #$00
    sta net_boot
    lda net_boot+1
    sta net_role
    lda net_boot+2
    sta net_delay
    sta net_want
    ; The ticks before 0 have no buttons, and are as many on both consoles
    ; whatever the delay of each: a console begins to read when it comes
    ; to the tick that is its delay before 0.
    lda #<-NET_DELAY_MAX
    sta net_tick
    lda #$ff
    sta net_margin
    lda #$01
    sta net_start               ; past the title at once (net_title_press)
    sta net_rate_ask            ; the session's own rate, asked for in its first NMI
    sta net_mode                ; last, when the rest is in place

@exit:
    rts

; Start a session, as player 1 (A = 00) or player 2 (A = 01), with a delay
; of X ticks. Both consoles begin from the state of one switched on for the
; first time: all 2 KB of RAM cleared, not only what the game's reset
; clears, and the cartridge set up again. Does not return.
net_start_session:
    sei
    pha
    lda CODE_LIVES              ; the Konami code, if this console's title had it (net_store)
    sta net_code
    pla
    sta net_boot+1
    stx net_boot+2
    eor net_boot+2
    eor #NET_BOOT_CHECK
    sta net_boot+3
    lda #NET_BOOT_MARK
    sta net_boot
    lda #$00
    sta PPUCTRL
    sta PPUMASK
    tax
@clear:
    sta $0000,x
    sta $0100,x
    sta $0200,x
    sta $0300,x
    sta $0400,x
    sta $0500,x
    sta $0600,x
    sta $0700,x
    inx
    bne @clear
    jmp net_cart_start

; The session is over: the other console is gone. Start again as a
; console that was reset.
net_drop:
    lda #$00
    sta PPUCTRL
    sta PPUMASK
    jmp net_cart_start

; The games differ. Before the session is given up, this console's RAM
; goes to its nesp32 (PEER's DUMP), as it stands at the start of the tick
; whose digests differed, where the other console stops too: in the NMI,
; after its writes to the PPU and the sound, and before the game's work.
; As Contra's net_differ, which says the rest.
DUMP_FIRST_TRIES = 2 * NESP_PEER_RATE_QUIET_MS / 12
.assert DUMP_FIRST_TRIES < 256, error

net_differ:
    sei
    lda #$00
    sta PPUCTRL
    sta PPUMASK
    sta net_dumped
    sta nesp_fast               ; the link's rate, which nesp_call's are at
@piece:
    lda net_dumped              ; where the piece begins: 64 bytes a piece
    lsr a
    lsr a
    sta nesp_ptr+1
    sta nesp_request+1
    lda net_dumped
    and #$03
    lsr a
    ror a
    ror a
    sta nesp_ptr
    sta nesp_request
    ldy #DUMP_PIECE-1
@copy:
    lda (nesp_ptr),y
    sta nesp_request+2,y
    dey
    bpl @copy
    lda #DUMP_TRIES
    ldx net_dumped
    bne :+
    lda #DUMP_FIRST_TRIES
:
    sta net_temp
    lda #NESP_SVC_PEER
    ldx #NESP_PEER_DUMP
    ldy #DUMP_PIECE+2
    jsr nesp_call
@heard:
    bcc @answered
    dec net_temp
    beq net_drop
    jsr nesp_again
    jmp @heard

@answered:
    cmp #NESP_ST_OK
    bne net_drop
    inc net_dumped
    lda net_dumped
    cmp #NESP_PEER_DUMP_BYTES / DUMP_PIECE
    bne @piece
    jmp net_drop

; Start at the title (TITLE_GAME): a game, as the original. With 2
; PLAYERS and no session, the menu's (net/menu.inc) from the next NMI on.
net_title_start:
.ifdef NET_PROBE_CYCLES
    jmp @game                   ; the probes' build: 2 PLAYERS is a game, with no menu
.endif
    lda net_mode
    bne @game
    lda TITLE_CURSOR
    beq @game
    jsr net_menu_open
    rts

@game:
    lda #$03
    jmp L7_EE17

; The NMI's gate, after its OAM DMA: the menu's, a lag (the game's own), a
; tick stalled before, or a tick.
net_nmi_gate:
.ifndef NET_SLOW
    tsx                         ; broke into the split's code: it ends there (net/split.inc)
    lda NMI_RETURN+1,x
    cmp #>net_irq_pushed
    bcc :+
    cmp #>net_split_cancel + 1
    bcs :+
    jsr net_split_broken
:
    sta MMC3_IRQ_OFF            ; the IRQ off, and the NMI's writes to the PPU with the
    lda net_chr_mode            ; CHR RAM's halves in order (net/split.inc, net_chr in line)
    beq :+
    lda #$06
    sta MMC3_SELECT
    sta net_select_low
    lda #$07
    sta net_select_high
    lda #$00
    sta net_chr_mode
:
.endif
    lda net_menu
    beq :+
    jmp net_menu_nmi
:
    ldy WORK_BUSY
    beq :+
    jmp NMI_LAG
:
    lda net_stalled
    bne net_nmi_stalled
    jmp NMI_TICK

; An NMI after one that stalled. The PPU has had the last tick's writes;
; the picture and the scroll as a tick's NMI sets them, the split's bytes
; cleared for this frame's, the sound, and the buttons tried for again.
net_nmi_stalled:
    lda PPUMASK_COPY
    ldx PICTURE_DELAY
    beq :+
    lda #$00
:
    sta PPUMASK
.ifdef NET_SLOW
    jsr L7_E8A3
.else
    jsr net_picture             ; and the IRQ's split (net/split.inc)
.endif
    lda #$00
    sta SPLIT_DONE
    sta WORK_DONE
    sta SPLIT_FLAG
    inc WORK_BUSY
    ldy #$03
    jsr SET_BANK
    jsr $8001
    jsr net_read_input
    bcs net_stall_end
    jmp NMI_WORK

; PLAY_TICK's wait at the start of the stage's work, for the vblank's end
; (sprite 0's flag cleared), in place of the game's loop on PPUSTATUS. A
; read of PPUSTATUS on the dot the vblank begins takes that frame's NMI
; away: no picture or scroll is set, and the next frame is drawn from the
; status bar's split, the status bar at the top. The game's loop ran into
; the vblank whenever the work's first part ended after the split (an
; early IRQ waiting for the hit, or a heavy tick), and in Mesen took the
; NMI away in 6 frames of 15,000 in stage 2 and 15 in stage 6. Once the
; frame's split is made, this waits for the next NMI (a lag's, NMI_LAG)
; to clear SPLIT_DONE, with no read: that NMI waits for the flag to clear
; before it returns. Until then it is the game's loop.
net_play_wait:
    lda SPLIT_DONE
    bne net_play_wait
    lda PPUSTATUS
    asl a
    bmi net_play_wait
    rts

; From the NMI, in place of CTRL_READ: returns for the tick's work, or
; ends the NMI with no work if there is to be no tick.
net_nmi_read:
    jsr net_read_input
    bcs :+
    rts
:
    pla
    pla

; No tick in this NMI: nothing is under way, and the status bar is split
; from sprite 0 as the work would have split it.
net_stall_end:
    lda #$00
    sta WORK_BUSY
.ifdef NET_SLOW
    jsr SPLIT_WAIT
.else
    inc WORK_DONE               ; no work: an IRQ before the hit waits for it (net/split.inc)
    jsr net_wait_end            ; the game's, or none with the IRQ's
.endif
    jmp NMI_LEAVE

; The controllers. Carry set if there is to be no tick in this NMI.
;
; With no session it is the game's own read, OUT0 back to mark, and after
; it the stir of the random number that the main loop used to do: see
; net_stir.
;
; In a session it reads this console's controller for the tick net_delay
; from now, makes the exchange, and gives the game both players' buttons
; for this tick if they are here.
net_read_input:
    lda net_mode
    bne @session
    jsr CTRL_READ
    lda #OUT0_MARK
    sta JOY1
.ifdef NET_PROBE_CYCLES
    ; A build for the probes only (make probe-roms): a session's exchange's
    ; cycles, burned here with no session, 106 a pass.
.if NET_PROBE_CYCLES >= 106     ; 0: a local game's, with no exchange
    ldx #NET_PROBE_CYCLES / 106
:   ldy #20
:   dey
    bne :-
    dex
    bne :--
.endif
.endif
    jmp net_stir

@session:
    lda net_rate_ask
    beq @ticks
    dec net_rate_ask
    bne @ticks
    jsr net_rate                ; in place of this NMI's exchange: a stall
    jmp net_stall

@ticks:
    lda net_tick
    clc
    adc net_delay
    cmp net_read
    bne @exchange               ; read already: in an NMI that stalled, or a tick ago
    sec
    sbc net_acked
    cmp #RING-1
    bcs @exchange               ; no room until the nesp32 has taken some
    lda net_want
    cmp net_delay
    beq @read
    bcs @longer
    dec net_delay               ; a tick shorter: this tick's buttons went a tick ago,
    bne @exchange               ; and this read goes by

@longer:
    inc net_delay               ; a tick longer: the tick between has the buttons
    lda net_pad                 ; as they were last read
    jsr net_store

@read:
    jsr net_read_port
    sta net_pad
    jsr net_store

@exchange:
    jsr net_exchange
    lda net_tick
    clc
    adc net_delay
    cmp net_read
    beq net_stall               ; this console's own buttons are still to read: no room
    lda net_have
    cmp net_tick
    beq net_late_stall          ; the other's are not here
    sec
    sbc net_tick                ; how many ticks of them are
    cmp net_margin
    bcs :+
    sta net_margin
:
    lda net_tick
    cmp #CHECK_AT
    bne :+
    jsr net_digest              ; for both consoles to send when they come to CHECK_TICK
    sta net_check
:
    lda net_tick
    and #RING-1
    tax
    lda net_tick
    cmp #CHECK_TICK
    bne @buttons
    ; A tick that carried the digests. If they are alike the game goes on
    ; with the buttons of the tick before, for both players.
    lda net_local,x
    cmp net_remote,x
    beq :+
    jmp net_differ
:
    dex
    txa
    and #RING-1
    tax

@buttons:
    ldy net_role
    lda net_local,x
    sta PAD_1,y
    tya
    eor #$01
    tay
    lda net_remote,x
    sta PAD_1,y
    jsr net_code_tick
    inc net_tick
    lda #$00
    sta net_silent
    sta net_stalled
    sta nesp_tries              ; the game's scratch, the same on both consoles
    tax
    jsr CTRL_EDGES              ; as the game's read goes on from its two pads
    jsr net_title_press
    ; fall through

; The original adds TICK_COUNT to RANDOM for as long as the CPU has
; nothing else to do, so its value hangs on how many cycles each frame
; took. Two consoles given the same buttons would not play the same game.
; Here it is stirred once a tick, from what both consoles have alike: the
; number itself, the tick count and the buttons.
net_stir:
    lda RANDOM
    asl
    asl
    clc
    adc RANDOM                  ; 5 times the number
    sec
    adc TICK_COUNT
    eor PAD_1
    clc
    adc PAD_2
    sta RANDOM
    clc
    rts

net_late_stall:
    inc net_late

net_stall:
    lda #$01
    sta net_stalled
    inc net_silent
    lda net_silent
    cmp #SILENT_FRAMES
    bcc :+
    jmp net_drop
:
    sec
    rts

; A session begins at the title: the first tick of it there has player 1's
; Start pressed, with 2 PLAYERS, on both consoles alike.
net_title_press:
    lda net_start
    beq @exit
    lda MODE
    cmp #MODE_TITLE
    bne @exit
    lda #$00
    sta net_start
    lda #$01
    sta TITLE_CURSOR
    lda PRESSED_1
    ora #BTN_START
    sta PRESSED_1
@exit:
    rts

; The Konami code, entered on the host's title before the session: its
; player 1's byte at CODE_TICK is the host's CODE_LIVES as the session
; began (net_store), which both consoles put in the game's place for it,
; with no buttons. The RAM the session cleared had it on neither.
net_code_tick:
    lda net_tick
    cmp #CODE_TICK
    bne @exit
    lda PAD_1
    sta CODE_LIVES
    lda #$00
    sta PAD_1
@exit:
    rts

; A into this console's buttons, for the next tick that has none: or, if
; that is the tick that carries the digest, the digest. One tick in 128 is
; the one whose exchange carries the report.
net_store:
    ldx net_read
    cpx #CHECK_TICK
    bne :+
    lda net_check
:
    cpx #CODE_TICK
    bne :+
    ldy net_role
    bne :+
    lda net_code                ; the host's: the Konami code in place of its buttons
:
    pha
    txa
    and #RING-1
    tax
    pla
    sta net_local,x
    inc net_read
    lda net_read
    and #$7f
    cmp #TUNE_AT+1
    bne :+
    sta net_tune
:
    rts

; A digest of the game into A, at the start of tick CHECK_AT on both
; consoles: the zero page from $10 but for SPLIT_BUDGET (the split's
; timing), BANK_LAST (which a stalled NMI's switch for the sound sets as a
; tick's does not) and the sound engine's ($E0-$EF), the pads, the scroll and the
; PPU's copies; and the sprites. Not the scratch below $10, the split's
; bytes ($F9-$FB) nor the link's. Each byte goes in with A rotated, its
; bits round and not through the carry, and EORed: a step that loses
; nothing, so that one byte that differs always makes the digest differ.
net_digest:
    lda #$00
    ldx #$10
@low:
    cpx #SPLIT_BUDGET
    beq :+
    cpx #BANK_LAST
    beq :+
    cmp #$80                    ; bit 7 into carry: a rotate of A alone
    rol a
    eor $00,x
:
    inx
    cpx #$E0
    bne @low
    ldx #$00
@high:
    ldy net_digest_high,x
    cmp #$80
    rol a
    eor $00,y
    inx
    cpx #NET_DIGEST_HIGH
    bne @high
    ldx #$00
@sprites:
    cmp #$80
    rol a
    eor $0200,x
    inx
    bne @sprites
    rts

net_digest_high:
    .byte HELD_1, HELD_2, PRESSED_1, PRESSED_2, SCROLL_Y, SCROLL_X, PPUMASK_COPY, PPUCTRL_COPY
NET_DIGEST_HIGH = * - net_digest_high

; This console's controller into A: D0 and D1 of port 1 ORed, as CTRL_READ
; reads it. OUT0 is low for the reads and no longer: the nesp32 takes it
; for a byte of noise. The game plays no samples, so nothing spoils a read
; (docs/PHANTOM-RIGHT.md), and one does.
net_read_port:
    ldx #$00
    stx JOY1
    ldy #$08
@bit:
    lda JOY1
    sta net_temp
    lsr
    ora net_temp
    lsr
    rol net_shift
    dey
    bne @bit
    ldx #OUT0_MARK
    stx JOY1
    lda net_shift
    rts

; A session's exchange: PEER's TICKS, as a short frame. As Contra's
; net_exchange, which says how.
net_exchange:
    lda net_acked
    and #RING-1
    tax
    lda net_local,x
    sta nesp_tx+2
    inx
    txa
    and #RING-1
    tax
    lda net_local,x
    sta nesp_tx+3
    lda net_acked
    asl
    asl
    asl
    asl
    sta net_temp
    lda net_have
    and #$0f
    ora net_temp
    sta nesp_tx+1
    lda net_tune
    beq @plain
    ; The report, in place of a second tick of buttons: the delay, the
    ; NMIs that waited (7 at the most) and the fewest ticks held (3).
    lda #$00
    sta net_tune
    lda net_late
    cmp #$08
    bcc :+
    lda #$07
:
    asl
    asl
    sta net_temp
    lda net_margin
    cmp #$04
    bcc :+
    lda #$03
:
    ora net_temp
    sta net_temp
    lda net_delay
    asl
    asl
    asl
    asl
    asl
    ora net_temp
    sta nesp_tx+3
    ldx #$01                    ; one tick of buttons goes with it
    stx net_temp
    lda #NESP_PEER_TUNE
    ldy #$02
    jsr net_ask
    bcs @missed
    cmp #NESP_SHORT_NONE
    beq @drop
    pha
    lda #$00                    ; a new report begins
    sta net_late
    lda #$ff
    sta net_margin
    lda nesp_rx+4               ; the advice
    beq @acks
    cmp #NET_DELAY_MAX+1
    bcs @acks
    sta net_want
    bcc @acks

@plain:
    jsr net_unsent
    cmp #PER_FRAME+1
    bcc :+
    lda #PER_FRAME
:
    sta net_temp                ; how many ticks of buttons go
    ldy #$01
    jsr net_ask
    bcs @missed
    cmp #NESP_SHORT_NONE
    beq @drop                   ; the other console is gone, or the nesp32 was switched off and on
    pha                         ; whether one of the other's buttons came

@acks:
    lda #$00
    sta net_rate_misses
    lda net_acked               ; the nesp32 holds what it was sent
    clc
    adc net_temp
    sta net_acked
    pla
    beq @exit
    lda net_have
    sec
    sbc net_tick
    ; At most RING - 1 ticks past the next to take, not RING: the tick that
    ; carries the digests takes the buttons of the tick before it, whose
    ; place in the ring the RINGth would be (Contra's net_exchange).
    cmp #RING - 1
    bcs @exit                   ; no room: it is asked for again
    lda net_have
    and #RING-1
    tax
    lda nesp_rx+3
    sta net_remote,x
    inc net_have

@exit:
    rts

@missed:
    jmp net_rate_missed

@drop:
    jmp net_drop

; A short request of count A, whose reply is to have Y bytes of data, and
; the same once more if no reply to it is heard, in the same NMI. Carry
; and A as nesp_short leaves them.
net_ask:
    pha
    jsr nesp_short
    bcc @heard
    pla
    ldy nesp_count              ; as it was asked
    jmp nesp_short

@heard:
    tax
    pla
    txa
    clc
    rts

; Ask the nesp32 for the session's line at its own rate, NESP_SHORT_PERIOD
; cycles a bit (PEER's RATE), at the link's rate. As Contra's net_rate.
net_rate:
    lda #$00
    sta net_rate_ask
    sta net_rate_misses
    inc net_rate_tries
    lda #NESP_SHORT_PERIOD
    sta nesp_request
    lda #NESP_SVC_PEER
    ldx #NESP_PEER_RATE
    ldy #$01
    jsr nesp_call
    bcs @exit
    cmp #NESP_ST_OK
    bne @exit
    lda nesp_reply_len
    cmp #$01
    bne @exit
    lda nesp_reply
    cmp #NESP_SHORT_PERIOD
    bne @exit
    lda #$80
    sta nesp_fast

@exit:
    rts

; An exchange at the session's own rate had no reply. Many in a row, and
; this console goes back to the link's rate, and asks again once the
; nesp32 will have, a few times a session at the most.
net_rate_missed:
    bit nesp_fast
    bpl @exit
    inc net_rate_misses
    lda net_rate_misses
    cmp #NET_RATE_MISSES
    bcc @exit
    lda #$00
    sta nesp_fast
    lda net_rate_tries
    cmp #NET_RATE_TRIES
    bcs @exit
    lda #NET_RATE_WAIT          ; once the nesp32 has gone back to the link's too
    sta net_rate_ask

@exit:
    rts

; 2 PLAYERS at the title, with no session: the menu has the NMI from the
; next on (net/menu.inc). This tick of the title goes on to its end.
net_menu_open:
    lda #NET_MENU_FIRST
    sta net_menu
    rts

; An NMI while the menu has the console, after the game's OAM DMA: the
; menu's bank in, and a frame of it. The main loop it breaks into wants no
; bank of its own.
net_menu_nmi:
    ldy #NET_MENU_BANK
    jsr net_set_bank
    jsr menu_frame
    jmp NMI_LEAVE

.ifndef NET_SLOW
.include "sprites.inc"
.include "playfield.inc"
.include "split.inc"
.endif

.ifdef NET_DEBUG
; The debug build (make debug), for trying every stage on hardware: Select
; while the game is paused (player 1's, as the pause is) ends the stage, as
; the end of a stage does: the pause ends, and play goes on to the stage's
; clear ($2C = 4, L7_FC9A), which gives each player still in the game a
; life, takes the next stage and loads it. From the buttons of the tick, so
; both consoles of a session do it at the same tick. In place of the
; pause's call of L7_CE1C, each tick that the game is paused.
net_debug_pause:
    jsr L7_CE1C
    lda PRESSED_1
    and #BTN_SELECT
    beq @exit
    lda #$00
    sta PAUSED
    lda #$04                    ; the stage's clear
    sta $2C
@exit:
    rts

.endif

; A = how many ticks of this console's buttons the nesp32 does not hold.
net_unsent:
    lda net_read
    sec
    sbc net_acked
    rts
