; NESterm: a terminal for bulletin boards, on a NES with a nesp32 on
; controller port 2 (apps/nesterm/PLAN.md).
;
; The nesp32's TERM service has the terminal, 40 by 25 characters of 6 by
; 8 pixels, and a copy of what this console's screen shows; once a frame
; this asks it for the next batch (WRITES). A batch is mostly groups: four
; characters' codes, which this draws from its font into the three tiles
; they share, in CHR RAM, each character's pixels in the planes the nesp32
; says (its colour in its place's palette), into the tile numbers it
; says. The rest of a batch is writes to the PPU, the scroll, a step of
; the scroll, the cursor, the places' palettes, and colour sprites: tiles
; of the text in colours their place's palette lacks, a sprite over each
; in a sprite palette that has them, taken into the sprites as the batch
; is drawn.
;
; The cartridge is an MMC5 with 32 KB of CHR RAM, in its extended
; attributes' mode: each place of the nametable has a byte of ExRAM, its 4
; KB page of tiles and its palette. Each ring row's page is fixed, its row
; over 4 (written here at the start); tiles are drawn into a page through
; the 1 KB banks at $0000, and the sprites' are page 7's, at $1000.
;
; A frame:
;
;   vblank     the NMI copies the sprites, then makes the batch drawn last
;              frame: its tiles, names and other writes from the page
;              drawn; then the scroll
;   the top    that batch's palettes into ExRAM, in the top border's lines
;              (ExRAM takes no writes in the vblank), so that they show
;              with its tiles; then the batch that came last frame is
;              drawn into the page (draw)
;   the rest   one exchange with the nesp32 (link). If it runs late, the
;              next NMI ends it, and it is asked for again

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

; The MMC5's registers.
MMC5_PRG_MODE  = $5100
MMC5_CHR_MODE  = $5101
MMC5_EXRAM_MODE = $5104
MMC5_NAMETABLES = $5105
MMC5_PRG_C000  = $5116
MMC5_PRG_E000  = $5117
MMC5_CHR_0000  = $5120          ; to $5127: 1 KB each, $0000 to $1FFF
MMC5_CHR_1000  = $5124
MMC5_CHR_HIGH  = $5130
MMC5_SPLIT     = $5200
MMC5_IRQ       = $5204          ; writes: the IRQ on; reads: bit 6, the PPU is drawing a frame
EXRAM          = $5C00

FRAME_IRQ_INHIBIT = $40
PPUCTRL_TOP    = $88            ; NMI on, sprites from $1000 (the extended attributes give the background's)
PPUCTRL_DOWN   = $04            ; PPUDATA steps 32: a nametable's column
PPUMASK_ON     = $1E            ; background and sprites, the left column included
OUT0_MARK      = $01
BACKGROUND     = $0F            ; the colour until the nesp32's palette comes (term.c's)
SPRITE_NONE    = $FF
SPRITE_BANKS   = 4 * NESP_TERM_SPRITE_PAGE      ; the sprites' page, as 1 KB banks
EXRAM_PLACES   = 1               ; ExRAM's mode: the extended attributes
EXRAM_RAM      = 2               ; and as RAM
EXRAM_MAX      = 48             ; bytes of a batch's ExRAM runs kept for the next frame
IN_FRAME_TRIES = 2              ; loops of 256 looks, 9 cycles each, for the frame's start
BLINK          = $10            ; the cursor is on for 16 frames and off for 16
SPRITE_TOP     = 8 * NESP_TERM_TOP - 1     ; the first row of text's sprites' Y

.ifndef ROOM
ROOM       = 36                 ; bytes a batch may have: its exchange fits in the frame, with the nesp32 answering in up to 1 ms (simulated)
.endif
.ifndef WORK
WORK       = 8                  ; tiles' writes a vblank takes after the sprites' DMA (TERM_WORK_*)
.endif
TILE_PAGE  = 20                 ; a tile drawn, in the page: its kind, its banks, its address, its 16 bytes
NAMES_PAGE = 6                  ; a group's names: a copy of 3
CODES      = 4                  ; a group's characters
ROOM_SHORT = 20                 ; the last exchange was lost: less
HELLO_EVERY = 30                ; frames between hellos until one is answered
MISSED_SAID = 2                 ; hellos in a row with no answer before NO ANSWER is shown
PAD_START  = $10                ; pad's Start: the keyboard's message is passed over
; The messages before the nesp32 takes over: two lines of text, drawn as
; TERM draws (groups from this ROM's font, in palette 0's first colour)
; at MESSAGE_ROW and two rows under it, two groups a frame.
MESSAGE_NONE     = $FF
MESSAGE_ROW      = NESP_TERM_TOP + 11    ; the ring's row, with the scroll at 0
MESSAGE_LINES    = 2
MESSAGE_GROUPS   = MESSAGE_LINES * NESP_TERM_GROUPS
MESSAGE_A_FRAME  = 2            ; groups: 6 tiles, in WORK
MESSAGE_HOW      = NESP_TERM_HOW_DRAW | NESP_TERM_HOW_LEFT_0 | NESP_TERM_HOW_RIGHT_0
MESSAGE_COLOUR   = $30          ; white
PALETTE_TEXT     = $3F01        ; palette 0's colours
NO_BANKS   = $FF                ; a tile drawn: the sprites', at $1000, with no banks to change

.segment "HEADER"
    .byte "NES", $1A
    .byte 2                     ; 32 KB PRG
    .byte 0                     ; no CHR ROM
    .byte $50                   ; mapper 5 (MMC5)
    .byte $08                   ; NES 2.0
    .byte 0, 0
    .byte 0                     ; no PRG RAM
    .byte $09                   ; CHR RAM: 64 << 9, 32 KB
    .byte 0, 0, 0, 0

NESP_RX_MASK = $3F
NESP_TX_MAX  = 9                ; a hello's, with two services
NESP_CRC_TABLE = 1
.define NESP_APP "NTRM"
NESP_APP_VERSION = 1

.include "nesp.inc"

.assert ROOM + 1 <= NESP_RX_MASK, error, "a batch fits the reply buffer"
.assert WORK * TILE_PAGE + ROOM + 1 <= 256, error, "a batch drawn fits its page"
.assert ROOM + 1 <= EXRAM_MAX, error, "a batch's ExRAM runs fit what is kept of them"
.assert ROOM <= NESP_TERM_ROOM_MAX, error, "a batch is no longer than TERM sends"
.assert NESP_TX_MAX >= NESP_HELLO_FIXED + 2, error, "the hello fits"

.segment "ZEROPAGE"
frame_count:  .res 1
served_frame: .res 1
mask:         .res 1            ; PPUMASK, written every NMI
greeted:      .res 1            ; the nesp32 has answered the hello: TERM is ours
hello_wait:   .res 1            ; frames until the next hello
answered:     .res 1            ; the hello is answered, TERM there: KBD's state is asked
no_kbd:       .res 1            ; and KBD is not there
hellos_missed: .res 1           ; hellos in a row with no answer
message:      .res 1            ; the message on the screen (MESSAGE_*), or MESSAGE_NONE
message_group: .res 1           ; its next group to draw; MESSAGE_GROUPS when it is drawn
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
where:        .res 1            ; the run's ring row, TERM_SECOND and TERM_TILES_ONLY
table_hi:     .res 1            ; $10 for the sprites' page, or 0: where its tiles are drawn
banks:        .res 1            ; the run's page as 1 KB banks, for $0000; NO_BANKS for the sprites'
banks_set:    .res 1            ; the banks at $0000 now (apply's)
ex_ready:     .res 1            ; draw kept ExRAM runs with the page drawn
ex_due:       .res 1            ; the NMI made that page: its ExRAM runs, this frame
names:        .res 2            ; the group's first name's address
glyph:        .res 16           ; the characters' rows in the font, as pointers: 4, or 8 wide
reversed:     .res 8            ; a wide group's: each character's $E0 if reversed, else 0
tile:         .res 6            ; the three tiles' plane 0 in the page drawn, as pointers
plane1:       .res 6            ; and their plane 1
mask0:        .res 3            ; the bits of each tile's row in plane 0: its characters' (TERM_HOW_*)
mask1:        .res 3            ; and in plane 1
name:         .res 3            ; the group's tiles' numbers
how:          .res 3            ; and how each is drawn
joined:       .res 1
row_bits:     .res 1
ex_out:       .res 1            ; where in ex_runs the next ExRAM run goes

oam = $0200                     ; sprites, copied to the PPU every NMI
CURSOR_SPRITE = oam

.segment "DRAWN"
page:         .res 256          ; a batch drawn: runs as WRITES has them, a group as its tiles and names, then END
END = $FF

.segment "BSS"
nowhere:      .res 16           ; where a tile not drawn is drawn: a group draws all three
; A batch's ExRAM runs, for the frame after the vblank that makes its other
; writes: each its ExRAM address (high, low), its count and its bytes; a
; high byte of 0 ends them.
ex_runs:      .res EXRAM_MAX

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
    lda #MESSAGE_NONE
    sta message
    lda #MESSAGE_GROUPS
    sta message_group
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
    jsr palettes
    jsr draw
    lda #ROOM_SHORT             ; the last exchange was lost: a short batch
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

; The reset vector's: the MMC5 set up, then the program. PRG in 8 KB
; banks, this program's 16 KB at $C000; CHR in 1 KB banks, the sprites'
; page at $1000; vertical mirroring; no split, no IRQ. In the top 8 KB,
; the one bank an MMC5 is sure to have at $E000 at power-on.
.segment "STARTUP"
.proc power_on
    sei
    cld
    jsr mmc5_start
    jmp reset
.endproc

.proc mmc5_start
    lda #3
    sta MMC5_PRG_MODE
    sta MMC5_CHR_MODE
    lda #$82                    ; ROM, the third 8 KB of 32
    sta MMC5_PRG_C000
    lda #$83
    sta MMC5_PRG_E000
    lda #$44
    sta MMC5_NAMETABLES
    lda #0
    sta MMC5_CHR_HIGH
    sta MMC5_SPLIT
    sta MMC5_IRQ
    ldx #3
@sprites:
    txa
    ora #SPRITE_BANKS
    sta MMC5_CHR_1000,x
    dex
    bpl @sprites
    rts
.endproc
.segment "CODE"

; A blank PPU, with the background's colour, and the sprites hidden; ExRAM
; each ring row's page, in palette 0. Nothing of the nesp32's is applied.
; The caller has rendering and the NMI off; the NMI turns rendering on.
.proc start_screen
    lda #0
    sta PPUMASK
    bit PPUSTATUS
    sta banks_set               ; the banks at $0000: page 0's, from here
    ; Every page of CHR RAM blank, 4 KB at a time at $0000.
@page:
    lda banks_set
    jsr set_banks
    lda #0
    sta PPUADDR
    sta PPUADDR
    ldy #$1000 / 1024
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
    lda banks_set
    clc
    adc #4
    sta banks_set
    cmp #4 * NESP_TERM_PAGES
    bne @page
    ; fall through
.endproc

; start_screen's but for CHR RAM: a screen blank to look at, with what
; tiles it had (for a message, whose tiles are its own).
.proc blank_screen
    lda #0
    sta PPUMASK
    bit PPUSTATUS
    lda #NO_BANKS
    sta banks_set
    ; Both nametables blank.
    lda #>$2000
    sta PPUADDR
    lda #<$2000
    sta PPUADDR
    ldy #$800 / 1024
    lda #0
    tax
@names:
    sta PPUDATA
    sta PPUDATA
    sta PPUDATA
    sta PPUDATA
    inx
    bne @names
    dey
    bne @names
    ; ExRAM: each ring row's places in its page, palette 0.
    lda #EXRAM_RAM
    sta MMC5_EXRAM_MODE
    ldx #0
@exram:
    txa                         ; the low byte's rows: 0 to 7 of each 256
    lsr a
    lsr a
    lsr a
    lsr a
    lsr a
    lsr a
    lsr a
    sta EXRAM,x                 ; rows 0 to 7: pages 0 and 1
    clc
    adc #2
    sta EXRAM + $100,x          ; rows 8 to 15: pages 2 and 3
    adc #2
    sta EXRAM + $200,x
    adc #2
    sta EXRAM + $300,x          ; rows 24 to 31: pages 6 and 7 (30 and 31 the attributes')
    inx
    bne @exram
    lda #EXRAM_PLACES
    sta MMC5_EXRAM_MODE
    lda #>$3F00
    sta PPUADDR
    lda #<$3F00
    sta PPUADDR
    lda #BACKGROUND
    sta PPUDATA

    ldx #0
    lda #SPRITE_NONE
@hide:
    sta oam,x
    inx
    bne @hide
    lda #NESP_TERM_CURSOR_TILE
    sta CURSOR_SPRITE + 1
    lda #0
    sta CURSOR_SPRITE + 2
    sta applied
    sta staged
    sta drawn
    sta ex_ready
    sta ex_due
    sta scroll_y
    sta font_page               ; TERM_FONT_UPPER, as the nesp32 takes a blank console to have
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

; Hello until the nesp32 answers it, then a batch a frame. Before it is
; answered, a message says why, if it is long in coming: no answer, a
; nesp32 with no TERM (or one that refuses this hello), or no Bluetooth
; keyboard (KBD missing, or none paired), which Start passes over: the
; settings screen and a BBS's art need none.
.proc link
    lda greeted
    beq :+
    jmp @writes
:
    lda message                 ; Start, under the keyboard's message: on without one
    cmp #MESSAGE_KEYBOARD
    bne @drawing
    lda pad
    and #PAD_START
    beq @drawing
    jmp @greeted
@drawing:
    lda message_group           ; a message being drawn: its next groups, and nothing else
    cmp #MESSAGE_GROUPS
    bcs @ask
    jmp message_batch
@ask:
    lda hello_wait
    beq @hello
    dec hello_wait
    rts
@hello:
    lda #HELLO_EVERY
    sta hello_wait
    lda answered
    bne @keyboard
    lda #NESP_SVC_TERM
    sta nesp_request + NESP_HELLO_FIXED
    lda #NESP_SVC_KBD
    sta nesp_request + NESP_HELLO_FIXED + 1
    ldy #2
    jsr nesp_hello
    bcc @heard
    inc hellos_missed
    lda hellos_missed
    cmp #MISSED_SAID
    bcc @done
    lda #MESSAGE_NO_ANSWER
    jmp say
@heard:
    ldx #0
    stx hellos_missed
    cmp #NESP_ST_OK
    beq @answered
    cmp #NESP_ST_NO_SERVICE     ; only KBD missing is a nesp32 to use
    bne @update
    lda nesp_reply + 6
    cmp #1
    bne @update
    lda nesp_reply + 7
    cmp #NESP_SVC_KBD
    bne @update
    lda #1
    sta no_kbd
    sta answered
    lda #MESSAGE_KEYBOARD
    jmp say
@update:
    lda #MESSAGE_UPDATE
    jmp say
@answered:
    lda #1
    sta answered
    lda #0                      ; KBD's state at the next frame's exchange
    sta hello_wait
@done:
    rts
@keyboard:                      ; the hello answered: is there a keyboard?
    lda no_kbd
    bne @done
    lda #NESP_SVC_KBD
    ldx #NESP_KBD_STATE
    ldy #0
    jsr nesp_call
    bcs @done                   ; asked again in a while
    lda nesp_status
    cmp #NESP_ST_OK
    bne @lost                   ; a nesp32 started again: hello again
    lda nesp_reply
    cmp #NESP_KEYBOARD_OFF      ; Bluetooth starting: asked again
    beq @done
    cmp #NESP_KEYBOARD_NONE
    beq @none
    cmp #NESP_KEYBOARD_UNPAIRED
    bne @greeted
@none:
    lda #MESSAGE_KEYBOARD
    jmp say
@lost:
    lda #0
    sta answered
    rts
@greeted:
    jsr restart
    lda #1
    sta greeted
    lda #MESSAGE_NONE
    sta message
    lda #MESSAGE_GROUPS
    sta message_group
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
    sta answered
    sta no_kbd
    rts
.endproc

; A message (MESSAGE_* in A) to be on the screen: if it is not there
; already, the screen blanked (its tiles left: the message's are drawn
; over those it names) and its drawing begun.
.proc say
    cmp message
    beq @done
    sta message
    lda #0
    sta message_group
    sta PPUCTRL
    jsr blank_screen
    bit PPUSTATUS               ; no vblank pending to set the NMI off at once
    lda #PPUCTRL_TOP
    sta PPUCTRL
@done:
    rts
.endproc

; The message's next MESSAGE_A_FRAME groups staged in nesp_reply as a
; batch of TERM's, for draw: with the first, palette 0's colours.
.proc message_batch
    ldx message
    lda message_lo,x
    sta names
    lda message_hi,x
    sta names + 1
    ldx #1                      ; nesp_reply's first byte is a batch's number: none
    lda message_group
    bne @head
    lda #NESP_TERM_RUN_COPY | (>PALETTE_TEXT & $3F)
    sta nesp_reply,x
    lda #<PALETTE_TEXT
    sta nesp_reply + 1,x
    lda #3
    sta nesp_reply + 2,x
    lda #MESSAGE_COLOUR
    sta nesp_reply + 3,x
    sta nesp_reply + 4,x
    sta nesp_reply + 5,x
    ldx #7
@head:
    lda #NESP_TERM_RUN_GROUP
    sta nesp_reply,x
    lda message_group           ; its line, and the group in the line
    ldy #MESSAGE_ROW
    cmp #NESP_TERM_GROUPS
    bcc @line
    sbc #NESP_TERM_GROUPS
    ldy #MESSAGE_ROW + 2
@line:
    sta nesp_reply + 2,x        ; the first group in its line
    tya
    sta nesp_reply + 1,x
    lda message_group
    sta count                   ; the group in the message
    lda #MESSAGE_A_FRAME
    sta nesp_reply + 3,x
    inx
    inx
    inx
    inx
    lda message_group           ; its text: CODES characters a group
    asl a
    asl a
    tay
    lda #MESSAGE_A_FRAME
    sta joined                  ; groups left
@group:
.repeat ::CODES, i
    lda (names),y
    sta nesp_reply + i,x
    iny
.endrepeat
    lda count                   ; the tiles' names: 1 on, 3 a group of the
    asl a                       ; message (its two lines are in one page)
    adc count
    adc #1
.repeat 3, i
    sta nesp_reply + CODES + 2 * i,x
  .if i < 2
    adc #1
  .endif
.endrepeat
    lda #MESSAGE_HOW
.repeat 3, i
    sta nesp_reply + CODES + 2 * i + 1,x
.endrepeat
    txa
    clc
    adc #NESP_TERM_GROUP_BYTES
    tax
    inc count
    dec joined
    bne @group
    stx nesp_reply_len
    lda #1
    sta staged
    lda message_group
    clc
    adc #MESSAGE_A_FRAME
    sta message_group
    rts
.endproc
.assert NESP_TERM_GROUPS .mod MESSAGE_A_FRAME = 0, error, "a frame's groups are in one line"
.assert NESP_TERM_GROUP_BYTES = CODES + 6, error, "a group: its codes, then three names and hows"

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
    lda ex_ready                ; its ExRAM runs, this frame
    sta ex_due
    lda #0
    sta ex_ready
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
    beq @tile
    cmp #NESP_TERM_RUN_STEP
    bne :+
    jmp @step                   ; too far to branch
:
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

; A tile a group drew: its page's banks at $0000 if they are not there
; (none for the sprites'), then its 16 bytes at its address, unrolled.
; (The group's names are a copy.)
@tile:
    lda #PPUCTRL_TOP
    sta PPUCTRL
    lda page + 1,x
    cmp banks_set
    beq @banked
    cmp #NO_BANKS
    beq @banked
    sta banks_set
    jsr set_banks
@banked:
    lda page + 2,x
    sta PPUADDR
    lda page + 3,x
    sta PPUADDR
.repeat 16, i
    lda page + 4 + i,x
    sta PPUDATA
.endrepeat
    txa
    clc
    adc #TILE_PAGE
    tax
    jmp @run

; One line on: the row leaving the top has its names cleared, and the
; scroll moves, by the new scroll's tables.
@step:
    lda #PPUCTRL_TOP
    sta PPUCTRL
    ldy page + 1,x
    lda leaving_hi,y
    sta PPUADDR
    lda leaving_lo,y
    sta PPUADDR
    lda #0
.repeat 30
    sta PPUDATA
.endrepeat
    tya
    asl a
    asl a
    asl a
    sta scroll_y
    inx
    inx
    jmp @run
.endproc
.assert NESP_TERM_RUN_DOWN = $40 && NESP_TERM_RUN_FILL = $80, error, "apply tests bits 6 and 7"
.assert NESP_TERM_RUN_SCROLL = $C0 && NESP_TERM_RUN_CURSOR = $C1 && NESP_TERM_RUN_GROUP = $C2, error, "apply's specials"
.assert NESP_TERM_RUN_STEP = $C4, error, "apply's step"
.assert END > NESP_TERM_RUN_STEP, error, "END is none of them"

; The banks at $0000: a page's 4, from the first's number in A.
.proc set_banks
    sta MMC5_CHR_0000
    clc
    adc #1
    sta MMC5_CHR_0000 + 1
    adc #1
    sta MMC5_CHR_0000 + 2
    adc #1
    sta MMC5_CHR_0000 + 3
    rts
.endproc

; The ExRAM runs of the batch the NMI made, written once the PPU draws the
; frame (in the vblank, ExRAM takes no writes): in the top border's lines,
; before the text, so that they show with the batch's tiles. If the MMC5
; does not say it draws, the wait gives up within a frame's vblank, and
; they are written then.
.proc palettes
    lda ex_due
    beq @none
    lda #0
    sta ex_due
    ldy #IN_FRAME_TRIES
    ldx #0
@wait:
    bit MMC5_IRQ                ; bit 6: in the frame
    bvs @drawing
    dex
    bne @wait
    dey
    bne @wait
@drawing:
    ldx #0
@run:
    lda ex_runs,x               ; the address's high byte, 0 at the end
    beq @none
    sta names + 1
    lda ex_runs + 1,x
    sta names
    ldy ex_runs + 2,x
    sty count
    inx
    inx
    inx
    ldy #0
@byte:
    lda ex_runs,x
    sta (names),y
    inx
    iny
    cpy count
    bne @byte
    beq @run
@none:
    rts
.endproc

; The batch in nesp_reply, after its number, into the page for the NMI:
; each group drawn, the other runs as they are. Before the split, with
; the time from the NMI's end to sprite 0's hit: WORK groups take some
; (measured) cycles of it.
.proc draw
    lda staged
    bne :+
    rts                         ; nothing staged
:
    ldx #1
    stx from
    dex
    stx out
    stx ex_out
@run:
    ldx from
    cpx nesp_reply_len
    bcc :+
    jmp @done                   ; too far to branch
:
    lda nesp_reply,x
    cmp #NESP_TERM_RUN_GROUP
    bne :+
    jmp @group                  ; too far to branch
:
    cmp #NESP_TERM_RUN_FONT
    bne :+
    jmp @font
:
    cmp #NESP_TERM_RUN_EXRAM
    bne :+
    jmp @exram                  ; too far to branch
:
    cmp #NESP_TERM_RUN_SPRITE
    bne :+
    jmp @sprite
:
    cmp #NESP_TERM_RUN_SPRITES_OFF
    bne :+
    jmp @sprites_off
:
    cmp #NESP_TERM_RUN_STEP
    bne @not_step
    jsr move_sprites            ; up a row with the text, shown with the step
    ldy #2
    bne @copy
@not_step:
    ; Any other run, as it is: its length from its kind.
    ldy #2
    cmp #NESP_TERM_RUN_SCROLL
    beq @copy
    iny
    cmp #NESP_TERM_RUN_CURSOR
    beq @copy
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
    lda font_page
    cmp #NESP_TERM_FONT_WIDE * 8
    beq @wide
    jsr draw_groups
    jmp @run
@wide:
    jsr draw_wide_groups
    jmp @run
@exram:                         ; kept for the frame after the NMI that makes the page
    ldy nesp_reply + 1,x        ; the ring row: ExRAM's address, its names' less $2000 - $5C00
    lda nesp_reply + 2,x        ; the first column
    clc
    adc row_names_lo,y
    sta count
    lda row_names_hi,y
    adc #>(EXRAM - $2000)
    ldy ex_out
    sta ex_runs,y
    lda count
    sta ex_runs + 1,y
    lda nesp_reply + 3,x
    sta ex_runs + 2,y
    sta count
    iny
    iny
    iny
@exram_byte:
    lda nesp_reply + 4,x
    sta ex_runs,y
    inx
    iny
    dec count
    bne @exram_byte
    sty ex_out
    inx
    inx
    inx
    inx
    stx from
    lda #1
    sta ex_ready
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
@sprite:                        ; into the sprites, which the next NMI copies: drawing's alone
    lda nesp_reply + 1,x
    asl a
    asl a
    tay
    lda nesp_reply + 2,x
    sta oam,y
    lda nesp_reply + 3,x
    sta oam + 1,y
    lda nesp_reply + 4,x
    sta oam + 2,y
    lda nesp_reply + 5,x
    sta oam + 3,y
    txa
    clc
    adc #6
    sta from
    jmp @run
@sprites_off:
    ldy #4 * NESP_TERM_SPRITE_FIRST
    lda #SPRITE_NONE
@hide:
    sta oam,y
    iny
    iny
    iny
    iny
    bne @hide
    inx
    stx from
    jmp @run
@done:
    ldy ex_out
    lda #0
    sta ex_runs,y               ; the ExRAM runs' end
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
.assert NESP_TERM_SPRITE_FIRST + NESP_TERM_SPRITES = 64, error, "the colour sprites are the rest of OAM"
.assert NESP_TERM_SPRITE_FIRST = 1, error, "the cursor is sprite 0"

; The colour sprites up a row, as the step after them moves the text:
; those it takes above the text hidden. X is kept.
.proc move_sprites
    ldy #4 * NESP_TERM_SPRITE_FIRST
@sprite:
    lda oam,y
    cmp #SPRITE_NONE
    beq @next
    cmp #SPRITE_TOP + 8
    bcs @up
    lda #SPRITE_NONE
    bne @set
@up:
    sbc #8                      ; carry set
@set:
    sta oam,y
@next:
    iny
    iny
    iny
    iny
    bne @sprite
    rts
.endproc

; A run of groups at nesp_reply + from, into the page at out. A group is
; its 4 codes, then each of its 3 tiles' number and how it is drawn
; (TERM_HOW_*). Its three tiles are its characters' rows joined:
;   tile 0: a | b >> 6    tile 1: b << 2 | c >> 4    tile 2: c << 4 | d >> 2
; each character's 6 pixels in bits 7 to 2 (the font's), and each plane of
; a tile is the joined row with only the bits of the characters in it
; (mask0, mask1). All three are drawn; a tile with TERM_HOW_DRAW goes to
; the page, a tile of 16 bytes at its number in the run's pattern table,
; and the rest to nowhere. Then the group's names, a copy of 3, unless the
; run is TERM_TILES_ONLY.
.proc draw_groups
    lda nesp_reply + 1,x        ; the ring row, TERM_SECOND, TERM_TILES_ONLY
    sta where
    and #$3F
    tay
    lda nesp_reply + 2,x        ; the first group: its names 3 a group on
    sta joined
    asl a
    adc joined                  ; carry clear: under 30
    adc row_names_lo,y
    sta names
    lda row_names_hi,y
    adc #0
    sta names + 1
    lda where
    and #NESP_TERM_SECOND
    beq @own_page
    lda #NO_BANKS               ; the sprites' page, at $1000
    sta banks
    lda #$10
    bne @table
@own_page:
    tya                         ; the ring row's page, as banks: (row / 4) * 4
    and #$FC
    sta banks
    lda #0
@table:
    sta table_hi
    lda nesp_reply + 3,x
    sta count
    txa
    clc
    adc #4
    sta from
@group:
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
.repeat 3, t
    lda nesp_reply + CODES + 2 * t,x
    sta name + t
    lda nesp_reply + CODES + 1 + 2 * t,x
    sta how + t
.endrepeat
.repeat 3, t
    lda how + t
    and #$0F
    tay
    lda .ident(.sprintf("plane0_%d", t)),y
    sta mask0 + t
    lda .ident(.sprintf("plane1_%d", t)),y
    sta mask1 + t
    lda how + t
    bmi :+
    lda #<nowhere
    sta tile + 2 * t
    lda #<(nowhere + 8)
    sta plane1 + 2 * t
    lda #>nowhere
    sta tile + 2 * t + 1
    sta plane1 + 2 * t + 1
    jmp :++
:
    ldy out
    lda #NESP_TERM_RUN_GROUP    ; in the page, a tile
    sta page,y
    lda banks
    sta page + 1,y
    lda name + t
    lsr a
    lsr a
    lsr a
    lsr a
    ora table_hi
    sta page + 2,y
    lda name + t
    asl a
    asl a
    asl a
    asl a
    sta page + 3,y
    tya
    clc
    adc #4
    sta tile + 2 * t
    adc #8
    sta plane1 + 2 * t
    adc #8
    sta out
    lda #>page
    sta tile + 2 * t + 1
    sta plane1 + 2 * t + 1
:
.endrepeat
    ldy #7
@row:
    lda (glyph + 2),y           ; b
    tax
    lda (glyph),y               ; a
    ora right_6,x
    sta row_bits
    and mask0
    sta (tile),y
    lda row_bits
    and mask1
    sta (plane1),y
    lda left_2,x
    sta joined
    lda (glyph + 4),y           ; c
    tax
    lda right_4,x
    ora joined
    sta row_bits
    and mask0 + 1
    sta (tile + 2),y
    lda row_bits
    and mask1 + 1
    sta (plane1 + 2),y
    lda left_4,x
    sta joined
    lda (glyph + 6),y           ; d
    lsr a
    lsr a
    ora joined
    sta row_bits
    and mask0 + 2
    sta (tile + 4),y
    lda row_bits
    and mask1 + 2
    sta (plane1 + 4),y
    dey
    bpl @row
    bit where                   ; TERM_TILES_ONLY: no names
    bvs @named
    ldy out
    lda names + 1
    sta page,y
    lda names
    sta page + 1,y
    lda #3
    sta page + 2,y
    lda name
    sta page + 3,y
    lda name + 1
    sta page + 4,y
    lda name + 2
    sta page + 5,y
    tya
    clc
    adc #NAMES_PAGE
    sta out
@named:
    lda names
    clc
    adc #3
    sta names
    bcc :+
    inc names + 1
:
    lda from
    clc
    adc #NESP_TERM_GROUP_BYTES
    sta from
    dec count
    beq @end
    jmp @group
@end:
    rts
.endproc
.assert NESP_TERM_TILES_ONLY = $40, error, "draw_groups tests it with bit"

; A run of groups of TERM_FONT_WIDE's, as draw_groups's: a group is its 8
; codes, a byte with bit n set if code n is reversed, then its 3 tiles'
; numbers and hows. Each character is 3 pixels, in bits 7 to 5 of the
; font's rows, and its 3 tiles are:
;   tile 0: a | b >> 3 | c >> 6
;   tile 1: c << 2 | d >> 1 | e >> 4 | f >> 7
;   tile 2: f << 1 | g >> 2 | h >> 5
; A tile is in one colour: its how's LEFT_0 and LEFT_1 are its planes.
.proc draw_wide_groups
    lda nesp_reply + 1,x        ; the ring row, TERM_SECOND, TERM_TILES_ONLY
    sta where
    and #$3F
    tay
    lda nesp_reply + 2,x        ; the first group: its names 3 a group on
    sta joined
    asl a
    adc joined                  ; carry clear: under 30
    adc row_names_lo,y
    sta names
    lda row_names_hi,y
    adc #0
    sta names + 1
    lda where
    and #NESP_TERM_SECOND
    beq @own_page
    lda #NO_BANKS               ; the sprites' page, at $1000
    sta banks
    lda #$10
    bne @table
@own_page:
    tya                         ; the ring row's page, as banks: (row / 4) * 4
    and #$FC
    sta banks
    lda #0
@table:
    sta table_hi
    lda nesp_reply + 3,x
    sta count
    txa
    clc
    adc #4
    sta from
@group:
    ldx from
.repeat 8, c
    ldy nesp_reply + c,x
    lda font_lo,y
    sta glyph + 2 * c
    lda font_hi,y
    clc
    adc font_page
    sta glyph + 2 * c + 1
.endrepeat
    lda nesp_reply + 8,x        ; which are reversed
.repeat 8, c
    ldy #0
    lsr a
    bcc :+
    ldy #$E0
:   sty reversed + c
.endrepeat
.repeat 3, t
    lda nesp_reply + 9 + 2 * t,x
    sta name + t
    lda nesp_reply + 10 + 2 * t,x
    sta how + t
.endrepeat
.repeat 3, t
    ldy #0
    lda how + t
    lsr a                       ; LEFT_0
    bcc :+
    dey
:   sty mask0 + t
    ldy #0
    lsr a                       ; LEFT_1
    bcc :+
    dey
:   sty mask1 + t
    lda how + t
    bmi :+
    lda #<nowhere
    sta tile + 2 * t
    lda #<(nowhere + 8)
    sta plane1 + 2 * t
    lda #>nowhere
    sta tile + 2 * t + 1
    sta plane1 + 2 * t + 1
    jmp :++
:
    ldy out
    lda #NESP_TERM_RUN_GROUP    ; in the page, a tile
    sta page,y
    lda banks
    sta page + 1,y
    lda name + t
    lsr a
    lsr a
    lsr a
    lsr a
    ora table_hi
    sta page + 2,y
    lda name + t
    asl a
    asl a
    asl a
    asl a
    sta page + 3,y
    tya
    clc
    adc #4
    sta tile + 2 * t
    adc #8
    sta plane1 + 2 * t
    adc #8
    sta out
    lda #>page
    sta tile + 2 * t + 1
    sta plane1 + 2 * t + 1
:
.endrepeat
    ldy #7
@row:
    ; tile 0: a | b >> 3 | c >> 6
    lda (glyph + 2),y           ; b
    eor reversed + 1
    lsr a
    lsr a
    lsr a
    sta joined
    lda (glyph + 4),y           ; c
    eor reversed + 2
    tax
    lda right_6,x
    ora joined
    sta joined
    lda (glyph),y               ; a
    eor reversed
    ora joined
    sta row_bits
    and mask0
    sta (tile),y
    lda row_bits
    and mask1
    sta (plane1),y
    ; tile 1: c << 2 | d >> 1 | e >> 4 | f >> 7
    lda left_2,x
    sta joined
    lda (glyph + 6),y           ; d
    eor reversed + 3
    lsr a
    ora joined
    sta joined
    lda (glyph + 8),y           ; e
    eor reversed + 4
    tax
    lda right_4,x
    ora joined
    sta joined
    lda (glyph + 10),y          ; f
    eor reversed + 5
    asl a                       ; f's first pixel into carry: bit 0 of tile 1
    sta row_bits                ; f << 1, for tile 2
    lda joined
    adc #0                      ; bit 0 is clear: the carry is f >> 7
    sta joined
    and mask0 + 1
    sta (tile + 2),y
    lda joined
    and mask1 + 1
    sta (plane1 + 2),y
    ; tile 2: f << 1 | g >> 2 | h >> 5
    lda (glyph + 12),y          ; g
    eor reversed + 6
    lsr a
    lsr a
    ora row_bits
    sta joined
    lda (glyph + 14),y          ; h
    eor reversed + 7
    lsr a
    lsr a
    lsr a
    lsr a
    lsr a
    ora joined
    sta row_bits
    and mask0 + 2
    sta (tile + 4),y
    lda row_bits
    and mask1 + 2
    sta (plane1 + 4),y
    dey
    bmi @rows_done
    jmp @row
@rows_done:
    bit where                   ; TERM_TILES_ONLY: no names
    bvs @named
    ldy out
    lda names + 1
    sta page,y
    lda names
    sta page + 1,y
    lda #3
    sta page + 2,y
    lda name
    sta page + 3,y
    lda name + 1
    sta page + 4,y
    lda name + 2
    sta page + 5,y
    tya
    clc
    adc #NAMES_PAGE
    sta out
@named:
    lda names
    clc
    adc #3
    sta names
    bcc :+
    inc names + 1
:
    lda from
    clc
    adc #NESP_TERM_GROUP_WIDE_BYTES
    sta from
    dec count
    beq @end
    jmp @group
@end:
    rts
.endproc
.assert NESP_TERM_GROUP_WIDE_BYTES = 9 + 6, error, "a wide group: 8 codes, which are reversed, three names and hows"
.assert NESP_TERM_HOW_LEFT_0 = 1 && NESP_TERM_HOW_LEFT_1 = 2, error, "draw_wide_groups shifts them out"
.assert NESP_TERM_PAGE_ROWS = 4, error, "draw_groups takes a row's page's banks as row & $FC"
.assert NESP_TERM_HOW_DRAW = $80, error, "draw_groups tests it with bmi"

.proc irq
    rti
.endproc

.segment "RODATA"

; A line of a message: its text centred in the terminal's columns, as the
; font's codes (a C64's screen codes: a letter's is its ASCII's less $40).
.macro message_line text
    .local left
    left = (NESP_TERM_COLUMNS - .strlen(text)) / 2
    .assert .strlen(text) <= NESP_TERM_COLUMNS, error, "a message's line is too long"
    .res left, $20
    .repeat .strlen(text), i
        .if .strat(text, i) >= $40
            .byte .strat(text, i) - $40
        .else
            .byte .strat(text, i)
        .endif
    .endrepeat
    .res NESP_TERM_COLUMNS - left - .strlen(text), $20
.endmacro

message_no_answer:
    message_line "NO ANSWER FROM THE NESP32"
    message_line ""
message_update:
    message_line "THE NESP32 NEEDS AN UPDATE"
    message_line ""
message_keyboard:
    message_line "NESTERM NEEDS A BLUETOOTH KEYBOARD"
    message_line "PRESS START TO GO ON WITHOUT ONE"
MESSAGE_NO_ANSWER = 0
MESSAGE_UPDATE    = 1
MESSAGE_KEYBOARD  = 2
message_lo: .lobytes message_no_answer, message_update, message_keyboard
message_hi: .hibytes message_no_answer, message_update, message_keyboard

row_names_lo:
.repeat NESP_TERM_RING, r
    .byte <($2000 + 32 * r + 1)
.endrepeat
row_names_hi:
.repeat NESP_TERM_RING, r
    .byte >($2000 + 32 * r + 1)
.endrepeat

; A step's, by the new scroll s (the ring's row at the top): the row
; leaving the top, s + 1, has its names cleared.
.macro row_address name, part, plus, column
name:
  .repeat NESP_TERM_RING, s
    .byte part($2000 + 32 * ((s + plus) .mod NESP_TERM_RING) + column)
  .endrepeat
.endmacro
row_address leaving_lo, <, NESP_TERM_TOP - 1, 1
row_address leaving_hi, >, NESP_TERM_TOP - 1, 1

; Each tile's bits of its two characters in each plane, by how it is drawn
; (TERM_HOW_*, its low 4 bits): tile 0 has the left character in bits 7 to
; 2 and the right in 1 and 0; tile 1, 7 to 4 and 3 to 0; tile 2, 7 and 6
; and 5 to 0.
.macro plane_masks name, plane, left, right
name:
  .repeat 16, h
    .byte (((h >> plane) & 1) * left) | (((h >> (plane + 2)) & 1) * right)
  .endrepeat
.endmacro
plane_masks plane0_0, 0, $FC, $03
plane_masks plane1_0, 1, $FC, $03
plane_masks plane0_1, 0, $F0, $0F
plane_masks plane1_1, 1, $F0, $0F
plane_masks plane0_2, 0, $C0, $3F
plane_masks plane1_2, 1, $C0, $3F
.assert NESP_TERM_HOW_LEFT_0 = 1 && NESP_TERM_HOW_LEFT_1 = 2 && NESP_TERM_HOW_RIGHT_0 = 4 && NESP_TERM_HOW_RIGHT_1 = 8, error, "plane_masks' bits"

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
    .addr power_on
    .addr irq
