;=====================================================================
; PAGETEST.ASM -- the card's window from a cartridge: all 32 card RAM
; pages through slot 1 keep their own bytes, a ROM page drops writes and
; shows the FujiNet ROM, and the mailbox page shows its magic. Runs from
; 0000h-0FFFh, since slot 1 is the one it moves.
; Prints PAGETEST PASS or PAGETEST FAIL <step>.
;=====================================================================

        INCLUDE "cart.inc"

PROGNAME:
        DEFB    "PAGETEST",0

; SLOT1: page A into slot 1 (1000h-1FFFh). Clobbers BC.
SLOT1:  LD      BC,ZX_PORT_PAGE_A
        OUT     (C),A
        RET

MAIN:   CALL    PRINT
        DEFB    "PAGETEST",13,0
        CALL    MBINIT
        LD      A,'1'
        JP      NZ,FAIL

        LD      E,0                     ; each page gets its number and complement
FILL:   LD      A,ZX_PAGE_RAM
        ADD     A,E
        CALL    SLOT1
        LD      A,E
        LD      (1000h),A
        LD      (1FFFh),A
        CPL
        LD      (1800h),A
        INC     E
        LD      A,E
        CP      32
        JR      NZ,FILL

        LD      E,0
CHECK:  LD      A,ZX_PAGE_RAM
        ADD     A,E
        CALL    SLOT1
        LD      A,(1000h)
        CP      E
        LD      A,'2'
        JP      NZ,FAIL
        LD      A,(1FFFh)
        CP      E
        LD      A,'2'
        JP      NZ,FAIL
        LD      A,(1800h)
        CPL
        CP      E
        LD      A,'3'
        JP      NZ,FAIL
        INC     E
        LD      A,E
        CP      32
        JR      NZ,CHECK
        CALL    PRINT
        DEFB    "RAM 128K OK",13,0

        XOR     A                       ; ROM page 0: the FujiNet ROM, read-only
        CALL    SLOT1
        LD      A,(1000h)
        CP      0F3h
        LD      A,'4'
        JP      NZ,FAIL
        LD      A,55h
        LD      (1000h),A
        LD      A,(1000h)
        CP      0F3h
        LD      A,'5'
        JP      NZ,FAIL
        CALL    PRINT
        DEFB    "ROM OK",13,0

        LD      A,ZX_PAGE_MAILBOX       ; the mailbox through slot 1 too
        CALL    SLOT1
        LD      A,(1409h)
        CP      'F'
        LD      A,'6'
        JP      NZ,FAIL
        LD      BC,ZX_PORT_CONTROL
        IN      A,(C)
        CP      0A1h
        LD      A,'7'
        JP      NZ,FAIL
        CALL    PRINT
        DEFB    "MAILBOX OK",13,0
        JP      PASS

        INCLUDE "zxmail.inc"
        INCLUDE "zxscreen.inc"

FONT:
        INCLUDE "font.inc"
