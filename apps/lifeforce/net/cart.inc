; Netplay: the cartridge. lifeforce.asm includes it at its top when
; NETPLAY is defined.
;
; The netplay ROM is on an MMC3 with 8 KB of PRG RAM at $6000, where the
; game's own board, a UxROM, has none, and twice the game's PRG ROM, for
; the room: Contra's board (apps/contra/net/cart.inc), for the same reason.
; The game's 16 KB banks are the MMC3's 8 KB banks two by two, R6 at $8000
; and R7 at $A000, and its fixed bank 7 is the MMC3's last two, at $C000
; and $E000, the last in the file. Bank 8 comes after bank 6, and banks 9
; to 15 after it are empty (net/lifeforce_net.cfg). The 8 KB of CHR RAM
; are the game's as they were, the MMC3's CHR banks laid out in order over
; them, and the mirroring is vertical, as the game's board has it.
;
; The game's fixed bank has room for little (FREE_7_3F3B, 149 bytes):
; the reset's setting of the MMC3, which has to be there. The rest runs from
; the PRG RAM, which the reset fills from bank 8 before the game's own
; reset: the bank switch, which the game calls whatever bank it has in, and
; what the lag's NMI does after it.

.include "ram.inc"

MMC3_SELECT     = $8000        ; the register the next write to $8001 sets, and the modes
MMC3_DATA       = $8001
MMC3_MIRRORING  = $A000         ; 0 vertical
MMC3_PRG_RAM    = $A001         ; $80 on and writable
MMC3_IRQ_OFF    = $E000

NET_BANK        = 8             ; the game's number for the netplay's bank
NET_BANK_LOW    = 14            ; and its MMC3 8 KB banks
NET_BANK_HIGH   = 15

; The reset vector. Until the first write to $8000 sets the MMC3's mode,
; $C000 may be any bank: only $E000 on is known to be the last, and this
; is there. The PRG RAM on, the scanline counter's IRQ off, the CHR RAM in
; order, bank 8 in for its copy into the PRG RAM, then bank 0 (as the
; simulation's UxROM begins) and the game's reset.
HAVE_FREE_7_3F3B = 1
.macro FILL_FREE_7_3F3B
net_cart_start:
    sei
    cld
    ldx #$00
    stx MMC3_SELECT             ; PRG mode 0: the last two banks at $C000 and $E000
    stx MMC3_MIRRORING
    stx MMC3_IRQ_OFF
    lda #$80
    sta MMC3_PRG_RAM
    ldx #$05
:   stx MMC3_SELECT             ; R0 to R5
    lda net_chr_banks,x
    sta MMC3_DATA
    dex
    bpl :-
    lda #$06
    sta MMC3_SELECT
    lda #NET_BANK_LOW
    sta MMC3_DATA
    lda #$07
    sta MMC3_SELECT
    lda #NET_BANK_HIGH
    sta MMC3_DATA
    jsr net_copy
    jmp RESET

; R0 to R5: the CHR RAM in order, two banks of 2 KB and four of 1 KB.
net_chr_banks:
    .byte 0, 2, 4, 5, 6, 7
.endmacro

.pushseg

; Bank 8: its number first, as every bank of the game begins (LDA $8000
; is how the game tells which bank is in), then the copy.
.segment "NETBANK"
    .byte NET_BANK
.assert * = $8001, error

; The PRG RAM's image into the PRG RAM (the library's serial routines and
; its CRC table, this file's and net.inc's code, then the library's), its
; memory cleared, and bank 0 in. Each page of it as many times whatever is
; in it, so that every build takes as long: some 2 frames.
NET_IMAGE       = $8100         ; where it is in bank 8
NET_IMAGE_RUN   = $6000         ; and where it runs
NET_IMAGE_PAGES = >(NET_IMAGE_END - NET_IMAGE_RUN)
.import __CODE_RUN__, __CODE_SIZE__
.assert __CODE_RUN__ + __CODE_SIZE__ <= NET_IMAGE_END, error, "the PRG RAM's image runs into netplay's memory (net/ram.inc)"
net_copy:
    ldx #$00
@copy:
.repeat NET_IMAGE_PAGES, page
    lda NET_IMAGE + page * $100,x
    sta NET_IMAGE_RUN + page * $100,x
.endrep
    lda #$00
    sta NET_RAM,x
    inx
    beq :+
    jmp @copy
:
    ldy #$00
    jmp net_set_bank

.segment "NETRAM"

; Every bank's 8 KB halves, by the game's number for it. Bank 7, the fixed
; one, is the last in the file; bank 8 is after bank 6, and bank 9, the
; menu's, after it.
net_bank_low:
    .byte 0, 2, 4, 6, 8, 10, 12, 30, NET_BANK_LOW, 16
net_bank_high:
    .byte 1, 3, 5, 7, 9, 11, 13, 31, NET_BANK_HIGH, 17
.assert NET_MENU_BANK = 9, error, "bank 9 is the file's ninth: the MMC3's 16 and 17"

; SET_BANK_Y jumps here: the game's bank Y is R6 and R7, each a register
; picked by a write to $8000 and then its bank written to $8001. A is Y,
; as the original leaves it, with its flags.
net_set_bank:
    lda #$06
net_select_low = * - 1          ; R6, with the CHR banks' mode bit (net_chr, net/split.inc)
    sta MMC3_SELECT
    lda net_bank_low,y
    sta MMC3_DATA
    lda #$07
net_select_high = * - 1         ; R7, likewise
    sta MMC3_SELECT
    lda net_bank_high,y
    sta MMC3_DATA
    tya
    rts
net_set_bank_end:
.assert >net_set_bank = >(net_set_bank_end - 1), error, "net_lag_leave looks for it on one page"

; A lag's NMI (NMI_LAG) runs the sound engine in bank 3 and puts the bank
; back. It breaks into the last tick's work, which may have been in a
; switch, between a register picked and its bank written, and the switch
; would go on to write the rest to the NMI's pick. So once the bank is
; back this looks at where the NMI is to return to, and if that is in
; net_set_bank it returns to its start instead: the switch is made again
; from the first write, with the Y it had, which the NMI puts back. The
; stack holds this call's return, then the NMI's Y, X and A, then the
; CPU's flags and the address.
NET_LAG_RETURN  = $0107         ; past the stack pointer: the address's low byte

net_lag_leave:
    jsr net_set_bank
    tsx
    lda NET_LAG_RETURN+1,x
    cmp #>net_set_bank
    bne @done
    lda NET_LAG_RETURN,x
    cmp #<net_set_bank
    bcc @done
    cmp #<net_set_bank_end
    bcs @done
    lda #<net_set_bank
    sta NET_LAG_RETURN,x
@done:
    rts

.include "net.inc"
.include "menu.inc"

.popseg
