;=====================================================================
; ZXSCREEN.INC -- 32x24 text on the Spectrum screen, own font, no ROM.
;
; The includer sets SCRVARS to 2 bytes of RAM (row, column) and puts the
; font (FONT, 96 characters from 20h, 8 bytes each) somewhere.
;
;   CLS     clear to ink 0 on paper 7, cursor home
;   PRCHR   A at the cursor; 13 starts a new line
;   PRINT   the NUL-ended string after the CALL
;   PRSTR   the NUL-ended string at HL      PNSTR   at most B bytes at HL
;   PHEX    A as two hex digits
;=====================================================================

CURROW  EQU     SCRVARS
CURCOL  EQU     SCRVARS+1

CLS:    LD      HL,4000h
        LD      DE,4001h
        LD      BC,1800h
        LD      (HL),0
        LDIR
        LD      (HL),38h
        LD      BC,02FFh
        LDIR
        XOR     A
        LD      (CURROW),A
        LD      (CURCOL),A
        RET

NEWLN:  XOR     A
        LD      (CURCOL),A
        LD      A,(CURROW)
        INC     A
        CP      24
        JR      C,NEWLN1
        XOR     A
NEWLN1: LD      (CURROW),A
        RET

PRCHR:  PUSH    AF
        PUSH    BC
        PUSH    DE
        PUSH    HL
        CP      13
        JR      NZ,PRC1
        CALL    NEWLN
        JR      PRC9
PRC1:   SUB     20h
        JR      NC,PRC2
        XOR     A
PRC2:   CP      60h
        JR      C,PRC3
        XOR     A
PRC3:   LD      L,A                     ; DE = FONT + 8 * (char - 20h)
        LD      H,0
        ADD     HL,HL
        ADD     HL,HL
        ADD     HL,HL
        LD      DE,FONT
        ADD     HL,DE
        EX      DE,HL
        LD      A,(CURROW)              ; HL = the cell's top pixel line
        LD      C,A
        AND     18h
        OR      40h
        LD      H,A
        LD      A,C
        AND     07h
        RRCA
        RRCA
        RRCA
        LD      L,A
        LD      A,(CURCOL)
        OR      L
        LD      L,A
        LD      B,8
PRC4:   LD      A,(DE)
        LD      (HL),A
        INC     DE
        INC     H
        DJNZ    PRC4
        LD      A,(CURCOL)
        INC     A
        LD      (CURCOL),A
        CP      32
        CALL    NC,NEWLN
PRC9:   POP     HL
        POP     DE
        POP     BC
        POP     AF
        RET

PRSTR:  LD      A,(HL)
        OR      A
        RET     Z
        CALL    PRCHR
        INC     HL
        JR      PRSTR

PNSTR:  LD      A,(HL)
        OR      A
        RET     Z
        CALL    PRCHR
        INC     HL
        DJNZ    PNSTR
        RET

PRINT:  EX      (SP),HL
        CALL    PRSTR
        INC     HL
        EX      (SP),HL
        RET

PHEX:   PUSH    AF
        RRCA
        RRCA
        RRCA
        RRCA
        CALL    PHEX1
        POP     AF
PHEX1:  AND     0Fh
        ADD     A,'0'
        CP      '9'+1
        JR      C,PHEX2
        ADD     A,7
PHEX2:  JP      PRCHR
