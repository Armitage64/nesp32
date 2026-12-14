; Netplay: the sprite pass, faster. net/net.inc includes it, unless
; NET_SLOW is defined; it runs from the PRG RAM with the rest of
; netplay's code. The pass's entry ($E663, after bank 3 is in) jumps here
; in place of the game's ($F676). Contra's (apps/contra/net/sprites.inc)
; is the model: the same engine of Konami's.
;
; The game's pass goes round the 33 slots of objects ($0300 the sprite,
; $0321 Y, $0342 X, $0363 the attributes), from one slot or another each
; tick, and builds each one's sprites into the OAM's page: a pair of 8x16
; tiles, a list of them, or one ($F6F0). Each tile's place in the page is
; the last one's and $C4, past place 0 (sprite 0, the status bar's split),
; so that what does not fit differs from frame to frame. Then it hides
; every place no tile took, one at a time.
;
; Here:
;   - the slots with nothing in them are passed over in a shorter loop;
;   - a tile's next place is read from a table (net_next), not added and
;     checked;
;   - the places left are hidden by a run of stores, one for each place in
;     the order the step visits them (net_ring), twice round, entered where
;     the first is and ended where the last is: 4 cycles a place, not 23.
;
; Everything the game's pass leaves is left the same: the OAM's page, $00
; to $0F, and X and Y, which the game's dispatcher after it keeps in $02
; (tests/test_sprites.py holds the two to it, on any memory and in the
; game tick by tick).

PLACE_STEP      = $C4           ; the step from one tile's place to the next's
PLACES          = 63            ; places in the OAM's page but sprite 0's

; In place of the game's pass ($F676), with bank 3 in.
net_sprites:
    ldy $40
    lda L7_F674,y
    ldy SPLIT_ON
    bne :+
    lda #$F4
:   sta $0200
    lda #$00
    sta $0203
    jsr net_flip_set            ; sprite 0's tile, the tiles turned over or not, and the check (net/split.inc)
    lda #$20
    sta $0202
    lda $2E
    clc
    adc #$4C
    bne :+
    lda #$4C
:   sta $2E
    sta PAD_1                   ; the next tile's place in the page
    lda STAGE
    asl a
    sta $0F
    ldy #PLACES-1
    sty $07                     ; places left, less one
    ldx #$20
    stx $06                     ; slots left, less one
    lda TICK_COUNT
    lsr a
    bcc @slot
    ldx #$0F

@slot:
    lda $0300,x
    bne @build

@next:
    dec $06
    bmi @hide
    dex
    bpl @slot
    ldx #$20
    bne @slot

@build:
    stx PAD_2
    ldy $0363,x
    sty $00
    ldy $0321,x
    sty $01
    ldy $0342,x
    sty $02
    jsr net_sprite
    ldy $07
    bmi @full                   ; the page is full
    ldx PAD_2
    jmp @next

@full:
    rts

@hide:
    stx PAD_2                   ; the last slot looked at, as the game leaves it
    ldy $07
    ldx PAD_1

; Hide Y + 1 places, from place X on, as the game's loop ($F6DE) does: X
; the place after the last one, and Y $FF.
net_hide:
    txa
    lsr a
    lsr a
    tax
    lda net_ring_index,x        ; where place X is in the ring
    sta net_temp
    tya
    sec
    adc net_temp                ; and where the stores are to stop
    tax
    lda net_ring_lo,x
    sta @stop+1
    sta @back+1
    lda net_ring_hi,x
    sta @stop+2
    sta @back+2
    lda net_ring_order,x        ; the place after the last
    pha
    ldx net_temp
    lda net_ring_lo,x
    sta @go+1
    lda net_ring_hi,x
    sta @go+2
    lda #$60                    ; RTS
@stop:
    sta net_ring
    lda #$F4
@go:
    jsr net_ring
    lda #$8D                    ; STA absolute, as it was
@back:
    sta net_ring
    pla
    tax
    ldy #$ff
    rts

; Build object A's sprites: the game's $F6F0, but for where each tile's
; next place comes from.
net_sprite:
    asl a
    bcs ns_list
    asl a
    tay
    bcs ns_staged
    lda L7_C26F
    sta $08
    lda L7_C270
    bne ns_pair

ns_staged:
    ldx $0F
    lda L7_C263,x
    sta $08
    lda L7_C264,x

ns_pair:
    sta $09
    ldx PAD_1
    lda ($08),y
    beq ns_exit
    eor #$00
net_flip_1 = * - 1
    sta $0201,x
net_check_1:
    lsr a
    bcs :+
    jsr net_flip_inexact        ; a tile from the $1000 table (net/split.inc)
:
    iny
    lda ($08),y
    ora $00
    sta $0202,x
    iny
    lda $02
    sec
    sbc #$08
    bcc ns_right                  ; the left tile off the screen: its place is the right one's
    sta $0203,x
    lda #$F7
    adc $01
    sta $0200,x
    lda net_next,x
    tax
    dec $07

ns_right:
    lda ($08),y
    beq ns_last
    eor #$00
net_flip_2 = * - 1
    sta $0201,x
net_check_2:
    lsr a
    bcs :+
    jsr net_flip_inexact        ; a tile from the $1000 table (net/split.inc)
:
    iny
    lda ($08),y
    ora $00
    sta $0202,x
    lda $02
    sta $0203,x
    lda #$F8
    clc
    adc $01
    sta $0200,x
    lda net_next,x
    dec $07
    sta PAD_1
    rts

ns_last:
    stx PAD_1
ns_exit:
    rts

ns_list:
    tay
    lda ($8E),y
    sta $08
    iny
    lda ($8E),y
    sta $09
    ldy #$00
    lda ($08),y
    beq ns_exit
    bmi ns_one
    iny
    ldx #$00
    sta $03                     ; tiles
    lda $00
    beq ns_mask
    inx
    and #$08
    bne :+
    dex
    lda #$FC
    bne ns_masked
:   lda $00
    and #$FC
    sta $00

ns_mask:
    lda #$FF

ns_masked:
    sta $0D
    stx $0B
    ldx PAD_1

ns_tile:
    lda ($08),y
    iny
    clc
    adc $01
    sta $0200,x
    lda ($08),y
    eor #$00
net_flip_3 = * - 1
    sta $0201,x
net_check_3:
    lsr a
    bcs :+
    jsr net_flip_inexact        ; a tile from the $1000 table (net/split.inc)
:
    iny
    lda ($08),y
    and $0D
    ora $00
    eor $0B
    sta $0202,x
    iny
    lda ($08),y
    clc
    bmi ns_back
    adc $02
    bcs ns_off                    ; off the right of the screen: no place taken
ns_on:
    sta $0203,x
    lda net_next,x
    tax
    dec $07
ns_off:
    iny
    dec $03
    bne ns_tile
    stx PAD_1
    rts

ns_back:
    adc $02
    bcs ns_on
    bcc ns_off

ns_one:
    iny
    ldx PAD_1
    lda $01
    sbc #$08                    ; the carry set, from the first ASL
    sta $0200,x
    lda ($08),y
    eor #$00
net_flip_4 = * - 1
    sta $0201,x
net_check_4:
    lsr a
    bcs :+
    jsr net_flip_inexact        ; a tile from the $1000 table (net/split.inc)
:
    iny
    lda ($08),y
    ora $00
    sta $0202,x
    lda #$FC
    clc
    adc $02
    sta $0203,x
    lda net_next,x
    sta PAD_1
    dec $07
    rts

; Place X's next: X and $C4, past place 0. For every X, though only the
; places (multiples of 4) are looked up.
net_next:
.repeat 256, i
    .byte (i + PLACE_STEP) .mod 256 + ((i + PLACE_STEP) .mod 256 = 0) * PLACE_STEP
.endrep

; The places in the order the step visits them: the Kth (from 0) is
; (K + 1) times $C4, and after the 63rd comes the first again. Twice round,
; and one more, for the place after a run's last.
net_ring_order:
.repeat 2 * PLACES + 1, k
    .byte (PLACE_STEP * (k .mod PLACES + 1)) .mod 256
.endrep

; Where place 4J is in that order: 4J = 4 * 49 * (K + 1), and 17 is 49's
; inverse, 64 being the places' number with place 0's.
net_ring_index:
.repeat 64, j
    .byte (j * 17 + 63) .mod 64
.endrep

; A store to the page for each place, in that order, twice round, then
; the RTS that ends a run of all of them.
net_ring:
.repeat 2 * PLACES, k
    sta $0200 + (PLACE_STEP * (k .mod PLACES + 1)) .mod 256
.endrep
    rts

net_ring_lo:
.repeat 2 * PLACES + 1, k
    .byte <(net_ring + 3 * k)
.endrep
net_ring_hi:
.repeat 2 * PLACES + 1, k
    .byte >(net_ring + 3 * k)
.endrep
