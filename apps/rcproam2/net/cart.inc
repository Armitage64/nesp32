; Netplay: the cartridge. rcproam2.asm includes it when NETPLAY is defined.
;
; The netplay ROM is on an MMC5 with 512 KB of PRG ROM, 8 KB of PRG RAM at
; $6000 and 8 KB of CHR RAM, where the game's own board is an AxROM with
; 256 KB and no PRG RAM (net/rcproam2_net.cfg). The game's eight 32 KB
; banks are the first half of the ROM, where they were; banks 8 to 15 are
; the netplay's.
;
; AxROM switches all of $8000-$FFFF at once. The MMC5 is in PRG mode 1:
; two 16 KB banks, $8000 by $5115 and $C000 by $5117, so a 32 KB bank is
; two writes. (Mode 0, 32 KB in one write, stops an EverDrive N8 replica:
; tools/mmc5test.) $5117 goes first: it swaps the half the stub is in,
; and the code goes on at the same address in the new bank, where the
; stub is the same. An NMI between the two writes finds $C000 already the
; new bank, and its stub puts the new bank back in both halves.
;
; AxROM's bit 4 of the bank's write picks the one screen: the game writes
; its banks' numbers ($00-$07) everywhere but at the race's status bar
; ($10). The MMC5 has it in $5105: $00 all four nametables from the
; console's first, $55 all from its second.
;
; CHR mode 1 (4 KB): $5123 = 0 and $5127 = 1 are the 8 KB of CHR RAM.
; The game turns on 8x16 sprites in one of its screens, and then the MMC5
; fetches the background by its second set ($512B = 1, the background's
; table at $1000), and $2007 goes by the set written last: the first.

.include "net_ram.inc"

MMC5_PCM_IRQ    = $5010
MMC5_SOUND      = $5015
MMC5_PRG_MODE   = $5100
MMC5_CHR_MODE   = $5101
MMC5_RAM_P1     = $5102
MMC5_RAM_P2     = $5103
MMC5_EXRAM      = $5104
MMC5_NT         = $5105
MMC5_RAM_BANK   = $5113
MMC5_PRG8       = $5115         ; 16 KB at $8000 in PRG mode 1; bit 7 ROM
MMC5_PRGC       = $5117         ; 16 KB at $C000 in PRG mode 1
MMC5_CHR_LO     = $5123         ; 4 KB at $0000, in CHR mode 1
MMC5_CHR_HI     = $5127         ; 4 KB at $1000
MMC5_CHR_BG     = $512B         ; the background's, with 8x16 sprites
MMC5_CHR_UPPER  = $5130
MMC5_SPLIT      = $5200
MMC5_IRQ_LINE   = $5203
MMC5_IRQ_STAT   = $5204

NT_A            = $00           ; $5105: AxROM's first screen
NT_B            = $55           ; and its second
NET_BANK        = 15            ; the netplay's bank with the reset

; The stub at $FF80 that every bank ends with, the MMC5's for AxROM's: the
; reset, the NMI and the call into another bank at the same addresses as
; the game's, so that nothing else moves. bank is the bank's number, which
; its NMI keeps as the original's does; the names are the bank's labels for
; them in the converted source.
;
; The switch is a call (net_switch): it costs a little more than the
; original's single write, and the stack two bytes more for a moment,
; where the original's code goes deeper after it.
.macro NET_STUB bank, reset, nmi, far_call, far_jump, table
.local switch, banks, nmi_tail
; $FF80, the reset vector: the netplay's last 16 KB at $C000, where this
; goes on at $FF85 (net_reset), whatever the bank was.
reset:
    .assert * = $FF80, error
    lda #$FF
    sta MMC5_PRGC
.if bank = 0
    jmp GAME_RESET              ; net_reset ends here, in bank 0
.elseif bank = NET_BANK
    jmp net_reset
.else
    jmp reset                   ; never: no bank but 15 is at $C000 after the write
.endif
    .byte $FF

; Bank 0 and the playfield's screen in line, not by a call to switch: the
; race's NMI has to write its tiles and turn the picture on within the
; vblank, with little to spare (net/ticks.inc, net_nmi). The carry is the
; NMI's own until RTI.
nmi:
    .assert * = $FF89, error
    .assert NT_A = 0, error
    pha
    txa
    pha
    tya
    pha
    lda #bank
    pha
    lda #$82
    sta MMC5_PRGC
    lda #$80
    sta MMC5_PRG8
    asl a                       ; NT_A
    sta MMC5_NT
    sta net_nt
    jsr NMI_MODE
    jmp nmi_tail
    .res $FFA7 - $FF80 - (* - reset), $FF

; X the bank, Y the index into its table of addresses at $8000: in the PRG
; RAM (net_far_call, net/ticks.inc), where the banks switch from under
; nothing, so the switch is in line both ways.
far_call:
    .assert * = $FFA7, error
    jmp net_far_call

far_jump:
    jmp (FAR_TARGET)

; Bank X in all of $8000-$FFFF, and the screen net_nt: the first, as
; AxROM's write of a bank's number picks it, but in a session's race
; between the split's IRQ at the picture's foot and the split (net_irq,
; net/ticks.inc), where it is the status bar's. X and the carry kept; A
; is 0 with the first screen.
switch:
    lda banks,x
    sta MMC5_PRGC
    and #<~$02
    sta MMC5_PRG8
    lda net_nt
    sta MMC5_NT
    rts

; $5117's value for each bank: its second 16 KB, as ROM; $5115's is its
; first, without bit 1. The game's eight and the netplay's code's; bank 15
; is never switched to, nor has the NMI on.
banks:
table:
    .assert * = NET_BANKS, error
.repeat NET_CODE_BANK + 1, number
    .byte $82 + number * 4
.endrepeat

nmi_tail:
    pla
    tax
    jsr switch
    pla
    tay
    pla
    tax
    pla
    bit PPUSTATUS
    rti

; inc FRAME_COUNT in each NMI that counts it, in bank 0 and bank 4: in a
; tick only (net/ticks.inc). Here, for the same address in every bank.
    .assert * = NET_COUNT_FRAME, error
    bit net_ticking
    bpl :+
    inc FRAME_COUNT
:   rts

; The IRQ vector of every bank: the status bar's split by the MMC5's
; scanline IRQ (net_irq, in the PRG RAM: net/ticks.inc).
    .assert * = NET_IRQ, error
    jmp net_irq
    .res $FFFA - $FF80 - (* - reset), $FF
.endmacro

NET_BANKS       = $FFBE         ; the stub's table of $5117's values, read by net_far_call
NET_COUNT_FRAME = $FFD5
NET_IRQ         = $FFDE

.include "ticks.inc"
