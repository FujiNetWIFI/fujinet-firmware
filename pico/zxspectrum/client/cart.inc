;=====================================================================
; CART.INC -- the start of every test client: a 16K cartridge the card
; serves as the Spectrum's ROM. It runs with interrupts off, its stack and
; screen variables at the top of the RAM every model has, and keeps its
; code under 2000h, where the mailbox goes.
;=====================================================================

SCRVARS EQU     7F00h
STACK   EQU     7F00h

        ORG     0000h
        DI
        JP      CSTART
        DEFS    0038h-$,0FFh
        EI
        RET
        DEFS    0066h-$,0FFh
        RETN

CSTART: LD      SP,STACK
        CALL    CLS
        JP      MAIN

; HALTED: stay here with the verdict on screen.
HALTED: JR      HALTED

; FAIL: print "<prog> FAIL <A>" and stop.
FAIL:   PUSH    AF
        CALL    NEWLN
        LD      HL,PROGNAME
        CALL    PRSTR
        CALL    PRINT
        DEFB    " FAIL ",0
        POP     AF
        CALL    PRCHR
        JR      HALTED

PASS:   CALL    NEWLN
        LD      HL,PROGNAME
        CALL    PRSTR
        CALL    PRINT
        DEFB    " PASS",0
        JR      HALTED
