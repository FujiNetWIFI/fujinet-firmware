; fujihyb.asm -- a FujiNet hybrid: an F6 or F4 game whose last bank keeps the mailbox.
;
; ./build.sh fujihyb assembles it once per 4K bank, with BANK, NBANKS (4 for F6, 8 for F4) and
; SC (1 for a Super Chip). The last bank is fujitest plus two status rows: each frame it calls
; bank 0 through the hotspots, which counts the visit and, with a Super Chip, leaves the count
; in its RAM for the last bank to read back. Every bank has the same tail, so a console RESET
; lands in the cold stub whatever bank is mapped.

        CPU     6502
        INCLUDE "vcs.inc"

; ---------------- zero page ----------------
PAD3    EQU     $81             ; the display kernel's 3-cycle pad target
SAVSP   EQU     $82             ; stack pointer, parked across the kernel
APERR   EQU     $8C             ; what went wrong, if anything
VISITS  EQU     $90             ; bank 0's count of calls
FRAMES  EQU     $91
SCBAD   EQU     $92             ; reads of the Super Chip that missed

        INCLUDE "fujinet.inc"

AC_SSID EQU     0               ; GET_ADAPTERCONFIG_EXTENDED, as fujitest.asm
AC_VER  EQU     125
AC_SIP  EQU     140

; ---------------- the board ----------------
        IF      NBANKS == 4
HOT0    EQU     $1FF6           ; F6: $1FF6-$1FF9
        ELSE
HOT0    EQU     $1FF4           ; F4: $1FF4-$1FFB
        ENDIF
HOTFN   EQU     HOT0+NBANKS-1   ; the FujiNet bank, the last
SCW     EQU     $1000           ; Super Chip: stores here...
SCR     EQU     $1080           ; ...read back here
SCSLOT  EQU     5

; Code starts past the Super Chip's window, which leaves the same 256 bytes at the top of every
; bank: the rule the ESP32 names a Super Chip by. Without one, bank 0's code there differs.
CODE    EQU     $1000+SC*$100
START   EQU     CODE            ; in the FujiNet bank
B0WORK  EQU     CODE            ; in bank 0

; ---------------- bank 0: the visit ----------------
        IF      BANK == 0
        ORG     B0WORK
        inc     VISITS
        IF      SC
        lda     VISITS
        sta     SCW+SCSLOT
        ENDIF
        rts
        ENDIF

; ---------------- the FujiNet bank: fujitest ----------------
        IF      BANK == NBANKS-1
        ORG     START
        lda     #0
        ldx     #$FF
CLRLP:  sta     $00,x           ; $00-$7F is the TIA, $80-$FF is RAM
        dex
        bne     CLRLP
        sta     $00

        lda     #2              ; keep the screen blanked while we talk
        sta     VBLANK

        jsr     FNARM           ; open the decode gate
        jsr     FNCHK
        beq     GOTCART
        lda     #FNENOC
        sta     APERR
        jmp     SHOW

GOTCART:
        lda     #FNDEVF
        sta     FNDEV
        lda     #FNCADPX
        sta     FNCMD
        lda     #0
        sta     FNNPR
        jsr     FNBEG
        jsr     FNGO
        sta     APERR
        cmp     #FNEOK
        bne     SHOW
        jsr     FNACK
        sta     APERR

SHOW:   lda     #(TTITLE)&$FF
        sta     FNPTRL
        lda     #(TTITLE)>>8
        sta     FNPTRH
        lda     #0
        jsr     FNRSTR

        lda     APERR
        beq     SHOWOK
        lda     #(TFAIL)&$FF
        sta     FNPTRL
        lda     #(TFAIL)>>8
        sta     FNPTRH
        lda     #2
        jsr     FNRSTR
        lda     #3
        jsr     FNROWA
        lda     APERR
        jsr     FNHEX
        jsr     FNENDR
        jmp     RUN

SHOWOK: lda     #(TSSID)&$FF
        sta     FNPTRL
        lda     #(TSSID)>>8
        sta     FNPTRH
        lda     #2
        jsr     FNRSTR
        lda     #3
        ldx     #AC_SSID
        ldy     #FNTCOL
        jsr     FNRRPL

        lda     #(TIP)&$FF
        sta     FNPTRL
        lda     #(TIP)>>8
        sta     FNPTRH
        lda     #5
        jsr     FNRSTR
        lda     #6
        ldx     #AC_SIP
        ldy     #FNTCOL
        jsr     FNRRPL

        lda     #(TVER)&$FF
        sta     FNPTRL
        lda     #(TVER)>>8
        sta     FNPTRH
        lda     #8
        jsr     FNRSTR
        lda     #9
        ldx     #AC_VER
        ldy     #FNTCOL
        jsr     FNRRPL

RUN:    lda     #(TBOARD)&$FF
        sta     FNPTRL
        lda     #(TBOARD)>>8
        sta     FNPTRH
        lda     #14
        jsr     FNRSTR
        lda     #0
        sta     VBLANK
        jsr     DINIT
        jmp     DLOOP

; Each frame, a round trip to bank 0; once a second, row 15 shows the count and, with a Super
; Chip, whether bank 0's store came back. All of it inside one timer span, longer than the
; render with room to spare and ending mid-scanline, so every frame is the same length.
APPVBL: lda     #5
        sta     TIM64T
        jsr     VISIT0
        IF      SC
        lda     SCR+SCSLOT
        cmp     VISITS
        beq     APPV1
        inc     SCBAD
APPV1:
        ENDIF
        inc     FRAMES
        lda     FRAMES
        and     #$3F
        bne     APPV3
        lda     #15
        jsr     FNROWA
        lda     VISITS
        jsr     FNHEX
        IF      SC
        lda     #' '
        sta     FNRSEL+FH_TCHR
        ldx     #0
        lda     SCBAD
        beq     APPV2
        ldx     #TSCBAD-TSCOK
APPV2:  lda     TSCOK,x
        sta     FNRSEL+FH_TCHR
        lda     TSCOK+1,x
        sta     FNRSEL+FH_TCHR
        lda     TSCOK+2,x
        sta     FNRSEL+FH_TCHR
        ENDIF
        jsr     FNENDR
APPV3:  lda     INTIM
        bne     APPV3
        rts

TTITLE: DB      "FUJINET 2600",0
TSSID:  DB      "SSID",0
TIP:    DB      "IP",0
TVER:   DB      "VERSION",0
TFAIL:  DB      "FAILED ERR",0
        IF      NBANKS == 4
          IF    SC
TBOARD: DB      "F6SC HYBRID",0
          ELSE
TBOARD: DB      "F6 HYBRID",0
          ENDIF
        ELSE
          IF    SC
TBOARD: DB      "F4SC HYBRID",0
          ELSE
TBOARD: DB      "F4 HYBRID",0
          ENDIF
        ENDIF
TSCOK:  DB      "OK "
TSCBAD: DB      "BAD"

        INCLUDE "fujilib.inc"
        INCLUDE "fujidisp.inc"
        ENDIF

; ---------------- every bank: the tail ----------------
; After a hotspot read the next fetch comes from the new bank, at the next address, so this
; code is the same in every bank.
        ORG     $1FD0
COLD:   sei
        cld
        ldx     #$FF
        txs
        lda     HOTFN
        jmp     START

VISIT0: lda     HOT0
        jsr     B0WORK
        lda     HOTFN
        rts

        ORG     $1FFC
        DW      COLD            ; RESET
        DW      COLD            ; BRK

        END
