; Netplay: the digest of the game, which both consoles send one tick in 256
; (CHECK_TICK) in place of their buttons, so that their nesp32s can tell
; whether the two games are still alike.
;
; It is of the zero page and of pages 4, 5 and 6, where the cars, the race
; and its places are. Left out are what the sound engine keeps, which runs
; in every NMI, a stall's too ($81, $83-$88; and page 3); the scratch the
; game's routines leave, which is written before it is read again ($83-$8F,
; $98-$A9, $D6-$FA: PLAN.md, "Memory"), FAR_CALL's included ($A8, $A9); and
; the link's own zero page ($89, $9A, $9B, $AC, $FE, $FF), and net_nt ($AD).
; Each byte goes in with A rotated, its bits round and not through the
; carry, and EORed: a step that loses nothing, so that one byte that
; differs always makes the digest differ.
;
; Whole, it took some 10,000 cycles, in the NMI of one tick: a frame
; dropped each 256 ticks, 0.27 in 100 in play (PLAN.md). So it is taken in
; parts, NET_DIGEST_PARTS of them, one in each tick from CHECK_FIRST to
; CHECK_AT, some 500 cycles each: part k of what is in the tick
; CHECK_FIRST + k. Each part is taken at a place that both consoles come to
; in that tick, the same one on both: in the race, its sprite-0 wait
; (net_s0_wait), which every race NMI has and which a late NMI does not
; leave out, as it can its exchange; in the shop, its wait before its split
; (net_shop_wait), the shop's NMI having no time at its end; elsewhere the
; exchange (net_exchange_nmi), which every NMI of the other screens has.
; Which it is, is the game's own state, so the same on both consoles. Which
; tick's part is taken already is kept (net_digest_tick), so that the
; exchange after an earlier place does not take it again.

.pushseg
.segment "NETFAST"

net_digest_tick = $6027         ; the tick whose part is taken; $FF none
net_digest_acc  = $6028         ; the digest so far

; The parts: an address and a count of bytes each, in order.
.macro NET_DIGEST_PART first, count
    .byte <(first), >(first), count
.endmacro
net_digest_parts:
    NET_DIGEST_PART $0000, 32
    NET_DIGEST_PART $0020, 32
    NET_DIGEST_PART $0040, 32
    NET_DIGEST_PART $0060, 33         ; to $80
    NET_DIGEST_PART $0082, 1
    NET_DIGEST_PART $0090, 8          ; to $97
    NET_DIGEST_PART $00AA, nesp_tries - $AA
    NET_DIGEST_PART net_nt + 1, $D6 - (net_nt + 1)
    NET_DIGEST_PART $00FB, nesp_ptr - $FB
.repeat 24, piece
    NET_DIGEST_PART $0400 + piece * 32, 32
.endrepeat
net_digest_parts_end:
NET_DIGEST_PARTS = (net_digest_parts_end - net_digest_parts) / 3
.assert nesp_rx_data = $89 && nesp_tx_data = $9A && nesp_rx_end = $9B, error
.assert nesp_tries = $AC && net_nt = $AD && nesp_ptr = $FE, error, "the digest's parts"

; A the tick: its part of the digest, if it has one and it is not taken
; already; into net_check with the last. A, X and the flags not kept, the
; I flag as it was.
;
; IRQs are let in meanwhile. In the race's sprite-0 wait, with the I flag
; set, a part (some 500 cycles) ran past the split's line on a console
; (in Mesen against a real NES, 2026-12-04: the simulation does not count
; the sprites' DMA, and has the NMI there 4 lines sooner), and held the
; split's IRQ: the status bar's black below its 8 lines came 2 or 3 lines
; down, a black bar at the top that grew in the 33 ticks with a part, each
; 256. The IRQ's handler keeps A and X, and none of this routine's memory.
net_digest_for:
    cmp net_digest_tick
    beq @done                   ; taken already, in this NMI
    sta net_digest_tick
    sec
    sbc #CHECK_FIRST
    cmp #NET_DIGEST_PARTS
    bcc @part
    lda #$FF                    ; not a tick with a part: none taken
    sta net_digest_tick
@done:
    rts
@part:
    php
    cli
    sta net_temp
    asl a
    adc net_temp                ; 3 bytes a part (the carry clear: under 128)
    tax
    lda net_digest_parts,x
    sta @eor + 1
    lda net_digest_parts + 1,x
    sta @eor + 2
    lda net_digest_parts + 2,x
    sta @end + 1
    lda #$00
    ldx net_temp
    beq :+                      ; the first part begins it
    lda net_digest_acc
:   ldx #$00
@byte:
    cmp #$80                    ; bit 7 into carry: a rotate of A alone
    rol a
@eor:
    eor $FFFF,x
    inx
@end:
    cpx #$FF
    bne @byte
    sta net_digest_acc
    ldx net_temp
    cpx #NET_DIGEST_PARTS - 1
    bne :+
    sta net_check               ; the last
:   plp
    rts

.popseg
