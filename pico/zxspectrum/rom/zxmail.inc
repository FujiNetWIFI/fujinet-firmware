;=====================================================================
; ZXMAIL.INC -- the card's mailbox from the Z80, mirroring the firmware's
; fuji_mailbox.h and zx_card.h. The card is paged in (MBINIT) with the
; mailbox at 2000h, slot 2, unless the includer sets MBBASE and MBPORT
; for slot 1, as the FujiNet ROM does.
;
;   MBINIT page the card in, NZ if there is none. MBBEGIN: A device, E
;   command, L params; MBPARB/MBPARW a param in A/HL; MBTX a payload byte.
;   MBCALL: carry if no reply, else Z on an ACK, the reply at MB_REPLY.
;   MBCARD/MBCARD2: card command A with C (and B); Z, or A = its error.
;   An includer that sets MB_LASTDEV gets each request's device there.
;=====================================================================

ZX_PORT_PAGE_A  EQU     283Bh
ZX_PORT_PAGE_B  EQU     293Bh
ZX_PORT_CONTROL EQU     2A3Bh
ZX_PORT_PRINTER EQU     2C3Bh
ZX_PAGE_ROM     EQU     00h
ZX_PAGE_CONFIG  EQU     20h
ZX_PAGE_MAILBOX EQU     48h
ZX_PAGE_RAM     EQU     0C0h
ZX_CTL_PAGED    EQU     01h
ZX_CTL_NMI_DONE EQU     04h

        IFNDEF  MBBASE
MBBASE          EQU     2000h
MBPORT          EQU     ZX_PORT_PAGE_B
        ENDIF

MB_REPLY        EQU     MBBASE
MB_ACKSEQ       EQU     MBBASE+400h
MB_STATUS       EQU     MBBASE+401h
MB_ERR          EQU     MBBASE+402h
MB_REPLYCMD     EQU     MBBASE+403h
MB_RXLEN        EQU     MBBASE+404h
MB_BOOTSTATE    EQU     MBBASE+406h
MB_BOOTPCT      EQU     MBBASE+407h
MB_BOOTERR      EQU     MBBASE+408h
MB_MAGICF       EQU     MBBASE+409h
MB_MAGICN       EQU     MBBASE+40Ah
MB_LINK         EQU     MBBASE+415h
MB_MODEL        EQU     MBBASE+420h
MB_KIND         EQU     MBBASE+421h
MB_CMDSEQ       EQU     MBBASE+423h
MB_CMDERR       EQU     MBBASE+424h
MB_SETTINGS     EQU     MBBASE+430h
MB_FORCED       EQU     MBBASE+431h
MB_PORT7FFD     EQU     MBBASE+435h
MB_PORT1FFD     EQU     MBBASE+436h
MB_BORDER       EQU     MBBASE+437h
MB_REGS         EQU     MBBASE+500h     ; write V to +n: register n = V
MB_TXDATA       EQU     MBBASE+700h     ; a write appends to the TX stream

MR_DEVICE       EQU     00h
MR_CMD          EQU     01h
MR_NPARAM       EQU     02h
MR_DATA_RST     EQU     05h
MR_SEQ          EQU     10h
MR_CARD_ARG     EQU     14h
MR_CARD_CMD     EQU     1Ch
MR_CARD_SEQ     EQU     1Dh

MB_ACK          EQU     06h
MB_DEV_FUJI     EQU     70h
MB_BOOT_READY   EQU     02h
MB_BOOT_FAILED  EQU     80h

ZX_CMD_RESET    EQU     1
ZX_CMD_SETTINGS EQU     2
ZX_RESET_BASIC  EQU     0
ZX_RESET_CONFIG EQU     1
ZX_RESET_STAGED EQU     2
ZX_MODEL_48K    EQU     1
ZX_MODEL_128K   EQU     2
ZX_MODEL_PLUS3  EQU     3

MBINIT: LD      BC,MBPORT
        LD      A,ZX_PAGE_MAILBOX
        OUT     (C),A
        LD      BC,ZX_PORT_CONTROL
        LD      A,1
        OUT     (C),A
        LD      A,(MB_MAGICF)
        CP      'F'
        RET     NZ
        LD      A,(MB_MAGICN)
        CP      'N'
        RET

; MBREG: register C = A. Clobbers B, H, L.
MBREG:  LD      H,MB_REGS / 256
        LD      L,C
        LD      (HL),A
        RET

MBTX:   LD      (MB_TXDATA),A
        RET

MBPARB: PUSH    AF
        LD      A,1
        CALL    MBTX
        POP     AF
        JR      MBTX

MBPARW: LD      A,2
        CALL    MBTX
        LD      A,L
        CALL    MBTX
        LD      A,H
        JR      MBTX

MBBEGIN:
        IFDEF   MB_LASTDEV
        LD      (MB_LASTDEV),A
        ENDIF
        PUSH    HL
        PUSH    AF
        LD      C,MR_DATA_RST
        XOR     A
        CALL    MBREG
        POP     AF
        LD      C,MR_DEVICE
        CALL    MBREG
        LD      A,E
        LD      C,MR_CMD
        CALL    MBREG
        POP     HL
        LD      A,L
        LD      C,MR_NPARAM
        JR      MBREG

; MBNEXT: A = the SEQ the next request must carry, the card's ACKSEQ + 1,
; 255 wrapping to 1: never a counter of our own, since a reset restarts us
; but not the card.
MBNEXT: LD      A,(MB_ACKSEQ)
        INC     A
        RET     NZ
        INC     A
        RET

MBCALL: CALL    MBNEXT
        LD      D,A
        LD      C,MR_SEQ
        CALL    MBREG
        LD      B,8                     ; quanta of about 0.3 s
MBC1:   LD      HL,0
MBC2:   LD      A,(MB_ACKSEQ)
        CP      D
        JR      Z,MBC3
        DEC     HL
        LD      A,H
        OR      L
        JR      NZ,MBC2
        DJNZ    MBC1
        SCF
        RET
MBC3:   LD      A,(MB_ERR)
        OR      A
        RET     NZ
        LD      A,(MB_REPLYCMD)
        CP      MB_ACK
        RET

; MBCARD2: as MBCARD, with a second argument in B.
MBCARD2:
        PUSH    AF
        PUSH    BC
        LD      A,B
        LD      C,MR_CARD_ARG+1
        CALL    MBREG
        POP     BC
        POP     AF
MBCARD: PUSH    AF
        LD      A,C
        LD      C,MR_CARD_ARG
        CALL    MBREG
        POP     AF
        LD      C,MR_CARD_CMD
        CALL    MBREG
        LD      A,(MB_CMDSEQ)
        INC     A
        LD      D,A
        LD      C,MR_CARD_SEQ
        CALL    MBREG
        LD      HL,0
MBCD1:  LD      A,(MB_CMDSEQ)
        CP      D
        JR      Z,MBCD2
        DEC     HL
        LD      A,H
        OR      L
        JR      NZ,MBCD1
        SCF
        RET
MBCD2:  LD      A,(MB_CMDERR)
        OR      A
        RET
