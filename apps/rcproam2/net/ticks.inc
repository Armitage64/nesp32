; Netplay: the game's ticks, and the session's hooks in the game. cart.inc
; includes it; its code is in bank 0's free space before the stub
; (FREE_0_7D27), where the NMI and the main code that it hooks are, and
; the session's own is in bank 8 (net/session.inc).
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
; So in a session (net_session) each NMI is one of four, decided as it
; begins (net_nmi). (The race's NMI comes in its mode before the race is
; under way, while the main code draws the track, and those are lags as
; any other: the original runs the race's work in them, as many times as
; the drawing takes frames.)
;
;   the menu's  while the menu has the console: none of the game's NMI runs
;   a lag       the main code is at work (a load), not waiting for the NMI.
;               The game's NMI runs, but does not read the controllers, which
;               stay as they were with nothing newly pressed, nor count
;               FRAME_COUNT. Nothing else it does in a load changes the game
;   a tick      the main code waits for the NMI (in one of NET_WAITS: in the
;               race, RACE_WAIT), and both players' buttons for the tick
;               are here: the game's NMI runs, with them as its controllers
;   a stall     it waits, but the buttons are not here. In the race the NMI
;               draws (the status bar's split included) and plays the music,
;               and leaves out the race's work (net_ee1d, net_race); on the
;               other screens it plays the music alone
;
; The exchange with the nesp32 is made in each NMI of a session once its
; writes to the PPU are done: in the race after the split (net_race), on
; the other screens where the game reads the controllers (net_read_pads),
; and at once in a stall, which writes nothing. It brings the buttons for
; the ticks ahead; a tick is taken with the buttons that earlier NMIs'
; exchanges brought.
;
; With no session every NMI is a tick, as on the original's board: Rare's
; screens before the title, which a busy loop times and Start cuts short,
; come before any session. The game's delays count ticks (net_tick_delay,
; net_tick_delay_press), about as many as their frames on AxROM.

; In the PRG RAM, which the reset sets.
net_ticking     = $6000         ; bit 7: the NMI under way is a tick
net_ticks       = $6001         ; ticks, counted for the delays
net_count       = $6002         ; 2 bytes: a delay's ticks to go
net_where       = $6004         ; 3 bytes: the bank and address the NMI came at
net_session     = $6007         ; bit 7: in a session
net_irq_at      = $6008         ; the line the MMC5's IRQ is set for
net_irq_on      = $6009         ; bit 7: the split's IRQ is on (a session's race)
net_nt          = $600A         ; the screen a bank switch picks (net/cart.inc): NT_A or NT_B
NET_IRQ_RAM     = $7000         ; where net_irq runs: the reset copies it there

; --- the status bar's split, by the MMC5's scanline IRQ -------------------------

; In the race the status bar is the console's second nametable, down to
; the line below sprite 0, where the race's NMI waits for sprite 0 to hit
; and switches to the first for the playfield (NT_B at $83D2, NT_A at
; $840C). A frame whose vblank comes while the NMI before it is still at
; work has no NMI of its own (the race turns the NMI off while it runs),
; and nothing switched back to the status bar's nametable at its top: its
; status bar showed the playfield's. In a session, whose exchange makes
; more of the race's NMIs run that long, every other frame did.
;
; So in a session's race the MMC5's scanline IRQ does it too, whether the
; NMI runs or not: at line NET_IRQ_TOP, the picture's foot, the status
; bar's nametable for the next frame's top; at the line below sprite 0,
; the playfield's. In a frame whose NMI runs, the NMI has made the split
; by the time its IRQ can come (the NMI holds the I flag until the
; exchange is done, net_race: the serial routines count cycles), and the
; IRQ changes nothing. The main code runs with the I flag clear in a
; session (net_title). Every bank switch picks the first screen, as
; AxROM's write does (the race's work makes many), so between the IRQ at
; the picture's foot and the split the stub's switches pick the status
; bar's (net_nt). An IRQ that is not the MMC5's (the game turns the
; DMC's on, though it plays no samples) is only acknowledged.
NET_IRQ_TOP     = 239
NET_SPLIT_BELOW = 2             ; lines below sprite 0's Y: where the race's NMI splits
SPRITE0_Y       = $0200

.pushseg
.segment "NETIRQ"
net_irq:
    pha
    bit MMC5_IRQ_STAT           ; acknowledged, and whether it was the MMC5's
    bpl @other
    lda net_irq_at
    cmp #NET_IRQ_TOP
    beq @top
    lda #NT_A                   ; the playfield's, from the split down
    sta MMC5_NT
    sta net_nt
    lda #NET_IRQ_TOP
    bne @set
@top:
    lda #NT_B                   ; the status bar's, for the next frame's top,
    sta MMC5_NT                 ; which the race's bank switches keep
    sta net_nt
    lda SPRITE0_Y
    clc
    adc #NET_SPLIT_BELOW
@set:
    sta net_irq_at
    sta MMC5_IRQ_LINE
    pla
    rti
@other:
    lda APU_STATUS
    pla
    rti
.popseg

; Where the main code waits for the NMI: bank, first and last instruction
; of each loop. Found by where the main code was at each NMI over the
; trace's games (a race's start and end, the screens after it); the race's
; NMIs are ticks whatever the main code is doing.
.macro NET_WAIT bank, first, last
    .byte bank
    .word first, last
.endmacro


; In the PRG RAM, with net_irq: bank 0's free space is full. The delays are
; called from bank 0, whose net_wait_tick they call.
.pushseg
.segment "NETIRQ"
net_waits:
    NET_WAIT 0, RACE_WAIT, RACE_WAIT + 5    ; first: the race's
    NET_WAIT 0, $89EC, $89EF    ; L0_89E7's, for $075A
    NET_WAIT 0, $89B5, $89BD    ; the title's, for its timer or Start
    NET_WAIT 0, $89CA, $89D2
    NET_WAIT 2, $E68E, $E693    ; after a race, for $05EB
    NET_WAIT 4, $841A, $841F    ; mode 5's, for Start (RACE_OVER)
    NET_WAIT 0, $88DD, $88E5    ; mode 7's, for its timer or Start
    NET_WAIT 0, net_wait_tick_loop, net_wait_tick_loop + 3
    NET_WAIT 4, net_delay_4_wait, net_delay_4_wait + 3
NET_WAITS_SIZE = * - net_waits

; $8EC1's delay: X units, each some 41,000 cycles of the main code's,
; which with the NMI of the screens it is used on came to 1.5 frames.
; Here 3 ticks for every 2. A and X are 0 after, as the original.
net_tick_delay:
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
net_tick_delay_press:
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

.popseg

.macro FILL_FREE_0_7D27

; NMI_MODE's first instruction, from the NMI's stub: which this NMI is.
; The stack has this call's return, NMI_MODE's, then the stub's pushes
; (the bank, Y, X, A) and the interrupt's (P, then the address the main
; code goes on at).
net_nmi:
    ; The playfield's screen, before the NMI writes its tiles: the split's
    ; IRQ at the picture's foot made it the status bar's for the frame's
    ; top, and the stub's switch into this bank kept that. The race's NMI
    ; picks the status bar's itself once its tiles are written ($83D2).
    lda #NT_A
    sta net_nt
    sta MMC5_NT
    bit net_menu
    bpl :+
    jmp @menu
:   bit net_session
    bmi :+
    jmp @tick                   ; no session: every NMI, as the original
:
    lda #$00
    sta net_exchanged
    lda NMI_MODE_NUMBER
    beq :+
    bit net_irq_on              ; no split but in the race
    bpl :+
    lda #$00
    sta net_irq_on
    sta MMC5_IRQ_STAT
    .assert NT_A = 0, error
    sta net_nt
    sta MMC5_NT
:   tsx
    lda $0105,x                 ; the bank
    sta net_where
    lda $010A,x                 ; where the main code was
    sta net_where + 1
    lda $010B,x
    sta net_where + 2
    ldx #$00
@entry:
    cpx #NET_WAITS_SIZE
    bcs @lag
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
    bcs @waiting
@next:
    txa
    clc
    adc #5
    tax
    bne @entry

@lag:
    inc net_lags
    lda #$00
    sta net_ticking
    bit PPUSTATUS               ; NMI_MODE's own first instruction
    rts

@waiting:
    ldx #NET_CODE_BANK
    ldy #NET_DECIDE
    jsr FAR_CALL                ; net_ticking: a tick, or a stall
    bit net_ticking
    bmi @counted
    lda NMI_MODE_NUMBER
    beq @counted                ; the race draws in a stall: net_race
    pla                         ; else none of the game's NMI: its music alone
    pla
    jsr net_exchange_once
    jmp NMI_TAIL

@tick:
    lda #$80
    sta net_ticking
@counted:
    bit net_ticking
    bpl :+
    inc net_ticks
:   bit PPUSTATUS
    rts

@menu:
    pla                         ; none of the game's NMI
    pla
    ldx #NET_CODE_BANK
    ldy #NET_MENU
    jmp FAR_CALL

; This NMI's exchange, once.
net_exchange_once:
    lda net_exchanged
    bne :+
    inc net_exchanged
    ldx #NET_CODE_BANK
    ldy #NET_EXCHANGE
    jmp FAR_CALL
:   rts

; READ_PADS's first instruction. With no session, the game's read. In a
; session: on the screens but the race, the exchange first (the NMI's
; writes to the PPU are done by now); then in a tick the tick's buttons,
; player 1's and player 2's, as the game's read would have put them, and
; 3's and 4's none; in a lag or the race's stall, nothing: the buttons as
; the last tick left them, held and newly pressed. One console may lag
; where the other does not, so nothing a lag does may change the game; and
; the main code waits for a tick, which reads them afresh, before it looks
; at them again.
net_read_pads:
    bit net_session
    bmi @session
    lda PADS_HELD
    jmp READ_PADS + 3

@session:
    lda NMI_MODE_NUMBER
    beq :+
    jsr net_exchange_once
:   bit net_ticking
    bpl @not
    ldx #$03
:   lda PADS_HELD,x
    sta PADS_PRESSED,x
    dex
    bpl :-
    lda net_pads
    sta PADS_HELD
    lda net_pads + 1
    sta PADS_HELD + 1
    lda #$00
    sta PADS_HELD + 2
    sta PADS_HELD + 3
    ; Both players join by themselves: Start held for the first ticks of
    ; the initials screen, as a player holds it to join, and let go, so
    ; that player 1 cannot start the race before player 2 is in. (With no
    ; session the title's Start joins player 1; a session passes the title
    ; by.) The same ticks on both consoles: the game stays alike.
    lda net_join
    beq :+
    lda NMI_MODE_NUMBER
    cmp #INITIALS_MODE
    bne :+
    dec net_join
    lda PADS_HELD
    ora #BUTTON_START
    sta PADS_HELD
    lda PADS_HELD + 1
    ora #BUTTON_START
    sta PADS_HELD + 1
:   jmp READ_PADS_EDGES

@not:
    rts

; FOUR_SCORE's first instructions. In a session there is none: port 2 is
; the nesp32's, and the game's strobe would leave OUT0 low, which the
; nesp32 would take for a byte.
net_four_score:
    bit net_session
    bmi :+
    ldx #$01
    stx JOY1
    jmp FOUR_SCORE + 5
:   lda #$00
    sta FOUR_SCORE_IN
    rts

; The race's EE1D (the cars' places), in a tick only.
net_ee1d:
    bit net_ticking
    bpl :+
    jmp RACE_PLACES
:   rts

; The race's F17D and 91FF, before the split: a few more of the tiles
; queued for the PPU each NMI ($04CF, $04D0, $04D1), in a tick only, so that
; the queue is where it would be with no stalls.
net_f17d:
    bit net_ticking
    bpl :+
    jmp RACE_TILES
:   rts

net_91ff:
    bit net_ticking
    bpl :+
    jmp RACE_ATTRIBUTES
:   rts

; And their flags for a row and a column of tiles, which F17D has sent:
; cleared in a tick only, so that a stall leaves them for the tick after.
; The race's split, after sprite 0's hit ($840C), with A = NT_A: and the
; bank switches' screen the playfield's from here, if the IRQ at the
; picture's foot had made it the status bar's.
net_split:
    sta MMC5_NT
    sta net_nt
    rts

net_tiles_sent:
    bit net_ticking
    bpl :+
    lda #$00
    sta TILES_ROW
    sta TILES_COLUMN
:   rts

; The race's work for a frame (RACE_FRAME), from the NMI after the split.
; In a session the exchange first; and in a stall none of the race's
; work, the NMI's music alone.
net_race:
    bit net_session
    bpl @go
    jsr net_exchange_once
    bit net_irq_on              ; the split's IRQ, from the race's first NMI
    bmi :+
    lda #NET_IRQ_TOP
    sta net_irq_at
    sta MMC5_IRQ_LINE
    lda #$80
    sta net_irq_on
    sta MMC5_IRQ_STAT
:   bit net_ticking
    bmi @tick
    pla
    pla
    jmp NMI_TAIL

@tick:
    cli                         ; the exchange is done: the split's IRQ may come
@go:
    jmp RACE_FRAME

; The title, from the game's reset ($8816). In a session just begun the
; title is passed by, as if Start had been pressed on it, and the session
; begins (net_session_begin), at the initials screen. With none, the
; title; and when Start is pressed on it, the menu (net_menu_run), from
; which LOCAL GAME comes back here, to the initials screen as the original.
net_title:
    lda net_boot
    cmp #NET_BOOT_MARK
    bne @own
    ldx #NET_CODE_BANK
    ldy #NET_BEGIN
    jsr FAR_CALL
    lda net_mode
    beq @own                    ; the order was spoiled
    lda #$01                    ; Start, as the title leaves it
    sta RACE_OVER
    lda #$00
    sta net_irq_on
    lda #$80
    sta net_session
    cli                         ; for the split's IRQ, in the race
    bne @mode

@own:
    jsr TITLE
    lda #NET_MENU_FIRST
    sta net_menu
:   bit net_menu                ; the menu runs in the NMI until it is left
    bmi :-
; The NMI's mode as a load's, which draws nothing but the sprites and the
; palette: the title's waits for its sprite 0 to hit, on a picture that is
; no longer there. The initials screen sets its own.
@mode:
    lda #LOAD_MODE
    sta NMI_MODE_NUMBER
    lda #$90                    ; the NMI on, as the title leaves it
    bit PPUSTATUS
    sta PPUCTRL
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

TITLE           = $89AD         ; the title, until Start
LOAD_MODE       = 1             ; the NMI's mode in a load
INITIALS_MODE   = 3             ; the NMI's mode on the initials screen
BUTTON_START    = $10
NMI_TAIL        = $848A         ; the end of every mode's NMI: the music, the NMI on again
RACE_PLACES     = $EE1D         ; in the race's NMI, before the split
RACE_TILES      = $F17D
RACE_ATTRIBUTES = $91FF
TILES_ROW       = $04DF         ; set by the race's work, for F17D
TILES_COLUMN    = $04E0
READ_PADS_EDGES = $CF75         ; READ_PADS's last part: what was newly pressed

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
