; NESterm: a terminal for bulletin boards, on a NES with a nesp32 on
; controller port 2 (apps/nesterm/PLAN.md).
;
; The nesp32's TERM service has the terminal, 40 by 25 characters of 6 by
; 8 pixels, and a copy of what this console's screen shows; once a frame
; this asks it for the next batch (WRITES). A batch is mostly groups: four
; characters' codes, which this draws from its font into the three tiles
; they share, in CHR RAM. The rest of a batch is writes to the PPU, the
; scroll and the cursor.
;
; A frame:
;
;   vblank     the NMI copies the sprites, then makes the batch drawn last
;              frame: its tiles, names and other writes from the page
;              drawn; then the scroll
;   the top    the batch that came last frame is drawn into that page
;              (draw), then the main loop waits for sprite 0's hit, on
;              the last line of the top rows of text, and changes the
;              background's pattern table there for the rows below (split)
;   the rest   one exchange with the nesp32 (link). If it runs late, the
;              next NMI ends it, and it is asked for again
;
; With no hit (the nesp32 has not yet sent the mark sprite 0 hits), the
; wait gives up, and the exchange asks for a smaller batch, which fits in
; what is left of the frame.
;
; Phase 1b of the plan: the screen, drawn by the console, with the demo
; text the nesp32 types and what is typed on its Bluetooth keyboard. No
; connection yet.

PPUCTRL   = $2000
PPUMASK   = $2001
PPUSTATUS = $2002
OAMADDR   = $2003
PPUSCROLL = $2005
PPUADDR   = $2006
PPUDATA   = $2007
APU_DMC   = $4010
OAMDMA    = $4014
APU_STATUS = $4015
JOY1      = $4016
JOY2      = $4017
APU_FRAME = $4017               ; writes; reads are JOY2

FRAME_IRQ_INHIBIT = $40
PPUCTRL_TOP    = $88            ; NMI on, sprites from $1000, background from $0000
PPUCTRL_BOTTOM = $98            ; the same, background from $1000: the rows below the split
PPUCTRL_DOWN   = $04            ; PPUDATA steps 32: a nametable's column
PPUMASK_ON     = $1E            ; background and sprites, the left column included
OUT0_MARK      = $01
BACKGROUND     = $02            ; the colour until the nesp32's palette comes (term.c's)
SPRITE_BEHIND  = $20
SPRITE_NONE    = $FF
BLINK          = $10            ; the cursor is on for 16 frames and off for 16

.ifndef ROOM
ROOM       = 36                 ; bytes a batch may have: its exchange fits after the split, with the nesp32 answering in up to 1 ms (simulated)
.endif
.ifndef WORK
WORK       = 4                  ; groups' writes a vblank takes after the sprites' DMA (TERM_WORK_*): 5 ended 87 cycles before its end (simulated)
.endif
GROUP_BYTES = 36                ; a group drawn: its kind, three tiles' addresses and 8 bytes, its names' address and 3 names
ROOM_SHORT = 20                 ; with no split, the exchange starts later: less
HELLO_EVERY = 30                ; frames between hellos until one is answered
SPLIT_TRIES = 6                 ; loops of 256 looks, 11 cycles each, for sprite 0's hit

.segment "HEADER"
    .byte "NES", $1A
    .byte 1                     ; 16 KB PRG
    .byte 0                     ; no CHR ROM: 8 KB of CHR RAM
    .byte $01, $00              ; mapper 0 (NROM), vertical mirroring
    .res 8, 0

NESP_RX_MASK = $3F
NESP_TX_MAX  = 9                ; a hello's, with two services
NESP_CRC_TABLE = 1
.define NESP_APP "NTRM"
NESP_APP_VERSION = 1

.include "nesp.inc"

.assert ROOM + 1 <= NESP_RX_MASK, error, "a batch fits the reply buffer"
.assert WORK * GROUP_BYTES + ROOM + 1 <= 256, error, "a batch drawn fits its page"
.assert ROOM <= NESP_TERM_ROOM_MAX, error, "a batch is no longer than TERM sends"
.assert NESP_TX_MAX >= NESP_HELLO_FIXED + 2, error, "the hello fits"

.segment "ZEROPAGE"
frame_count:  .res 1
served_frame: .res 1
mask:         .res 1            ; PPUMASK, written every NMI
greeted:      .res 1            ; the nesp32 has answered the hello: TERM is ours
hello_wait:   .res 1            ; frames until the next hello
applied:      .res 1            ; the last batch taken
staged:       .res 1            ; a batch is in nesp_reply, to be drawn
drawn:        .res 1            ; a batch is in the page drawn, for the NMI to make
room:         .res 1            ; what this frame's exchange asks for
missed:       .res 1            ; the last exchange brought no reply: perhaps too long a one
pad:          .res 1            ; controller 1's buttons, read in the NMI: for the settings screen
font_page:    .res 1            ; the font groups are drawn from (TERM_FONT_*), times its 8 pages
scroll_y:     .res 1            ; PPUSCROLL's Y: the ring's row at the top, times 8
cursor_y:     .res 1            ; the cursor sprite's Y when it shows
kind:         .res 1
; draw's
out:          .res 1            ; where in the page drawn the next run goes
from:         .res 1            ; where in nesp_reply the next code is
count:        .res 1            ; groups left in the run
layout:       .res 1            ; the group's place in the layout's tables
first_tile:   .res 1            ; the ring row's first tile number
tiles:        .res 2            ; its first tile's address in the run's pattern table
names:        .res 2            ; its first name's address: the nametable's column 1
glyph:        .res 8            ; the four characters' rows in the font, as pointers
tile:         .res 6            ; the three tiles' 8 bytes in the page drawn, as pointers
joined:       .res 1

oam = $0200                     ; sprites, copied to the PPU every NMI
HIT_SPRITE = oam                ; sprite 0, which the split waits on
CURSOR_SPRITE = oam + 4

.segment "DRAWN"
page:         .res 256          ; a batch drawn: runs as WRITES has them, a group as GROUP_BYTES, then END
END = $FF

.segment "CODE"

.proc reset
    sei
    cld
    ldx #FRAME_IRQ_INHIBIT
    stx APU_FRAME
    ldx #$FF
    txs
    inx
    stx PPUCTRL
    stx PPUMASK
    stx APU_DMC
    stx APU_STATUS
    lda #OUT0_MARK              ; the line to the nesp32 rests at mark
    sta JOY1
    bit PPUSTATUS
@vblank1:
    bit PPUSTATUS
    bpl @vblank1
    txa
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
@vblank2:
    bit PPUSTATUS
    bpl @vblank2
    jsr start_screen
    bit PPUSTATUS
    lda #PPUCTRL_TOP
    sta PPUCTRL
    ; fall through
.endproc

; Once a frame, starting right after the NMI. The loop compares with the
; last frame it served rather than waiting for a change: an NMI that cuts
; off a receive has already counted the new frame, and that frame still
; needs its turn. The tests skip the clock ahead whenever the CPU sits at
; main_wait with frame_count equal to served_frame.
main_loop:
main_wait:
    lda frame_count
    cmp served_frame
    beq main_wait
    sta served_frame
    jsr draw
    jsr split
    lda #ROOM_SHORT             ; no split, or the last exchange was lost: a short batch
    bcs @room
    ldx missed
    bne @room
    lda #ROOM
@room:
    sta room
    jsr link
    jsr blink
    jmp main_loop

; The cursor blinks: its sprite where the nesp32 put it, or none.
.proc blink
    lda frame_count
    and #BLINK
    beq @on
    lda #SPRITE_NONE
    bne @set
@on:
    lda cursor_y
@set:
    sta CURSOR_SPRITE
    rts
.endproc

; A blank PPU, with the background's colour, and the sprites: sprite 0 for
; the split, the cursor hidden. Nothing of the nesp32's is applied. The
; caller has rendering and the NMI off; the NMI turns rendering on.
.proc start_screen
    lda #0
    sta PPUMASK
    bit PPUSTATUS
    sta PPUADDR
    sta PPUADDR
    ldy #$2800 / 1024           ; 8 KB of tiles and both nametables, 1 KB a loop
    tax
@zero:
    sta PPUDATA
    sta PPUDATA
    sta PPUDATA
    sta PPUDATA
    inx
    bne @zero
    dey
    bne @zero
    lda #>$3F00
    sta PPUADDR
    lda #<$3F00
    sta PPUADDR
    lda #BACKGROUND
    sta PPUDATA

    lda #SPRITE_NONE
@hide:
    sta oam,x
    inx
    bne @hide
    lda #NESP_TERM_HIT_Y
    sta HIT_SPRITE
    lda #NESP_TERM_HIT_TILE
    sta HIT_SPRITE + 1
    lda #SPRITE_BEHIND          ; behind the mark it hits, which is lit
    sta HIT_SPRITE + 2
    lda #NESP_TERM_HIT_X
    sta HIT_SPRITE + 3
    lda #NESP_TERM_CURSOR_TILE
    sta CURSOR_SPRITE + 1
    lda #0
    sta CURSOR_SPRITE + 2
    sta applied
    sta staged
    sta drawn
    sta scroll_y
    sta font_page               ; TERM_FONT_UPPER, as the nesp32 takes a blank console to have
    lda #>page
    sta tile + 1
    sta tile + 3
    sta tile + 5
    lda #SPRITE_NONE
    sta cursor_y
    lda #PPUMASK_ON
    sta mask
    rts
.endproc

; A new hello was answered: the nesp32 starts the screen afresh, and takes
; the console to be blank.
.proc restart
    lda #0
    sta PPUCTRL
    jsr start_screen
    bit PPUSTATUS               ; no vblank pending to set the NMI off at once
    lda #PPUCTRL_TOP
    sta PPUCTRL
    rts
.endproc

; Hello until the nesp32 answers it, then a batch a frame.
.proc link
    lda greeted
    bne @writes
    lda hello_wait
    beq @hello
    dec hello_wait
    rts
@hello:
    lda #HELLO_EVERY
    sta hello_wait
    lda #NESP_SVC_TERM
    sta nesp_request + NESP_HELLO_FIXED
    lda #NESP_SVC_KBD
    sta nesp_request + NESP_HELLO_FIXED + 1
    ldy #2
    jsr nesp_hello
    bcs @done
    cmp #NESP_ST_OK
    beq @greeted
    cmp #NESP_ST_NO_SERVICE     ; only KBD missing is a nesp32 to use
    bne @done
    lda nesp_reply + 6
    cmp #1
    bne @done
    lda nesp_reply + 7
    cmp #NESP_SVC_KBD
    bne @done
@greeted:
    jsr restart
    lda #1
    sta greeted
@done:
    rts

@writes:
    lda staged                  ; the last is not drawn yet: it is in nesp_reply
    bne @done
    lda applied
    sta nesp_request
    lda room
    sta nesp_request + 1
    lda #WORK
    sta nesp_request + 2
    lda pad                     ; for the settings screen: Select, and moving in it
    sta nesp_request + 3
    lda #NESP_SVC_TERM
    ldx #NESP_TERM_WRITES
    ldy #4
    jsr nesp_call
    lda #0
    rol a                       ; carry: no reply
    sta missed
    bne @done
    lda nesp_status
    cmp #NESP_ST_OK
    bne @refused
    lda nesp_reply_len
    beq @done
    lda nesp_reply              ; the batch after the last made, or nothing new
    sec
    sbc applied
    cmp #1
    bne @done
    lda nesp_reply
    sta applied
    lda #1
    sta staged
    rts
@refused:                       ; the nesp32 was switched off and on, or lost us
    lda #0
    sta greeted
    sta hello_wait
    rts
.endproc

.proc nmi
    pha
    txa
    pha
    tya
    pha
    lda #0                      ; the sprites first: the batch's writes may go on to the vblank's end
    sta OAMADDR
    lda #>oam
    sta OAMDMA
    lda drawn
    beq @scroll
    jsr apply
    lda #0
    sta drawn
@scroll:
    bit PPUSTATUS
    lda #PPUCTRL_TOP
    sta PPUCTRL
    lda #0
    sta PPUSCROLL
    lda scroll_y
    sta PPUSCROLL
    lda mask
    sta PPUMASK
    inc frame_count
    ; Controller 1, by taking OUT0 low for the 8 reads: OUT0 is also the
    ; line to the nesp32, and rests at mark, which keeps the controller
    ; loading its buttons. The low pulse, some four bits at the link's
    ; rate, the nesp32's UART takes for a byte and its decoder passes over
    ; as noise; it is over long before the main loop's request. After the
    ; vblank's writes, so it costs them nothing.
    lda #0
    sta JOY1
.repeat 8
    lda JOY1
    lsr a
    rol pad
.endrepeat
    lda #OUT0_MARK
    sta JOY1
    nesp_nmi_hook
    pla
    tay
    pla
    tax
    pla
    rti
.endproc

; The batch drawn: its runs in the page, to END.
.proc apply
    bit PPUSTATUS               ; the address latch
    ldx #0
@run:
    lda page,x
    cmp #NESP_TERM_RUN_SCROLL
    bcs @special
    sta kind
    and #$3F
    sta PPUADDR
    lda page + 1,x
    sta PPUADDR
    lda #PPUCTRL_TOP
    bit kind
    bvc @across
    ora #PPUCTRL_DOWN
@across:
    sta PPUCTRL
    ldy page + 2,x
    bit kind
    bmi @fill
    inx
    inx
    inx
@copy:
    lda page,x
    sta PPUDATA
    inx
    dey
    bne @copy
    beq @run
@fill:
    lda page + 3,x
@fill_more:
    sta PPUDATA
    dey
    bne @fill_more
    inx
    inx
    inx
    inx
    bne @run
@special:
    cmp #NESP_TERM_RUN_GROUP
    beq @group
    cmp #NESP_TERM_RUN_CURSOR
    beq @cursor
    bcs @done                   ; END
    lda page + 1,x              ; the scroll: the ring's row at the top
    asl a
    asl a
    asl a
    sta scroll_y
    inx
    inx
    bne @run
@cursor:
    lda page + 1,x
    sta CURSOR_SPRITE + 3
    lda page + 2,x
    sta cursor_y
    inx
    inx
    inx
    bne @run
@done:
    rts

; A group: three tiles of 8 bytes, each at its own address, then the
; three names, unrolled.
@group:
    lda #PPUCTRL_TOP
    sta PPUCTRL
.repeat 3, t
    lda page + 1 + 10 * t,x
    sta PPUADDR
    lda page + 2 + 10 * t,x
    sta PPUADDR
  .repeat 8, i
    lda page + 3 + 10 * t + i,x
    sta PPUDATA
  .endrepeat
.endrepeat
    lda page + 31,x
    sta PPUADDR
    lda page + 32,x
    sta PPUADDR
.repeat 3, n
    lda page + 33 + n,x
    sta PPUDATA
.endrepeat
    txa
    clc
    adc #GROUP_BYTES
    tax
    jmp @run
.endproc
.assert NESP_TERM_RUN_DOWN = $40 && NESP_TERM_RUN_FILL = $80, error, "apply tests bits 6 and 7"
.assert NESP_TERM_RUN_SCROLL = $C0 && NESP_TERM_RUN_CURSOR = $C1 && NESP_TERM_RUN_GROUP = $C2, error, "apply's specials"
.assert END > NESP_TERM_RUN_GROUP, error, "END is none of them"

; The batch in nesp_reply, after its number, into the page for the NMI:
; each group drawn, the other runs as they are. Before the split, with
; the time from the NMI's end to sprite 0's hit: WORK groups take some
; (measured) cycles of it.
.proc draw
    lda staged
    beq @none
    ldx #1
    stx from
    dex
    stx out
@run:
    ldx from
    cpx nesp_reply_len
    bcs @done
    lda nesp_reply,x
    cmp #NESP_TERM_RUN_GROUP
    beq @group
    cmp #NESP_TERM_RUN_FONT
    beq @font
    ; Any other run, as it is: its length from its kind.
    ldy #2
    cmp #NESP_TERM_RUN_SCROLL
    beq @copy
    iny
    bcs @copy                   ; the cursor
    cmp #NESP_TERM_RUN_FILL
    bcc @counted
    iny                         ; a fill: its byte
    bne @copy
@counted:
    lda nesp_reply + 2,x
    adc #3                      ; carry clear: the head and its bytes
    tay
@copy:
    sty count
    ldy out
@copy_byte:
    lda nesp_reply,x
    sta page,y
    inx
    iny
    dec count
    bne @copy_byte
    stx from
    sty out
    jmp @run
@group:
    jsr draw_groups
    jmp @run
@font:                          ; the font, for the groups after it: drawing's alone
    lda nesp_reply + 1,x
    asl a
    asl a
    asl a                       ; 2 KB, 8 pages, a font
    sta font_page
    inx
    inx
    stx from
    jmp @run
@done:
    ldy out
    lda #END
    sta page,y
    lda #0
    sta staged
    lda #1
    sta drawn
@none:
    rts
.endproc

; A run of groups at nesp_reply + from: each drawn into GROUP_BYTES of the
; page at out. A group's three tiles are its four characters' rows joined:
;   tile 0: a | b >> 6    tile 1: b << 2 | c >> 4    tile 2: c << 4 | d >> 2
; each character's 6 pixels in bits 7 to 2 (the font's). The tiles go to
; their numbers and planes in the run's pattern table (layout's tables).
.proc draw_groups
    lda nesp_reply + 1,x        ; the ring row, and the table in bit 7
    and #$7F
    tay
    lda row_tile,y
    sta first_tile
    lda row_tiles_lo,y
    sta tiles
    lda nesp_reply + 1,x
    and #$80
    lsr a
    lsr a
    lsr a                       ; >$1000 for the second table
    ora row_tiles_hi,y
    sta tiles + 1
    lda row_names_lo,y
    sta names
    lda row_names_hi,y
    sta names + 1
    tya                         ; the layout by bit 1 of the row: its squares' palettes
    and #2
    beq @layout
    lda #NESP_TERM_GROUPS
@layout:
    clc
    adc nesp_reply + 2,x        ; the first group
    sta layout
    lda nesp_reply + 3,x
    sta count
    txa
    clc
    adc #4
    sta from
@group:
    ldy out
    ldx layout
    lda #NESP_TERM_RUN_GROUP
    sta page,y
.repeat 3, t
    lda tiles + 1
    sta page + 1 + 10 * t,y
    lda .ident(.sprintf("tile_offset_%d", t)),x
    clc
    adc tiles
    sta page + 2 + 10 * t,y
    bcc :+
    lda tiles + 1
    adc #0                      ; carry set: one more
    sta page + 1 + 10 * t,y
:
.endrepeat
    lda names + 1
    sta page + 31,y
    lda group_column,x
    clc
    adc names
    sta page + 32,y
    bcc :+
    lda names + 1
    adc #0
    sta page + 31,y
:
.repeat 3, t
    lda .ident(.sprintf("tile_rank_%d", t)),x
    clc
    adc first_tile
    sta page + 33 + t,y
.endrepeat
    tya
    clc
    adc #3
    sta tile
    adc #10
    sta tile + 2
    adc #10
    sta tile + 4
    ldx from
.repeat 4, c
    ldy nesp_reply + c,x
    lda font_lo,y
    sta glyph + 2 * c
    lda font_hi,y
    clc
    adc font_page
    sta glyph + 2 * c + 1
.endrepeat
    ldy #7
@row:
    lda (glyph + 2),y           ; b
    tax
    lda (glyph),y               ; a
    ora right_6,x
    sta (tile),y
    lda left_2,x
    sta joined
    lda (glyph + 4),y           ; c
    tax
    lda right_4,x
    ora joined
    sta (tile + 2),y
    lda left_4,x
    sta joined
    lda (glyph + 6),y           ; d
    lsr a
    lsr a
    ora joined
    sta (tile + 4),y
    dey
    bpl @row
    lda from
    clc
    adc #4
    sta from
    lda out
    clc
    adc #GROUP_BYTES
    sta out
    inc layout
    dec count
    beq @end
    jmp @group
@end:
    rts
.endproc

; The split: the rows below it from the second pattern table. Wait for the
; last frame's hit to clear at the pre-render line, then for this frame's,
; on the top rows' last line in the right border, and write PPUCTRL. From
; the look that sees the hit to the write is 7 cycles, and the looks are 11
; apart: the write lands between dots 272 and 305 of the line, in the
; hblank (dots 257 to 320), on an NTSC console and a PAL one alike. Carry
; clear if it split; set if no hit came, which gives up within a frame.
.proc split
    lda #PPUCTRL_BOTTOM
    ldy #SPLIT_TRIES
    ldx #0
@clear:
    bit PPUSTATUS
    bvc @wait
    dex
    bne @clear
    dey
    bne @clear
    sec
    rts
@wait:
    ldy #SPLIT_TRIES
@hit:
    bit PPUSTATUS               ; the look: 11 cycles to the next
    bvs @found
    dex
    bne @hit
    dey
    bne @hit
    sec
    rts
@found:
    sta PPUCTRL
    clc
    rts
.endproc
.assert >split = >(* - 1), error, "split crosses a page: its timing would change"

.proc irq
    rti
.endproc

.segment "RODATA"

; The layout (term.c's, and term_ppu.py's): ring row r's first tile is
; TERM_FIRST + 15 * (r % 15), and column c (0 to 29) of it is tile c / 2
; after that, in plane (r / 2 + (c + 1) / 2) % 2.
row_tile:
.repeat NESP_TERM_RING, r
    .byte NESP_TERM_FIRST + NESP_TERM_ROW_TILES * (r .mod NESP_TERM_ROW_TILES)
.endrepeat
row_tiles_lo:
.repeat NESP_TERM_RING, r
    .byte <(16 * (NESP_TERM_FIRST + NESP_TERM_ROW_TILES * (r .mod NESP_TERM_ROW_TILES)))
.endrepeat
row_tiles_hi:
.repeat NESP_TERM_RING, r
    .byte >(16 * (NESP_TERM_FIRST + NESP_TERM_ROW_TILES * (r .mod NESP_TERM_ROW_TILES)))
.endrepeat
row_names_lo:
.repeat NESP_TERM_RING, r
    .byte <($2000 + 32 * r + 1)
.endrepeat
row_names_hi:
.repeat NESP_TERM_RING, r
    .byte >($2000 + 32 * r + 1)
.endrepeat

; By the layout (bit 1 of the row: the first NESP_TERM_GROUPS for 0, the
; next for 1) and the group: each of its tiles' place in the row's block,
; 16 a tile and 8 for plane 1, and its number after the row's first.
.macro by_group name, t, what
name:
  .repeat 2, q
    .repeat NESP_TERM_GROUPS, g
      .if what
        .byte (3 * g + t) / 2
      .else
        .byte 16 * ((3 * g + t) / 2) + 8 * ((q + (3 * g + t + 1) / 2) .mod 2)
      .endif
    .endrepeat
  .endrepeat
.endmacro
by_group tile_offset_0, 0, 0
by_group tile_offset_1, 1, 0
by_group tile_offset_2, 2, 0
by_group tile_rank_0, 0, 1
by_group tile_rank_1, 1, 1
by_group tile_rank_2, 2, 1
group_column:
.repeat 2, q
  .repeat NESP_TERM_GROUPS, g
    .byte 3 * g
  .endrepeat
.endrepeat

font_lo:
.repeat 256, code
    .byte <(font + 8 * code)
.endrepeat
font_hi:
.repeat 256, code
    .byte >(font + 8 * code)
.endrepeat

.segment "PAGES"

; Shifts for joining characters, a page each so that no look crosses one.
right_6:
.repeat 256, b
    .byte b >> 6
.endrepeat
left_2:
.repeat 256, b
    .byte (b << 2) & $FF
.endrepeat
right_4:
.repeat 256, b
    .byte b >> 4
.endrepeat
left_4:
.repeat 256, b
    .byte (b << 4) & $FF
.endrepeat
; The fonts (tools/font.py, TERM_FONT_*): each 256 characters of 8 rows, 2
; KB, so that no character's 8 cross a page.
font:
    .incbin "font.bin"

.segment "VECTORS"
    .addr nmi
    .addr reset
    .addr irq
