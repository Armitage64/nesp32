; Netplay: a two-player game over two consoles, each with a nesp32 on
; controller port 2 and the nesp32s joined over the network. In bank 8 of
; the netplay ROM, which the game never has in; net/net.inc includes it,
; and net/ticks.inc has the hooks in the game, in bank 0, which call it by
; FAR_CALL. It is Rescue Rangers' (apps/rescuerangers/net/net.asm), with
; R.C. Pro-Am II's ticks.
;
; Both consoles run the whole game. What crosses the link is the buttons:
; one byte for each tick. A console takes a tick only when it holds both
; players' buttons for it, so the two games see the same buttons at the
; same tick and stay the same. Its own buttons are used net_delay ticks
; after they were read, which is the time they have to reach the other
; console. That delay is each console's own, and its nesp32 advises it,
; from what the other console reports of how this one's buttons arrive.
;
; Unlike Rescue Rangers', where a tick is decided after the NMI's
; exchange, here it is decided as the NMI begins (net_decide), from the
; buttons that earlier exchanges brought: R.C. Pro-Am II's work is in its
; NMI, the race's before its split too, and the exchange can only come
; once the NMI's writes to the PPU are done (net_exchange, at the split in
; the race). So a tick's buttons have to be here one NMI sooner: a frame
; more of delay than the exchange's place alone would cost.
;
; Ticks are counted from -NET_DELAY_MAX on both consoles, and the first
; byte of the stream that the nesp32s pass on is tick 0's. The ticks before
; it have no buttons.

.segment "NETCODE"

; What bank 0 calls, by FAR_CALL with X = 8 and Y the index here: the
; stub's FAR_CALL reads each address from the bank's first bytes.
net_entries:
    .addr net_differ, net_exchange_nmi, menu_frame, net_session_begin, net_drop
    .addr net_exchange_early, net_exchange_send, net_catch
.assert net_entries = $8000, error, "FAR_CALL reads the bank's table at $8000"
.assert NET_DIFFER = 0 && NET_EXCHANGE = 2 && NET_MENU = 4 && NET_BEGIN = 6, error
.assert NET_DROP = 8 && NET_EARLY = 10 && NET_SEND = 12 && NET_CATCH = 14, error

.define NESP_APP "RCP2"
NESP_APP_VERSION = 1

.include "nesp.inc"

.assert PER_FRAME = NESP_PEER_PER_FRAME, error
.assert NET_DELAY_MAX = NESP_PEER_DELAY_MAX, error
.assert NESP_PEER_DUMP_BYTES = $800 && DUMP_PIECE = $40, error, "net_differ's pieces"

.segment "NETCODE"

; Start a session, as player 1 (A = 00) or player 2 (A = 01), with a delay
; of X ticks. Both consoles begin from the state of one switched on for the
; first time, at the initials screen. Does not return: the console starts
; again from its reset, which goes past Rare's screens (the warm boot's
; mark, "SIMON", is put back) and the title (net_title) into the session.
; All 2 KB are cleared first, the stack's page too, which the game's reset
; does not clear and each console left its own in.
net_start_session:
    sei
    ldy #$00
    sty PPUCTRL
    sty PPUMASK
    sta net_boot+1
    stx net_boot+2
    eor net_boot+2
    eor #NET_BOOT_CHECK
    sta net_boot+3
    lda #NET_BOOT_MARK
    sta net_boot
    tya
:
    sta $0000,y
    sta $0100,y
    sta $0200,y
    sta $0300,y
    sta $0400,y
    sta $0500,y
    sta $0600,y
    sta $0700,y
    iny
    bne :-
    ldx #$04
:   lda net_warm,x
    sta WARM_BOOT,x
    dex
    bpl :-
    jmp RESET                   ; the stub's, in this bank as in every one

WARM_BOOT       = $01D4         ; "SIMON": the reset goes past Rare's screens
net_warm:
    .byte "SIMON"

; From net_title, in the game's reset, with the NMI off: the session begins,
; as net_boot orders it, if its check holds. net_mode is 00 if not.
net_session_begin:
    lda net_boot+1
    eor net_boot+2
    eor #NET_BOOT_CHECK
    cmp net_boot+3
    beq :+
    lda #$00
    sta net_boot
    sta net_mode
    rts
:
    lda #$00
    sta net_boot
    sta net_stalled
    sta net_menu
    sta nesp_fast               ; the link's rate, until the session asks for its own
    sta net_rate_tries
    sta net_rate_misses
    lda #OUT0_MARK
    sta JOY1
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
    lda #$00
    sta net_read
    sta net_acked
    sta net_have
    sta net_pads
    sta net_pads+1
    sta net_pad
    sta net_lags
    sta net_stalls
    ldx #RING * 2 - 1
:   sta net_local,x
    dex
    bpl :-
    sta net_late
    sta net_tune
    sta net_silent
    sta net_wide                ; one tick a reply, until WIDE is answered (net_rate)
    sta net_unheard
    sta net_end
    sta net_skips
    lda #$ff
    sta net_margin
    lda #NET_JOIN_TICKS
    sta net_join                ; player 2 joins as the initials screen comes up
    lda #$01
    sta net_rate_ask            ; the session's own rate, asked for in its first exchange
    sta net_mode                ; last, when the rest is in place
    rts

; The session is over: the other console is gone, or the games differ.
; Start again as a console that was reset, with no session.
net_drop:
    sei
    cld
    lda #$00
    sta PPUCTRL
    sta PPUMASK
    sta net_mode
    sta net_menu
    sta net_session
    sta net_boot
    jmp RESET

; The games differ. Before the session is given up, this console's RAM
; goes to its nesp32 (PEER's DUMP), as it stands at the start of the tick
; whose digests differed, where the other console stops too. The nesp32
; writes it to its log and keeps the last over power-off, in its flash
; (nesp32's docs/PROTOCOL.md, "A kept dump"), and the two consoles' dumps
; say which bytes differ. The link's own zero page and the stack below
; this are the dump's doing. A nesp32 that does not answer, or has no
; DUMP, is given no more. The first piece is tried for longer: a dump's
; requests are at the link's rate, and a nesp32 at the session's hears
; them only once it has gone back to the link's.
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

; --- an NMI --------------------------------------------------------------------


; Once in each NMI of a session, after its writes to the PPU
; (net_exchange_once): this console's controller read for the tick
; net_delay ahead of the next, and the exchange. The digest is taken here,
; at the same place in the same tick on both consoles, in the tick
; CHECK_AT. In the race the read and the request may have been made
; already, in the sprite-0 wait (net_exchange_early): then the request is
; only sent.
net_exchange_nmi:
    bit net_made
    bmi @made
    bit net_ticking
    bpl @ticks
    lda net_tick
    cmp #CHECK_AT + 1           ; the tick just taken was CHECK_AT
    bne @ticks
    bit net_irq_on              ; in the race, the split's IRQs may come meanwhile:
    bpl :+                      ; some 10,000 cycles, which may run past its lines
    cli
:   jsr net_digest
    sei
    sta net_check
@ticks:
    jsr net_exchange_reads

; The line at the session's own rate is asked for in place of an exchange,
; once the read is made.
    lda net_rate_ask
    beq @exchange
    dec net_rate_ask
    bne @exchange
    jmp net_rate

@exchange:
    jmp net_exchange

@made:
    lda #$00
    sta net_made
    jsr nesp_short_send
    bcc :+
    bit net_end
    bmi :+                      ; once only at the race's work's end
    jsr nesp_short_send         ; once more, as net_ask
:   jmp net_exchange_heard

; In the race's wait for sprite 0 (net_s0_wait, net/ticks.inc), before the
; split, where the NMI has some 600 cycles with nothing to do: the read and
; the request made, net_made set, and only the sending left for after the
; split. Not in the tick that takes the digest, which is to be taken in the
; same place on both consoles, nor in the NMI that asks for the line's rate,
; a request at the link's rate that nothing may break into: those go as
; before, after the split. Called with the I flag set, and left so; it is
; clear meanwhile, so that the split's IRQ makes the split if this runs
; past it.
net_exchange_early:
    bit net_ticking
    bpl :+
    lda net_tick
    cmp #CHECK_AT + 1
    beq @none                   ; the digest's
:   lda net_rate_ask
    cmp #$01
    beq @none                   ; the rate's
    cli
    jsr net_exchange_reads
    lda net_rate_ask
    beq :+
    dec net_rate_ask            ; 2 or more: not 0 after
:   jsr net_exchange_make
    jsr nesp_short_make
    sei
    lda #$80
    sta net_made
@none:
    rts

; A late race NMI's end (net_race_end): the request made in the sprite-0
; wait is sent, so that this console's buttons go on time, but its reply
; is not waited for, some 830 cycles. It is not heard, so the nesp32 is
; not taken to hold what it was sent: the next request sends the same
; again, which the nesp32 passes over, and the other's buttons it would
; have brought come in the replies after, two at a time (WIDE).
; The race's read, after a late NMI's exchange was not heard (net_decide,
; NET_CATCH): an exchange before the decision. Made at once, with the I flag
; set, it came before the split, some 20 lines late: the status bar's screen
; down over the playfield's top for a frame, 88 frames in 1,413 of race 1 in
; the simulation, and the status bar seen flashing on a real NES
; (2026-12-02). So the split's IRQ, set for the line below sprite 0, is let
; in first, and waited for (at most some 30 lines, in case it does not
; come): its handler sets NET_IRQ_MARK's after.
net_catch:
    cli
    ldx #$00
:   lda net_irq_at
    cmp #NET_IRQ_MARK
    beq :+
    dex
    bne :-
:   sei
    jmp net_exchange

net_exchange_send:
    ldx #$00
@send:
    lda nesp_tx,x
.ifdef NESP_SHORT_PERIOD
    bit nesp_fast
    bpl @link
    jsr nesp_fast_tx_byte       ; at the session's rate; preserves X
    jmp @sent
@link:
.endif
    jsr nesp_tx_byte            ; preserves X
@sent:
    inx
    cpx nesp_tx_len
    bne @send
    rts

; This console's buttons for the tick net_delay ahead of the next, read
; now; and if the reading has fallen behind (an NMI that took a tick and
; made no read), the ticks between with the buttons as they were last
; read, one an NMI, until it has caught up. (Rescue Rangers' reads and
; takes a tick in one place; here a tick is taken where the NMI's writes to
; the PPU let it, and the read is made here.)
net_exchange_reads:
    lda net_read
    sec
    sbc net_acked
    cmp #RING-1
    bcs @done                   ; no room until the nesp32 has taken some
    lda net_tick
    clc
    adc net_delay
    sec
    sbc net_read
    bmi @done                   ; read already
    beq @now
    lda net_pad                 ; behind
    jmp net_store

@now:
    lda net_want
    cmp net_delay
    beq @read
    bcs @longer
    dec net_delay               ; a tick shorter: this read goes by
    bne @done

@longer:
    inc net_delay               ; a tick longer: the tick between has the buttons
    lda net_pad                 ; as they were last read
    jsr net_store

@read:
    jsr net_read_pad
    jmp net_store

@done:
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

; A digest of the game into A: of the zero page and of pages 4, 5 and 6,
; where the cars, the race and its places are. Left out are what the
; sound engine keeps, which runs in every NMI, a stall's too ($81, $83-$88;
; and page 3); the scratch the game's routines leave, which is written
; before it is read again ($83-$8F, $98-$A9, $D6-$FA: PLAN.md, "Memory"),
; FAR_CALL's included ($A8, $A9); and the link's own zero page ($89, $9A,
; $9B, $AC, $FE, $FF), and net_nt ($AD). Each byte goes in with A rotated, its
; bits round and not through the carry, and EORed: a step that loses
; nothing, so that one byte that differs always makes the digest differ.
net_digest:
    lda #$00
    ldy #$00
@range:
    ldx net_digest_ranges+1,y
    stx net_temp                ; where it ends
    ldx net_digest_ranges,y
@zero:
    cmp #$80                    ; bit 7 into carry: a rotate of A alone
    rol a
    eor $00,x
    inx
    cpx net_temp
    bne @zero
    iny
    iny
    cpy #net_digest_ranges_end - net_digest_ranges
    bne @range
    ldx #$00
@pages:
    cmp #$80
    rol a
    eor $0400,x
    cmp #$80
    rol a
    eor $0500,x
    cmp #$80
    rol a
    eor $0600,x
    inx
    bne @pages
    rts

; The zero page in the digest: from each first byte to before each second.
net_digest_ranges:
    .byte $00, $81, $82, $83, $90, $98, $AA, nesp_tries
    .byte net_nt + 1, $D6, $FB, nesp_ptr
net_digest_ranges_end:
.assert nesp_rx_data = $89 && nesp_tx_data = $9A && nesp_rx_end = $9B, error
.assert nesp_tries = $AC && net_nt = $AD && nesp_ptr = $FE, error, "the digest's ranges"

; This console's controller into A, read twice; if the two differ, it is
; as it was the last time both were alike. The game plays no samples, so
; nothing should spoil a read, but the check costs little.
; Once: the read is made twice and kept if alike where a game plays DPCM
; samples, whose fetches can spoil a read on a real NES (Dr. Mario's phantom
; Right). This game never starts the DMC: its only write to $4015 is the
; sound's reset, $0F, pulse, triangle and noise (bank 0 $C557), and the
; sound engine writes $4000-$400F, by channel. The second read was some 180
; cycles of every race NMI (PLAN.md, "The frame time").
net_read_pad:
    jsr net_read_port
    lda net_temp
    sta net_pad
    rts

; Controller 1 into net_temp, A in bit 7, as the game's read has it. OUT0
; is low for the reads and no longer: the nesp32 takes it for a byte of
; noise.
net_read_port:
    ldx #$00
    stx JOY1
    ldy #$08
@bit:
    lda JOY1
    and #$03
    cmp #$01
    rol net_temp
    dey
    bne @bit
    ldx #OUT0_MARK
    stx JOY1
    rts

; A session's exchange: PEER's TICKS, as a short frame (nesp32's
; docs/PROTOCOL.md). Out: up to PER_FRAME ticks of this console's buttons,
; from the first the nesp32 has not said it holds, and the tick of the
; other console's that is wanted next, the two named by their low four
; bits in one byte. In: one tick of the other's, if it is there. With
; net_tune set the request's count is NESP_PEER_TUNE: one tick of buttons
; and then this console's report, and the reply has the delay advised.
; In three: net_exchange_make (the request's data, its count in A and its
; reply's bytes in Y, for nesp_short), the asking, and net_exchange_heard
; (the reply, from nesp_short's carry and A); the race makes its request
; before the split and asks after it (net_exchange_early).
net_exchange:
    jsr net_exchange_make
    jsr net_ask
    jmp net_exchange_heard

net_exchange_make:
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
    stx net_sent
    stx net_told                ; and the report
    lda #NESP_PEER_TUNE
    ldy #$02
    rts

@plain:
    jsr net_unsent
    cmp #PER_FRAME+1
    bcc :+
    lda #PER_FRAME
:
    sta net_sent                ; how many ticks of buttons go
    ldy #$00
    sty net_told
    iny
    bit net_wide
    bpl :+
    iny                         ; room for two of the other's (WIDE)
:   rts

net_exchange_heard:
    bcs @missed
    cmp #NESP_SHORT_NONE
    beq @drop                   ; the other console is gone, or the nesp32 was switched off and on
    pha                         ; whether one of the other's buttons came
    lda net_told
    beq @acks
    lda #$00                    ; a new report begins
    sta net_late
    lda #$ff
    sta net_margin
    lda nesp_rx+4               ; the advice
    beq @acks
    cmp #NET_DELAY_MAX+1
    bcs @acks
.if NET_DELAY_MIN > 1
    cmp #NET_DELAY_MIN
    bcs :+
    lda #NET_DELAY_MIN
:
.endif
    sta net_want

@acks:
    lda #$00
    sta net_rate_misses
    sta net_unheard             ; heard: nothing to catch up (net_decide)
    lda net_acked               ; the nesp32 holds what it was sent
    clc
    adc net_sent
    sta net_acked
    pla
    beq @exit
    sta net_temp                ; how many of the other's came: 1, or 2 (WIDE)
    lda nesp_rx+3
    jsr net_heard_one
    bcs @exit
    lda net_temp
    cmp #$02
    bne @exit
    lda nesp_rx+4
    jsr net_heard_one

@exit:
    rts

@missed:
    jmp net_rate_missed

@drop:
    jmp net_drop

; A tick of the other's buttons (A), the next it lacks, kept if there is
; room: carry set if not, and it is asked for again.
net_heard_one:
    pha
    lda net_have
    sec
    sbc net_tick
    cmp #RING
    bcs @full
    lda net_have
    and #RING-1
    tax
    pla
    sta net_remote,x
    inc net_have
    clc
    rts
@full:
    pla
    sec
    rts

; A short request of count A, whose reply is to have Y bytes of data, and
; the same once more if no reply to it is heard. Carry and A as nesp_short
; leaves them.
net_ask:
    pha
    jsr nesp_short
    bcc @heard
    bit net_end
    bmi @once                   ; once only at the race's work's end
    pla
    ldy nesp_count              ; as it was asked
    jmp nesp_short

@once:
    pla
    sec
    rts

@heard:
    tax
    pla
    txa
    clc
    rts

; Ask the nesp32 for the session's line at its own rate, NESP_SHORT_PERIOD
; cycles a bit (PEER's RATE), at the link's rate. With its answer that it
; is at that rate, this console's exchanges are at it too (nesp_fast).
; With any other answer, or none, the line stays the link's.
net_rate:
    lda #$00
    sta net_rate_ask
    sta net_rate_misses
    inc net_rate_tries
    ; And WIDE: a reply with room for two ticks of the other's, so that the
    ; race may leave out a late NMI's exchange (net_race_end) and catch up.
    ; A nesp32 without it says NO_OP, and the replies stay one tick's.
    lda #NESP_SVC_PEER
    ldx #NESP_PEER_WIDE
    ldy #$00
    jsr nesp_call
    bcs @rate
    cmp #NESP_ST_OK
    bne @rate
    lda nesp_reply_len
    cmp #$01
    bne @rate
    lda nesp_reply
    beq @rate
    lda #$80
    sta net_wide
@rate:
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
; this console goes back to the link's rate, and asks again once the nesp32
; will have too, a few times a session at the most.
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
    lda #NET_RATE_WAIT
    sta net_rate_ask

@exit:
    rts

; A = how many ticks of this console's buttons the nesp32 does not hold.
net_unsent:
    lda net_read
    sec
    sbc net_acked
    rts
