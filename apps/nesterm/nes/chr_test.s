; Does a console, a flash cartridge or an emulator give a mapper 32 KB of
; CHR RAM, as the NES 2.0 header asks? A test for NESterm's tiles
; (PLAN.md); it needs no nesp32. Built for one mapper, -D MAPPER=n:
;
;   1    MMC1, CHR in 4 KB banks
;   4    MMC3, 1 KB banks, the scanline IRQ
;   5    MMC5, 1 KB banks, and its extended attributes
;   28   Action 53, 8 KB banks
;   64   RAMBO-1, as the MMC3
;   69   Sunsoft FME-7, 1 KB banks, an IRQ that counts CPU cycles
;   118  TxSROM, as the MMC3
;
; Each of the 32 banks of 1 KB is written, all of them first, then each
; read back. A bank that is not there is another under its number, so a
; cartridge with 8 KB keeps only the last 8 written (24 to 31) and 16 KB
; the last 16. The screen then shows a square for each bank, in four rows
; of 8, banks 0 to 31 from the top left: green if it held what was
; written, red if not.
;
; With an IRQ (4, 64, 69, 118) the bottom two rows' squares are drawn from
; another bank, a chessboard, switched to by the IRQ at about line 128:
; solid squares there, the IRQ did not come.
;
; MMC5: every square is drawn through the extended attributes, each tile
; its own 4 KB page and palette, solid; without them, the page and
; palette of the ordinary attributes: a chessboard, still green or red.
; Then the top row's extended attributes are written again, as NESterm
; would write them, with ExRAM in its mode for them (1), -D EXWRITE=n:
; 1 in the vblank, in the NMI, and 2 while the screen is drawn, in lines
; 18 to 28 (the squares are in 48 to 63). Black squares in the top row:
; such writes do not take (nesdev's wiki: in modes 0 and 1 a write while
; the PPU is not rendering writes 0).

.ifndef MAPPER
MAPPER = 4
.endif
.ifndef EXWRITE
EXWRITE = 0
.endif

PPUCTRL   = $2000
PPUMASK   = $2001
PPUSTATUS = $2002
OAMADDR   = $2003
PPUSCROLL = $2005
PPUADDR   = $2006
PPUDATA   = $2007
OAMDMA    = $4014

GREEN       = $1A
RED         = $16
SPLIT       = 127           ; scanline IRQs: at the end of this line

.if MAPPER = 4 || MAPPER = 64 || MAPPER = 118
MMC3_LIKE = 1
IRQ = 1
.elseif MAPPER = 69
IRQ = 1
.else
IRQ = 0
.endif
.ifndef MMC3_LIKE
MMC3_LIKE = 0
.endif

; The bank the screen's tiles are in (seen at $1000), and the bottom's.
.if MAPPER = 5
TOP = 0                     ; the chessboard; pages 1 to 4 solid
.else
TOP = 28
.endif
BOTTOM = 24

.segment "HEADER"
    .byte "NES", $1A
    .byte 2                 ; 32 KB of PRG
    .byte 0                 ; no CHR ROM
    .byte ((MAPPER & $0F) << 4) | 1     ; vertical
    .byte (MAPPER & $F0) | $08          ; NES 2.0
    .byte 0, 0
    .byte 0                 ; no PRG RAM
    .byte $09               ; CHR RAM: 64 << 9, 32 KB
    .byte 0, 0, 0, 0

.segment "ZEROPAGE"
bank:   .res 1
base:   .res 1
high:   .res 1
bad:    .res 1
ptr:    .res 2
frames: .res 1

.segment "BSS"
result: .res 32             ; 0 held, 1 not
ex_lo:  .res 32             ; the top row's extended attributes, for EXWRITE
ex_hi:  .res 32
ex_val: .res 32

.segment "OAM"
oam:    .res 256

.segment "CODE"

reset:
    sei
    cld
    ldx #$FF
    txs
    inx
    stx PPUCTRL
    stx PPUMASK
    lda #$40
    sta $4017               ; no APU frame IRQ
    stx $4010
    bit PPUSTATUS
:   bit PPUSTATUS
    bpl :-
:   bit PPUSTATUS
    bpl :-
    jsr map_init

    ; every bank written
    lda #0
    sta bank
@write_bank:
    jsr select_and_point
@write_high:
    ldx #0
@write_byte:
    txa
    clc
    adc base
    sta PPUDATA
    inx
    bne @write_byte
    lda base
    clc
    adc #3
    sta base
    dec high
    bne @write_high
    inc bank
    lda bank
    cmp #32
    bne @write_bank

    ; and each read back
    lda #0
    sta bank
@read_bank:
    jsr select_and_point
    lda PPUDATA             ; the read buffer's stale byte
    lda #0
    sta bad
@read_high:
    ldx #0
@read_byte:
    txa
    clc
    adc base
    cmp PPUDATA
    beq :+
    lda #1
    sta bad
:   inx
    bne @read_byte
    lda base
    clc
    adc #3
    sta base
    dec high
    bne @read_high
    ldx bank
    lda bad
    sta result,x
    inc bank
    lda bank
    cmp #32
    bne @read_bank

    ; the squares' tiles, at $1000: tile 0 blank, tile 1 solid (MMC5: a
    ; chessboard) in TOP; a chessboard in BOTTOM
.if IRQ
    lda #BOTTOM
    jsr map_chr
    lda #$AA
    ldy #$55
    jsr tiles
.endif
.if MAPPER = 5
    ldx #4                  ; pages 1 to 4: banks 4, 8, 12, 16
:   txa
    pha
    jsr map_chr
    lda #$FF
    ldy #$FF
    jsr tiles
    pla
    clc
    adc #4
    tax
    cpx #20
    bne :-
    lda #TOP
    jsr map_chr
    lda #$AA
    ldy #$55
    jsr tiles
.else
    lda #TOP
    jsr map_chr
    lda #$FF
    ldy #$FF
    jsr tiles
.endif

    ; the nametable cleared
    lda #$20
    sta PPUADDR
    lda #$00
    sta PPUADDR
    ldy #4
    ldx #0
:   sta PPUDATA
    inx
    bne :-
    dey
    bne :-

    ; a square for each bank
    ldx #0
@square:
    jsr square_at
    lda #1
    sta PPUDATA
    sta PPUDATA
    jsr square_at
    lda high                ; the line below
    clc
    adc #32
    pha
    lda base
    adc #0
    sta PPUADDR
    pla
    sta PPUADDR
    lda #1
    sta PPUDATA
    sta PPUDATA
    ; its attribute: $23C0 + (y / 4) * 8 + column, bottom quadrants
    txa
    and #7
    sta bad
    txa
    lsr
    lsr
    lsr
    tay
    lda attribute_rows,y
    clc
    adc bad
    tay
    lda #$23
    sta PPUADDR
    sty PPUADDR
    lda result,x
    clc
    adc #1                  ; palette 1, green, or 2, red
    asl
    asl
    asl
    asl
    sta PPUDATA
    inx
    cpx #32
    bne @square

.if MAPPER = 5
    ; the extended attributes, ExRAM as RAM for now: 0 (page 0, palette
    ; 0) everywhere, and each square's tiles page 1 to 4, its palette
    lda #$00
    sta ptr
    lda #$5C
    sta ptr + 1
    ldx #4
    ldy #0
    tya
:   sta (ptr),y
    iny
    bne :-
    inc ptr + 1
    dex
    bne :-
    ldx #0
@ex_square:
    jsr square_at           ; base, high: $2000 + the square's place
    lda high
    sta ptr
    lda base
    clc
    adc #$5C - $20
    sta ptr + 1
    txa
    and #3
    clc
    adc #1                  ; page 1 to 4
    sta bad
    lda result,x
    clc
    adc #1
    lsr
    ror
    ror                     ; palette 1 or 2 in bits 6 and 7
    ora bad
.if EXWRITE
    cpx #8
    bcs @ex_now
    pha                     ; the top row's: kept, to be written later
    txa
    asl
    asl
    tay
    pla
    sta ex_val,y
    sta ex_val + 1,y
    sta ex_val + 2,y
    sta ex_val + 3,y
    lda ptr + 1
    sta ex_hi,y
    sta ex_hi + 1,y
    sta ex_hi + 2,y
    sta ex_hi + 3,y
    lda ptr
    sta ex_lo,y
    clc
    adc #1
    sta ex_lo + 1,y
    adc #31
    sta ex_lo + 2,y
    adc #1
    sta ex_lo + 3,y
    jmp @ex_next
@ex_now:
.endif
    ldy #0
    sta (ptr),y
    iny
    sta (ptr),y
    ldy #32
    sta (ptr),y
    iny
    sta (ptr),y
@ex_next:
    inx
    cpx #32
    bne @ex_square
    lda #1                  ; ExRAM the extended attributes
    sta $5104
.endif

    ; the palettes
    lda #$3F
    sta PPUADDR
    lda #$00
    sta PPUADDR
    ldx #0
:   lda palettes,x
    sta PPUDATA
    inx
    cpx #32
    bne :-

    ; no sprites
    lda #$FF
    ldx #0
:   sta oam,x
    inx
    bne :-

    lda #%10010000          ; NMI; background at $1000, sprites at $0000
    sta PPUCTRL
    cli
forever:
.if EXWRITE = 2
    lda frames
:   cmp frames
    beq :-
    ldy #3                  ; some 3,800 cycles: into the picture
    ldx #0
:   dex
    bne :-
    dey
    bne :-
    jsr ex_row
.endif
    jmp forever

.if EXWRITE
; The top row's extended attributes written.
ex_row:
    ldx #31
:   lda ex_lo,x
    sta ptr
    lda ex_hi,x
    sta ptr + 1
    lda ex_val,x
    ldy #0
    sta (ptr),y
    dex
    bpl :-
    rts
.endif

; The bank's 1 KB at the PPU's address, base and high for its pattern.
select_and_point:
    lda bank
    jsr map_chr
    sta PPUADDR
    lda #$00
    sta PPUADDR
    lda bank                ; base = bank * 9: different for each bank
    asl
    asl
    asl
    clc
    adc bank
    sta base
    lda #4
    sta high
    rts

; Tile 0 blank and tile 1 at $1000: A its even lines, Y its odd, in both
; planes.
tiles:
    sta bad
    sty base
    lda #$10
    sta PPUADDR
    lda #$00
    sta PPUADDR
    ldx #16
:   sta PPUDATA
    dex
    bne :-
:   txa
    and #1
    beq :+
    lda base
    bne :++
:   lda bad
:   sta PPUDATA
    inx
    cpx #16
    bne :---
    rts

; PPUADDR at square X's top left: column 4 * (X & 7), row square_rows;
; the address in base (high byte) and high (low byte).
square_at:
    txa
    lsr
    lsr
    lsr
    tay
    lda square_rows,y
    sta high
    lda square_high,y
    sta base
    txa
    and #7
    asl
    asl
    clc
    adc high
    sta high
    lda base
    sta PPUADDR
    lda high
    sta PPUADDR
    rts

nmi:
    pha
    txa
    pha
    tya
    pha
.if EXWRITE = 1
    jsr ex_row
.endif
    inc frames
    lda #0
    sta OAMADDR
    lda #>oam
    sta OAMDMA
    lda #0
    sta PPUSCROLL
    sta PPUSCROLL
    lda #%10010000
    sta PPUCTRL
    lda #%00011110
    sta PPUMASK
.if IRQ
    jsr map_frame
.endif
    pla
    tay
    pla
    tax
    pla
    rti

irq:
.if IRQ
    pha
    txa
    pha
    tya
    pha
    jsr map_irq
    pla
    tay
    pla
    tax
    pla
.endif
    rti

; --- the mappers: map_init; map_chr, A the 1 KB bank, back the PPU's
; address's high byte; with an IRQ, map_frame (the top's bank, the IRQ
; set) and map_irq (the bottom's) ---------------------------------------

.if MMC3_LIKE

map_init:
    lda #$00
    sta $E000               ; no IRQ
    ldx #0                  ; R0 to R7: 0, 0, 0..., R6 0, R7 1
:   stx $8000
    lda mmc3_banks,x
    sta $8001
    inx
    cpx #8
    bne :-
    lda #0
    sta $A000               ; vertical
    sta $A001
    rts
mmc3_banks: .byte 0, 0, 0, 0, 0, 0, 0, 1

map_chr:                    ; R2: 1 KB at $1000
    pha
    lda #2
    sta $8000
    pla
    sta $8001
    lda #$10
    rts

map_frame:
    lda #TOP
    jsr map_chr
    sta $E000
    lda #SPLIT
    sta $C000
    lda #0
    sta $C001               ; reload (RAMBO-1: and count lines)
    sta $E001
    rts

map_irq:
    sta $E000
    lda #BOTTOM
    jmp map_chr

.elseif MAPPER = 69

map_init:
    ldx #8                  ; commands 8 to $D: PRG $6000 ROM 0, $8000 0,
:   stx $8000               ; $A000 1, $C000 2, vertical, no IRQ
    lda fme7_init - 8,x
    sta $A000
    inx
    cpx #$0E
    bne :-
    rts
fme7_init: .byte 0, 0, 1, 2, 0, 0

map_chr:                    ; command 4: 1 KB at $1000
    pha
    lda #4
    sta $8000
    pla
    sta $A000
    lda #$10
    rts

; From the NMI to about line 128: 20 lines of vblank and 128, of 113.67
; cycles each.
CYCLES = (20 + 128) * 11367 / 100

map_frame:
    lda #TOP
    jsr map_chr
    lda #$0D
    sta $8000
    lda #0
    sta $A000               ; stopped, acknowledged
    lda #$0E
    sta $8000
    lda #<CYCLES
    sta $A000
    lda #$0F
    sta $8000
    lda #>CYCLES
    sta $A000
    lda #$0D
    sta $8000
    lda #$81                ; counting, and its IRQ
    sta $A000
    rts

map_irq:
    lda #$0D
    sta $8000
    lda #0
    sta $A000
    lda #BOTTOM
    jmp map_chr

.elseif MAPPER = 1

; Five writes, a bit each, low first: A to the register at ptr.
mmc1_write:
    ldy #0
    ldx #5
:   sta (ptr),y
    lsr
    dex
    bne :-
    rts

map_init:
    lda #$80
    sta $8000               ; reset
    lda #$00
    sta ptr
    lda #$80
    sta ptr + 1
    lda #%11110             ; 4 KB CHR, last PRG bank fixed, vertical
    jsr mmc1_write
    lda #$A0
    sta ptr + 1
    lda #0
    jsr mmc1_write          ; CHR 0
    lda #$E0
    sta ptr + 1
    lda #0
    jmp mmc1_write          ; PRG 0

map_chr:                    ; CHR 1: 4 KB at $1000
    pha
    lda #$C0
    sta ptr + 1
    pla
    pha
    lsr
    lsr
    jsr mmc1_write
    pla
    and #3
    asl
    asl
    ora #$10
    rts

.elseif MAPPER = 28

map_init:
    lda #$80                ; mode: vertical, 32 KB of PRG
    sta $5000
    ldy #$02
    tya
    sta identity,y
    lda #$81                ; the outer bank: the last
    sta $5000
    ldy #$FF
    tya
    sta identity,y
    lda #$01                ; the inner: 0
    sta $5000
    ldy #$00
    tya
    sta identity,y
    lda #$00                ; and the CHR bank's register left chosen
    sta $5000
    rts

map_chr:                    ; 8 KB at $0000
    pha
    lsr
    lsr
    lsr
    tay
    tya
    sta identity,y          ; no bus conflict: the ROM there has the same
    pla
    and #7
    asl
    asl
    rts

.elseif MAPPER = 5

map_init:
    lda #3
    sta $5100               ; PRG in 8 KB banks
    sta $5101               ; CHR in 1 KB banks
    lda #2
    sta $5104               ; ExRAM as RAM
    lda #$44
    sta $5105               ; vertical
    lda #$80
    sta $5114
    lda #$81
    sta $5115
    lda #$82
    sta $5116
    lda #0
    sta $5130
    sta $5200
    sta $5204
    ldx #7                  ; $5120 to $5127: 0 to 7
:   txa
    sta $5120,x
    dex
    bpl :-
    rts

map_chr:                    ; $5124: 1 KB at $1000
    sta $5124
    lda #$10
    rts

.else
.error "MAPPER: 1, 4, 5, 28, 64, 69 or 118"
.endif

.segment "RODATA"
; rows 6, 10 (above line 128) and 18, 22 (below)
square_rows: .byte <($2000 + 6 * 32), <($2000 + 10 * 32), <($2000 + 18 * 32), <($2000 + 22 * 32)
square_high: .byte >($2000 + 6 * 32), >($2000 + 10 * 32), >($2000 + 18 * 32), >($2000 + 22 * 32)
attribute_rows: .byte $C0 + 8 * (6 / 4), $C0 + 8 * (10 / 4), $C0 + 8 * (18 / 4), $C0 + 8 * (22 / 4)
palettes:
    .byte $0F, $0F, $0F, $0F
    .byte $0F, GREEN, GREEN, GREEN
    .byte $0F, RED, RED, RED
    .byte $0F, $0F, $0F, $0F
    .byte $0F, $0F, $0F, $0F
    .byte $0F, $0F, $0F, $0F
    .byte $0F, $0F, $0F, $0F
    .byte $0F, $0F, $0F, $0F

.if MAPPER = 28
.align 256
identity:
    .repeat 256, i
    .byte i
    .endrepeat
.endif

.segment "VECTORS"
    .word nmi, reset, irq
