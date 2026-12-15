;=====================================================================
; TAPTEST.ASM -- loaded from a .tap by LOAD "", then run by the loader's
; RANDOMIZE USR. Sums its 4K pattern, which only a load that kept every
; byte gets right, and prints TAPTEST PASS or TAPTEST FAIL through the
; Spectrum's ROM.
;=====================================================================

        ORG     6000h

START:  LD      A,2                     ; the upper screen
        CALL    1601h                   ; CHAN-OPEN
        LD      HL,PATTERN
        LD      BC,PATLEN
        LD      DE,0
SUM:    LD      A,(HL)
        ADD     A,E
        LD      E,A
        LD      A,D
        ADC     A,0
        LD      D,A
        INC     HL
        DEC     BC
        LD      A,B
        OR      C
        JR      NZ,SUM
        LD      HL,(EXPECT)
        OR      A
        SBC     HL,DE
        LD      HL,MPASS
        JR      Z,SAY
        LD      HL,MFAIL
SAY:    LD      A,(HL)
        OR      A
        RET     Z
        RST     10h
        INC     HL
        JR      SAY

MPASS:  DEFB    "TAPTEST PASS",13,0
MFAIL:  DEFB    "TAPTEST FAIL",13,0

        INCLUDE "pattern.inc"
