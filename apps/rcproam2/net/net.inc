; Netplay: the netplay's banks, after the game's eight. rcproam2.asm
; includes it at its end when NETPLAY is defined.
;
; Bank 15 is the last 32 KB of the ROM, which the MMC5 has at $E000 when
; it is switched on ($5117 = $FF), so its reset (net_reset) is the first
; code to run. Its stub is the game's, so that a reset in any bank comes
; here too.

.segment "NETRESET"

; The MMC5 set up as tools/mmc5test does, in the order of the MMC5 test
; ROM an EverDrive N8 replica runs: the picture and every IRQ off, PRG mode
; 3 with $5117 = $FF (this code, in the last 8 KB), then the modes the game
; needs. Then bank 0, and the game's own reset, as the original's stub at
; $FF80 goes to it. Nothing here waits for a vblank: the game's reset
; does, and counts the time it waits for its random numbers.
net_reset:
    sei
    cld
    ldx #$00
    stx PPUCTRL
    stx PPUMASK
    stx MMC5_PCM_IRQ
    stx MMC5_IRQ_STAT
    stx DMC_FREQ
    lda #$40
    sta JOY2                    ; the APU's frame counter: no IRQ
    lda #$FF
    sta MMC5_PRGC
    lda #$03
    sta MMC5_PRG_MODE
    stx MMC5_SPLIT
    stx MMC5_IRQ_STAT
    stx MMC5_NT
    stx MMC5_CHR_UPPER
    stx MMC5_RAM_BANK
    stx MMC5_SOUND
    stx APU_STATUS
    lda #$01
    sta MMC5_CHR_MODE
    sta MMC5_CHR_BG
    stx MMC5_CHR_LO
    sta MMC5_CHR_HI
    lda #$02
    sta MMC5_EXRAM              ; ExRAM as RAM
    sta MMC5_RAM_P1             ; the PRG RAM writable
    lda #$01
    sta MMC5_RAM_P2
    sta MMC5_PRG_MODE           ; 16 KB banks: $C000 is still this, the last
    lda #$80
    sta net_ticking             ; net/ticks.inc's: with no session, every NMI a tick
    stx net_ticks
    stx net_session
    stx net_irq_on
    .assert NT_A = 0, error
    stx net_nt
    lda #$80
    sta net_display             ; with no session, in every NMI
    stx net_mode                ; no session, nor menu, past a reset: one
    stx net_menu                ; ordered is in net_boot (net_title)
    ldx #$00                    ; the split's IRQ handler, the delays and the
:   lda __NETIRQ_LOAD__,x       ; table of waits into the PRG RAM
    sta __NETIRQ_RUN__,x
    inx
    cpx #<__NETIRQ_SIZE__
    bne :-
    lda #$80
    sta MMC5_PRG8               ; bank 0's first half
    lda #$82
    jmp NET_RESET_SWITCH        ; and its second: on at $FF85 in bank 0

; The write to $5117 in the stub's reset, at $FF82: what comes after it is
; bank 0's.
NET_RESET_SWITCH = $FF82

.import __NETIRQ_LOAD__, __NETIRQ_RUN__, __NETIRQ_SIZE__
.assert __NETIRQ_SIZE__ < $100, lderror, "the PRG RAM's code: the copy counts on fewer than 256 bytes"

.segment "NETSTUB"
    NET_STUB NET_BANK, NET_STUB_RESET, NET_STUB_NMI, NET_STUB_FAR_CALL, NET_STUB_FAR_JUMP, NET_STUB_BANKS

.segment "NETVECTORS"
    .addr NET_STUB_NMI, NET_STUB_RESET, NET_IRQ

; Bank 8: the session (net/session.inc) and the menu (net/menu.inc), with
; the stub, which FAR_CALL goes on in as it switches.
.include "session.inc"
.include "menu.inc"

.segment "NETSTUB8"
    NET_STUB NET_CODE_BANK, NET8_RESET, NET8_NMI, NET8_FAR_CALL, NET8_FAR_JUMP, NET8_BANKS

.segment "NETVECTORS8"
    .addr NET8_NMI, NET8_RESET, NET_IRQ

