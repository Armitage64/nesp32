; mmc5test: does a cartridge's MMC5 do what an AxROM game moved to it
; needs (R.C. Pro-Am II's netplay ROM, apps/rcproam2/PLAN.md)? CHR RAM,
; one-screen nametables switched mid-frame, 32 KB of PRG switched at once,
; PRG RAM. README.md has what each cartridge was seen to do.
;
; Every 8 KB of the ROM has this same code, at $E000 when it is there, so
; a switch leaves the code where it was, whichever bank a cartridge starts
; in. The first byte of each 8 KB is its number, which the PRG tests read
; back (mk.py puts them there).
;
; The screen: blue once the set-up is done, then yellow while CHR RAM is
; tested (there is no font before it). After that, white text on teal:
; each test's name and "..." while it runs, then PASS or FAIL, so a ROM
; that stops shows where. At the end the backdrop is green when all passed
; and red when any failed, and the bottom part of the screen is drawn from
; the other nametable, switched to by the scanline IRQ: if it can be read,
; the mid-frame switch works.
;
; MMC5's 32 KB PRG mode (mode 0) is not tested: the EverDrive N8 replica
; this was tried on stops in it. 32 KB is tested as mode 1's two writes.

PPUCTRL   = $2000
PPUMASK   = $2001
PPUSTATUS = $2002
PPUSCROLL = $2005
PPUADDR   = $2006
PPUDATA   = $2007

MMC5_PRG_MODE  = $5100
MMC5_CHR_MODE  = $5101
MMC5_RAM_P1    = $5102
MMC5_RAM_P2    = $5103
MMC5_EXRAM     = $5104
MMC5_NT        = $5105
MMC5_RAM_BANK  = $5113
MMC5_PRG8      = $5114
MMC5_PRGA      = $5115
MMC5_PRGC      = $5116
MMC5_PRGE      = $5117
MMC5_CHR_SPR7  = $5127
MMC5_CHR_BG3   = $512B
MMC5_CHR_HI    = $5130
MMC5_SPLIT     = $5200
MMC5_IRQ_LINE  = $5203
MMC5_IRQ_STAT  = $5204
MMC5_MUL_A     = $5205
MMC5_MUL_B     = $5206
EXRAM          = $5C00

NT_ALL_A  = $00         ; $5105: all four nametables from CIRAM's first page
NT_ALL_B  = $55         ; all from its second
NT_VERT   = $44         ; A B A B

GREEN     = $2A
RED       = $16

; The backdrop: blue once the set-up is done, yellow during the CHR RAM
; test (before there is a font to print with), teal behind the text after.
STAGE_START = $11
STAGE_CHR   = $28
STAGE_RUN   = $0C

.segment "ZEROPAGE"
ptr:      .res 2
fails:    .res 1
row:      .res 1
tmp:      .res 1
tmp2:     .res 1
nmis:     .res 1
irqs:     .res 1
result:   .res 1        ; 0 pass, else fail

.segment "ID"
          .byte 0       ; this 8 KB's number: mk.py writes it

; One test, on the screen as it runs. ppu: 1 when the test uses the PPU,
; which it can only with the picture off.
.macro RUN name, routine, ppu
    ldx #<name
    ldy #>name
    jsr begin_line
  .if ppu
    jsr hide
  .endif
    jsr routine
    pha
  .if ppu = 0
    jsr hide
  .endif
    pla
    jsr end_line
.endmacro

.segment "CODE"

reset:
    sei
    cld
    ldx #$FF
    txs
    ; The set-up of an MMC5 test ROM that an EverDrive N8 replica is seen
    ; to run, in its order: picture off, IRQs off (the APU's, the DMC's,
    ; MMC5's scanline and PCM ones), 8 KB PRG mode 3 with $5117 = $FF. Ours
    ; went straight to 32 KB mode 0 at first and never started there.
    inx
    stx PPUCTRL
    stx PPUMASK
    stx $5010           ; MMC5 PCM: no IRQ
    stx MMC5_IRQ_STAT
    stx $4010           ; DMC: no IRQ
    lda #$40
    sta $4017           ; APU frame counter: no IRQ
    bit PPUSTATUS
:   bit PPUSTATUS
    bpl :-
:   bit PPUSTATUS
    bpl :-

    lda #$FF
    sta MMC5_PRGE
    lda #3
    sta MMC5_PRG_MODE
    lda #0
    sta $5010
    sta MMC5_SPLIT
    sta MMC5_IRQ_STAT
    sta MMC5_NT
    sta MMC5_CHR_HI
    sta MMC5_RAM_BANK
    sta $5015           ; MMC5 sound off
    sta $4015
    ; CHR: 4 KB mode, as that ROM has it; the two halves of the 8 KB of
    ; CHR RAM at $0000 and $1000 (with 8x8 sprites, the $5120-$5127 set
    ; is the one used).
    lda #1
    sta MMC5_CHR_MODE
    lda #0
    sta $5123
    sta MMC5_CHR_BG3
    lda #1
    sta MMC5_CHR_SPR7
    ; ExRAM as plain RAM; PRG ROM at $8000-$DFFF.
    lda #2
    sta MMC5_EXRAM
    lda #$80
    sta MMC5_PRG8
    lda #$81
    sta MMC5_PRGA
    lda #$82
    sta MMC5_PRGC
    ; PRG RAM writable, its first 8 KB at $6000.
    lda #2
    sta MMC5_RAM_P1
    lda #1
    sta MMC5_RAM_P2

    lda #0
    sta fails
    sta nmis
    sta irqs

    ; Before the font is in, the only sign is the backdrop: blue once the
    ; set-up is done, yellow during the CHR RAM test. A ROM that stops
    ; there stays that colour.
    lda #STAGE_START
    jsr stage
    lda #STAGE_CHR
    jsr stage
    jsr test_chr_ram
    pha
    jsr clear_nametables
    lda #2
    sta row
    ldx #<s_title
    ldy #>s_title
    jsr print_line_plain
    inc row
    ; White text on teal from here on, the picture on while each test
    ; runs: its name and "..." first, PASS or FAIL after. A ROM that stops
    ; shows the test it stopped in with its "..." still there.
    jsr run_palette
    pla
    ldx #<s_chr
    ldy #>s_chr
    jsr report

    RUN s_nt,    test_nametables, 1
    RUN s_ram,   test_prg_ram,    0
    RUN s_exram, test_exram,      0
    RUN s_mul,   test_multiply,   0
    RUN s_chr8,  test_chr8,       1
    RUN s_prg8,  test_prg8,       0
    RUN s_prg16, test_prg16,      0
    RUN s_prg32, test_prg32x2,    0
    RUN s_kept,  test_ram_kept,   0

    ; The bottom of the screen, in the other nametable.
    lda #NT_ALL_B
    sta MMC5_NT
    lda #19
    sta row
    ldx #<s_b1
    ldy #>s_b1
    jsr print_line_plain
    ldx #<s_b2
    ldy #>s_b2
    jsr print_line_plain
    ldx #<s_b3
    ldy #>s_b3
    jsr print_line_plain
    lda #NT_ALL_A
    sta MMC5_NT

    ; The scanline IRQ, with the picture on: it switches to the other
    ; nametable from line 140 on. Count its IRQs over 60 frames.
    jsr set_palette
    lda #140
    sta MMC5_IRQ_LINE
    lda #$80
    sta MMC5_IRQ_STAT
    lda #0
    sta irqs
    sta nmis
    lda #$80
    sta PPUCTRL
    jsr screen_on
    cli
:   lda nmis
    cmp #60
    bcc :-
    sei
    lda irqs
    sta tmp2
    ; 59 to 61 IRQs in 60 frames is a pass
    lda #1
    sta result
    lda tmp2
    cmp #59
    bcc :+
    cmp #62
    bcs :+
    lda #0
    sta result
:
    ; Picture off to print the result, then on for good.
    jsr wait_nmi
    lda #0
    sta PPUMASK
    lda #NT_ALL_A
    sta MMC5_NT
    lda #14             ; the line after the others, in A's part
    sta row
    lda result
    ldx #<s_irq
    ldy #>s_irq
    jsr report
    jsr print_count
    jsr set_palette
    jsr wait_nmi
    jsr screen_on
    cli
forever:
    jmp forever

; With the picture off: the name at row `row` and "...", then the picture
; on for two frames. Returns with it on. X/Y: the name.
begin_line:
    stx ptr
    sty ptr+1
    jsr row_addr
    jsr print_ptr
    ldx #<s_dots
    ldy #>s_dots
    stx ptr
    sty ptr+1
    jsr print_ptr
    jsr show
    jsr wait_vblank
    jsr wait_vblank
    rts

; With the picture off: A's result over the "...", and the next row.
end_line:
    sta tmp2
    lda row
    lsr a
    lsr a
    lsr a
    ora #$20
    sta tmp
    lda row
    asl a
    asl a
    asl a
    asl a
    asl a
    ora #22
    tax
    lda tmp
    jsr ppu_at
    lda tmp2
    beq :+
    inc fails
    ldx #<s_fail
    ldy #>s_fail
    jmp :++
:   ldx #<s_pass
    ldy #>s_pass
:   stx ptr
    sty ptr+1
    jsr print_ptr
    inc row
    rts

wait_vblank:
    bit PPUSTATUS
:   bit PPUSTATUS
    bpl :-
    rts

; The picture on at the next vblank, from the top of nametable $2000.
show:
    jsr wait_vblank
    lda #0
    sta PPUADDR
    sta PPUADDR
    sta PPUSCROLL
    sta PPUSCROLL
    sta PPUCTRL
    lda #$0A
    sta PPUMASK
    rts

; The picture off at the next vblank.
hide:
    jsr wait_vblank
    lda #0
    sta PPUMASK
    rts

; Teal backdrop, white text.
run_palette:
    lda #$3F
    ldx #$00
    jsr ppu_at
    lda #STAGE_RUN
    sta PPUDATA
    lda #$30
    sta PPUDATA
    sta PPUDATA
    sta PPUDATA
    lda #0
    sta PPUADDR
    sta PPUADDR
    rts

; A: the backdrop colour, shown while the picture is off.
stage:
    pha
    bit PPUSTATUS
    lda #$3F
    sta PPUADDR
    lda #$00
    sta PPUADDR
    pla
    sta PPUDATA
    lda #$00            ; the address off the palette, so $3F00 is shown
    sta PPUADDR
    sta PPUADDR
    rts

; PRG back to the set-up's: mode 3, $5114-$5117 = $80 $81 $82 $FF.
prg_home:
    lda #$FF
    sta MMC5_PRGE
    lda #3
    sta MMC5_PRG_MODE
    lda #$80
    sta MMC5_PRG8
    lda #$81
    sta MMC5_PRGA
    lda #$82
    sta MMC5_PRGC
    rts

; CHR in 8 KB mode 0: one 8 KB bank, 0, at $0000-$1FFF. The font and the
; pattern written in 4 KB mode must read back at $0000 and $1000.
test_chr8:
    lda #0
    sta result
    sta MMC5_CHR_MODE
    sta MMC5_CHR_SPR7
    sta MMC5_CHR_BG3
    lda #$00
    sta PPUADDR
    sta PPUADDR
    lda PPUDATA
    ldx #0
:   lda PPUDATA
    cmp font,x
    beq :+
    inc result
:   inx
    bne :--
    lda #$10
    sta PPUADDR
    lda #$00
    sta PPUADDR
    lda PPUDATA
:   txa
    eor #$A5
    sta tmp
    lda PPUDATA
    cmp tmp
    beq :+
    inc result
:   inx
    bne :--
    ; back to 4 KB mode
    lda #1
    sta MMC5_CHR_MODE
    lda #0
    sta $5123
    sta MMC5_CHR_BG3
    lda #1
    sta MMC5_CHR_SPR7
    lda result
    rts

; --- the tests: each returns A = 0 pass, else fail ---------------------

; CHR RAM: the font into pattern table 0 and read back; a pattern into
; pattern table 1 and read back.
test_chr_ram:
    lda #$00
    sta PPUADDR
    sta PPUADDR
    ldx #0
:   lda font,x
    sta PPUDATA
    inx
    bne :-
:   lda font+$100,x
    sta PPUDATA
    inx
    bne :-
:   lda font+$200,x
    sta PPUDATA
    inx
    bne :-
:   lda font+$300,x
    sta PPUDATA
    inx
    bne :-
    lda #$10
    sta PPUADDR
    lda #$00
    sta PPUADDR
:   txa
    eor #$A5
    sta PPUDATA
    inx
    bne :-
    ; read back
    lda #0
    sta result
    lda #$00
    sta PPUADDR
    sta PPUADDR
    lda PPUDATA         ; the PPU's read buffer
    ldx #0
:   lda PPUDATA
    cmp font,x
    beq :+
    inc result
:   inx
    bne :--
    lda #$10
    sta PPUADDR
    lda #$00
    sta PPUADDR
    lda PPUDATA
:   txa
    eor #$A5
    sta tmp
    lda PPUDATA
    cmp tmp
    beq :+
    inc result
:   inx
    bne :--
    lda result
    rts

; One-screen nametables by $5105: a byte written with all from A, another
; with all from B, each read back under each; and A B A B.
test_nametables:
    lda #0
    sta result
    lda #NT_ALL_A
    sta MMC5_NT
    lda #$23
    ldx #$C0
    jsr ppu_at
    lda #$11
    sta PPUDATA
    lda #NT_ALL_B
    sta MMC5_NT
    lda #$23
    ldx #$C0
    jsr ppu_at
    lda #$22
    sta PPUDATA
    ; all A: $23C0 and $27C0 are A's
    lda #NT_ALL_A
    sta MMC5_NT
    lda #$23
    jsr read_at_c0
    cmp #$11
    beq :+
    inc result
:   lda #$27
    jsr read_at_c0
    cmp #$11
    beq :+
    inc result
    ; all B
:   lda #NT_ALL_B
    sta MMC5_NT
    lda #$23
    jsr read_at_c0
    cmp #$22
    beq :+
    inc result
:   lda #$2B
    jsr read_at_c0
    cmp #$22
    beq :+
    inc result
    ; A B A B: $27C0 is B's
:   lda #NT_VERT
    sta MMC5_NT
    lda #$27
    jsr read_at_c0
    cmp #$22
    beq :+
    inc result
:   ; put the attribute bytes back, in both
    lda #NT_ALL_B
    sta MMC5_NT
    lda #$23
    ldx #$C0
    jsr ppu_at
    lda #0
    sta PPUDATA
    lda #NT_ALL_A
    sta MMC5_NT
    lda #$23
    ldx #$C0
    jsr ppu_at
    lda #0
    sta PPUDATA
    lda result
    rts

read_at_c0:
    ldx #$C0
    jsr ppu_at
    lda PPUDATA
    lda PPUDATA
    rts

; 32 KB banks the way the N8 can: mode 1, $5115 then $5117, each 32 KB
; bank in turn. The $5117 write swaps $C000-$FFFF under this code, as the
; game's own switch would (its stub is the same in every bank, as this
; code is). The four 8 KB must be 4b to 4b+3.
test_prg32x2:
    lda #0
    sta result
    lda #1
    sta MMC5_PRG_MODE
    ldx #0
@bank:
    txa
    asl a
    asl a
    sta tmp             ; 4b
    ora #$80
    sta MMC5_PRGA
    clc
    adc #2
    sta MMC5_PRGE
    lda $8000
    cmp tmp
    bne @bad
    inc tmp
    lda $A000
    cmp tmp
    bne @bad
    inc tmp
    lda $C000
    cmp tmp
    bne @bad
    inc tmp
    lda $E000
    cmp tmp
    beq @next
@bad:
    inc result
@next:
    inx
    cpx #8
    bne @bank
    jsr prg_home
    lda result
    rts

; Mode 1: 16 KB at $8000 by $5115, each in turn; $C000 kept on this code.
test_prg16:
    lda #0
    sta result
    lda #1
    sta MMC5_PRG_MODE
    lda #$FF
    sta MMC5_PRGE
    ldx #0
@bank:
    txa
    asl a
    sta tmp             ; 2b
    ora #$80
    sta MMC5_PRGA
    lda $8000
    cmp tmp
    bne @bad
    inc tmp
    lda $A000
    cmp tmp
    beq @next
@bad:
    inc result
@next:
    inx
    cpx #16
    bne @bank
    jsr prg_home
    lda result
    rts

; Mode 3: 8 KB at $8000 by $5114, each in turn.
test_prg8:
    lda #0
    sta result
    lda #3
    sta MMC5_PRG_MODE
    lda #$FF
    sta MMC5_PRGE
    ldx #0
@bank:
    txa
    ora #$80            ; ROM
    sta MMC5_PRG8
    cpx $8000
    beq :+
    inc result
:   inx
    cpx #32
    bne @bank
    jsr prg_home
    lda result
    rts

; PRG RAM: all 8 KB at $6000 written and read back.
test_prg_ram:
    lda #0
    sta result
    lda #$00
    sta ptr
    lda #$60
    sta ptr+1
@wpage:
    ldy #0
:   tya
    eor ptr+1
    eor #$5A
    sta (ptr),y
    iny
    bne :-
    inc ptr+1
    lda ptr+1
    cmp #$80
    bne @wpage
    lda #$60
    sta ptr+1
@rpage:
    ldy #0
:   tya
    eor ptr+1
    eor #$5A
    cmp (ptr),y
    beq :+
    inc result
:   iny
    bne :--
    inc ptr+1
    lda ptr+1
    cmp #$80
    bne @rpage
    lda result
    rts

; PRG RAM kept over bank switches in each mode.
test_ram_kept:
    lda #0
    sta result
    lda #$C3
    sta $6123
    lda #$3C
    sta $7FFE
    lda #1
    sta MMC5_PRG_MODE
    lda #$84
    sta MMC5_PRGA
    lda #3
    sta MMC5_PRG_MODE
    lda #$85
    sta MMC5_PRG8
    lda #1              ; and 32 KB by two writes in mode 1 (no mode 0: the
    sta MMC5_PRG_MODE   ; N8 stops in it)
    lda #$88
    sta MMC5_PRGA
    lda #$8A
    sta MMC5_PRGE
    jsr prg_home
    lda $6123
    cmp #$C3
    beq :+
    inc result
:   lda $7FFE
    cmp #$3C
    beq :+
    inc result
:   lda result
    rts

; ExRAM as RAM: 1 KB at $5C00.
test_exram:
    lda #0
    sta result
    lda #<EXRAM
    sta ptr
    lda #>EXRAM
    sta ptr+1
    ldx #4
@w: ldy #0
:   tya
    eor ptr+1
    sta (ptr),y
    iny
    bne :-
    inc ptr+1
    dex
    bne @w
    lda #>EXRAM
    sta ptr+1
    ldx #4
@r: ldy #0
:   tya
    eor ptr+1
    cmp (ptr),y
    beq :+
    inc result
:   iny
    bne :--
    inc ptr+1
    dex
    bne @r
    lda result
    rts

; The multiplier: 13 x 11 = 143, 255 x 255 = 65025.
test_multiply:
    lda #0
    sta result
    lda #13
    sta MMC5_MUL_A
    lda #11
    sta MMC5_MUL_B
    lda MMC5_MUL_A
    cmp #143
    beq :+
    inc result
:   lda MMC5_MUL_B
    beq :+
    inc result
:   lda #$FF
    sta MMC5_MUL_A
    sta MMC5_MUL_B
    lda MMC5_MUL_A
    cmp #$01
    beq :+
    inc result
:   lda MMC5_MUL_B
    cmp #$FE
    beq :+
    inc result
:   lda result
    rts

; --- the screen -----------------------------------------------------------

; A = high byte, X = low: the PPU's address.
ppu_at:
    bit PPUSTATUS
    sta PPUADDR
    stx PPUADDR
    rts

clear_nametables:
    lda #NT_ALL_A
    jsr clear_one
    lda #NT_ALL_B
    jsr clear_one
    lda #NT_ALL_A
    sta MMC5_NT
    rts
clear_one:
    sta MMC5_NT
    lda #$20
    ldx #$00
    jsr ppu_at
    lda #0              ; tile 0: a space
    ldy #4
    ldx #0
:   sta PPUDATA
    inx
    bne :-
    dey
    bne :-
    rts

; The PPU address of column 2 of row `row`, in $2000.
row_addr:
    lda row
    lsr a
    lsr a
    lsr a
    ora #$20
    sta tmp
    lda row
    asl a
    asl a
    asl a
    asl a
    asl a
    ora #2
    tax
    lda tmp
    jmp ppu_at

; X/Y: a string ending in 0, printed at the start of row `row`.
print_line_plain:
    stx ptr
    sty ptr+1
    jsr row_addr
    jsr print_ptr
    inc row
    rts

print_ptr:
    ldy #0
:   lda (ptr),y
    beq :+
    sec
    sbc #32
    sta PPUDATA
    iny
    bne :-
:   rts

; A: the test's result; X/Y its name. One line: the name, then PASS or FAIL.
report:
    sta tmp2
    stx ptr
    sty ptr+1
    jsr row_addr
    jsr print_ptr
    lda tmp2
    beq :+
    inc fails
    ldx #<s_fail
    ldy #>s_fail
    jmp :++
:   ldx #<s_pass
    ldy #>s_pass
:   stx ptr
    sty ptr+1
    jsr print_ptr
    inc row
    rts

; The IRQs counted, after the line above: " N/60".
print_count:
    dec row
    lda row
    lsr a
    lsr a
    lsr a
    ora #$20
    sta tmp
    lda row
    asl a
    asl a
    asl a
    asl a
    asl a
    ora #26
    tax
    lda tmp
    jsr ppu_at
    lda irqs
    jsr print_dec
    lda #'/' - 32
    sta PPUDATA
    lda #'6' - 32
    sta PPUDATA
    lda #'0' - 32
    sta PPUDATA
    inc row
    rts

; A: printed in decimal, 3 digits.
print_dec:
    ldx #0
:   cmp #100
    bcc :+
    sbc #100
    inx
    bne :-
:   pha
    txa
    clc
    adc #'0' - 32
    sta PPUDATA
    pla
    ldx #0
:   cmp #10
    bcc :+
    sbc #10
    inx
    bne :-
:   pha
    txa
    clc
    adc #'0' - 32
    sta PPUDATA
    pla
    clc
    adc #'0' - 32
    sta PPUDATA
    rts

set_palette:
    lda #$3F
    ldx #$00
    jsr ppu_at
    lda fails
    beq :+
    lda #RED
    bne :++
:   lda #GREEN
:   sta PPUDATA
    lda #$30            ; white text
    sta PPUDATA
    sta PPUDATA
    sta PPUDATA
    rts

screen_on:
    bit PPUSTATUS
    lda #0
    sta PPUSCROLL
    sta PPUSCROLL
    lda #$80
    sta PPUCTRL
    lda #$0A            ; background on, left column too
    sta PPUMASK
    rts

wait_nmi:
    lda nmis
:   cmp nmis
    beq :-
    rts

nmi:
    pha
    lda #NT_ALL_A       ; the top of the frame from A
    sta MMC5_NT
    bit PPUSTATUS
    lda #0
    sta PPUSCROLL
    sta PPUSCROLL
    inc nmis
    pla
    rti

irq:
    pha
    lda MMC5_IRQ_STAT   ; acknowledges it
    lda #NT_ALL_B       ; the rest of the frame from B
    sta MMC5_NT
    inc irqs
    pla
    rti

s_title: .asciiz "MMC5 CHECK FOR NESP32"
s_chr:   .asciiz "CHR RAM WRITE/READ  "
s_chr8:  .asciiz "CHR 8K MODE 0       "
s_nt:    .asciiz "ONE-SCREEN $5105    "
s_prg32: .asciiz "PRG 32K BY MODE 1   "
s_prg16: .asciiz "PRG 16K MODE 1      "
s_prg8:  .asciiz "PRG 8K MODE 3       "
s_ram:   .asciiz "PRG RAM 8K          "
s_kept:  .asciiz "RAM KEPT OVER BANKS "
s_exram: .asciiz "EXRAM AS RAM        "
s_mul:   .asciiz "MULTIPLIER          "
s_irq:   .asciiz "SCANLINE IRQ "
s_pass:  .asciiz "PASS"
s_dots:  .asciiz "..."
s_fail:  .asciiz "FAIL"
s_b1:    .asciiz "THIS PART IS NAMETABLE B:"
s_b2:    .asciiz "IF YOU CAN READ IT, THE"
s_b3:    .asciiz "MID-FRAME SWITCH WORKS."

font:
    .incbin "font.chr"

.segment "VECTORS"
    .word nmi, reset, irq
