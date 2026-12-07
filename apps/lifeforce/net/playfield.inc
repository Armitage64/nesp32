; Netplay: the background's map, looked up faster. net/net.inc includes
; it, unless NET_SLOW is defined; it runs from the PRG RAM. $E3B8 jumps
; here, in place of its own work.
;
; $E3B8 takes a point of the screen (A across, Y down) to its bit in the
; map of what the background has there, 4 bytes a row of 32 cells, a page
; for each of the two nametables, at $0500: in A, the bit, with Z set if
; nothing is there. The objects that keep to the ground ask it some 12
; times a tick ($CC9C, $CD8D). The cell's column and its bit in the byte
; are read from tables here, where the game shifts for them, and the
; nametable's bit is kept as the byte's top bit at once.
;
; Everything it leaves is left the same: A, X, Y, the four flags, $00,
; $07, PAD_1 and PAD_2 (tests/test_playfield.py, on any memory).

net_playfield:
    sty $00
    clc
    adc SCROLL_X
    tay
    rol a                       ; the carry out of the column: the next nametable
    eor PPUCTRL_COPY
    lsr a
    lda #$00
    ror a                       ; the nametable's bit, as the byte's top bit
    sta $07
    lda net_cell_bit,y
    sta PAD_1
    lda net_cell_byte,y
    sta PAD_2
    lda $00
    clc
    adc SCROLL_Y
    bcs @wrap
    cmp #$F0
    bcc @row
@wrap:
    adc #$0F                    ; the carry set: past the 240 lines, 16 on
@row:
    and #$F8
    lsr a                       ; the carry clear, as the game's ROR leaves it
    ora $07
    ora PAD_2
    sta $07
    tay
    lda $0500,y
    ldy PAD_1
    and L7_E602,y
    rts

; By the column's pixel: the cell's bit in its byte, and the byte in the row.
net_cell_bit:
.repeat 256, i
    .byte (i >> 3) & 7
.endrep
net_cell_byte:
.repeat 256, i
    .byte i >> 6
.endrep
