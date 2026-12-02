; The digest's code, a copy in bank 8 for the exchange (net_digest) and in
; bank 4 for the shop's wait before its split (net_shop_digest, net/ticks.inc).
.macro NET_DIGEST_CODE
    .local range, zero, pages, ranges, ranges_end
    lda #$00
    ldy #$00
range:
    ldx ranges+1,y
    stx net_temp                ; where it ends
    ldx ranges,y
zero:
    cmp #$80                    ; bit 7 into carry: a rotate of A alone
    rol a
    eor $00,x
    inx
    cpx net_temp
    bne zero
    iny
    iny
    cpy #ranges_end - ranges
    bne range
    ldx #$00
pages:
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
    bne pages
    rts
; The zero page in the digest: from each first byte to before each second.
ranges:
    .byte $00, $81, $82, $83, $90, $98, $AA, nesp_tries
    .byte net_nt + 1, $D6, $FB, nesp_ptr
ranges_end:
.endmacro
