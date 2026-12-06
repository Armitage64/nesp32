; Netplay: the game's ticks, and the session's hooks in the game. cart.inc
; includes it; its code is in bank 0's free space before the stub
; (FREE_0_7D27), where the NMI and the main code that it hooks are, and
; the session's own is in bank 8 (net/session.inc).
;
; Not all of R.C. Pro-Am II goes by its frames. The race is all in the
; NMI, a frame of it in each, but elsewhere the game's work is in the main
; code, a frame at a time, and some of it takes as long as the board
; takes: a screen's loading keeps the main code busy for many frames, and
; some screens are shown for a delay that is a busy loop. Meanwhile the
; NMI still reads the controllers and counts FRAME_COUNT, which the random
; numbers add in. On two consoles in a session (or on a board with slower
; bank switches) those take other numbers of frames, and the games part.
;
; So in a session (net_session) each NMI is one of four, decided as it
; begins (net_nmi). (The race's NMI comes in its mode before the race is
; under way, while the main code draws the track, and those are lags as
; any other: the original runs the race's work in them, as many times as
; the drawing takes frames.)
;
;   the menu's  while the menu has the console: none of the game's NMI runs
;   a lag       the main code is at work (a load), not waiting for the NMI.
;               The game's NMI runs, but does not read the controllers, which
;               stay as they were with nothing newly pressed, nor count
;               FRAME_COUNT. Nothing else it does in a load changes the game;
;               the shop's NMI, which runs the shop, does its work in a
;               tick only (net_shop_work)
;   a tick      the main code waits for the NMI (in one of NET_WAITS: in the
;               race, RACE_WAIT), and both players' buttons for the tick
;               are here: the game's NMI runs, with them as its controllers
;   a stall     it waits, but the buttons are not here. In the race the NMI
;               draws (the status bar's split included) and plays the music,
;               and leaves out the race's work (net_ee1d, net_race); on the
;               other screens it plays the music alone
;
; The exchange with the nesp32 is made in each NMI of a session once its
; writes to the PPU are done: in the race after the split (net_race), on
; the other screens where the game reads the controllers (net_read_pads),
; and at once in a stall, which writes nothing. It brings the buttons for
; the ticks ahead; a tick is taken with the buttons that earlier NMIs'
; exchanges brought.
;
; With no session every NMI is a tick, as on the original's board: Rare's
; screens before the title, which a busy loop times and Start cuts short,
; come before any session. The game's delays count ticks (net_tick_delay,
; net_tick_delay_press), about as many as their frames on AxROM.

; In the PRG RAM, which the reset sets.
net_ticking     = $6000         ; bit 7: the NMI under way is a tick
net_ticks       = $6001         ; ticks, counted for the delays
net_count       = $6002         ; 2 bytes: a delay's ticks to go
net_where       = $6004         ; 3 bytes: the bank and address the NMI came at
net_session     = $6007         ; bit 7: in a session
net_irq_at      = $6008         ; the line the MMC5's IRQ is set for
net_irq_on      = $6009         ; bit 7: the split's IRQ is on (a session's race);
                                ; NET_IRQ_OVER: off, the race over, until the next
NET_IRQ_OVER    = $40
net_nt          = $AD           ; the screen a bank switch picks (net/cart.inc): NT_A or NT_B.
                                ; Zero page (one the game was never seen to read), for the
                                ; NMI's stub, which has a byte for it
net_display     = $600B         ; bit 7: the race's tiles are to be sent in this NMI
net_waiting     = $600C         ; bit 7: the main code waits for this NMI (net_scan)
NET_PAGE_MAP    = $6E00         ; 256: for each page, its first wait's place in net_waits, plus 1

; No car's picture known to be in its tiles (net/fast.inc, net_car_tiles),
; and the NMI's upload not skipped. A only.
.macro NET_CAR_FORGET
    lda #$FF
    sta net_car_in
    sta net_car_in + 1
    sta net_car_in + 2
    sta net_car_in + 3
    lda #$00
    sta net_car_skip
.endmacro
                                ; (after the code the reset copies to $7000: IRQRAM)
net_ready       = $600E         ; bit 7: the next tick's buttons are here (net_ready_now)
net_take        = $600F         ; bit 7: this NMI's tick is to be taken at the controllers' read
net_fast        = $6010         ; bit 7: the next NMI may take its tick at once (net_ready_now)
net_fc          = $6011         ; FRAME_COUNT as net_nmi began, for a lag to put back
net_made        = $6012         ; bit 7: the exchange's request is made, to be sent (net_exchange_early)
net_sent        = $6013         ; ticks of this console's buttons in the request
net_told        = $6014         ; not 0: the request has this console's report
net_past        = $6015         ; bit 7: the race's NMI is past NET_IRQ_MARK (net_irq)
net_wide        = $6016         ; bit 7: the nesp32's short replies have two ticks' room (WIDE)
net_skips       = $6017         ; the race's exchanges left out, late (net_race_end)
net_unheard     = $6018         ; bit 7: the last race NMI's reply was not heard
net_end         = $6019         ; bit 7: the exchange at the race's work's end: one try
net_shop_kept   = $601A         ; bit 7: the shop drew before it knew (net_shop_draw):
net_shop_c8     = $601B         ; its player's $C8 and the rows, $0127, as they were,
net_shop_rows   = $601C         ; for a lag to put back
NET_IRQ_RAM     = $7000         ; where net_irq runs: the reset copies it there

; --- the status bar's split, by the MMC5's scanline IRQ -------------------------

; In the race the status bar is the console's second nametable, down to
; the line below sprite 0, where the race's NMI waits for sprite 0 to hit
; and switches to the first for the playfield (NT_B at $83D2, NT_A at
; $840C). A frame whose vblank comes while the NMI before it is still at
; work has no NMI of its own (the race turns the NMI off while it runs),
; and nothing switched back to the status bar's nametable at its top: its
; status bar showed the playfield's. In a session, whose exchange makes
; more of the race's NMIs run that long, every other frame did.
;
; So in a session's race the MMC5's scanline IRQ does it too, whether the
; NMI runs or not: at line NET_IRQ_TOP, the picture's foot, the status
; bar's nametable for the next frame's top; at the line below sprite 0,
; the playfield's. In a frame whose NMI runs, the IRQ is let in from the
; sprite-0 wait on (net_s0_wait) and makes the split at its line, and the
; NMI's own split after it (net_split) changes nothing; the NMI holds the
; I flag where the serial routines count cycles (its exchanges). The main code runs with the I flag clear in a
; session's race, and only there (net_race_wait, net_race_over). Every bank switch picks the first screen, as
; AxROM's write does (the race's work makes many), so between the IRQ at
; the picture's foot and the split the stub's switches pick the status
; bar's (net_nt). An IRQ that is not the MMC5's (the game turns the
; DMC's on, though it plays no samples) is only acknowledged.
NET_IRQ_TOP     = 239
; The line past which the race's NMI, once its work is done, leaves its
; exchange out (net_race_end): the exchange and the music after it would
; run past the vblank, and the frame after would have no NMI. Some 1,850
; cycles of exchange and 1,400 of music, 29 lines, before line 241.
.ifndef NET_IRQ_MARK
NET_IRQ_MARK    = 208
.endif
NET_SPLIT_BELOW = 2             ; lines below sprite 0's Y: where the race's NMI splits
NET_SPLIT_WAIT  = 8             ; 7 cycles each, before the split's write
SPRITE0_Y       = $0200

.pushseg
.segment "NETIRQ"
net_irq:
    pha
    bit MMC5_IRQ_STAT           ; acknowledged, and whether it was the MMC5's
    bpl @other
    lda net_irq_at
    cmp #NET_IRQ_TOP
    beq @top
    cmp #NET_IRQ_MARK
    beq @mark
    ; The MMC5's IRQ for a line comes as the line before it begins (in
    ; Mesen); the race's own split is in the gap between the two. So the
    ; playfield's screen goes in some 95 cycles after the IRQ, dots 256 to
    ; 320 of the line before, after its picture and before the next line's
    ; first tiles are fetched: this waits 55 of them. (Half a line early,
    ; the status bar's foot showed the playfield's.)
    lda #NET_SPLIT_WAIT
:   sec
    sbc #$01
    bne :-
    lda #NT_A                   ; the playfield's, from the split down
    sta MMC5_NT
    sta net_nt
    lda #NET_IRQ_MARK
    bne @set
@mark:
    lda #$80                    ; late for the exchange (net_race_end)
    sta net_past
    bit PPUSTATUS               ; held into the vblank by an exchange's I flag:
    bmi @top                    ; the status bar's screen now, the line passed
    lda #NET_IRQ_TOP
    bne @set
@top:
    lda #NT_B                   ; the status bar's, for the next frame's top,
    sta MMC5_NT                 ; which the race's bank switches keep
    sta net_nt
    lda SPRITE0_Y
    clc
    adc #NET_SPLIT_BELOW
@set:
    sta net_irq_at
    sta MMC5_IRQ_LINE
    pla
    rti
@other:
    lda APU_STATUS
    pla
    rti
.popseg

; Where the main code waits for the NMI: bank, first and last instruction
; of each loop. Found by where the main code was at each NMI over the
; trace's games (a race's start and end, the screens after it); the race's
; NMIs are ticks whatever the main code is doing.
.macro NET_WAIT bank, first, last
    .assert >(first) = >(last), error, "a wait across two pages: net_scan compares the low byte"
    .byte bank
    .word first, last
.endmacro


; In the PRG RAM, with net_irq: bank 0's free space is full. The delays are
; called from bank 0, whose net_wait_tick they call.
.pushseg
.segment "NETIRQ"
; Each wait within a page (net_scan compares the low byte only), and the
; waits of one page next to each other: net_scan looks only at those
; of the page the main code was in, by NET_PAGE_MAP, which the reset builds
; from this (net/net.inc). The page in which none is, the main code at work,
; is a lag at one look: on a screen whose main code is at work in most of
; its NMIs (the upgrades'), looking through all of them came before its
; writes to the PPU, and made them late.
net_waits:
    NET_WAIT 0, RACE_WAIT, RACE_WAIT + 5    ; the race's
    NET_WAIT 0, $89EC, $89EF    ; L0_89E7's, for $075A
    NET_WAIT 0, $89B5, $89BD    ; the title's, for its timer or Start
    NET_WAIT 0, $89CA, $89D2
    NET_WAIT 2, $E68E, $E693    ; after a race, for $05EB
    NET_WAIT 4, $841A, $841F    ; mode 5's, for Start (RACE_OVER)
    NET_WAIT 0, $88DD, $88E5    ; mode 7's, for its timer or Start
    NET_WAIT 0, net_wait_tick_loop, net_wait_tick_loop + 3
    NET_WAIT 4, net_delay_4_wait, net_delay_4_wait + 3
NET_WAITS_SIZE = * - net_waits

; $8EC1's delay: X units, each some 41,000 cycles of the main code's,
; which with the NMI of the screens it is used on came to 1.5 frames.
; Here 3 ticks for every 2. A and X are 0 after, as the original.
net_tick_delay:
    jsr net_units
@tick:
    jsr net_wait_tick
    jsr net_count_down
    bne @tick
    lda #$00
    tax
    rts

; $8E9E's: the same, but it ends at a button newly pressed on any of the
; four controllers, looked at every tick, unless RACE_OVER. Then A is
; what was pressed (not 0).
net_tick_delay_press:
    jsr net_units
@tick:
    lda RACE_OVER
    bne @wait
    lda PADS_PRESSED
    ora PADS_PRESSED + 1
    ora PADS_PRESSED + 2
    ora PADS_PRESSED + 3
    bne @done
@wait:
    jsr net_wait_tick
    jsr net_count_down
    bne @tick
    lda #$00
    tax
@done:
    rts

; net_count = X + X / 2, at least 1.
net_units:
    txa
    lsr a
    sta net_count
    lda #$00
    sta net_count + 1
    txa
    clc
    adc net_count
    sta net_count
    bcc @carry
    inc net_count + 1
@carry:
    ora net_count + 1
    bne @done
    inc net_count
@done:
    rts

; net_count down by 1: Z set at 0.
net_count_down:
    lda net_count
    bne @low
    dec net_count + 1
@low:
    dec net_count
    lda net_count
    ora net_count + 1
    rts

; Whether the next tick can be taken: both players' buttons for it here.
; net_ready, worked out after each exchange (net_exchange_once), when they
; may have come, for the next NMI's start on the screens but the race to
; look at (net_decide_start): those NMIs' writes to the PPU come after it,
; and have little time to spare.
;
; net_fast as well: the buttons here, and on the tick that carries the
; digests, the two alike. Then the screens' NMIs (but the race's) take the
; tick at once, without looking first where the main code is
; (net_nmi_fast). Digests that differ go the slow way, net_nmi_look, which
; dumps the RAM as the tick begins. (The digests' tick went the slow way
; whatever they were, once in 256 ticks: the continue screen's text, late
; for it, flashed as wrong tiles.)
net_ready_now:
    lda #$00
    sta net_ready
    sta net_fast
    lda net_read
    sec
    sbc net_tick
    beq :+                      ; this console's own for the tick are not read
    bmi :+
    lda net_have
    cmp net_tick
    beq :+                      ; the other's are not here
    lda #$80
    sta net_ready
    lda net_tick
    cmp #CHECK_TICK
    bne @fast
    and #RING-1
    tax
    lda net_local,x
    cmp net_remote,x
    bne :+
@fast:
    lda #$80
    sta net_fast
:   rts

; The race's wait for sprite 0 ($83F5), in place of its loop: in a session
; the exchange's request is made first (net_exchange_early, in bank 8),
; where the NMI would only wait. Some 600 cycles of the frame, of the
; 3,300 the exchange took after the split (PLAN.md, "The frame time"). If
; it runs past the line, the split's IRQ makes the split (net_irq), as in
; a frame with no NMI. The call and its return put 6 cycles between the hit
; and the split, which $8405's wait takes back.
;
; In a session the IRQ is let in from the request's end on (cli), through
; the wait and $8405's, to the split: the IRQ for the line 2 below sprite 0
; comes first and makes the split, where the NMI's own (net_split) would
; make it too, and the NMI's after it changes nothing. Before, with the I
; flag set again at the request's end, a request that ended between the hit
; and the IRQ's line had the IRQ held, then cleared by net_split, which
; came late, timed from the request's end: some lines of the status bar's
; screen in 45 frames of 3,935 (Mesen against a real NES, 2026-12-05). The
; rest of the race's NMI is as it was with the I flag clear: net_race lets
; IRQs in for the work, and a stall's exchange (send and reply) is over long
; before the next IRQ's line (NET_IRQ_MARK). The request is reached by
; net_far_early, not FAR_CALL, whose return writes net_nt to the MMC5's
; screen: an IRQ between its read and its write would put the status bar's
; screen back, so FAR_CALL had to hold the I flag, and the IRQ came up to
; 230 dots late in 51 frames of 5,458, most of them paused (2026-12-05).
net_s0_wait:
    bit net_session
    bpl @wait
    bit net_ticking
    bpl :+
    ldx net_tick                ; the tick just taken's part of the digest
    dex                         ; (net/digest.inc; the split's IRQ let in
    txa                         ; meanwhile)
    jsr net_digest_for
:   jsr net_far_early           ; net/fast.inc: IRQs let in from here on
@wait:
    bit PPUSTATUS
    bvc @wait
    rts

; FAR_CALL, from the stub at $FFA7 (net/cart.inc): bank X, its routine Y
; in its table at $8000, and back to bank 0, as the original's. Here the
; code is the same whatever the banks, so each switch is in line, $5117
; then $5115 (an NMI between the two puts the bank at $C000 in both:
; net/cart.inc), and the screen net_nt, as AxROM's write picks the first.
; A and X are net_nt after (0 but in the race's status bar), the carry the
; routine's.
net_far_call:
    lda NET_BANKS,x
    sta MMC5_PRGC
    and #<~$02
    sta MMC5_PRG8
    lda net_nt
    sta MMC5_NT
    lda $8000,y
    sta FAR_TARGET
    lda $8001,y
    sta FAR_TARGET + 1
    jsr net_far_jump
    lda #$82                    ; bank 0's, NET_BANKS' first
    sta MMC5_PRGC
    lda #$80
    sta MMC5_PRG8
    lda net_nt
    sta MMC5_NT
    tax
    rts

net_far_jump:
    jmp (FAR_TARGET)

; Whether the NMI net_nmi took for a tick at once (net_ticking $C0) is one:
; from net_tail or the controllers' read, whichever comes first, both after
; the screen's writes to the PPU. The main code waits for it (net_scan, from
; the stack as net_nmi found it): a tick, net_ticking $80. Or it is at work:
; a lag, which takes nothing and counts nothing, and FRAME_COUNT goes back
; to what it was (the screen's NMI counted it first thing). Each screen's
; handler that ran meanwhile ran as in a lag of the original, which counted
; it too: a lag changes nothing of the game, so the handler does nothing
; there that the tick after would not do again.
;
; net_ticking $40: a lag net_nmi_look knew of already, whose FRAME_COUNT
; goes back the same way. (The screens count it as the original does, at
; their NMI's start: net_nmi does not know yet whether there is a tick.)
;
; net_resolve_x: with X as tsx would have it in net_resolve called from
; the handler itself (net_shop_work, deeper by a FAR_CALL).
net_resolve:
    tsx                         ; from net_tail or READ_PADS, each called from the
net_resolve_x:                  ; handler itself: the stack as net_scan's has it
    bit net_ticking
    bvc @sure
    bpl @lag
    jsr net_scan_x
    lda #$80
    bit net_waiting
    bmi @tick
@lag:
    lda net_fc
    sta FRAME_COUNT
    lda #$00
    sta net_take
@tick:
    sta net_ticking
@sure:
    rts

; The end of the race's NMI in a tick, its work done (net_tail): its
; exchange, which came before the work, after the split, and made the
; frames that ran long run past the next vblank. Here it is left out when
; the NMI is past NET_IRQ_MARK (net_past), as the frames whose work ran
; long are: the ticks it would have brought come two at a time in the
; exchanges after (WIDE, net_wide). Only once the request is made
; (net_made, in the sprite-0 wait): the tick that takes the digest, and
; the NMI that asks for the line's rate, go as before. In a stall the
; exchange is made at the split (net_race). The serial routines count
; cycles: the late NMI's send is made with the I flag set, and clear again
; after, as the work had it, so that an IRQ held meanwhile comes.
;
; The exchange at the work's end is made with the I flag clear: a reply late
; on the nesp32 (up to NESP_TIMEOUT, 4.15 ms) held the split's IRQs past
; line 239 with it set, and the next frame's top was the playfield's screen
; (seen on a real NES, 2026-12-02; in the simulation, 3 ms one reply in
; ten, 5 frames in 600). Begun before NET_IRQ_MARK, it ends before line 239
; unless the reply is that late, and then NET_IRQ_TOP's IRQ, which comes in
; the middle of it, spoils the reply, which is not heard; the next NMI
; catches up (net_decide).
net_race_end:
    lda NMI_MODE_NUMBER
    bne @done
    bit net_ticking
    bpl @done
    bit net_made
    bpl @now
    bit net_wide
    bpl @now
    bit net_past
    bpl @now
    lda #$00                    ; late: sent, but not heard; made again in
    sta net_made                ; the next NMI
    inc net_skips
    lda #$80
    sta net_unheard
    lda net_delay               ; at a delay of 3 or more the other console has a
    cmp #$03                    ; tick to spare, and the request waits for the next
    bcs @done                   ; NMI; at 2 it is sent now, or the other would stall
    sei
    ldx #NET_CODE_BANK
    ldy #NET_SEND
    jsr FAR_CALL
    cli
    rts
@now:
    lda #$80                    ; one try, and not heard until it is: a reply
    sta net_end                 ; waited for twice could run into the next frame
    sta net_unheard
    sei
    bit net_past                ; and the IRQ for the picture's foot set now, not
    bmi :+                      ; by NET_IRQ_MARK's, which only sets it
    lda #NET_IRQ_TOP
    sta net_irq_at
    sta MMC5_IRQ_LINE
    bit MMC5_IRQ_STAT
:   cli                         ; and taken during the exchange: see below
    jsr net_exchange_once
    lda #$00
    sta net_end
    cli                         ; the digest's sets it (net_exchange_nmi)
@done:
    rts

; In a session, whether the main code waits for this NMI (net_waiting $80)
; or is at work, a lag (00): from net_nmi, and in the race from
; net_read_pads. From both the stack has this call's return, another
; (net_nmi's or READ_PADS's), NMI_MODE's, then the stub's pushes (the bank,
; Y, X, A) and the interrupt's (P, then the address the main code goes on
; at). In the PRG RAM: bank 0's free space is full. net_scan_x: with X as tsx would have it there (net_resolve).
net_scan:
    tsx
net_scan_x:
    ldy $010D,x                 ; the page the main code was in
    lda NET_PAGE_MAP,y          ; its first wait's place in net_waits, plus 1, or none
    beq @lag
    tay
@entry:
    lda $0107,x                 ; the bank
    cmp net_waits - 1,y
    bne @next
    lda $010C,x                 ; first <= address <= last, in the page
    cmp net_waits + 1 - 1,y
    bcc @next
    cmp net_waits + 3 - 1,y
    bcc @waiting
    beq @waiting
@next:
    tya
    clc
    adc #5
    tay
    cpy #NET_WAITS_SIZE + 1
    bcs @lag
    lda $010D,x                 ; the next wait, if in the same page
    cmp net_waits + 2 - 1,y
    beq @entry

@lag:
    inc net_lags
    lda #$00
    sta net_waiting
    rts

@waiting:
    lda #$80
    sta net_waiting
    rts

; In the race, at the controllers' read, once its writes to the PPU are
; done: a tick, taken, or a stall. In a tick both players' buttons go to
; net_pads for the game's read (net_read_pads), and net_ticking is $80; in
; a stall it is 00.
net_decide:
    jsr net_ready_now
    bit net_ready
    bmi net_decide_ready
    ; Not here, after a late NMI whose reply was not waited for (net_race_end):
    ; an exchange now, before the decision, as the race's came before its
    ; work, and the NMI's own at its end as ever.
    bit net_unheard
    bpl net_decide_stall
net_decide_catch:               ; (probes/measure.lua counts the catch-ups here)
    lda #$00
    sta net_unheard
    ldx #NET_CODE_BANK
    ldy #NET_CATCH
    jsr FAR_CALL
    jsr net_ready_now
    bit net_ready
    bpl net_decide_stall
net_decide_ready:
    lda net_tick
    cmp #CHECK_TICK
    bne net_take_tick
    and #RING-1
    tax
    lda net_local,x
    cmp net_remote,x
    beq net_take_tick
net_decide_differ:
    ldx #NET_CODE_BANK
    ldy #NET_DIFFER
    jmp FAR_CALL                ; and on in bank 8: it does not come back

; The tick is taken: its buttons, or on the tick that carries the digests
; those of the tick before, for both players.
net_take_tick:
    lda #$00
    sta net_take
    lda net_have
    sec
    sbc net_tick                ; how many ticks of the other's are here
    cmp net_margin
    bcs :+
    sta net_margin
:   lda net_tick
    and #RING-1
    tax
    lda net_tick
    cmp #CHECK_TICK
    bne net_tick_taken
    dex
    txa
    and #RING-1
    tax
net_tick_taken:
    ldy net_role
    lda net_local,x
    sta net_pads,y
    tya
    eor #$01
    tay
    lda net_remote,x
    sta net_pads,y
    inc net_tick
net_ticked:
    lda #$00
    sta net_silent
    sta net_stalled
    lda #$80
    sta net_ticking
    rts

net_decide_stall:
    lda net_have
    cmp net_tick
    bne :+
    inc net_late                ; the other's were not here
:   inc net_stalls
    lda #NET_STALL
    sta net_stalled
    lda #$00
    sta net_ticking
    inc net_silent
    lda net_silent
    cmp #SILENT_FRAMES
    bcc :+
    ldx #NET_CODE_BANK
    ldy #NET_DROP
    jmp FAR_CALL
:   rts
.popseg

.macro FILL_FREE_0_7D27

; NMI_MODE's first instruction, from the NMI's stub: which this NMI is.
; The stack has this call's return, NMI_MODE's, then the stub's pushes
; (the bank, Y, X, A) and the interrupt's (P, then the address the main
; code goes on at).
; NMI_MODE's look up of a mode's handler ($8018) on the screens but the
; race, which goes to its own first: none of this is the race's. Its NMI
; has to write its tiles and turn the picture on within the vblank, which
; the original does with some 65 cycles to spare, and in a session it
; decides at the controllers' read, after (net_read_pads). The stack has
; this call's return, then NMI_MODE's. Y is NMI_MODE_NUMBER, and is again
; after, with A its handler's address's low byte, as NMI_MODE wants them.
net_nmi:
    bit net_fast                ; in a session, a tick taken at once
    bmi net_nmi_fast
    bit net_session
    bmi net_nmi_look
    bit net_menu
    bmi net_nmi_menu
net_nmi_handler:
    ldy NMI_MODE_NUMBER
    lda NMI_MODES_LO,y          ; NMI_MODE's own
    rts

net_nmi_menu:
    pla                         ; none of the game's NMI
    pla
    ldx #NET_CODE_BANK
    ldy #NET_MENU
    jmp FAR_CALL

; In a session, the next tick's buttons here (net_fast): a tick, taken at
; once, and found out to be one or a lag after the screen's writes to the
; PPU (net_resolve), for which FRAME_COUNT is kept. Looking at the main
; code's place first came before those writes, on screens whose NMI has
; no time to spare (the continue screen's picture shook).
net_nmi_fast:
    lda FRAME_COUNT
    sta net_fc
    lda #$C0                    ; a tick, to be made sure of
    sta net_ticking
    sta net_take
    bne net_nmi_handler

; The buttons not here, or the tick that carries the digests: where the main
; code is first, for a stall or a lag.
net_nmi_look:
    jsr net_scan                ; net_exchanged and net_ticking are 00: net_tail
    bit net_waiting
    bpl net_nmi_lag             ; a lag: the game's NMI, but no tick
    ; A tick if the buttons for it are here (net_ready, worked out after
    ; the last exchange), taken at the controllers' read (net_take_tick),
    ; once the screen's writes to the PPU are done; and on the tick that
    ; carries the digests, whether they are alike, so that the RAM sent if
    ; not is as the tick began. In line: these screens' writes to the PPU
    ; come after, with little time to spare.
net_try_tick:
    bit net_ready
    bpl net_nmi_stall
    lda net_tick
    cmp #CHECK_TICK
    beq net_nmi_check
net_nmi_tick:
    lda #$80
    sta net_ticking
    sta net_take
    bne net_nmi_handler
net_nmi_lag:                    ; FRAME_COUNT, which the screen counts, put back
    lda FRAME_COUNT             ; (net_resolve)
    sta net_fc
    lda #$40
    sta net_ticking
    bne net_nmi_handler
net_nmi_check:
    and #RING-1
    tax
    lda net_local,x
    cmp net_remote,x
    beq net_nmi_tick
    jmp net_decide_differ
net_nmi_stall:
    jsr net_decide_stall
    lda NMI_MODE_NUMBER
    cmp #MENU_MODE              ; the shop's NMI runs as in a lag (net_ticking 00),
    beq net_nmi_handler         ; which sets its screen up and splits it
    pla                         ; else a stall: none of the game's NMI, its music alone
    pla
    jsr net_exchange_once
    jmp NMI_TAIL

; In the race, at the controllers' read (net_read_pads), once net_scan has
; looked: a lag (A = NET_LAGS), a tick (net_ticking $80) or a stall (A =
; NET_STALLS). (The other screens' NMIs decide in net_nmi.)
NET_LAGS        = 0
NET_STALLS      = 1
NET_TICKS       = 2
net_decide_here:
    bit net_waiting
    bmi :+
    lda #$00
    sta net_ticking
    .assert NET_LAGS = 0, error
    rts
:   jsr net_decide              ; taken here
    bit net_ticking
    bmi :+
    lda #NET_STALLS
    rts
:   lda #NET_TICKS
    rts

; This NMI's exchange, once.
net_exchange_once:
    lda net_exchanged
    bne :+
    inc net_exchanged
    ldx #NET_CODE_BANK
    ldy #NET_EXCHANGE
    jsr FAR_CALL
    jmp net_ready_now           ; for the next NMI's start
:   rts

; READ_PADS's first instruction. With no session, the game's read. In a
; session: on the screens but the race, the exchange first (the NMI's
; writes to the PPU are done by now); then in a tick the tick's buttons,
; player 1's and player 2's, as the game's read would have put them, and
; 3's and 4's none; in a lag or the race's stall, nothing: the buttons as
; the last tick left them, held and newly pressed. One console may lag
; where the other does not, so nothing a lag does may change the game; and
; the main code waits for a tick, which reads them afresh, before it looks
; at them again.
net_read_pads:
    bit net_session
    bmi @session
    lda PADS_HELD
    jmp READ_PADS + 3

@session:
    lda NMI_MODE_NUMBER
    beq :+
    jsr net_resolve             ; a tick or a lag, if net_tail has not said
    bit net_take                ; the tick net_nmi decided, taken now
    bpl net_read_none
net_read_take = *               ; (the tests note the game here, tests/netplay.py)
    jsr net_take_tick
net_read_none:
    jsr net_exchange_once
    jmp @decided
:   sta net_exchanged           ; the race: here what net_nmi does for the rest
    ; The screen the bank switches pick until the split, as $83D2 has it:
    ; the status bar's (but in the frames before the race starts), for the
    ; call into bank 8 to decide.
    .assert NT_A = 0, error
    ldx #NT_B
    lda RACE_STARTING
    cmp #$01
    bne :+
    ldx #NT_A
:   stx net_nt
    jsr net_scan                ; the race decides here, its PPU writes done
    jsr net_decide_here
@decided:
    bit net_ticking
    bpl @not
    ldx #$03
:   lda PADS_HELD,x
    sta PADS_PRESSED,x
    dex
    bpl :-
    lda net_pads
    sta PADS_HELD
    lda net_pads + 1
    sta PADS_HELD + 1
    lda #$00
    sta PADS_HELD + 2
    sta PADS_HELD + 3
    ; Both players join by themselves: Start held for the first ticks of
    ; the initials screen, as a player holds it to join, and let go, so
    ; that player 1 cannot start the race before player 2 is in. (With no
    ; session the title's Start joins player 1; a session passes the title
    ; by.) The same ticks on both consoles: the game stays alike.
    lda net_join
    beq :+
    lda NMI_MODE_NUMBER
    cmp #INITIALS_MODE
    bne :+
    dec net_join
    lda PADS_HELD
    ora #BUTTON_START
    sta PADS_HELD
    lda PADS_HELD + 1
    ora #BUTTON_START
    sta PADS_HELD + 1
:   jmp READ_PADS_EDGES

@not:
    rts

; FOUR_SCORE's first instructions. In a session there is none: port 2 is
; the nesp32's, and the game's strobe would leave OUT0 low, which the
; nesp32 would take for a byte.
net_four_score:
    bit net_session
    bmi :+
    ldx #$01
    stx JOY1
    jmp FOUR_SCORE + 5
:   lda #$00
    sta FOUR_SCORE_IN
    rts

; The race's EE1D (the cars' places), in a tick only.
net_ee1d:
    bit net_ticking
    bpl :+
    jmp RACE_PLACES
:   rts

; The race's F17D and 91FF, before the split: a few more of the tiles
; queued for the PPU each NMI ($04CF, $04D0, $04D1), and the flags for a
; row and a column of them cleared once sent. In a session, once for each
; tick's work, in the NMI after it (net_display, set as the work begins),
; and not while the track is drawn (net_race_wait): so the queue is where
; it would be with no stalls. Not by the tick's decision, which in the race comes after
; them, once the NMI's writes to the PPU are done. With no session
; net_display stays set: every NMI.
.pushseg
.segment "NETFAST"          ; for bank 0's room
net_f17d:
    bit net_display
    bpl :+
    lda TILES_ROW               ; a row and a column of tiles: $F17D's choice
    beq @own                    ; for them ($F1D7) is its rts, none of the queue
    lda TILES_COLUMN            ; ($04E1 is 4); here 16 cycles sooner, with its
    beq @own                    ; jump's address left in $A4 as it leaves it
    lda #<$F1D7
    sta $A4
    lda #>$F1D7
    sta $A5
:   rts
@own:
    jmp RACE_TILES
.popseg

net_91ff:
    bit net_display
    bpl :+
    jmp net_attrs               ; net/fast.inc: and the colours changed
:   rts

; And their flags for a row and a column of tiles, which F17D has sent.
; The end of every NMI ($848A, and mode 2's own, $8E88), in place of its
; call to $F495 (the sounds asked for): a tick counted for the delays.
net_tail:
    bit net_session
    bpl :+
    jsr net_resolve             ; a tick or a lag (mode 2's comes before its read)
    jsr net_race_end            ; the race's exchange, if there is time
:   bit net_ticking
    bpl :+
    inc net_ticks
:   bit net_session             ; in a session, for the next NMI: neither
    bpl :+                      ; a tick nor its exchange made yet (here, as
    lda #$00                    ; net_nmi's start has the screens' writes to
    sta net_ticking             ; the PPU to come after it)
    sta net_exchanged
:   jmp SOUND_ASKED

; The race's split ($840C), with A = NT_A: and the bank switches from here
; pick the playfield's screen, as net_read_pads may have made them pick the
; status bar's.
;
; In a session's race the split is the IRQ's too (net_irq), at the line
; below sprite 0: once this has made it, the IRQ is set for the picture's
; foot, and one already due is acknowledged. Else it came after the
; exchange, which holds the I flag, and made the split again for nothing,
; some 107 cycles of the frame (PLAN.md, "The frame time").
net_split:
    sta MMC5_NT
    sta net_nt
    bit net_irq_on
    bpl :+
    lda #NET_IRQ_MARK
    sta net_irq_at
    sta MMC5_IRQ_LINE
    bit MMC5_IRQ_STAT
    lda #$00
    sta net_past
:   rts

; The main code's call of RACE_WAIT once a race is set up ($88A9), and its
; call after it, once the race is over ($88AC): in a session, the race's
; tiles are sent only between (net_display). Before, while the track is
; drawn, the race's NMI comes as many times as the drawing takes frames,
; and none of them is a tick. The first NMI after the call sends what the
; drawing queued: the status bar's nametable among it, where sprite 0 has
; to hit for the race's NMI to go on. No call is added: the stack has
; little room.
;
; The main code takes IRQs only between the two, for the split's (net_irq):
; the original runs with them off (its reset's sei), and the screens
; before and after a race were written for that. With them on all through
; a session, the MiSTer's console (2026-12-01) went wrong on the results'
; screen, a byte of the sprites' drawing ($B7) spoiled in a busy loop with
; the NMI off, and its picture shook on the continue screen after.
;
; The race's NMI comes once more after net_race_over, and turned the IRQ on
; again (net_race): on the results' screen and the shop, set for the
; status bar's lines, it came when the digest cleared the I flag
; (net_exchange_nmi), and the screen was the status bar's nametable from
; then on, the screen's own writes going to it too. On a real NES the
; results flashed once, and a player's options in the shop were missing
; (2026-12-02). So the race over leaves it off (NET_IRQ_OVER) until this.
; Both in the PRG RAM's code (NETFAST), for bank 0's room. Each forgets
; which car's picture is in its tiles (net/fast.inc, net_car_tiles): the
; screens between races write the pattern tables, and the next race's set
; up its cars' tiles ($8A77), before its first NMI.
.pushseg
.segment "NETFAST"
net_race_wait:
    lda #$00                    ; the track's drawing wrote all its colours: none
    sta NET_ATTRS_LEFT          ; queued to send again (net/fast.inc, net_attrs)
    NET_CAR_FORGET
    bit net_session
    bpl :+
    lda #$80
    sta net_display
    lda net_irq_on              ; a race again: its NMI turns the split's IRQ on
    and #$80
    sta net_irq_on
    cli
:   jmp RACE_WAIT

net_race_over:
    NET_CAR_FORGET
    bit net_session
    bpl :+
    sei
    lda #NET_IRQ_OVER           ; the status bar's split by the IRQ, off, and not
    sta net_irq_on              ; on again until the next race (net_race)
    lda #$00
    sta net_display
    sta MMC5_IRQ_STAT
    .assert NT_A = 0, error
    sta net_nt
    sta MMC5_NT
:   jmp RACE_RESULTS
.popseg

; With the car's picture skipped (net/fast.inc, net_car_tiles) the NMI
; came here up to 740 cycles sooner, before the pre-render line cleared
; the last frame's sprite-0 hit: the race's wait for it ($83F5) passed at
; once, and the split came in the vblank, the status bar's lines the
; playfield's (a real NES, 2026-12-06). So those cycles are spent here,
; after the picture is on: from here the NMI goes as when it wrote the
; picture. (Waiting for the hit to clear instead waited a whole frame
; when a long NMI came here past it: tests/test_lockstep.py.)
NET_CAR_CYCLES = 720
net_tiles_sent:
    bit net_car_skip
    bpl :++
    lda #NET_CAR_CYCLES / 5
    sec
:   sbc #$01                    ; 5 cycles a time round, the carry kept
    bne :-
:   lda #$00                    ; the car's picture skipped or not, for the
    sta net_car_skip            ; next NMI to say (net/fast.inc, net_car_tiles)
    lda $06EE                   ; and if this one's six bytes went to the cars'
    cmp #$02                    ; tiles, none of them known
    bcs :+
    NET_CAR_FORGET
:   bit net_display
    bpl :+
    lda #$00
    sta TILES_ROW
    sta TILES_COLUMN
    bit net_session
    bpl :+
    sta net_display             ; sent, until the race's work queues more
:   rts

; The race's work for a frame (RACE_FRAME), from the NMI after the split.
; In a session the exchange first; and in a stall none of the race's
; work, the NMI's music alone.
net_race:
    bit net_session
    bpl @go
    bit net_irq_on              ; the split's IRQ, from the race's first NMI
    bmi :+
    bvs :+                      ; not after it is over (net_race_over)
    lda #NET_IRQ_TOP
    sta net_irq_at
    sta MMC5_IRQ_LINE
    bit MMC5_IRQ_STAT           ; one its line set while it was off, not now
    lda #$80
    sta net_irq_on
    sta MMC5_IRQ_STAT
:   bit net_ticking
    bmi @tick
    jsr net_exchange_once       ; a stall: the exchange now (a tick's: net_race_end)
    pla
    pla
    jmp NMI_TAIL

@tick:
    lda #$80
    sta net_display             ; the work queues tiles for the next NMI to send
    cli                         ; the exchange is done: the split's IRQ may come
@go:
    jmp RACE_FRAME

; The title, from the game's reset ($8816). In a session just begun the
; title is passed by, as if Start had been pressed on it, and the session
; begins (net_session_begin), at the initials screen. With none, the
; title; and when Start is pressed on it, the menu (net_menu_run), from
; which LOCAL GAME comes back here, to the initials screen as the original.
net_title:
    lda net_boot
    cmp #NET_BOOT_MARK
    bne @own
    ldx #NET_CODE_BANK
    ldy #NET_BEGIN
    jsr FAR_CALL
    lda net_mode
    beq @own                    ; the order was spoiled
    lda #$01                    ; Start, as the title leaves it
    sta RACE_OVER
    lda #$00
    sta net_irq_on
    lda #$00
    sta net_display             ; until the race's main code waits (net_race_wait)
    sta net_ticking             ; and no tick yet, nor exchange (net_tail)
    sta net_exchanged
    lda #$80
    sta net_session
    bne @mode                   ; IRQs off: only the race takes them (net_race_wait)

@own:
    jsr TITLE
    lda #NET_MENU_FIRST
    sta net_menu
:   bit net_menu                ; the menu runs in the NMI until it is left
    bmi :-
; The NMI's mode as a load's, which draws nothing but the sprites and the
; palette: the title's waits for its sprite 0 to hit, on a picture that is
; no longer there. The initials screen sets its own.
@mode:
    lda #LOAD_MODE
    sta NMI_MODE_NUMBER
    lda #$90                    ; the NMI on, as the title leaves it
    bit PPUSTATUS
    sta PPUCTRL
    rts

; Wait for the next tick.
net_wait_tick:
    lda net_ticks
net_wait_tick_loop:
    cmp net_ticks
    beq net_wait_tick_loop
    rts
.endmacro
HAVE_FREE_0_7D27 = 1

TITLE           = $89AD         ; the title, until Start
LOAD_MODE       = 1             ; the NMI's mode in a load
MENU_MODE       = 2             ; the NMI's mode with 8x16 sprites, which has its own end
MENU_MODE_TAIL  = $8E88
SOUND_ASKED     = $F495
RACE_RESULTS    = $BA6C         ; the main code's first call once the race is over
INITIALS_MODE   = 3             ; the NMI's mode on the initials screen
BUTTON_START    = $10
NMI_TAIL        = $848A         ; the end of every mode's NMI: the music, the NMI on again
RACE_PLACES     = $EE1D         ; in the race's NMI, before the split
RACE_STARTING   = $0443         ; 1: the race's NMI leaves out the split
NMI_MODES_LO    = $8024         ; NMI_MODE's table of handlers
RACE_TILES      = $F17D
RACE_ATTRIBUTES = $91FF
TILES_ROW       = $04DF         ; set by the race's work, for F17D
TILES_COLUMN    = $04E0
READ_PADS_EDGES = $CF75         ; READ_PADS's last part: what was newly pressed

; Bank 4's delay at $EA30, after mode 5's wait for Start: A units of some
; 330,000 cycles of the main code's, which is some 12 frames each. Here 12
; ticks each. A is 0 after, X and Y 0, the carry set, as the original.
NET_UNIT_TICKS_4 = 12

.macro FILL_FREE_4_6A40
net_delay_4:
    sta net_count
net_delay_4_unit:
    ldx #NET_UNIT_TICKS_4
net_delay_4_tick:
    lda net_ticks
net_delay_4_wait:
    cmp net_ticks
    beq net_delay_4_wait
    dex
    bne net_delay_4_tick
    dec net_count
    bne net_delay_4_unit
    ldy #$00
    lda #$00
    sec
    rts

; Mode 2's NMI (MENU_MODE: the shop's, between races) is bank 4's $9F49,
; by FAR_CALL from $8E74. Like the race's, it runs the screen: each player's
; choice and the shop's end (A136), its pictures, drawn a part an NMI
; ($BF, $FB: A085, A568), and $04D0, counted down at its end. So a lag,
; which may come on one console and not the other, does none of that: it
; is found out whether this NMI is a tick (net_resolve), and the work is
; done in a tick only (net_shop_work); the delay and the split after it as
; ever. On hardware (2026-12-02) a session went apart in the shop, one
; console's $BF, $D0, $D3 and $04D0 a step ahead of the other's.
;
; Nor is what comes before the work drawn in a lag (net_shop_draw): it is
; not the same the second time. A picture is sent a part an NMI ($0125-
; $0127, its place and rows, set by the work, A568), and the sending counts
; the rows down (A09B): after a lag that sent them, the next tick sent 256
; rows from where the last ended, 4 KB over the screen (in the simulation,
; with lags made in the shop). The tick is found out at the NMI's start,
; on step 0 ($BF), whose drawing is short and changes $C4, $0751 and some of
; the zero page. On the other steps, the drawing only A09B's, finding out
; first made the longest pictures run past the vblank (a test saw its
; picture turned on late): there the drawing is as the original's, and a
; lag puts back the two bytes it changed, $0127 and its player's $C8.
;
; The stack in both has this call's return, net_far_call's, the handler's
; call of FAR_CALL, then NMI_MODE's: net_resolve's from net_tail, but two
; more.
; The shop's setting up, its last lines (A is 0). Its NMI's work reads the
; buttons the last tick read (A136), before its own read; and while the
; shop loads every NMI is a lag, which reads none. So the Start that left
; the results' screen, read in the last tick before, was still newly
; pressed in the shop's first tick, and readied that player at once: on a
; real NES (2026-12-02) player 1's choices never showed, the panel at
; ENTER RACE as the computer players'. (The original's NMIs read the
; controllers through the load, and the press was gone.) Made in the main
; code, so at the same point of the game on both consoles.
; The shop's wait for its split, some 5,000 cycles of busy loop ($9F99),
; to be past the vblank before it looks for sprite 0's hit. In a tick the
; digest's part is taken here first (net/digest.inc), some 500 cycles of
; the wait's: at the end of the NMI (net_exchange_nmi), after the split,
; the whole digest ran past the next vblank, and the frame after had no
; NMI, its upper half with the lower half's tiles (seen on a real NES,
; 2026-12-02). Both consoles take it here, at the same place in the same
; tick. A stall in the shop runs its NMI as a lag (net_nmi_stall) for the
; same reason: none of it ran, and its frame was not split.
net_shop_wait:
    bit net_session
    bpl @delay
    bit net_ticking             ; settled by net_shop_work
    bpl @delay
    lda net_tick                ; the tick to be taken at the controllers' read
    jsr net_digest_for
@delay:
    ldx #$04
:   ldy #$00
:   dey
    bne :-
    dex
    bne :--
    rts

; The shop's picture is turned on at the end of its NMI ($9F6D), after its
; pictures' part, with little of the vblank left: the original some 150
; cycles before the pre-render line's dot 280, a session's NMI (its stub,
; net_nmi, net_far_call, net_shop_draw) some 150 cycles later. The PPU takes
; the vertical scroll from $2005's into its address only at dots 280 to
; 304 of that line, and only with the picture on: turned on after, the
; picture began at $2006's $2000, row 0 with fine Y 2, not row 28, and the
; screen jumped for a frame (in Mesen, 20 of 164 shop frames, 2026-12-05;
; the jumps seen on a real NES as the shop loads and at button presses,
; when the pictures are sent). So in a session the shop writes the place
; whole by $2006 instead, in the same bytes and cycles: then the copy at
; dot 280 changes nothing, and a picture turned on after it begins at the
; right place.
NET_SHOP_V      = $0380         ; nametable 0, row 28, fine Y 0: $2005's 0, $E0

net_shop_begin:
    sta $FB
    sta PADS_PRESSED
    sta PADS_PRESSED + 1
    sta PADS_PRESSED + 2
    sta PADS_PRESSED + 3
    rts

net_shop_draw:
    ; The shop has 8x16 sprites, the background's table at $0000 above its
    ; split and at $1000 below ($20, then $38 at $9FB0): the MMC5 fetches
    ; the background by its second set then, one 4 KB bank for both tables,
    ; and with $512B always 1 the upper half showed the lower's tiles. The
    ; pictures of players 1 and 3 have the same tiles, one in each table,
    ; so player 1's panel showed player 3's picture, the car at the start
    ; line, whatever player 1 chose (Mesen and a real NES, 2026-12-02; the
    ; simulated console keeps no CHR banks). So $512B is 0 from here to the
    ; split, where net_shop_tail makes it 1; and $5127 after, so that the
    ; first set is the one written last, which $2007 goes by.
    lda #$00
    sta MMC5_CHR_BG
    lda #$01
    sta MMC5_CHR_HI
    bit net_session
    bpl @tick
    lda #$00
    sta net_shop_kept
    lda net_ticking
    cmp #$C0
    bne @known                  ; a tick or a lag already
    lda $BF
    beq @find                   ; step 0's drawing changes more ($C4, $0751, ...)
    ldx $FB                     ; else only A09B's, kept for a lag to put back:
    lda $C8,x                   ; finding out first made the picture's rows run
    sta net_shop_c8             ; past the vblank (its picture turned on late)
    lda $0127
    sta net_shop_rows
    lda #$80
    sta net_shop_kept
    bne @tick
@find:
    tsx
    inx
    inx
    jsr net_resolve_x
@known:
    bit net_ticking
    bpl @none
@tick:
    jsr L4_A09B
    lda $BF
    bne @none
    jsr L4_A066
    jsr L4_9BA4
    jsr L4_9AF0
    jsr L4_9FC8
    jsr L4_A8EB
@none:
    rts

net_shop_work:
    bit net_session
    bpl @tick
    tsx
    inx
    inx
    jsr net_resolve_x
    bit net_ticking
    bpl @lag
@tick:
.ifdef NET_SHOP_DUMP
    ; The debug build (make debug): Select and Start held on either
    ; controller in the shop, both consoles' RAM to their nesp32s as for a
    ; desync (net_differ), and the session ends. With Select and B, the
    ; screen's nametable (the first 1 KB at $2000) in place of $0400-$07FF:
    ; what the console drew, which the dump of the RAM does not say.
    lda PADS_HELD
    ora PADS_HELD + 1
    and #BUTTON_START | $20
    cmp #BUTTON_START | $20
    beq @dump
    lda PADS_HELD
    ora PADS_HELD + 1
    and #$40 | $20
    cmp #$40 | $20
    bne :+
    lda #$00
    sta PPUMASK
    lda #$20
    sta PPUCTRL                 ; +1 a write, as the shop has it
    sta PPUADDR
    lda #$00
    sta PPUADDR
    lda PPUDATA                 ; the read's buffer
    ldx #$00
@screen:
    lda PPUDATA
    sta $0400,x
    lda PPUDATA
    sta $0500,x
    inx
    bne @screen
    lda #$22
    sta PPUADDR
    lda #$00
    sta PPUADDR
    lda PPUDATA
@screen2:
    lda PPUDATA
    sta $0600,x
    lda PPUDATA
    sta $0700,x
    inx
    bne @screen2
@dump:
    ldx #NET_CODE_BANK
    ldy #NET_DIFFER
    jmp FAR_CALL
:
.endif
    inc FRAME_COUNT
    jsr L4_A085
    jsr L4_A136
    jsr L4_9C92
    jsr L4_9C3B
    jsr L4_A568
    jsr L4_A9B7
@none:
    rts
@lag:
    bit net_shop_kept
    bpl @none
    ldx $FB
    lda net_shop_c8
    sta $C8,x
    lda net_shop_rows
    sta $0127
    rts

; Its end, after the split ($9FB3): in a lag, back to net_far_call, past
; $04D0 and A291. Else $04CF, which it looks at.
net_shop_tail:
    lda #$01                    ; the lower half's background, the table at $1000
    sta MMC5_CHR_BG             ; (net_shop_draw), and the first set written
    sta MMC5_CHR_HI             ; last again, for $2007 (net/cart.inc)
    bit net_ticking
    bmi :+
    pla
    pla
    rts
:   lda $04CF
    rts
.endmacro
HAVE_FREE_4_6A40 = 1
