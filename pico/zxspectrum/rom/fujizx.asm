;=====================================================================
; FUJIZX.ASM -- the FujiNet ROM. The card serves page 0 at 0000h, the
; mailbox at 1000h, page 1 (start-up) or page 2 (the % statements,
; basic.asm) at 2000h and card RAM at 3000h-3FFFh.
;
; Ways in: the card starts the Spectrum here after a power-on; RST 8
; and NMI come here by trap from the Spectrum's ROM, and a channel's
; CALL to 3FF8h-3FFFh by trap too. Every trap leaves through the RET at
; 007Ch, after which the card pages out. RST 10h calls a routine in the
; Spectrum's ROM.
;=====================================================================

MBBASE  EQU     1000h                   ; the mailbox in slot 1
MBPORT  EQU     283Bh
SCRVARS EQU     3F00h                   ; card RAM
STACK   EQU     3F00h
ROMPG1  EQU     01h                     ; page 1, shown in slot 2
ROMPG2  EQU     02h                     ; page 2, the same

; card RAM
V_CFGRUN EQU    300Ah                   ; 2: CONFIG's entry, while it is copied
V_HLSAVE EQU    3070h                   ; 2: RST 8 and RST 10h keep registers here
V_DESAVE EQU    3072h                   ; 2
V_AFSAVE EQU    3074h                   ; 2
V_CHSAVE EQU    3076h                   ; 2: CH_ADD at the error
V_INTERP EQU    3078h                   ; bit 0: one of our statements is running
V_NARGS EQU     3079h                   ; arguments a statement was given
V_ARG0  EQU     307Ah
V_ARG1  EQU     307Bh
V_LEN   EQU     307Ch                   ; 2
V_CHSKIP EQU    307Eh                   ; CHOUT: arguments still to drop
V_NUNIT EQU     307Fh                   ; the N: unit (1-8) a channel routine serves
V_OUNIT EQU     3080h                   ; the unit V_OBUF holds bytes for
V_OLEN  EQU     3081h
V_STREAM EQU    3082h                   ; %open's or %close's stream
V_ADDR  EQU     3084h                   ; 2: where %aload and %asave are in memory
V_NMISP EQU     30A0h                   ; 2: the program's SP at our NMI (its PC on top)
V_NMIR  EQU     30A2h                   ; R, I and IFF2 at our NMI
V_NMII  EQU     30A3h
V_NMIIFF EQU    30A4h
V_NMIJP EQU     30A5h                   ; 3: JP 007Bh or 007Ch, RETN's IFF1
V_SNAPNO EQU    30A8h                   ; 2: the last snapshot's number
V_NMI7FFD EQU   30AAh                   ; 7FFD and the border at our NMI: the card's
V_NMIBDR EQU    30ABh                   ; view moves as the menu pages banks itself
MB_LASTDEV EQU  30ACh                   ; the device of the last FujiNet request
V_ERRNO EQU     30ADh                   ; a number FNERR prints after its message, or 0
V_STAT  EQU     30AEh                   ; 6: %status's bytes waiting, connected, error
V_WANT  EQU     30B4h                   ; 2: WSREAD: bytes still wanted
V_GOT   EQU     30B6h                   ; 2: bytes put in the workspace
V_WSTART EQU    30B8h                   ; 2: where they start
V_DEST  EQU     30BAh                   ; 6: KEEPVAR's DEST, STRLEN, FLAGX, FLAGS
V_SNAPDIR EQU   3880h                   ; 64: where the NMI menu saves snapshots
V_SNAHDR EQU    38C0h                   ; 27: a .sna header being made
NMISTACK EQU    3F00h                   ; card RAM: the NMI menu's stack
NMIREGS EQU     NMISTACK-20             ; IY IX HL' DE' BC' AF' HL DE BC AF
PG_SCREEN EQU   ZX_PAGE_RAM+1           ; 2 card RAM pages: the screen under the menu
PG_HOLD EQU     ZX_PAGE_RAM+3           ; 12: 4000h-FFFFh while CONFIG runs from the menu
NFILE   EQU     MB_DEV_FUJI+8           ; N8: %aload's and %asave's
V_IPOS  EQU     3088h                   ; 8: each unit's next byte in its V_IBUF
V_ILEN  EQU     3090h                   ; 8: and how many it holds
V_IBUF  EQU     3400h                   ; 8 x 128: what each unit has read
V_OBUF  EQU     3800h                   ; 128: a line being printed
IBUFLEN EQU     128
V_CFGBACK EQU   3FDDh                   ; 3: JP CFGBACK while CONFIG runs from the NMI
                                        ; menu, which CONFIG looks for; else 0
STUBS   EQU     3FE0h                   ; card RAM: JP CHOUT, JP NOUT, JP NIN
CHVEC   EQU     3FF8h                   ; the 3FF8h trap's ways in: JR to a stub
NOUTVEC EQU     3FFAh
NINVEC  EQU     3FFCh
V_WORK  EQU     3100h                   ; 256: a statement's string
V_TABLE EQU     3200h                   ; 512: slot tables being changed

; the Spectrum's system variables
LAST_K  EQU     5C08h
FLAGS   EQU     5C3Bh
CH_ADD  EQU     5C5Dh

; Spectrum ROM routines, the same in the 48K ROM, 128K ROM 1 and +3 ROM 3
TEMP_PTR2 EQU   007Bh                   ; LD A,(HL) / RET
CURCHL  EQU     5C51h
PO_TOKENS EQU   0C10h                   ; prints keyword A (its code less A5h)

PORT_7FFD EQU   7FFDh                   ; 128K paging
PORT_1FFD EQU   1FFDh                   ; +2A/+3 paging
OP_JP   EQU     0C3h
LINK_WAITS EQU  40                      ; WAITLINK's quarter seconds

        SECTION page0
        ORG     0000h

        DI
        JP      START

        DEFS    0008h-$,0FFh
        JP      RST8H

        DEFS    0010h-$,0FFh
        JP      CALLBAS                 ; RST 10h / DEFW routine

        DEFS    0038h-$,0FFh
        EI                              ; an interrupt while the window is in
        RET

        DEFS    0066h-$,0FFh
        JP      NMIH

        DEFS    007Bh-$,0FFh
EXIT_EI:
        EI                              ; 007Bh: leave with interrupts on
EXIT:   RET                             ; 007Ch: the card pages out after this

;---------------------------------------------------------------------
; CALLBAS: RST 10h, DEFW addr calls addr in the Spectrum's ROM with every
; register as it is. The routine returns into 0008h, under a 0, where
; the RST 8 trap brings it back here with every register it returns.
;---------------------------------------------------------------------
CALLBAS:
        LD      (V_HLSAVE),HL
        LD      (V_DESAVE),DE
        POP     HL
        LD      E,(HL)
        INC     HL
        LD      D,(HL)
        INC     HL
        PUSH    HL                      ; back here
        LD      HL,0
        PUSH    HL
        LD      HL,0008h
        PUSH    HL
        PUSH    DE
        LD      HL,(V_HLSAVE)
        LD      DE,(V_DESAVE)
        JP      EXIT

;---------------------------------------------------------------------
; RST8H: a routine CALLBAS called is back (a 0 under the return), or
; the ROM reports an error. "Nonsense in BASIC" may be one of our
; statements (bascore.inc); anything else goes on in the ROM's 0008h.
;---------------------------------------------------------------------
RST8H:  LD      (V_HLSAVE),HL
        PUSH    AF
        POP     HL
        LD      (V_AFSAVE),HL
        POP     HL
        LD      A,H
        OR      L
        JR      Z,ROMRET
        PUSH    HL
        RST     10h                     ; the error code after the RST 8
        DEFW    TEMP_PTR2
        CP      0Bh
        JR      NZ,ROMERR
        LD      HL,V_INTERP             ; from inside one of ours: the ROM's
        BIT     0,(HL)
        JR      NZ,ROMERR
        BIT     5,(IY+37h)              ; FLAGX: INPUT
        JR      NZ,ROMERR
        CALL    CARDIN
        JP      BASCMD
ROMERR: XOR     A
        LD      (V_INTERP),A
        LD      HL,000Bh
        PUSH    HL
        LD      HL,(CH_ADD)
        JP      EXIT
ROMRET: LD      HL,(V_AFSAVE)
        PUSH    HL
        POP     AF
        LD      HL,(V_HLSAVE)
        RET

;---------------------------------------------------------------------
; NMIH: the card's NMI button. Every register to card RAM, then the
; menu in page 1; NMIEXIT puts them back and goes on where the program
; was, interrupts as they were.
;---------------------------------------------------------------------
NMIH:   LD      (V_NMISP),SP
        LD      SP,NMISTACK
        PUSH    AF
        PUSH    BC
        PUSH    DE
        PUSH    HL
        EXX
        EX      AF,AF'
        PUSH    AF
        PUSH    BC
        PUSH    DE
        PUSH    HL
        PUSH    IX
        PUSH    IY
        LD      A,R
        LD      (V_NMIR),A
        LD      A,I                     ; P/V = IFF2: interrupts before the NMI
        LD      (V_NMII),A
        LD      A,0
        JP      PO,NM1
        INC     A
NM1:    LD      (V_NMIIFF),A
        LD      BC,ZX_PORT_PAGE_A
        LD      A,ZX_PAGE_MAILBOX
        OUT     (C),A
        LD      B,ZX_PORT_PAGE_B / 256
        LD      A,ROMPG1
        OUT     (C),A
        JP      NMIMENU

NMIEXIT:
        LD      BC,ZX_PORT_CONTROL      ; our NMI is over
        LD      A,ZX_CTL_PAGED+ZX_CTL_NMI_DONE
        OUT     (C),A
        LD      A,OP_JP
        LD      (V_NMIJP),A
        LD      HL,007Ch
        LD      A,(V_NMIIFF)
        OR      A
        JR      Z,NX1
        DEC     HL                      ; through the EI at 007Bh
NX1:    LD      (V_NMIJP+1),HL
        LD      A,(V_NMIR)
        LD      R,A
        LD      SP,NMIREGS
        POP     IY
        POP     IX
        POP     HL
        POP     DE
        POP     BC
        POP     AF
        EXX
        EX      AF,AF'
        POP     HL
        POP     DE
        POP     BC
        POP     AF
        LD      SP,(V_NMISP)
        JP      V_NMIJP

; CFGBACK: CONFIG, run from the NMI menu, goes back to the program here
; (through V_CFGBACK), with the mailbox where its library left it.
CFGBACK:
        LD      SP,NMIREGS
        LD      BC,ZX_PORT_PAGE_B
        LD      A,ROMPG1
        OUT     (C),A
        JP      NMBACK

;---------------------------------------------------------------------
; CHOUT: the output routine of a channel %lprint points at CHVEC: A to
; the FujiNet printer as text. ENTER is CR LF, keywords are spelled out
; by the ROM (in 48 BASIC; it prints them back through here), color
; and position codes go with their arguments. FLAGS bit 0 says the last
; was a space, as the ROM's own channels keep it, so keywords get one.
;---------------------------------------------------------------------
CHOUT:  PUSH    AF
        LD      A,(V_CHSKIP)
        OR      A
        JR      Z,CO1
        DEC     A
        LD      (V_CHSKIP),A
        POP     AF
        JP      EXIT
CO1:    POP     AF
        CP      20h
        JR      NC,CO5
        CP      0Dh
        JR      Z,CO2
        CP      06h                     ; PRINT's comma
        JR      Z,CO3
        SUB     10h
        JP      C,EXIT                  ; other controls: nothing
        CP      6
        LD      A,1                     ; INK to OVER: one argument
        JR      C,CO4
        INC     A                       ; AT and TAB: two
CO4:    LD      (V_CHSKIP),A
        JP      EXIT
CO2:    CALL    PRNOUT
        LD      A,0Ah
        JR      CO8
CO3:    LD      A,' '
        JR      CO8
CO5:    CP      80h
        JR      C,CO8
        CP      0A5h
        JR      C,CO7                   ; block graphics and UDGs
        BIT     4,(IY+1)                ; keywords need 48 BASIC's table
        JR      NZ,CO7
        SUB     0A5h
        RST     10h
        DEFW    PO_TOKENS
        JP      EXIT
CO7:    LD      A,'?'
CO8:    RES     0,(IY+1)
        CP      ' '
        JR      NZ,CO9
        SET     0,(IY+1)
CO9:    CALL    PRNOUT
        JP      EXIT

PRNOUT: PUSH    BC
        LD      BC,ZX_PORT_PRINTER
        OUT     (C),A
        POP     BC
        RET

; CARDIN: the mailbox in slot 1, for code a trap ran.
CARDIN: PUSH    AF
        PUSH    BC
        LD      BC,ZX_PORT_PAGE_A
        LD      A,ZX_PAGE_MAILBOX
        OUT     (C),A
        POP     BC
        POP     AF
        RET

; INSTALL: the channel ways in, in card RAM.
INSTALL:
        LD      HL,STUBTAB
        LD      DE,STUBS
        LD      BC,9
        LDIR
        LD      HL,ENTTAB
        LD      DE,CHVEC
        LD      BC,6
        LDIR
        RET
STUBTAB:
        JP      CHOUT
        JP      NOUT
        JP      NIN
ENTTAB: DEFB    18h,STUBS-CHVEC-2       ; JR to each stub
        DEFB    18h,STUBS+3-NOUTVEC-2
        DEFB    18h,STUBS+6-NINVEC-2

;---------------------------------------------------------------------
; A network channel (%open) names its N: unit in its record's sixth
; byte. NOUT sends a line at a time, or 128 bytes; NIN returns carry
; and A = the next byte, NC and Z if none has come yet, NC and NZ when
; the connection is gone: as INPUT # and INKEY$ # want.
;---------------------------------------------------------------------
NOUT:   PUSH    AF
        CALL    CARDIN
        CALL    CHUNIT
        LD      HL,V_OUNIT
        CP      (HL)
        JR      Z,NO1
        PUSH    AF
        CALL    OFLUSH                  ; another unit's bytes first
        POP     AF
        LD      (V_OUNIT),A
NO1:    LD      HL,V_OLEN
        LD      E,(HL)
        LD      D,0
        INC     (HL)
        LD      HL,V_OBUF
        ADD     HL,DE
        POP     AF
        LD      (HL),A
        CP      0Dh
        JR      Z,NO2
        LD      A,(V_OLEN)
        CP      IBUFLEN
        JP      C,EXIT
NO2:    CALL    OFLUSH
        JP      EXIT

; CHUNIT: A = the unit of the current channel.
CHUNIT: LD      HL,(CURCHL)
        LD      DE,5
        ADD     HL,DE
        LD      A,(HL)
        RET

; OFLUSH: V_OBUF's bytes to its unit.
OFLUSH: LD      A,(V_OLEN)
        OR      A
        RET     Z
        LD      A,(V_OUNIT)
        ADD     A,MB_DEV_FUJI
        LD      E,'W'
        LD      L,1
        CALL    MBBEGIN
        LD      A,(V_OLEN)
        LD      L,A
        LD      H,0
        CALL    MBPARW
        LD      HL,V_OBUF
        LD      A,(V_OLEN)
        LD      B,A
OF1:    LD      A,(HL)
        CALL    MBTX
        INC     HL
        DJNZ    OF1
        XOR     A
        LD      (V_OLEN),A
        JP      FNGO

NIN:    CALL    CARDIN
        CALL    OFLUSH                  ; what was printed goes first
        CALL    CHUNIT
        LD      (V_NUNIT),A
        DEC     A
        LD      C,A
        LD      B,0                     ; BC = the unit less 1
        LD      HL,V_IPOS
        ADD     HL,BC
        LD      A,(HL)
        LD      HL,V_ILEN
        ADD     HL,BC
        CP      (HL)
        JR      C,NI4                   ; bytes left
        PUSH    BC
        LD      A,(V_NUNIT)             ; none: what has come?
        ADD     A,MB_DEV_FUJI
        LD      E,'S'
        LD      L,0
        CALL    MBBEGIN
        CALL    FNGO
        POP     BC
        LD      HL,(MB_REPLY)           ; bytes waiting
        LD      A,H
        OR      L
        JR      NZ,NI2
        LD      A,(MB_REPLY+2)          ; connected: NC, and Z while it is
        DEC     A
        OR      A
        JP      EXIT
NI2:    LD      DE,IBUFLEN+1
        OR      A
        SBC     HL,DE
        ADD     HL,DE
        JR      C,NI3
        LD      HL,IBUFLEN
NI3:    PUSH    BC
        PUSH    HL
        LD      A,(V_NUNIT)
        ADD     A,MB_DEV_FUJI
        LD      E,'R'
        LD      L,1
        CALL    MBBEGIN
        POP     HL
        CALL    MBPARW
        CALL    FNGO
        POP     BC
        LD      HL,V_IPOS
        ADD     HL,BC
        LD      (HL),0
        LD      HL,V_ILEN
        ADD     HL,BC
        LD      A,(MB_RXLEN)            ; at most IBUFLEN
        LD      (HL),A
        OR      A
        JP      Z,EXIT                  ; nothing after all: NC, Z
        CALL    IBUF
        EX      DE,HL                   ; DE = the unit's buffer
        LD      HL,V_ILEN
        ADD     HL,BC
        PUSH    BC
        LD      C,(HL)
        LD      B,0
        LD      HL,MB_REPLY
        LDIR
        POP     BC
        XOR     A
NI4:    LD      HL,V_IPOS               ; A = the position
        ADD     HL,BC
        INC     (HL)
        LD      E,A
        LD      D,0
        CALL    IBUF
        ADD     HL,DE
        LD      A,(HL)
        SCF
        JP      EXIT

; IBUF: HL = unit C's (0-7) buffer.
IBUF:   LD      A,C
        RRCA                            ; C * 128: high byte C / 2, low (C & 1) * 128
        LD      L,A
        AND     7Fh
        ADD     A,V_IBUF / 256
        LD      H,A
        LD      A,L
        AND     80h
        LD      L,A
        RET

;---------------------------------------------------------------------
; CFGCPY: BC bytes from CONFIG offset HL to DE, a page at a time
; through slot 1, which it leaves on a CONFIG page.
;---------------------------------------------------------------------
; CFGMAP: slot 1 = the CONFIG page holding offset HL; HL = its address
; there. Keeps BC, DE.
CFGMAP: PUSH    BC
        LD      A,H
        RRCA
        RRCA
        RRCA
        RRCA
        AND     0Fh
        ADD     A,ZX_PAGE_CONFIG
        LD      BC,ZX_PORT_PAGE_A
        OUT     (C),A
        LD      A,H
        AND     0Fh
        OR      10h
        LD      H,A
        POP     BC
        RET

; CHUNK: BC = the smaller of BC and the bytes from HL (in slot 1) to
; 2000h. Keeps the rest in V_LEFT.
CHUNK:  PUSH    HL
        PUSH    DE
        EX      DE,HL                   ; DE = address in slot 1
        LD      HL,2000h
        OR      A
        SBC     HL,DE                   ; HL = room in this page
        PUSH    HL
        OR      A
        SBC     HL,BC
        POP     HL
        JR      NC,CH1                  ; room >= BC: all of BC
        PUSH    BC
        EX      (SP),HL
        POP     BC                      ; BC = room
        OR      A
        SBC     HL,BC                   ; HL = what is left after it
        LD      (V_LEFT),HL
        POP     DE
        POP     HL
        RET
CH1:    LD      HL,0
        LD      (V_LEFT),HL
        POP     DE
        POP     HL
        RET

V_LEFT  EQU     3066h                   ; 2

CFGCPY: LD      A,B
        OR      C
        RET     Z
        PUSH    HL                      ; offset
        CALL    CFGMAP
        CALL    CHUNK
        PUSH    BC
        LDIR
        POP     BC
        POP     HL
        ADD     HL,BC                   ; next offset
        LD      BC,(V_LEFT)
        JR      CFGCPY

START:  LD      SP,STACK
        IM      1
        LD      BC,ZX_PORT_PAGE_B       ; page 1 at 2000h
        LD      A,ROMPG1
        OUT     (C),A
        CALL    MBINIT
        JP      BOOT

        INCLUDE "zxmail.inc"
        INCLUDE "zxkeys.inc"
        INCLUDE "bascore.inc"

        DEFS    1000h-$,0FFh

;=====================================================================
; Page 1, at 2000h.
;=====================================================================
        SECTION page1
        ORG     2000h

FONT:
        INCLUDE "font.inc"

; The card reset the Spectrum into this ROM: after a power-on, or to
; run CONFIG.
BOOT:   JR      Z,BOOT1
        CALL    CLS
        CALL    PRINT
        DEFB    "No mailbox",13,0
        HALT
BOOT1:  CALL    FRESH
        CALL    CLS
        CALL    PRINT
        DEFB    "FujiNet ZX Spectrum",13,13,0
        CALL    RUNCFG
        CALL    PRINT
        DEFB    "Model ",0
        LD      A,(MB_MODEL)
        CALL    PHEX
        CALL    NEWLN
        CALL    WAITLINK
        JR      C,NOIMAGE
        CALL    PRINT
        DEFB    "Mounting slot 1",13,0
        LD      A,MB_DEV_FUJI           ; MOUNT_IMAGE slot 0, read
        LD      E,F_MOUNT_IMAGE
        LD      L,2
        CALL    MBBEGIN
        XOR     A
        CALL    MBPARB
        LD      A,1
        CALL    MBPARB
        CALL    MBCALL
        JR      C,NOIMAGE
        JR      NZ,NOIMAGE
        LD      A,(MB_BOOTSTATE)
        CP      MB_BOOT_READY
        JR      NZ,NOIMAGE
        LD      A,(MB_KIND)
        OR      A
        JR      Z,NOIMAGE
        CALL    PRINT
        DEFB    "Booting",13,0
        LD      A,ZX_CMD_RESET
        LD      C,ZX_RESET_STAGED
        CALL    MBCARD
        PUSH    AF
        CALL    PRINT
        DEFB    "The card refused: ",0
        POP     AF
        CALL    PHEX
        CALL    NEWLN

NOIMAGE:
        CALL    PRINT
        DEFB    "No boot image",13,13,"BREAK: BASIC",13,0
        CALL    KNONE
NOIM1:  CALL    KBREAK
        JR      NZ,NOIM1
        LD      A,ZX_CMD_RESET
        LD      C,ZX_RESET_BASIC
        CALL    MBCARD
        HALT

; WAITLINK: until the ESP32 has answered the card, up to about 10 s.
; Carry if it never does.
WAITLINK:
        LD      B,LINK_WAITS
WL1:    LD      A,(MB_LINK)
        OR      A
        RET     NZ
        LD      HL,0
WL2:    DEC     HL
        LD      A,H
        OR      L
        JR      NZ,WL2
        DJNZ    WL1
        SCF
        RET

; FRESH: card RAM as a new start leaves it.
FRESH:  XOR     A
        LD      (V_CFGBACK),A
        LD      (V_OLEN),A
        LD      H,A
        LD      L,A
        LD      (V_SNAPNO),HL
        LD      HL,SNAPDEF
        LD      DE,V_SNAPDIR
        LD      BC,SNAPDEFLEN
        LDIR
        RET
SNAPDEF:
        DEFB    "N:SD:///zx/",0
SNAPDEFLEN EQU  $-SNAPDEF

;---------------------------------------------------------------------
; RUNCFG: CONFIG, if the card has one and the Spectrum has the RAM, is
; copied out of the CONFIG pages and run. Its first 16 bytes say how:
; "FZCF", load address, length, entry. Returns only if it doesn't run.
;---------------------------------------------------------------------
CFGHDR  EQU     1000h                   ; CONFIG page 0 in slot 1

RUNCFG: CALL    CFGCHK
        JR      Z,CFGRUN
        CALL    HAVE48K                 ; no CONFIG at all: nothing to say
        RET     Z
        CALL    PRINT
        DEFB    "CONFIG needs 48K: use % commands",13,13,0
        RET

CFGRUN: LD      BC,ZX_PORT_PAGE_A
        LD      A,ZX_PAGE_CONFIG
        OUT     (C),A
        LD      HL,(CFGHDR+8)           ; entry
        LD      (V_CFGRUN),HL
        LD      DE,(CFGHDR+4)           ; load address
        LD      BC,(CFGHDR+6)           ; length
        LD      HL,10h                  ; past the header
        CALL    CFGCPY
        LD      BC,ZX_PORT_PAGE_A       ; the mailbox back, then CONFIG
        LD      A,ZX_PAGE_MAILBOX
        OUT     (C),A
        LD      HL,(V_CFGRUN)
        JP      (HL)

; CFGCHK: Z if the card has CONFIG and the Spectrum the RAM to run it.
CFGCHK: LD      BC,ZX_PORT_PAGE_A
        LD      A,ZX_PAGE_CONFIG
        OUT     (C),A
        LD      HL,CFGHDR
        LD      DE,CFGMAGIC
        LD      B,4
RC1:    LD      A,(DE)
        CP      (HL)
        JR      NZ,RC2
        INC     HL
        INC     DE
        DJNZ    RC1
        CALL    HAVE48K
RC2:    PUSH    AF
        LD      BC,ZX_PORT_PAGE_A
        LD      A,ZX_PAGE_MAILBOX
        OUT     (C),A
        POP     AF
        RET

CFGMAGIC:
        DEFB    "FZCF"

; HAVE48K: Z if there is RAM at 8000h.
HAVE48K:
        LD      HL,8000h
        LD      A,(HL)
        CPL
        LD      (HL),A
        CP      (HL)
        PUSH    AF
        CPL
        LD      (HL),A
        POP     AF
        RET

        INCLUDE "nmi.asm"
        INCLUDE "zxscreen.inc"

        DEFS    1000h-$,0FFh

        INCLUDE "basic.asm"
