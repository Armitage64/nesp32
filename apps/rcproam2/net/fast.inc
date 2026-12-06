; Netplay: the game's own work made quicker, for the frame time a session
; needs. net.inc includes it. The code is in the PRG RAM ($7300, NETFAST,
; which the reset copies there), which every bank sees, so the game's
; code in any bank reaches it without a switch.
;
; None of it changes what the game does: the same bytes reach the same
; places as the original's routines put them, sooner.

net_car_now     = $601E         ; $5117 of the routine of the last car picture picked; 0: in $01-$80
net_car_code    = $601F         ; 2: its address
net_car_pic     = $602B         ; the last picture picked ($05EA's), when it has a routine
net_car_in      = $602C         ; 4: the picture in each car's tiles ($0440), or $FF: not known
net_car_skip    = $6030         ; bit 7: this NMI skipped its car's picture (net_attrs)

.pushseg
.segment "NETFAST"

; --- the cars' pictures -----------------------------------------------------
;
; The race's work copies one car's picture into $01-$80 each frame (bank
; 2's $8036, FAR_CALL 2,#$12), and the next NMI writes $01-$80 to that
; car's tiles: 1,370 cycles of copying and 896 in the vblank. Each picture
; is a routine of its own here (tools/fast_gen.py, CARS0-CARS3), which
; writes its bytes straight to PPUDATA: the copy becomes the note of which
; routine (net_car_pick), and the NMI runs it (net_car_tiles), some 740
; cycles at most with the bank switches.
;
; A smaller picture (fewer than 128 bytes) left the rest of $01-$80 as the
; last copy had it, which the NMI wrote to the rest of the car's tiles;
; here those tiles keep what they had. The sprites never show them (the
; picture's own tiles are all its sprites use).
;
; And a picture already in its car's tiles is not written again: the NMI
; writes one car's in turn ($0440, 0-3), and a car's picture changes only
; as it turns, so most NMIs had 740 cycles of writes that changed nothing.
; net_car_in has the picture each car's tiles have; it is forgotten
; (NET_CAR_FORGET, net/ticks.inc) at the reset and at a race's start and
; end, as other screens write the pattern tables, and after an NMI whose
; six bytes ($06EE, $830A) went to the cars' tiles (net_tiles_sent). Only
; 15 cycles more for an NMI that writes its picture. Pictures with no routine
; (the zero page's) are not kept.

; In the race's work, for FAR_CALL 2,#$12: the picture of car $0440.
; A and X as FAR_CALL leaves them, net_nt.
; $8A and $8B the picture's address and Y 0, as the copy leaves them.
net_car_pick:
    ldx $0440
    ldy $05EA,x
    cpy #NET_CAR_PICTURES
    bcs @copy                   ; past the game's table: the original's copy
    sty net_car_pic
    lda net_car_page,y
    sta net_car_now
    beq @copy                   ; no routine: the original's copy
    lda net_car_lo,y
    sta net_car_code
    lda net_car_hi,y
    sta net_car_code + 1
    lda net_car_src_lo,y
    sta $8A
    lda net_car_src_hi,y
    sta $8B
    ldy #$00
    lda net_nt
    tax
    rts
@copy:
    lda #$00
    sta net_car_now
    ldx #$02
    ldy #$12
    jmp FAR_CALL

; In the race's NMI, at the first of its 128 writes of $01-$80 (PPUADDR is
; the car's tiles already): the routine in at $C000 and run, and bank 0's
; second half back. 39 cycles of its own, against 896 for the 128 writes.
net_car_tiles:                  ; X is $0440, as the NMI left it
    ldy net_car_now
    beq @zero_page
    lda net_car_pic
    cmp net_car_in,x
    beq @same
    sta net_car_in,x
    sty MMC5_PRGC
    jsr @go
    lda #$82                    ; bank 0's second half
    sta MMC5_PRGC
    jmp NET_CAR_DONE
@same:
    lda #$80                    ; for net_attrs; cleared after the picture is
    sta net_car_skip            ; on (net_tiles_sent, net/ticks.inc)
    jmp NET_CAR_DONE
@go:
    jmp (net_car_code)
@zero_page:
    lda #$FF                    ; not kept
    sta net_car_in,x
    lda $01
    sta PPUDATA
    jmp NET_CAR_ZP

; --- the cars' and the objects' sprites ---------------------------------------
;
; Bank 5 draws a layout's sprites from the tables at $B527 and $B60E: the
; cars' with $C28E (by $B8, the car's picture), some 58 cycles a sprite;
; the track's objects', the cars' smoke and the like with $C10A, some 85.
; Each reads the layout's bytes through ($8A),y. Here each layout, plain and
; mirrored (bit 6 of $B9), is a routine with its bytes in its code
; (tools/fast_gen.py): some 42 and 61 a sprite. The cars' are in banks 11
; and 12 (SPR0-SPR3), the objects' from layout 100 up (those the race
; draws) in 13 and 14 (OBJ0-OBJ3), in pages of 16 KB for $8000, each with
; the tables of its routines at its start. Bank 5's second half stays in
; at $C000 (the routines read its $C43E), and its first is put back after
; (net_spr_back). They leave the RAM as the original's do, and X and Y;
; not A or the flags, which none of their callers reads. A layout with no
; routine goes to the original's.
net_spr_code    = $6023         ; 2: the routine's address

; In place of $C79D's jmp $C28E: X the car ($FB), $B8 and $B9 its picture
; and attributes.
net_car_sprites:
    ldy $B8
    cpy #NET_SPR_LAYOUTS
    bcs @original
    lda net_spr_page,y
    bne :+
@original:
    jmp $C28E
:   lda $06DA,x                 ; $C28E: blinking, every other 2 frames not drawn
    beq :+
    lda FRAME_COUNT
    and #$02
    beq :+
    rts
:   lda FRAME_COUNT             ; $C2B7: the colours cycling
    and #$04
    beq :+
    lda $06DE,x
    beq :+
    lda FRAME_COUNT
    and #$03
    sta $94
    lda $B9
    and #$FC
    ora $94
    sta $B9
:   lda net_spr_page,y
    sta MMC5_PRG8               ; the routines' page at $8000
    bit $B9
    bvs :+
    lda NET_SPR_N_LO,y
    sta net_spr_code
    lda NET_SPR_N_HI,y
    sta net_spr_code + 1
    jmp (net_spr_code)
:   lda NET_SPR_M_LO,y
    sta net_spr_code
    lda NET_SPR_M_HI,y
    sta net_spr_code + 1
    jmp (net_spr_code)

; In place of $C10A's first four bytes (lda $B7 / bne): the original goes
; on at $C10E.
OBJ_SPRITES_ON  = $C10E
net_obj_sprites:
    lda $B7
    beq :+
    rts                         ; the sprites are full
:   ldy $B8
    cpy #NET_OBJ_LAYOUTS
    bcs @original
    lda net_obj_page,y
    beq @original
    sta MMC5_PRG8
    bit $B9
    bvs @mirrored
    lda NET_OBJ_N_HI,y
    beq @back                   ; not this mirroring
    sta net_spr_code + 1
    lda NET_OBJ_N_LO,y
    sta net_spr_code
    jmp (net_spr_code)
@mirrored:
    lda NET_OBJ_M_HI,y
    beq @back
    sta net_spr_code + 1
    lda NET_OBJ_M_LO,y
    sta net_spr_code
    jmp (net_spr_code)
@back:
    lda #$80 + 5 * 4
    sta MMC5_PRG8
@original:
    jmp OBJ_SPRITES_ON

; A car off the screen, as bank 5's $C433: marked, and its sprites left.
net_spr_off:
    ldx $FB
    lda $0764,x
    ora #$04
    sta $0764,x
; The routines' end: bank 5's first half back at $8000.
net_spr_back:
    lda #$80 + 5 * 4
    sta MMC5_PRG8
    rts

; --- the sprite-0 wait's request ---------------------------------------------
;
; The race's sprite-0 wait (net_s0_wait) makes the exchange's request in
; bank 8 (net_exchange_early). FAR_CALL's return writes net_nt to the
; MMC5's screen ($5105), so it ran with the I flag set, and the split's IRQ,
; due about then, came late: up to 230 dots, some of the line below the
; status bar its screen's (Mesen against a real NES, 2026-12-05). Here the
; two halves only, no screen: IRQs are let in throughout, and from here on
; through the wait to the split, which the IRQ makes at its line.
net_far_early:
    lda #$82 + NET_CODE_BANK * 4
    sta MMC5_PRGC
    lda #$80 + NET_CODE_BANK * 4
    sta MMC5_PRG8
    jsr net_exchange_early
    lda #$82                    ; bank 0 back
    sta MMC5_PRGC
    lda #$80
    sta MMC5_PRG8
    cli
    rts

; --- the scroll's new row and column of tiles ---------------------------------
;
; As the track scrolls 8 pixels, the race's work builds the new row of 32
; tiles (bank 1's $80AF) or column of 30 ($8185) from the track's map into
; $046F or $0451, for the next NMI to send: some 1,460 and 1,550 cycles,
; most of it a loop of 36 or 37 a tile. Bank 3 has the same code at the
; same addresses, and bank 6 the same at others ($84ED, $85C3): whichever
; the track's theme picks is in when they run, and these read its map
; through ($8A) and ($8C) as they do. Here they are as they were but for
; their loops over the tiles, unrolled over a chunk of the map at a time
; (16 tiles wide, 8 high): 19 and 23 cycles a tile. Each leaves the RAM,
; X and Y as the original's does.
; A map byte of $FF picks a chunk $7F80 past the track's table: for the
; table at $A02C, $1FAC, whose 128 bytes run from the RAM's last mirror
; into the PPU's registers ($2000-$202B), read in the main code while the
; picture is drawn. What a console reads there goes by the PPU's place in
; the frame, and the tiles are in the digest: two consoles could part.
; Other tables would put it at the APU's, the MMC5's or the PRG RAM's.
; Here a chunk from $1F00 to $7FFF is taken in the RAM below ($07AC for
; $1FAC: the same bytes as the original's for its first 84, then the zero
; page's in place of the registers'). Found in the simulation, races 10 to
; 23 with the bench's driving; not in Mesen's 40 races with the probes'.
NET_TILES_ROW   = $046F
NET_TILES_COL   = $0451

; The row: L1_80AF.
net_row:
    lda #$20
    sta $90
    lda #$00
    sta $91
    lda $04DB
    sta $04DD
    lda $04D4
    sec
    sbc $04D7
    bmi @up
    ldx #$F0
    jmp @go
@up:
    lda $04DD
    clc
    adc #$08
    cmp #$F0
    bcc :+
    sbc #$F0
:   sta $04DD
    ldx #$08
@go:
    txa
    clc
    adc $04D4
    sta $9E
    lda $04D5
    adc #$00
    sta $9F
    lda $04D2
    clc
    adc #$08
    sta $9C
    lda $04D3
    adc #$00
    sta $9D
    lda $9C
    asl a
    lda $9D
    rol a
    and #$1F
    sta $8A
    lsr $9F
    lda $9E
    ror a
    and #$E0
    ora $8A
    sta $8A
    lda $9F
    and #$07
    sta $8B
    lda $8A
    clc
    adc $044C
    sta $8A
    lda $8B
    adc $044D
    sta $8B
    lda $9C
    lsr a
    lsr a
    lsr a
    and #$1F
    tax
    and #$0F
    sta $9D
    lda $9E
    asl a
    and #$70
    ora $9D
    sta $92
net_row_chunk:                  ; L1_8124
    ldy $91
    lda ($8A),y
    lsr a
    sta $8D
    lda #$00
    ror a
    adc $0448
    sta $8C
    lda $8D
    adc $0449
    bmi :+                      ; the track's table of chunks, as it should be
    cmp #$1F                    ; past it (a map byte of $FF, NET_CHUNK_PAST):
    bcc :+                      ; not the PPU's registers, the MMC5's or the
    and #$07                    ; PRG RAM's, but the RAM they would mirror
:   sta $8D
    lda $92                     ; this chunk's tiles: to its right edge,
    and #$0F                    ; or as many as are left
    eor #$0F
    sec
    adc #$00                    ; 16 less the first column
    cmp $90
    bcc :+
    lda $90
:   tay
    eor #$FF
    sec
    adc $90
    sta $90
    lda net_row_entry_lo - 1,y
    sta @to + 1
    lda net_row_entry_hi - 1,y
    sta @to + 2
    ldy $92
@to:
    jmp net_row_tiles
net_row_next:
    lda $90
    beq @done
    tya                         ; the next chunk to the right, from its first column
    sec
    sbc #$10
    sta $92
    inc $91
    jmp net_row_chunk
@done:
    dey                         ; the last tile's, as the original leaves it
    lda $04DD                   ; L1_815B
    and #$F8
    sta $044F
    lda #$00
    asl $044F
    rol a
    asl $044F
    rol a
    ora #$20
    sta $0450
    lda $04D4
    sta $04D7
    lda #$01
    sta $04DF
    rts

; 16 tiles of a chunk's row, entered at the 16th from the end for 16.
net_row_tiles:
.repeat 16, tile
.ident(.sprintf("net_row_tile%d", tile)):
    lda ($8C),y
    sta NET_TILES_ROW,x
    iny
    inx
    cpx #$20
    bne :+
    ldx #$00
:
.endrepeat
    jmp net_row_next

net_row_entry_lo:
.repeat 16, count
    .byte <.ident(.sprintf("net_row_tile%d", 15 - count))
.endrepeat
net_row_entry_hi:
.repeat 16, count
    .byte >.ident(.sprintf("net_row_tile%d", 15 - count))
.endrepeat

; The column: L1_8185.
net_column:
    lda #$1E
    sta $90
    lda #$00
    sta $91
    lda $04D2
    sec
    sbc $04D6
    bmi @left
    ldx #$00
    ldy #$01
    jmp @go
@left:
    ldx #$08
    ldy #$00
@go:
    txa
    clc
    adc $04D2
    sta $9C
    tya
    adc $04D3
    sta $9D
    lda $04D4
    clc
    adc #$08
    sta $9E
    lda $04D5
    adc #$00
    sta $9F
    lda $9C
    asl a
    lda $9D
    rol a
    and #$1F
    sta $8A
    lsr $9F
    lda $9E
    ror a
    and #$E0
    ora $8A
    sta $8A
    lda $9F
    and #$07
    sta $8B
    lda $8A
    clc
    adc $044C
    sta $8A
    lda $8B
    adc $044D
    sta $8B
    lda $04DB
    clc
    adc #$08
    cmp #$F0
    bcc :+
    sbc #$F0
:   lsr a
    lsr a
    lsr a
    and #$1F
    tax
    lda $9C
    lsr a
    lsr a
    lsr a
    and #$0F
    sta $9D
    lda $9E
    asl a
    and #$70
    ora $9D
    sta $92
net_col_chunk:                  ; L1_8204
    ldy $91
    lda ($8A),y
    lsr a
    sta $8D
    lda #$00
    ror a
    adc $0448
    sta $8C
    lda $8D
    adc $0449
    bmi :+                      ; the track's table of chunks, as it should be
    cmp #$1F                    ; past it (a map byte of $FF, NET_CHUNK_PAST):
    bcc :+                      ; not the PPU's registers, the MMC5's or the
    and #$07                    ; PRG RAM's, but the RAM they would mirror
:   sta $8D
    lda $92                     ; this chunk's tiles: to its foot, or as
    lsr a                       ; many as are left
    lsr a
    lsr a
    lsr a
    eor #$07
    sec
    adc #$00                    ; 8 less the first row
    cmp $90
    bcc :+
    lda $90
:   tay
    eor #$FF
    sec
    adc $90
    sta $90
    lda net_col_entry_lo - 1,y
    sta @to + 1
    lda net_col_entry_hi - 1,y
    sta @to + 2
    ldy $92
    clc
@to:
    jmp net_col_tiles
net_col_next:
    lda $90
    beq @done
    lda $92                     ; the next chunk down, from its first row
    and #$0F
    sta $92
    lda $91
    clc
    adc #$20
    sta $91
    jmp net_col_chunk
@done:
    tya                         ; the last tile's, as the original leaves it
    sec
    sbc #$10
    tay
    lda $9C                     ; L1_8243
    lsr a
    lsr a
    lsr a
    sta $044E
    lda $04D2
    sta $04D6
    lda #$02
    sta $04E0
    rts

; 8 tiles of a chunk's column, entered at the 8th from the end for 8. The
; carry is clear throughout: Y is below $80 and X below $1E but where it
; goes round.
net_col_tiles:
.repeat 8, tile
.ident(.sprintf("net_col_tile%d", tile)):
    lda ($8C),y
    sta NET_TILES_COL,x
    tya
    adc #$10
    tay
    inx
    cpx #$1E
    bne :+
    ldx #$00
    clc
:
.endrepeat
    jmp net_col_next

net_col_entry_lo:
.repeat 8, count
    .byte <.ident(.sprintf("net_col_tile%d", 7 - count))
.endrepeat
net_col_entry_hi:
.repeat 8, count
    .byte >.ident(.sprintf("net_col_tile%d", 7 - count))
.endrepeat

; --- the scroll's colours ----------------------------------------------------
;
; The playfield's colours, its attributes, are kept whole in $048F-$04CE
; (8 rows of 8 bytes, the screen's $23C0-$23FF). When the scroll crosses a
; 16-pixel line, the race's work changes one row of them (bank 1's $8302,
; for a new row of tiles) or one column ($865C), and queues all 64 bytes
; for the NMIs ($04D0 = 8 rows; $F17D sends 5, 3 or none a frame, by the
; tiles due with them, some 100 cycles a row). So the new tiles at the
; screen's edge had the old colours for a frame or two, three when a row
; and a column of tiles came together; the original's own. Bank 3 has the
; same at the same addresses, bank 6 at others.
;
; Here the builder notes which row or column it changed, and the NMI after
; sends only that: some 100 cycles for a row, 130 for a column, at once,
; in place of 800 over two or three NMIs. A second change before that NMI,
; or one while the original's queue is still being sent, queues the whole
; as the original did. Measured in Mesen on the original (race 1): at
; least 525 cycles of the vblank are left after its last write to the
; PPU, a row and a column of tiles due or not (probes/attrs.lua).
NET_ATTRS       = $048F
NET_ATTRS_LEFT  = $04D0         ; rows of the 8 still to send, $F17D's
net_attr_row    = $6029         ; bit 7: the row (bits 3-5, times 8) to send
net_attr_col    = $602A         ; bit 7: the column (bits 0-2) to send

; The row's builder's end, in place of its lda #$08 / sta $04D0 / rts:
; $A7 is the row times 8. The column's, with X the column. X and Y kept.
net_attr_row_built:
    lda NET_ATTRS_LEFT
    ora net_attr_row
    bne net_attr_whole          ; the original's queue under way, or one waits
    lda $A7
    ora #$80
    sta net_attr_row
    rts
net_attr_col_built:
    lda NET_ATTRS_LEFT
    ora net_attr_col
    bne net_attr_whole
    txa
    ora #$80
    sta net_attr_col
    rts
net_attr_whole:
    lda #$00
    sta net_attr_row
    sta net_attr_col
    lda #$08
    sta NET_ATTRS_LEFT
    rts

; The race's attributes (RACE_ATTRIBUTES, $91FF: the tiles, then what
; $F17D picked of the queue), then the row and the column noted. The NMI
; turns the picture on after its OAM DMA, which has to be before the
; pre-render line's copy of the scroll (README.md, the shop's jumps); so
; with a row and a column of tiles due, when $F17D sends none, the column
; goes too only in an NMI that skipped its car's picture (net_car_tiles);
; else in the next NMI.
net_attrs:
    jsr RACE_ATTRIBUTES
    lda net_attr_row
    bpl @column
    ldy #$10                    ; +1 across, as $939F has it
    sty PPUCTRL
    ldy #$23
    sty PPUADDR
    and #$38
    tax
    ora #$C0
    sta PPUADDR
.repeat 8, i
    lda NET_ATTRS + i,x
    sta PPUDATA
.endrepeat
    lda #$00
    sta net_attr_row
    lda TILES_ROW
    beq @column
    lda TILES_COLUMN
    beq @column
    bit net_car_skip            ; both: the column waits, unless the car's
    bpl @done                   ; picture was not written
@column:
    lda net_attr_col
    bpl @done
    and #$07
    tax
    ldy #$14                    ; +32 down: rows 0 and 4 for one address
    sty PPUCTRL
    ldy #$23
.repeat 4, i
    sty PPUADDR
    txa
    ora #$C0 + i * 8
    sta PPUADDR
    lda NET_ATTRS + i * 8,x
    sta PPUDATA
    lda NET_ATTRS + (i + 4) * 8,x
    sta PPUDATA
.endrepeat
    lda #$00
    sta net_attr_col
@done:
    rts

; --- the race's far calls ---------------------------------------------------
;
; FAR_CALL X,#Y (net_far_call, net/ticks.inc) reads the routine's address
; from the bank's table, writes it to FAR_TARGET, switches both halves and
; the screen, calls it, then switches bank 0 and the screen back: some 85
; cycles, against the original's 42 for AxROM's one write. The race's work
; makes some 14 a frame. Those are made here straight, each to the routine
; it always calls (NET_FAR_X_YY, tools/fast_gen.py): the two halves in, the
; routine called, bank 0's halves back, some 45 cycles.
;
; Left out, as nothing in the race needs them: the screen's writes (in the
; race's work $5105 is net_nt already: the split and the IRQ write both,
; and the game writes $5105 itself only in its NMI and its screens'
; clearing), and FAR_TARGET (only the stub's jmp reads it). The routine
; gets X and Y as FAR_CALL's had them, the bank and the index; after, A
; and X are net_nt, as FAR_CALL leaves them, and the carry the routine's.
.macro NET_FAR bank, index
.ident(.sprintf("net_far_%d_%02X", bank, index)):
    lda #$82 + bank * 4
    sta MMC5_PRGC
    lda #$80 + bank * 4
    sta MMC5_PRG8
    ldx #bank
    ldy #index
    jsr .ident(.sprintf("NET_FAR_%d_%02X", bank, index))
    lda #$82                    ; bank 0
    sta MMC5_PRGC
    lda #$80
    sta MMC5_PRG8
    lda net_nt
    tax
    rts
.endmacro

    NET_FAR 1, $00              ; the scroll's tiles, by the track's theme (D317)
    NET_FAR 3, $00
    NET_FAR 6, $04
    NET_FAR 2, $24              ; the race's NMI's end (848A)
    NET_FAR 2, $28              ; F495
    NET_FAR 2, $30              ; the race's NMI (8407)
    NET_FAR 3, $06              ; the race's NMI (after the cars' picture)
    NET_FAR 5, $00              ; a track object drawn (E241)
    NET_FAR 5, $02              ; the race's NMI: the sprites (846F)
    NET_FAR 5, $04              ; the race's NMI (8407)
    NET_FAR 5, $0E              ; B28D, twice a frame
    NET_FAR 5, $10              ; each car (B5A8, B60E)
    NET_FAR 6, $00              ; E2A6

.popseg
