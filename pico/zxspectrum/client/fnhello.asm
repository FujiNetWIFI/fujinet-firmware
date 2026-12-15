;=====================================================================
; FNHELLO.ASM -- find the card's mailbox and make one FujiBus round trip.
; Prints FNHELLO PASS or FNHELLO FAIL <step>.
;=====================================================================

        INCLUDE "cart.inc"

PROGNAME:
        DEFB    "FNHELLO",0

MAIN:   CALL    PRINT
        DEFB    "FNHELLO",13,0
        CALL    MBINIT
        LD      A,'1'
        JP      NZ,FAIL
        CALL    PRINT
        DEFB    "CARD MODEL ",0
        LD      A,(MB_MODEL)
        CALL    PHEX
        CALL    NEWLN
        LD      A,MB_DEV_FUJI           ; GET_ADAPTERCONFIG_EXTENDED
        LD      E,0C4h
        LD      L,0
        CALL    MBBEGIN
        CALL    MBCALL
        LD      A,'2'
        JP      C,FAIL
        LD      A,'3'
        JP      NZ,FAIL
        CALL    PRINT
        DEFB    "FUJINET ",0
        LD      HL,MB_REPLY+125         ; fn_version
        LD      B,15
        CALL    PNSTR
        JP      PASS

        INCLUDE "zxmail.inc"
        INCLUDE "zxscreen.inc"

FONT:
        INCLUDE "font.inc"
