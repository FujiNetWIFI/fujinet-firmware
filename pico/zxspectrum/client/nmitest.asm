;=====================================================================
; NMITEST.ASM -- a 48K program at 8000h that counts frames on the screen
; with interrupts on, the alternate registers and IX, IY held for
; tools/snapcheck.py to find in a snapshot the NMI menu saves.
;=====================================================================

        ORG     8000h
SCRVARS EQU     0FE00h
COUNT   EQU     0FE10h                  ; the scenarios watch it rise

        DI
        LD      SP,0FF00h
        IM      1
        CALL    CLS
        CALL    PRINT
        DEFB    "NMITEST RUNNING",0
        LD      BC,1111h
        LD      DE,2222h
        LD      HL,3333h
        EXX
        LD      IX,1357h
        LD      IY,5C3Ah                ; as the ROM's interrupt routine wants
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

        INCLUDE "zxscreen.inc"
FONT:
        INCLUDE "font.inc"
