; Netplay: a two-player game over two consoles, each with a nesp32 on
; controller port 2 and the nesp32s joined over the network. bank7.asm
; includes it when NETPLAY is defined. It runs from the PRG RAM, where the
; reset copies it (net/cart.inc).
;
; Both consoles run the whole game. What crosses the link is the buttons:
; one byte for each tick, where a tick is one frame of the game. A console
; takes a tick only when it holds both players' buttons for it, so the two
; games see the same buttons at the same tick and stay the same. Its own
; buttons are used net_delay ticks after they were read, which is the time
; they have to reach the other console.
;
; That delay is each console's own, and changes as the game goes. Nothing
; has to be agreed for it: the other console only ever takes the buttons
; it is given for each tick. Made a tick longer, this console sends the
; buttons it last read once more, for the tick between; made a tick
; shorter, it lets one read go by. Its nesp32 says when, from what the
; other console reports of how this one's buttons have been arriving
; (nesp32's peer.c); and this console reports the same of the other's, in
; one exchange in 128: how many NMIs waited for them, and the fewest ticks
; of them it ever held when it took one.
;
; All of the game runs in its NMI handler, and so does this. An NMI in a
; session is one of three things:
;
;   a tick    the buttons are here. The handler does all its work.
;   a stall   the other console's buttons for this tick are not here.
;             The handler has done its writes to the PPU and now stops
;             short of the game. The NMIs that follow (net_nmi_stalled)
;             write nothing to the PPU, whose picture stands, and try
;             again; the one that has the buttons runs the game.
;   a lag     the last NMI's work was not finished. The game's own
;             answer to that is left as it is: the sound goes on and
;             nothing else is done.
;
; So the game's state depends on how many ticks there have been and on
; nothing else: not on when the frames fell, nor on how long the nesp32
; took. The music is the exception: the sound engine runs in every NMI,
; and keeps the frames' time.
;
; The exchange with the nesp32 is made before the game's work, as soon as
; the controller has been read, so that the buttons go out at once and the
; other console's are asked for at the last moment they can be used. It is
; the PEER service's TICKS as a short frame (nesp32's docs/PROTOCOL.md):
; every cycle of it is one the game's frame has to spare. The link is
; nesp32's library, whose cycle-timed serial routines nothing interrupts
; here but a sample: see the tests.
;
; Ticks are counted from -NET_DELAY_MAX on both consoles, and the first
; byte of the stream that the nesp32s pass on is tick 0's. The ticks before
; it have no buttons.

.segment "NETCODE"

.include "ram.inc"

; The menu is in bank 5 (net/menu.inc).
.import menu_frame, menu_far           ; and its screens are in bank 6 (net/menu_far.inc)
.export net_far_call, net_far_hello, net_far_draw, net_start_session, net_menu_local

.define NESP_APP "CNTR"
NESP_APP_VERSION = 3

.pushseg
.include "nesp.inc"
.popseg

.assert PER_FRAME = NESP_PEER_PER_FRAME, error
.assert NET_DELAY_MAX = NESP_PEER_DELAY_MAX, error
.assert NESP_PEER_DUMP_BYTES = $800 && DUMP_PIECE = $40, error, "net_differ's pieces"

; From the reset code, once it has cleared the memory: OUT0 to mark, and
; into a session if net_start_session asked for one.
net_reset:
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
    sta CPU_GRAPHICS_BUFFER+$f0 ; no mark of an earlier game: the top score is the first one
    ; Straight into a two-player game, with no title first: the players
    ; have said what they want, in the menu. (The title is come back to
    ; when the game ends, still in the session, and player 1's Start
    ; begins another from there.)
    lda #$01
    sta PLAYER_MODE
    lda #$04
    sta GAME_ROUTINE_INDEX      ; game_routine_04: a new game's scores and lives
    lda #$1e
    sta PPUMASK_SETTINGS        ; the picture on, which the title's graphics would have set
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
    sta net_hold                ; no game until tick 0 (net_hold_tick)
    sta net_rate_ask            ; the session's own rate, asked for in its first NMI
    sta net_mode                ; last, when the rest is in place

@exit:
    rts

; Start a session, as player 1 (A = 00) or player 2 (A = 01), with a delay
; of X ticks. Both consoles begin from the state of one switched on for the
; first time, at the first tick. Does not return: the game starts again
; from its title.
net_start_session:
    sei
    pha
    lda KONAMI_CODE_STATUS      ; the 30 lives, if the code was put in on the title
    sta net_code                ; (the host's goes to both consoles: net_store)
    pla
    sta net_boot+1
    stx net_boot+2
    eor net_boot+2
    eor #NET_BOOT_CHECK
    sta net_boot+3
    lda #NET_BOOT_MARK
    sta net_boot

; The session is over: the other console is gone. Start again as a
; console that was reset.
net_drop:
    lda #$00
    sta PPUCTRL
    sta PPUMASK
    jmp reset_vector

; The games differ. Before the session is given up, this console's RAM
; goes to its nesp32 (PEER's DUMP), as it stands at the start of the tick
; whose digests differed, where the other console stops too: in the NMI,
; after its writes to the PPU and before the game's work. The nesp32
; writes it to its log and keeps the last over power-off, and the two
; consoles' dumps say which bytes differ. The link's own zero page
; (nesp_ptr among it) and the stack below this are the dump's doing. A
; nesp32 that does not answer, or has no DUMP, is given no more. The
; screen is off for it.
; The requests are at the link's rate (nesp_call's), and a nesp32 at the
; session's hears none of them until it has gone back to the link's, when
; it has heard nothing for PEER_RATE_QUIET_MS: so the first is tried for
; twice that, some 12 ms a try (73 bytes at 21 cycles a bit, and the wait
; for a reply), and the rest DUMP_TRIES times.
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

; Start at the title. Carry set if it is not to start a game: 2 PLAYERS
; with no session is the menu's (net/menu.inc), from the next NMI on.
net_title_start:
    lda PLAYER_MODE
    beq @game
    lda net_mode
    bne @game
    lda #$01
    sta net_menu
    sec
    rts

@game:
    clc
    rts

; An NMI while the menu has the console.
net_menu_nmi:
    ldy #$05
    jsr set_rom_bank_to_y
    jsr menu_frame
    jmp remove_registers_from_stack_and_rti

; From the menu: LOCAL GAME. The title's Start goes on as it would have.
net_menu_local:
    lda #$00
    sta net_menu
    sta CPU_GRAPHICS_BUFFER
    sta GRAPHICS_BUFFER_OFFSET
    lda #$03
    jmp set_game_routine_index_to_a

; From the menu, in bank 5: an exchange. net_far_hello is nesp_hello;
; net_far_call is nesp_call for op X of PEER's, with Y bytes of payload.
; Carry set if no reply came.
net_far_hello:
    jmp nesp_hello

net_far_call:
    lda #NESP_SVC_PEER
    jmp nesp_call

; From the menu: screen X, of those in bank 6 (menu_far.inc). Switching
; the bank keeps X.
net_far_draw:
    ldy #$06
    jsr set_rom_bank_to_y
    jsr menu_far
    ldy #$05
    jmp set_rom_bank_to_y

; An NMI after one that stalled. The PPU has had the last tick's writes
; and the picture stands, so only the sound engine runs before the buttons
; are tried for again.
net_nmi_stalled:
    inc NMI_CHECK
    ldy #$01
    jsr load_bank_number
    jsr handle_sound_slots
    jmp net_nmi_tick

; The controllers. Carry set if there is to be no tick in this NMI.
;
; With no session it is the game's own read, and after it the stir of the
; random number that the idle loop used to do: see net_stir.
;
; In a session it reads this console's controller for the tick net_delay
; from now, makes the exchange, and gives the game both players' buttons
; for this tick if they are here.
net_read_input:
    lda net_mode
    bne @session
    jsr load_controller_state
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
    jsr net_read_pad
    jsr net_store

@exchange:
    jsr net_exchange
    lda net_tick
    clc
    adc net_delay
    cmp net_read
    bne :+
    jmp net_stall               ; this console's own buttons are still to read: no room
:
    lda net_have
    cmp net_tick
    bne :+
    jmp net_late_stall          ; the other's are not here
:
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
    lda net_hold
    beq :+
    lda net_tick
    bpl :+
    jmp net_hold_tick           ; a tick before 0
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
    sta $0004,y                 ; $04 player 1 and $05 player 2, as the game's read has them
    tya
    eor #$01
    tay
    lda net_remote,x
    sta $0004,y
    lda net_hold
    beq :+
    jsr net_code_tick           ; tick 0: player 1's byte is the host's code
:
    inc net_tick
    ; What the game's read leaves behind it, the same on both consoles.
    lda $04
    sta $00
    lda $05
    sta $01
    lda #$00
    sta $07
    sta net_silent
    sta net_stalled
    jsr write_input
    ; fall through

; The original adds the frame counter to RANDOM_NUM for as long as the CPU
; has nothing else to do, so its value hangs on how many cycles each frame
; took: on what the sample channel stole, on where the picture's clock was
; when the console was switched on. Two consoles given the same buttons
; would not play the same game. Here it is stirred once for each frame of
; the game, from what both consoles have alike: the number itself, the
; frame counter and the buttons.
net_stir:
    lda RANDOM_NUM
    asl
    asl
    clc
    adc RANDOM_NUM              ; 5 times the number
    sec
    adc FRAME_COUNTER
    eor CONTROLLER_STATE
    clc
    adc CONTROLLER_STATE+1
    sta RANDOM_NUM
    clc
    rts

; A tick before 0, at the start of a session. The game waits for tick 0,
; as a stall would (only the music runs), so that its new game (scores and
; lives, game_routine_04) is made with the host's Konami code, which comes
; in tick 0's buttons. The ticks before 0 are as many on both consoles.
net_hold_tick:
    inc net_tick
    lda #$00
    sta net_silent
    lda #$01
    sta net_stalled
    sec
    rts

; Tick 0 of a session. Player 1's byte is the host's KONAMI_CODE_STATUS
; (net_store) and not buttons: both consoles take it, and player 1 has no
; buttons for that tick.
net_code_tick:
    lda $04
    sta KONAMI_CODE_STATUS
    lda #$00
    sta $04
    sta net_hold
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

; A into this console's buttons, for the next tick that has none: or, if
; that is the tick that carries the digest, the digest; or, the host's
; tick 0 at a session's start, its Konami code (net_code_tick). One tick in 128 is
; the one whose exchange carries the report.
net_store:
    ldx net_read
    cpx #CHECK_TICK
    bne :+
    lda net_check
:
    cpx #$00
    bne :+
    ldy net_hold
    beq :+
    ldy net_role
    bne :+
    lda net_code                ; the host's tick 0, at a session's start: its Konami code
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

; A digest of the game into A: of the zero page the game keeps, less the
; link's own bytes in it and the sound engine's, and of the sprites. Both
; consoles work it out at the start of the same tick, CHECK_AT.
; Each byte goes in with A rotated, its bits round and not through the
; carry, and EORed: a step that loses nothing, so that one byte that
; differs always makes the digest differ. (A rotate through the carry and
; an ADC, as it was, lost what came early: a byte of the zero page that
; differed went unseen some 255 times in 256.)
net_digest:
    lda #$00
    clc
    ldx #$18

@low:
    cmp #$80                    ; bit 7 into carry: a rotate of A alone
    rol a
    eor $00,x
    inx
    cpx #nesp_rx_data
    bne @low
    ldx #nesp_tx_data+1

@high:
    cmp #$80                    ; bit 7 into carry: a rotate of A alone
    rol a
    eor $00,x
    inx
    cpx #nesp_ptr
    bne @high
    ldx #$67

@sprites:
    cmp #$80                    ; bit 7 into carry: a rotate of A alone
    rol a
    eor CPU_SPRITE_BUFFER,x
    dex
    bpl @sprites
    rts

; This console's controller into A. While a sample plays it is read twice,
; and if a fetch spoiled one of the reads, it is as it was the last time
; both were alike. With none playing nothing spoils a read, and one does.
net_read_pad:
    jsr net_read_port
    lda APU_STATUS
    and #$10                    ; a sample has bytes still to fetch
    beq @once
    lda $04
    sta $00
    jsr net_read_port
    lda $04
    cmp $00
    beq @good
    lda net_pad

@good:
    sta net_pad
    rts

@once:
    lda $04
    sta net_pad
    rts

; Controller 1 into $04, as read_controller_state reads it. OUT0 is low
; for the reads and no longer: the nesp32 takes it for a byte of noise.
net_read_port:
    ldx #$00
    stx JOY1
    ldy #$08

@bit:
    lda JOY1
    sta $07
    lsr
    ora $07
    lsr
    rol $04
    dey
    bne @bit
    ldx #OUT0_MARK
    stx JOY1
    rts

; A session's exchange: PEER's TICKS, as a short frame (nesp32's
; docs/PROTOCOL.md). Out: up to PER_FRAME ticks of this console's buttons,
; from the first the nesp32 has not said it holds, and the tick of the
; other console's that is wanted next, the two named by their low four
; bits in one byte. In: one tick of the other's, if it is there.
;
;   request   count, first tick and tick wanted, buttons (and buttons)
;   reply     count, buttons
;
; A reply names no ticks. That one comes says the nesp32 holds the buttons
; it was sent, and its CRC says which request it answers.
;
; With net_tune set the request's count is NESP_PEER_TUNE: one tick of
; buttons and then this console's report, and the reply has the delay
; advised after its buttons.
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
    ; NMIs that waited (7 at the most) and the fewest ticks held (3). It
    ; goes with the buttons just read, in this NMI or not at all: in a
    ; later one there might be none to send.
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
    ; carries the digests (CHECK_TICK) takes the buttons of the tick before
    ; it, whose place in the ring the RINGth would be. With the other console
    ; 7 ticks ahead, at a delay of 4 or 5, its tick CHECK_TICK + 7 came in
    ; over CHECK_TICK - 1's buttons and the two consoles took that tick with
    ; different buttons (found in R.C. Pro-Am II: two Sticks at a delay of 5,
    ; after a network outage of nearly 3 s, 2026-12-04). The delay is at most
    ; 5 (NET_DELAY_MAX), so 6 ahead are as many as are wanted.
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
; the same once more if no reply to it is heard. On a console a sample's fetch takes cycles from the serial routines
; now and again, and a reply is misheard; the nesp32 has taken the buttons
; all the same, and passes them over when they come twice. Asked again in
; the same NMI, the game does not have to stand still a frame for it.
; Carry and A as nesp_short leaves them.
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
; cycles a bit (PEER's RATE), at the link's rate. With its answer that it
; is at that rate, from its next request on, this console's exchanges are
; at it too (nesp32's nesp.inc, nesp_fast). With any other answer, or none,
; or from a nesp32 whose firmware has no RATE (NO_OP), the line stays the
; link's.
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
; the line may not be good enough at it, or the nesp32 has gone back to
; the link's (it does when it hears nothing at it for a while): this
; console goes back to the link's rate too, and asks again once the nesp32
; will have, a few times a session at the most.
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

; A = how many ticks of this console's buttons the nesp32 does not hold.
net_unsent:
    lda net_read
    sec
    sbc net_acked
    rts

.ifndef NET_SLOW
.export net_sprites, net_bullets
.include "sprites.inc"
.include "collide.inc"
.endif

; The end of what net_cart_reset copies into the PRG RAM: the library's
; code is the last of it (net/contra_net.cfg).
.pushseg
.segment "CODE"
net_image_end:
.popseg
