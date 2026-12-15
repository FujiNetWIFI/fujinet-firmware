;=====================================================================
; JOYTEST.ASM -- the card's Kempston port: prints JOY xx with what port
; 1Fh reads, over and over on one line, for the rig to move the stick.
;=====================================================================

        INCLUDE "cart.inc"

PROGNAME:
        DEFB    "JOYTEST",0

MAIN:   CALL    PRINT
        DEFB    "JOYTEST",13,0
JOY1:   LD      A,1
        LD      (CURROW),A
        XOR     A
        LD      (CURCOL),A
        CALL    PRINT
        DEFB    "JOY ",0
        IN      A,(1Fh)
        CALL    PHEX
        JR      JOY1

        INCLUDE "zxmail.inc"
        INCLUDE "zxscreen.inc"

FONT:
        INCLUDE "font.inc"
