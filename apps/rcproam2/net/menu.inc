; Netplay: the menu, in bank 8 with the session. net/net.inc includes it.
;
; Not yet the menu: its first NMI goes back to the game as LOCAL GAME, so
; that Start on the title goes on to the initials screen as the original.
; The menu (HOST GAME, JOIN GAME, LOCAL GAME, after Rescue Rangers') is to
; come: PLAN.md, "The menu".

.segment "NETCODE"

menu_frame:
    lda #$00
    sta net_menu
    rts
