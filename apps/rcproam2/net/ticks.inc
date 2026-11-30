; Netplay: the game's ticks. cart.inc includes it; its code is in bank 0's
; free space before the stub (FREE_0_7D27), where the NMI and the main
; code that it hooks are.
;
; Not all of R.C. Pro-Am II goes by its frames. The race is all in the
; NMI, a frame of it in each, but elsewhere the game's work is in the main
; code, a frame at a time, and some of it takes as long as the board
; takes: a screen's loading keeps the main code busy for many frames, and
; some screens are shown for a delay that is a busy loop. Meanwhile the
; NMI still reads the controllers and counts FRAME_COUNT, which the random
; numbers add in. On two consoles in a session (or on a board with slower
; bank switches) those take other numbers of frames, and the games part.
;
; So in a session (net_session) a tick is an NMI that finds the main code
; waiting for it (net_nmi): in the race always, and elsewhere in one of
; the waits of NET_WAITS. With no session, every NMI is one, as on the
; original's board: Rare's screens before the title, which a busy loop
; times and Start cuts short, come before any session. In a tick, as in the original, FRAME_COUNT goes up and the
; controllers are read. In an NMI that is not one, neither: FRAME_COUNT
; stands, and the controllers are as they were, with nothing newly
; pressed, as if the player held the same buttons. The delays count ticks
; (net_delay, net_delay_press), about as many as their frames on AxROM.

; In the PRG RAM, which the reset sets.
net_tick        = $6000         ; bit 7: the NMI under way, or the last, is a tick
net_ticks       = $6001         ; ticks, counted for the delays
net_count       = $6002         ; 2 bytes: a delay's ticks to go
net_where       = $6004         ; 3 bytes: the bank and address the NMI came at
net_session     = $6007         ; bit 7: in a session, where ticks are as here

; Where the main code waits for the NMI: bank, first and last instruction
; of each loop. Found by where the main code was at each NMI over the
; trace's games (a race's start and end, the screens after it); the race's
; NMIs are ticks whatever the main code is doing.
.macro NET_WAIT bank, first, last
    .byte bank
    .word first, last
.endmacro

.macro FILL_FREE_0_7D27

; NMI_MODE's first instruction, from the NMI's stub: which this NMI is.
; The stack has this call's return, NMI_MODE's, then the stub's pushes
; (the bank, Y, X, A) and the interrupt's (P, then the address the main
; code goes on at).
net_nmi:
    bit net_session
    bpl @tick                   ; no session: every NMI, as the original
    lda NMI_MODE_NUMBER
    beq @tick                   ; the race
    tsx
    lda $0105,x                 ; the bank
    sta net_where
    lda $010A,x                 ; where the main code was
    sta net_where + 1
    lda $010B,x
    sta net_where + 2
    ldx #$00
@entry:
    cpx #NET_WAITS_SIZE
    bcs @not
    lda net_where
    cmp net_waits,x
    bne @next
    lda net_where + 1           ; first <= address
    cmp net_waits + 1,x
    lda net_where + 2
    sbc net_waits + 2,x
    bcc @next
    lda net_waits + 3,x         ; address <= last
    cmp net_where + 1
    lda net_waits + 4,x
    sbc net_where + 2
    bcs @tick
@next:
    txa
    clc
    adc #5
    tax
    bne @entry

@not:
    lda #$00
    sta net_tick
    bit PPUSTATUS               ; NMI_MODE's own first instruction
    rts

@tick:
    lda #$80
    sta net_tick
    inc net_ticks
    bit PPUSTATUS
    rts

net_waits:
    NET_WAIT 0, $89EC, $89EF    ; L0_89E7's, for $075A
    NET_WAIT 0, RACE_WAIT, RACE_WAIT + 5
    NET_WAIT 0, $89B5, $89BD    ; the title's, for its timer or Start
    NET_WAIT 0, $89CA, $89D2
    NET_WAIT 2, $E68E, $E693    ; after a race, for $05EB
    NET_WAIT 4, $841A, $841F    ; mode 5's, for Start (RACE_OVER)
    NET_WAIT 0, $88DD, $88E5    ; mode 7's, for its timer or Start
    NET_WAIT 0, net_wait_tick_loop, net_wait_tick_loop + 3
    NET_WAIT 4, net_delay_4_wait, net_delay_4_wait + 3
NET_WAITS_SIZE = * - net_waits

; READ_PADS's first instruction: in a tick, on into the read; in an NMI
; that is not one, the buttons stay held and none is newly pressed.
net_read_pads:
    bit net_tick
    bpl @not
    lda PADS_HELD
    jmp READ_PADS + 3

@not:
    lda #$00
    sta PADS_PRESSED
    sta PADS_PRESSED + 1
    sta PADS_PRESSED + 2
    sta PADS_PRESSED + 3
    rts

; $8EC1's delay: X units, each some 41,000 cycles of the main code's,
; which with the NMI of the screens it is used on came to 1.5 frames.
; Here 3 ticks for every 2. A and X are 0 after, as the original.
net_delay:
    jsr net_units
@tick:
    jsr net_wait_tick
    jsr net_count_down
    bne @tick
    lda #$00
    tax
    rts

; $8E9E's: the same, but it ends at a button newly pressed on any of the
; four controllers, looked at every tick, unless RACE_OVER. Then A is
; what was pressed (not 0).
net_delay_press:
    jsr net_units
@tick:
    lda RACE_OVER
    bne @wait
    lda PADS_PRESSED
    ora PADS_PRESSED + 1
    ora PADS_PRESSED + 2
    ora PADS_PRESSED + 3
    bne @done
@wait:
    jsr net_wait_tick
    jsr net_count_down
    bne @tick
    lda #$00
    tax
@done:
    rts

; net_count = X + X / 2, at least 1.
net_units:
    txa
    lsr a
    sta net_count
    lda #$00
    sta net_count + 1
    txa
    clc
    adc net_count
    sta net_count
    bcc @carry
    inc net_count + 1
@carry:
    ora net_count + 1
    bne @done
    inc net_count
@done:
    rts

; net_count down by 1: Z set at 0.
net_count_down:
    lda net_count
    bne @low
    dec net_count + 1
@low:
    dec net_count
    lda net_count
    ora net_count + 1
    rts

; Wait for the next tick.
net_wait_tick:
    lda net_ticks
net_wait_tick_loop:
    cmp net_ticks
    beq net_wait_tick_loop
    rts
.endmacro
HAVE_FREE_0_7D27 = 1

; Bank 4's delay at $EA30, after mode 5's wait for Start: A units of some
; 330,000 cycles of the main code's, which is some 12 frames each. Here 12
; ticks each. A is 0 after, X and Y 0, the carry set, as the original.
NET_UNIT_TICKS_4 = 12

.macro FILL_FREE_4_6A40
net_delay_4:
    sta net_count
net_delay_4_unit:
    ldx #NET_UNIT_TICKS_4
net_delay_4_tick:
    lda net_ticks
net_delay_4_wait:
    cmp net_ticks
    beq net_delay_4_wait
    dex
    bne net_delay_4_tick
    dec net_count
    bne net_delay_4_unit
    ldy #$00
    lda #$00
    sec
    rts
.endmacro
HAVE_FREE_4_6A40 = 1
