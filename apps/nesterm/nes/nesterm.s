; NESterm: a terminal for bulletin boards, on a NES with a nesp32 on
; controller port 2 (apps/nesterm/PLAN.md).
;
; The console draws nothing of its own. The nesp32's TERM service has the
; terminal, 40 by 25 characters of 6 by 8 pixels, and a copy of what this
; console's PPU holds; once a frame this asks it for the next batch of
; writes to the PPU (WRITES), which the NMI makes in the next vblank. The
; screen is in CHR RAM, which the nesp32 fills.
;
; A frame:
;
;   vblank     the NMI makes the last batch's writes, then sprites, scroll
;   the top    the main loop waits for sprite 0's hit, on the last line of
;              the top rows of text, and changes the background's pattern
;              table there for the rows below (split)
;   the rest   one exchange with the nesp32 (link). If it runs late, the
;              next NMI ends it, and it is asked for again
;
; With no hit (the nesp32 has not yet sent the mark sprite 0 hits), the
; wait gives up, and the exchange asks for a smaller batch, which fits in
; what is left of the frame.
;
; Phase 1 of the plan: the screen, with the demo text the nesp32 types and
; what is typed on its Bluetooth keyboard. No connection yet.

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
.assert ROOM <= NESP_TERM_ROOM_MAX, error, "a batch is no longer than TERM sends"
.assert NESP_TX_MAX >= NESP_HELLO_FIXED + 2, error, "the hello fits"

.segment "ZEROPAGE"
frame_count:  .res 1
served_frame: .res 1
mask:         .res 1            ; PPUMASK, written every NMI
greeted:      .res 1            ; the nesp32 has answered the hello: TERM is ours
hello_wait:   .res 1            ; frames until the next hello
applied:      .res 1            ; the last batch made, or staged to be
staged:       .res 1            ; a batch is in nesp_reply for the NMI to make
room:         .res 1            ; what this frame's exchange asks for
missed:       .res 1            ; the last exchange brought no reply: perhaps too long a one
scroll_y:     .res 1            ; PPUSCROLL's Y: the ring's row at the top, times 8
cursor_y:     .res 1            ; the cursor sprite's Y when it shows
kind:         .res 1

oam = $0200                     ; sprites, copied to the PPU every NMI
HIT_SPRITE = oam                ; sprite 0, which the split waits on
CURSOR_SPRITE = oam + 4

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
    sta scroll_y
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
    lda staged                  ; the last is not made yet: it is in nesp_reply
    bne @done
    lda applied
    sta nesp_request
    lda room
    sta nesp_request + 1
    lda #NESP_SVC_TERM
    ldx #NESP_TERM_WRITES
    ldy #2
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
    lda staged
    beq @sprites
    jsr apply
    lda #0
    sta staged
@sprites:
    lda #0
    sta OAMADDR
    lda #>oam
    sta OAMDMA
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
    nesp_nmi_hook
    pla
    tay
    pla
    tax
    pla
    rti
.endproc

; The batch in nesp_reply: its runs, after its number (TERM_RUN_*).
.proc apply
    bit PPUSTATUS               ; the address latch
    ldx #1
@run:
    cpx nesp_reply_len
    bcs @done
    lda nesp_reply,x
    cmp #NESP_TERM_RUN_SCROLL
    bcs @special
    sta kind
    and #$3F
    sta PPUADDR
    lda nesp_reply + 1,x
    sta PPUADDR
    lda #PPUCTRL_TOP
    bit kind
    bvc @across
    ora #PPUCTRL_DOWN
@across:
    sta PPUCTRL
    ldy nesp_reply + 2,x
    bit kind
    bmi @fill
    inx
    inx
    inx
@copy:
    lda nesp_reply,x
    sta PPUDATA
    inx
    dey
    bne @copy
    beq @run
@fill:
    lda nesp_reply + 3,x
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
    bne @cursor
    lda nesp_reply + 1,x        ; the scroll: the ring's row at the top
    asl a
    asl a
    asl a
    sta scroll_y
    inx
    inx
    bne @run
@cursor:
    cmp #NESP_TERM_RUN_CURSOR
    bne @done
    lda nesp_reply + 1,x
    sta CURSOR_SPRITE + 3
    lda nesp_reply + 2,x
    sta cursor_y
    inx
    inx
    inx
    bne @run
@done:
    rts
.endproc
.assert NESP_TERM_RUN_DOWN = $40 && NESP_TERM_RUN_FILL = $80, error, "apply tests bits 6 and 7"
.assert NESP_TERM_RUN_SCROLL = $C0, error, "apply takes what is $C0 or more as the scroll or the cursor"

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

.segment "VECTORS"
    .addr nmi
    .addr reset
    .addr irq
