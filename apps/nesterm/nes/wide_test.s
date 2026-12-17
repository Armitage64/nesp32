; The 80-column test: still screens of text 3 pixels wide (80 columns) and
; 4 (60), monochrome, drawn by tools/wide_test.py, to judge whether they can
; be read on a television (composite) and by RGB. No nesp32 is needed.
;
; Controller 1: Left and Right the picture (a menu, a message, art, the
; character set), A its width (80 or 60 columns), Select
; the text's colour (white, grey, green, amber).
;
; MMC5, as NESterm: every place of the nametable its own tile, through the
; extended attributes. Place i (0 to 959) is tile i & 255 of 4 KB page
; i / 256, so the nametable and ExRAM never change, and a screen is its
; 960 tiles, copied from its 8 KB bank of PRG into CHR RAM with the
; picture off (some 7 frames). Screen (and bank) = picture * 4 + mode. A tile's second plane is 0: the text is
; colour 1 of palette 0.

PPUCTRL   = $2000
PPUMASK   = $2001
PPUSTATUS = $2002
PPUSCROLL = $2005
PPUADDR   = $2006
PPUDATA   = $2007
JOY1      = $4016

PICTURES  = 4
MODES     = 2                   ; 80 columns, 60 columns
SHOW      = %00001010           ; the background, its left column too

BUTTON_A      = $80
BUTTON_SELECT = $20
BUTTON_LEFT   = $02
BUTTON_RIGHT  = $01

.segment "HEADER"
    .byte "NES", $1A
    .byte 8                     ; 128 KB of PRG
    .byte 0                     ; no CHR ROM
    .byte $51                   ; mapper 5, vertical
    .byte $08                   ; NES 2.0
    .byte 0, 0
    .byte 0                     ; no PRG RAM
    .byte $09                   ; CHR RAM: 64 << 9, 32 KB
    .byte 0, 0, 0, 0

.segment "ZEROPAGE"
frames:  .res 1
shown:   .res 1                 ; 0 while a screen is copied: the NMI leaves the PPU alone
dirty:   .res 1                 ; the palette to be written in the next vblank
screen:  .res 1
colour:  .res 1
pad:     .res 1
last:    .res 1
ptr:     .res 2
count:   .res 2

.segment "SCREENS"
    .incbin "wide_test.bin"     ; 8 KB a screen: its 960 tiles' first planes

.segment "CODE"

reset:
    sei
    cld
    ldx #$FF
    txs
    inx
    stx PPUCTRL
    stx PPUMASK
    txa
:   sta $00,x                   ; zero page cleared
    inx
    bne :-
    lda #$40
    sta $4017
    stx $4010
    bit PPUSTATUS
:   bit PPUSTATUS
    bpl :-
:   bit PPUSTATUS
    bpl :-

    lda #3
    sta $5100                   ; PRG in 8 KB banks
    sta $5101                   ; CHR in 1 KB banks
    lda #2
    sta $5104                   ; ExRAM as RAM, for now
    lda #$44
    sta $5105                   ; vertical
    lda #$80
    sta $5114
    lda #$FF
    sta $5117                   ; the last bank at $E000, as at power-on
    lda #0
    sta $5130
    sta $5200
    sta $5204

    ; ExRAM: place i's page, i / 256, palette 0
    lda #$00
    sta ptr
    lda #$5C
    sta ptr + 1
    ldx #0
@exram:
    txa
    ldy #0
:   sta (ptr),y
    iny
    bne :-
    inc ptr + 1
    inx
    cpx #4
    bne @exram

    ; the nametable: place i, tile i & 255; the attributes 0
    lda #$20
    sta PPUADDR
    lda #$00
    sta PPUADDR
    ldy #3
    ldx #0
:   stx PPUDATA
    inx
    bne :-
    dey
    bne :-
:   stx PPUDATA                 ; the last 192 places
    inx
    cpx #192
    bne :-
    lda #0
    ldx #64
:   sta PPUDATA
    dex
    bne :-

    lda #1
    sta $5104                   ; ExRAM the extended attributes

    lda #0
    sta screen
    sta colour
    lda #$80
    sta PPUCTRL                 ; NMI on
    jsr load

main:
    lda frames
:   cmp frames
    beq :-
    jsr read_pad
    lda pad
    eor last
    and pad                     ; pressed since the last frame
    ldx pad
    stx last
    tax
    and #BUTTON_SELECT
    beq :+
    lda colour
    clc
    adc #1
    and #3
    sta colour
    lda #1
    sta dirty
:   txa
    and #BUTTON_A
    beq @not_a
    lda screen                  ; the next mode
    and #3
    clc
    adc #1
    cmp #MODES
    bcc :+
    lda #0
:   sta count
    lda screen
    and #<~3
    ora count
    sta screen
    jsr load
    jmp main
@not_a:
    txa
    and #BUTTON_RIGHT
    beq :+
    lda screen
    clc
    adc #4
    and #PICTURES * 4 - 1
    sta screen
    jsr load
    jmp main
:   txa
    and #BUTTON_LEFT
    beq main
    lda screen
    sec
    sbc #4
    and #PICTURES * 4 - 1
    sta screen
    jsr load
    jmp main

; Controller 1 into pad: A in bit 7 to Right in bit 0.
read_pad:
    lda #1
    sta JOY1
    lda #0
    sta JOY1
    ldx #8
:   lda JOY1
    lsr
    rol pad
    dex
    bne :-
    rts

; The screen's tiles copied into CHR RAM, the picture off.
load:
    lda #0
    sta shown
    lda frames                  ; a frame in which the NMI did nothing: in its vblank now
:   cmp frames
    beq :-
    lda #0
    sta PPUMASK
    lda screen
    ora #$80
    sta $5114                   ; its bank at $8000
    lda #$00
    sta ptr
    lda #$80
    sta ptr + 1
    lda #0                      ; tiles 0 to 511: 1 KB banks 0 to 7 at $0000
    jsr banks
    lda #<512
    sta count
    lda #>512
    sta count + 1
    jsr copy
    lda #8                      ; tiles 512 to 959: banks 8 to 15
    jsr banks
    lda #<448
    sta count
    lda #>448
    sta count + 1
    jsr copy
    lda #1
    sta dirty
    sta shown
    rts

; $5120 to $5127: banks A to A + 7; the PPU's address $0000.
banks:
    ldx #0
:   sta $5120,x
    clc
    adc #1
    inx
    cpx #8
    bne :-
    lda #$00
    sta PPUADDR
    sta PPUADDR
    rts

; count tiles from ptr: 8 bytes of their first plane, 8 of 0.
copy:
@tile:
    ldy #0
:   lda (ptr),y
    sta PPUDATA
    iny
    cpy #8
    bne :-
    lda #0
    ldy #8
:   sta PPUDATA
    dey
    bne :-
    lda ptr
    clc
    adc #8
    sta ptr
    bcc :+
    inc ptr + 1
:   lda count
    bne :+
    dec count + 1
:   dec count
    lda count
    ora count + 1
    bne @tile
    rts

nmi:
    pha
    txa
    pha
    inc frames
    lda shown
    beq @done
    lda dirty
    beq @scroll
    lda #0
    sta dirty
    lda #$3F
    sta PPUADDR
    lda #$00
    sta PPUADDR
    lda #$0F
    sta PPUDATA
    ldx colour
    lda colours,x
    sta PPUDATA
    sta PPUDATA
    sta PPUDATA
@scroll:
    bit PPUSTATUS
    lda #0
    sta PPUSCROLL
    sta PPUSCROLL
    lda #$80
    sta PPUCTRL
    lda #SHOW
    sta PPUMASK
@done:
    pla
    tax
    pla
irq:
    rti

.segment "RODATA"
colours: .byte $30, $10, $2A, $27   ; white, grey, green, amber

.segment "VECTORS"
    .word nmi, reset, irq
