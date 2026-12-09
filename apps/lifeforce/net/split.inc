; Netplay: the status bar's split from the MMC3's scanline IRQ, so that the
; work need not look for it nor wait for it. net/net.inc includes it,
; unless NET_SLOW is defined (the _slow build keeps the game's split).
;
; The game splits the picture at sprite 0's hit, early on line 197, from
; its work: between objects it looks at the hit's flag (SPLIT_IF_HIT_2, 20
; to 30 looks a tick), and it keeps a budget of cycles (SPLIT_BUDGET, $FF a
; tick in a stage that scrolls across and $2C in one that scrolls up) that
; its objects spend; when the budget runs out it stops and waits for the
; hit (SPLIT_WAIT), so that the split comes on time. The budget runs out
; early, in the stages that scroll up most, and the CPU waits for thousands
; of cycles in the frames that have the most work: most of stage 2's and
; 6's frames that stand still.
;
; Here the MMC3's counter of lines raises an IRQ at the end of line 197,
; after the hit, and the IRQ makes the split: the same registers written
; at the same dots of line 198, in its hblank, as the game's wait makes
; them. The work's looks and waits return at once (net_poll, net_wait),
; and the budget is spent for nothing. Nothing the game keeps is changed;
; the split's bytes and the budget are out of the digest already.
;
; The counter counts a line when the PPU's A12 goes up after a while down,
; which it does once a line only if the picture's tiles are in the pattern
; table at $0000 and the sprites' at $1000. The game has it the other way
; round, with 8x16 sprites, whose empty slots on a line are fetched from
; $1FF0: its lines would be counted or not by the sprites on them. While
; the split is on, the halves of the CHR RAM are swapped by the MMC3 (the
; mode bit of its CHR banks, net_chr), the picture's tiles are taken from
; $0000 (PPUCTRL's bit 4 cleared), and each sprite's tile number has its
; bit 0 turned over (8x16 sprites take their pattern table from it): the
; same tiles from the same CHR RAM. The sprite pass turns the bits over
; (net/sprites.inc, which sets net_flip); the NMI's writes to the PPU are
; made with the halves in order (net_nmi_gate), and the swap after them
; (net_picture).
;
; Most of the game's sprites are from $0000, and turned over they are
; fetched from $1000, as the counter needs. A few objects' are from $1000
; (stage 3's big ones, stage 2's asteroids, stage 6's moai heads), which
; turned over are fetched from $0000: a line with one of those after
; another sprite is counted twice, and the IRQ comes early; a line of eight
; of them is not counted, and the IRQ comes late. So the sprite pass checks
; its tiles (net_flip_set), and a frame with one from $1000 has the game's
; own looks and waits make the split, with the IRQ as well: in a stage
; that scrolls up, where the game's own split is late since the exchange
; came before the work (README.md, "The frame rate"), an IRQ that comes
; early waits for the hit; in one that scrolls across it gives the split to
; the looks, and the frames after one with a tile from $1000 have no swap,
; until a pass has none. Whichever comes first makes the split, once
; (net_split_flagged).

; The line the IRQ comes at the end of: the counter is loaded on the line
; before the picture's first and counts each line from there.
SPLIT_LINE      = 197
MMC3_IRQ_LATCH  = $C000
MMC3_IRQ_RELOAD = $C001
MMC3_IRQ_ON     = $E001
; In net_flip, from the sprite pass: the tiles turned over, and none of
; them was the $1000 table's (the counter's lines exact).
FLIP_TILES      = $80
FLIP_EXACT      = $40
; The pause when the hit has come before the IRQ, as it does: for the
; writes to come at the dots of line 198 that the game's own come at.
SPLIT_PAUSE     = 5
; The game's pause, when the hit comes while it waits.
GAME_PAUSE      = $08                ; the game's $0A, less net_split_flagged's look again

; The game's looks at the hit and its waits for it, from the work
; (net_poll, and net_wait as its budget runs out) and the NMI (net_poll_nmi,
; and net_wait_end after the work and in a lag or a stall): each a JMP to
; the game's own as it is here (net_poll_game and the rest, with the
; split's PPUCTRL as the frame needs it), or an RTS, by the frame's way of
; splitting (net_ways):
;   WAYS_GAME     the game's, every one;
;   WAYS_SWAPPED  the same, but no wait as the budget runs out, only at the
;                 work's end: an IRQ that came early, during the work;
;   WAYS_IRQ      none: the IRQ splits.
; A way is set by the opcodes alone.
net_poll:
    jmp net_poll_game
net_poll_nmi:
    jmp net_poll_nmi_game
net_wait:
    jmp net_wait_game
net_wait_end:
    jmp net_wait_game

WAYS_GAME       = 0
WAYS_SWAPPED    = 1
WAYS_IRQ        = 2
OPCODE_JMP      = $4C
OPCODE_RTS      = $60

; The CHR banks in order (A = 0) or the halves swapped (A = $80): the mode
; bit in every write to MMC3_SELECT from here on, net_set_bank's too.
net_chr:
    sta net_chr_mode
    ora #$06
    sta MMC3_SELECT
    sta net_select_low
    ora #$01
    sta net_select_high
    rts

; In place of the tick's (and a stalled NMI's) L7_E8A3: the picture's
; address and scroll, then the split for this frame.
net_picture:
    jsr L7_E8A3
; In place of the lag's L7_E8B0, as the same, after it.
net_picture_split:
    lda PICTURE_DELAY           ; the picture off: no lines to count
    bne @game
    bit net_flip                ; the sprites' page as the swap needs it
    bpl @game
    lda PPUCTRL_COPY
    and #$EF                    ; the picture's tiles from $0000, the CHR RAM's $1000
    sta PPUCTRL
    lda #$86                    ; the halves swapped (net_chr, in line)
    sta MMC3_SELECT
    sta net_select_low
    sta net_chr_mode
    lda #$87
    sta net_select_high
    lda #$A1                    ; SPLIT's $B1, the picture's tiles from $0000
    sta net_split_ctrl
    bit net_flip
    bvc @swapped_inexact        ; a sprite from the $1000 table: the game's split too
    jsr net_irq_arm
    lda #$01
    sta net_frame_exact
    lda #WAYS_IRQ
    cmp net_ways
    beq @done
    sta net_ways
    lda #OPCODE_RTS
    sta net_poll
    sta net_poll_nmi
    sta net_wait
    sta net_wait_end
@done:
    rts
@game:
    lda #$B1
    sta net_split_ctrl
    lda PICTURE_DELAY
    bne @game_ways
    jsr net_irq_arm
    jmp @inexact
@swapped_inexact:
    jsr net_irq_arm
@inexact:
    lda #$00                    ; scrolls up: an IRQ early waits for the hit
    ldx $40
    bne :+
    lda #$01                    ; scrolls across: it gives the split to the game's looks
:   sta net_frame_exact
@game_ways:
    lda #WAYS_GAME
    cmp net_ways
    beq @done
    sta net_ways
    lda #OPCODE_JMP
    sta net_poll
    sta net_poll_nmi
    sta net_wait
    sta net_wait_end
    rts

; The IRQ at the end of line 197, for a frame with the split on; and the
; game's work, which runs in the NMI, let in to it. X kept.
net_irq_arm:
    lda #SPLIT_LINE + 1
    ldy SPLIT_ON
    beq :+
    sta MMC3_IRQ_LATCH
    sta MMC3_IRQ_RELOAD
    sta MMC3_IRQ_ON
    cli
:   rts

; The IRQ: once a frame, at the end of line 197. A and Y kept. In a frame
; whose lines it counts right (net_frame_exact) it makes the split; in one
; with sprites from $1000, or with the halves in order, whose lines it may
; count wrong, it comes as well, while the game's own looks and waits make
; the split: one that comes before the hit, as it most often does there,
; waits for it and makes the split on time, which the game's looks, late
; since the exchange (README.md, "The frame rate"), would not; one after it
; finds the split made, or makes it.
net_irq:
    sta MMC3_IRQ_OFF            ; answered, and off until the next NMI
    pha
    tya
    pha
net_irq_pushed:                 ; from here, an NMI that breaks in ends the IRQ (net_split_broken)
    lda PICTURE_DELAY
    bne net_irq_leave
    lda SPLIT_ON
    beq net_irq_leave
    lda SPLIT_DONE
    bne net_irq_leave
    ldy #SPLIT_PAUSE
    lda PPUSTATUS
    asl a
    bmi net_irq_pause           ; the hit has come, as it should have
    lda net_frame_exact
    beq :+                      ; early, in a frame with the game's split: wait for the hit
    lda WORK_DONE
    beq net_irq_early
:
    ldy #GAME_PAUSE             ; the work done: wait for the hit, as the game would
net_irq_wait:
    lda SPLIT_DONE
    bne net_irq_leave
    lda PPUSTATUS
    asl a
    bpl net_irq_wait
net_irq_pause:
    dey
    bne net_irq_pause
    jsr net_split_flagged
net_irq_leave:
    pla
    tay
    pla
    rti

; Early, with the work under way: the game's looks and waits make the
; split.
net_irq_early:
    lda #WAYS_GAME
    sta net_ways
    lda #OPCODE_JMP
    sta net_poll
    sta net_poll_nmi
    sta net_wait
    sta net_wait_end
    jmp net_irq_leave


; The game's SPLIT_IF_HIT, SPLIT_IF_HIT_2 and SPLIT_WAIT, as they are, but
; for the split's PPUCTRL (net_split_ctrl).
net_poll_nmi_game:
    lda PICTURE_DELAY
    bne net_split_none
net_poll_game:
    lda SPLIT_DONE
    bne net_split_none
    lda PPUSTATUS
    asl a
    bpl net_split_none
    lda SPLIT_ON
    bne net_split_flagged
net_split_none:
    rts

net_wait_game:
    lda PICTURE_DELAY
    bne net_split_none
    lda SPLIT_ON
    beq net_split_none
    lda SPLIT_DONE              ; made: no read of PPUSTATUS, which near the NMI may take it away
    bne net_split_none
    ldy #$00
    lda PPUSTATUS
    asl a
    bpl @wait
    iny
@wait:
    lda SPLIT_DONE
    bne net_split_none
    lda PPUSTATUS
    asl a
    bpl @wait
    tya
    bne net_split_flagged
    ldy #GAME_PAUSE
:   dey
    bne :-
; The split, once: an IRQ that comes between a look that saw the hit and
; its split would make it first, and the look then made a second, two lines
; on, which tore the status bar (a session in Mesen, and on hardware). So
; with the IRQ held off, SPLIT_DONE is looked at again here, and the IRQ
; let in as it was after. 10 cycles before the writes that the pauses
; before it are short by (SPLIT_PAUSE, GAME_PAUSE).
;
;
; And a split of a frame the next NMI has come in: a split that comes late
; (an IRQ late, as on the lines a big object of $1000's sprites fills, or
; the game's looks late) and that the NMI breaks into, would write the
; status bar's nametable and scroll into the next frame's from the vblank:
; the whole of that frame from the status bar's, the status bar at the
; top. So an NMI that breaks into the IRQ, a look, a wait or the split
; ends it there (net_split_broken, from net_nmi_gate), and the next frame
; has its own split.
net_split_flagged:
    php
net_split_guarded:              ; from here to net_split_back, the NMI ends it at net_split_made
    sei
    lda SPLIT_DONE
    bne net_split_made
    lda #$01
    sta SPLIT_FLAG
    jsr net_split
net_split_back:
    lsr SPLIT_FLAG
net_split_made:
    plp
    rts

; SPLIT, as it is, but for its PPUCTRL (net_split_ctrl, net_picture_split).
net_split:
    lda $40
    beq @across
    lda PPUSTATUS
    ldy #$24
    lda #$00
    sty PPUADDR
    sta PPUADDR
    sta PPUSCROLL
    sta PPUSCROLL
    beq @ctrl
@across:
    lda PPUSTATUS
    lda #$00
    sta PPUSCROLL
    lda SCROLL_Y
    sta PPUSCROLL
@ctrl:
    lda #$B1                    ; $A1 with the halves swapped: the picture's tiles from $0000
net_split_ctrl = * - 1
    sta PPUCTRL
    lda PPUMASK_COPY
    and #$EF
    sta PPUMASK
    inc SPLIT_DONE
net_split_cancel:               ; from net_split to here, the NMI ends it here
    rts
.assert net_split_cancel - net_irq_pushed < 256, error, "net_split_broken measures from net_irq_pushed in a byte"

; From net_nmi_gate: an NMI that broke into the IRQ, a look at the hit, a
; wait for it or the split has it end there, so that nothing of it goes
; into the frame the NMI begins: the IRQ to its end (net_irq_leave), a
; look or a wait to its RTS (net_split_none), the split before its writes
; past them (net_split_made), and in them, the rest left out
; (net_split_cancel). The stack holds this call's return, the NMI's Y, X
; and A, then the flags and the address it returns to. X and Y changed.
NMI_RETURN      = $0105         ; past the stack pointer in the gate: the address's low byte
BROKEN_RETURN   = NMI_RETURN + 2    ; and here, past this call's return
.macro NET_SPLIT_REGION last, target
    cpy #last - net_irq_pushed
    bcs :+
    lda #<target
    ldy #>target
    bne @back                   ; always: the targets are in the PRG RAM
:
.endmacro
net_split_broken:
    tsx
    lda BROKEN_RETURN,x
    sec
    sbc #<net_irq_pushed
    tay                         ; how far past net_irq_pushed it broke in
    lda BROKEN_RETURN+1,x
    sbc #>net_irq_pushed
    bne @done
    NET_SPLIT_REGION net_irq_leave, net_irq_leave
    cpy #net_irq_early - net_irq_pushed
    bcc @done                   ; in the IRQ's end
    NET_SPLIT_REGION net_poll_nmi_game, net_irq_leave
    NET_SPLIT_REGION net_split_guarded, net_split_none
    NET_SPLIT_REGION net_split_back, net_split_made
    cpy #net_split - net_irq_pushed
    bcc @done                   ; past its writes
    NET_SPLIT_REGION net_split_cancel, net_split_cancel
@done:
    rts
@back:
    sta BROKEN_RETURN,x
    tya
    sta BROKEN_RETURN+1,x
    lda #$00
    sta SPLIT_FLAG
    rts

; In place of L7_E8C3, which turns the picture and the NMI off for a
; screen's load of tiles into the CHR RAM (L7_F094, from the work): the
; same, then the split's IRQ off and the CHR RAM's halves in order, which
; the frame's split may have left swapped, or the tiles would go into the
; other half. After the NMI is off, so that no NMI swaps them again. A 0
; and the flags as the game's leaves them.
net_picture_off:
    lda PPUCTRL_COPY
    and #$7F
    sta PPUCTRL
    lda PPUSTATUS
    lda #$00
    sta PPUADDR
    sta PPUADDR
    sta PPUMASK
    sta MMC3_IRQ_OFF
    lda #$06
    sta MMC3_SELECT
    sta net_select_low
    lda #$07
    sta net_select_high
    lda #$00
    sta net_chr_mode
    rts

; In place of the lag's L7_E8B0: the scroll as it sets it, then the split.
net_picture_lag:
    jsr L7_E8B0
    jmp net_picture_split

; From the sprite pass's start: whether it turns the tiles over, and how it
; checks them for the $1000 table's. Sprite 0's tile, the four places the
; pass writes a tile (net_flip_1 to 4) and net_flip. In a stage that scrolls
; across the tiles are always turned over and not checked: there a sprite
; from $1000 only has the IRQ come early, which it allows for. In one that
; scrolls up a line full of them has the counter miss the line, and the
; IRQ comes late, after the hit, and the status bar starts lines below
; its place: so the pass checks each tile, and after a pass with a tile
; from $1000 the next does not turn them over, and its frame is the
; game's, with no swap and no IRQ, until a pass has none. X and Y
; changed.
NET_CHECK_TURNED = 0            ; net_check_form: turned over, a tile with bit 0 clear was $1000's
NET_CHECK_AS_IS  = 1            ; not turned over: one with bit 0 set
NET_CHECK_NONE   = 2            ; no check
OPCODE_LSR_A     = $4A
OPCODE_BCS       = $B0
OPCODE_BCC       = $90
net_flip_set:
    ldy #$00                    ; 1 to turn the tiles over
    ldx #NET_CHECK_NONE
    lda SPLIT_ON
    beq @set
    iny
    ldx #NET_CHECK_TURNED
    lda $40
    bne @set                    ; scrolls up: always, for the IRQ's wait (net_irq)
    bit net_flip
    bvs @set                    ; the last pass had no tile from $1000
    dey
    ldx #NET_CHECK_AS_IS
@set:
    sty $0201
    sty net_flip_1
    sty net_flip_2
    sty net_flip_3
    sty net_flip_4
    lda #FLIP_EXACT
    cpy #$00
    beq :+
    lda #FLIP_TILES | FLIP_EXACT
:   sta net_flip
    cpx net_check_form
    beq @done
    stx net_check_form
    cpx #NET_CHECK_NONE
    beq @none
    lda #OPCODE_BCS
    cpx #NET_CHECK_TURNED
    beq :+
    lda #OPCODE_BCC
:   ldx #OPCODE_LSR_A
    ldy #$03
.repeat 4, i
    stx .ident(.sprintf("net_check_%d", i + 1))
    sta .ident(.sprintf("net_check_%d", i + 1)) + 1
    sty .ident(.sprintf("net_check_%d", i + 1)) + 2
.endrep
@done:
    rts
@none:                          ; a JMP past the check
    lda #OPCODE_JMP
.repeat 4, i
    sta .ident(.sprintf("net_check_%d", i + 1))
.endrep
.repeat 4, i
    lda #<(.ident(.sprintf("net_check_%d", i + 1)) + 6)
    sta .ident(.sprintf("net_check_%d", i + 1)) + 1
    lda #>(.ident(.sprintf("net_check_%d", i + 1)) + 6)
    sta .ident(.sprintf("net_check_%d", i + 1)) + 2
.endrep
    rts

; From the sprite pass: a tile that was the $1000 table's. A changed.
net_flip_inexact:
    lda net_flip
    and #<~FLIP_EXACT
    sta net_flip
    rts
