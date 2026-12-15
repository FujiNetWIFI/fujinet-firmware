;=====================================================================
; BANK128.ASM -- a 128K program at 8000h for the NMI menu to save: each
; bank b it pages in at C000h holds b * 11h, bank 7 stays there, and it
; counts frames on the screen. tools/snapcheck.py bank128 checks the save.
;=====================================================================

        ORG     8000h
SCRVARS EQU     0BE00h                  ; below C000h, which pages
COUNT   EQU     0BE10h                  ; the scenario watches it rise
PORT_7FFD EQU   7FFDh

        DI
        LD      SP,0BF00h
        IM      1
        LD      IY,5C3Ah                ; as the ROM's interrupt routine wants
        LD      HL,BANKS
BK1:    LD      A,(HL)
        CP      0FFh
        JR      Z,BK2
        LD      E,A
        OR      10h                     ; 48 BASIC's ROM, for the interrupts
        LD      BC,PORT_7FFD
        OUT     (C),A
        LD      A,E                     ; b * 11h
        ADD     A,A
        ADD     A,A
        ADD     A,A
        ADD     A,A
        ADD     A,E
        PUSH    HL
        LD      HL,0C000h
        LD      DE,0C001h
        LD      BC,3FFFh
        LD      (HL),A
        LDIR
        POP     HL
        INC     HL
        JR      BK1
BK2:    CALL    CLS
        CALL    PRINT
        DEFB    "BANK128 RUNNING",0
        LD      HL,0
        LD      (COUNT),HL
        EI
LOOP:   HALT
        LD      HL,(COUNT)
        INC     HL
        LD      (COUNT),HL
        LD      A,2
        LD      (CURROW),A
        XOR     A
        LD      (CURCOL),A
        LD      A,H
        CALL    PHEX
        LD      A,L
        CALL    PHEX
        JR      LOOP

BANKS:  DEFB    0,1,3,4,6,7,0FFh        ; 7 last: it stays in

        INCLUDE "zxscreen.inc"
FONT:
        INCLUDE "font.inc"
