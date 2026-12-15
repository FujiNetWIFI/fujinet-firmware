;=====================================================================
; FNTEST.ASM -- the adapter's config, the host slots, then an N1: HTTP
; GET of FNTEST.TXT from the rig's server, compared with what it holds.
; Prints FNTEST PASS or FNTEST FAIL <step>.
;=====================================================================

        INCLUDE "cart.inc"

NET1    EQU     71h

PROGNAME:
        DEFB    "FNTEST",0

URL:    DEFB    "N:HTTP://127.0.0.1:8071/FNTEST.TXT",0
EXPECT: DEFB    "FUJINET ZX SPECTRUM FNTEST OK",13,10
EXPLEN  EQU     $-EXPECT

MAIN:   CALL    PRINT
        DEFB    "FNTEST",13,0
        CALL    MBINIT
        LD      A,'1'
        JP      NZ,FAIL

        LD      A,MB_DEV_FUJI           ; GET_ADAPTERCONFIG_EXTENDED
        LD      E,0C4h
        LD      L,0
        CALL    MBBEGIN
        CALL    MBCALL
        LD      A,'2'
        JP      C,FAIL
        JP      NZ,FAIL
        CALL    PRINT
        DEFB    "SSID ",0
        LD      HL,MB_REPLY
        LD      B,26
        CALL    PNSTR
        CALL    PRINT
        DEFB    13,"IP   ",0
        LD      HL,MB_REPLY+140
        LD      B,16
        CALL    PNSTR
        CALL    NEWLN

        LD      A,MB_DEV_FUJI           ; READ_HOST_SLOTS: 8 x 32 bytes
        LD      E,0F4h
        LD      L,0
        CALL    MBBEGIN
        CALL    MBCALL
        LD      A,'3'
        JP      C,FAIL
        JP      NZ,FAIL
        LD      HL,MB_REPLY
        LD      C,'1'
HOSTS:  LD      A,(HL)
        OR      A
        JR      Z,HOST2
        PUSH    HL
        CALL    PRINT
        DEFB    "HOST ",0
        LD      A,C
        CALL    PRCHR
        LD      A,' '
        CALL    PRCHR
        LD      B,26
        CALL    PNSTR
        CALL    NEWLN
        POP     HL
HOST2:  LD      DE,32
        ADD     HL,DE
        INC     C
        LD      A,C
        CP      '9'
        JR      NZ,HOSTS

        LD      A,NET1                  ; OPEN: mode 4 = read, no translation
        LD      E,'O'
        LD      L,2
        CALL    MBBEGIN
        LD      A,4
        CALL    MBPARB
        XOR     A
        CALL    MBPARB
        LD      HL,URL
OPEN1:  LD      A,(HL)
        CALL    MBTX
        INC     HL
        OR      A
        JR      NZ,OPEN1
        CALL    MBCALL
        LD      A,'4'
        JP      C,FAIL
        JP      NZ,FAIL

        LD      B,40
STAT1:  PUSH    BC
        LD      A,NET1                  ; STATUS: bytes waiting, connected, error
        LD      E,'S'
        LD      L,0
        CALL    MBBEGIN
        CALL    MBCALL
        POP     BC
        LD      A,'5'
        JP      C,FAIL
        JP      NZ,FAIL
        LD      HL,(MB_REPLY)
        LD      A,H
        OR      L
        JR      NZ,READ1
        DJNZ    STAT1
        LD      A,'5'
        JP      FAIL

READ1:  PUSH    HL                      ; READ what is waiting: one u16 param
        LD      A,NET1
        LD      E,'R'
        LD      L,1
        CALL    MBBEGIN
        POP     HL
        CALL    MBPARW
        CALL    MBCALL
        LD      A,'6'
        JP      C,FAIL
        JP      NZ,FAIL
        LD      HL,(MB_RXLEN)
        LD      A,H
        OR      A
        LD      A,'7'
        JP      NZ,FAIL
        LD      A,L
        CP      EXPLEN
        LD      A,'7'
        JP      NZ,FAIL
        LD      HL,MB_REPLY
        LD      DE,EXPECT
        LD      B,EXPLEN
CMP1:   LD      A,(DE)
        CP      (HL)
        LD      A,'8'
        JP      NZ,FAIL
        INC     HL
        INC     DE
        DJNZ    CMP1
        CALL    PRINT
        DEFB    "GOT  ",0
        LD      HL,MB_REPLY
        LD      B,EXPLEN-2
        CALL    PNSTR

        LD      A,NET1                  ; CLOSE
        LD      E,'C'
        LD      L,0
        CALL    MBBEGIN
        CALL    MBCALL
        JP      PASS

        INCLUDE "zxmail.inc"
        INCLUDE "zxscreen.inc"

FONT:
        INCLUDE "font.inc"
