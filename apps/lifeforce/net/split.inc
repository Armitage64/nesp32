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
; (stage 3's big ones, some in stage 2), which turned over are fetched from
; $0000, and a line with one of those after another sprite is counted
; twice: the IRQ comes early, before the hit. Then, if the work is under
; way, the IRQ hands the split back to the work's looks for this frame, as
; the game's own but for the split's PPUCTRL (WAYS_SWAPPED); if
; the work is done, the CPU has nothing else to do, and the IRQ waits for
; the hit itself.

; The line the IRQ comes at the end of: the counter is loaded on the line
; before the picture's first and counts each line from there.
SPLIT_LINE      = 197
MMC3_IRQ_LATCH  = $C000
MMC3_IRQ_RELOAD = $C001
MMC3_IRQ_ON     = $E001
; The pause when the hit has come before the IRQ, as it does: for the
; writes to come at the dots of line 198 that the game's own come at.
SPLIT_PAUSE     = 7
; The game's pause, when the hit comes while it waits.
GAME_PAUSE      = $0A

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
    lda #SPLIT_LINE + 1
    sta MMC3_IRQ_LATCH
    sta MMC3_IRQ_RELOAD
    sta MMC3_IRQ_ON
    cli                         ; the game's work runs in the NMI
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

; The IRQ: once a frame, at the end of line 197. A and Y kept.
net_irq:
    sta MMC3_IRQ_OFF            ; answered, and off until the next NMI
    pha
    tya
    pha
    lda PICTURE_DELAY
    bne net_irq_leave
    lda SPLIT_ON
    beq net_irq_leave
    ldy #SPLIT_PAUSE
    lda PPUSTATUS
    asl a
    bmi net_irq_pause           ; the hit has come, as it should have
    lda WORK_DONE
    beq net_irq_early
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

; Early, with the work under way: its looks make the split, and its wait at
; its end if the hit has not come by then.
net_irq_early:
    lda #WAYS_SWAPPED
    sta net_ways
    lda #OPCODE_JMP
    sta net_poll
    sta net_poll_nmi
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
net_split_flagged:
    lda #$01
    sta SPLIT_FLAG
    jsr net_split
    lsr SPLIT_FLAG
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
