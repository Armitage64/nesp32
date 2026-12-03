; Netplay: the game's own work made quicker, for the frame time a session
; needs. net.inc includes it. The code is in the PRG RAM ($7400, NETFAST,
; which the reset copies there), which every bank sees, so the game's
; code in any bank reaches it without a switch.
;
; None of it changes what the game does: the same bytes reach the same
; places as the original's routines put them, sooner.

net_car_now     = $601E         ; $5117 of the routine of the last car picture picked; 0: in $01-$80
net_car_code    = $601F         ; 2: its address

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

; In the race's work, for FAR_CALL 2,#$12: the picture of car $0440.
; A and X as FAR_CALL leaves them, net_nt.
net_car_pick:
    ldx $0440
    ldy $05EA,x
    lda net_car_page,y
    sta net_car_now
    beq @copy                   ; no routine: the original's copy
    lda net_car_lo,y
    sta net_car_code
    lda net_car_hi,y
    sta net_car_code + 1
    lda net_nt
    tax
    rts
@copy:
    ldx #$02
    ldy #$12
    jmp FAR_CALL

; In the race's NMI, at the first of its 128 writes of $01-$80 (PPUADDR is
; the car's tiles already): the routine in at $C000 and run, and bank 0's
; second half back. 39 cycles of its own, against 896 for the 128 writes.
net_car_tiles:
    lda net_car_now
    beq @zero_page
    sta MMC5_PRGC
    jsr @go
    lda #$82                    ; bank 0's second half
    sta MMC5_PRGC
    jmp NET_CAR_DONE
@go:
    jmp (net_car_code)
@zero_page:
    lda $01
    sta PPUDATA
    jmp NET_CAR_ZP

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
