;=====================================================================
; NMI.ASM -- page 1: the menu the card's NMI button brings up (NMIH in
; page 0 has kept every register): return, snapshot, reset, or CONFIG
; and back. The screen goes
; to card RAM while the menu is up, and all of 4000h-FFFFh while CONFIG
; is. A snapshot is a .sna in V_SNAPDIR: 48K, or 128K with the banks a
; 128K, +2 or +3 has paged out. The menu shows the normal screen even
; when the program shows the shadow one.
;=====================================================================

NMIMENU:
        LD      A,(MB_PORT7FFD)
        LD      (V_NMI7FFD),A
        AND     0F7h
        CALL    SET7FFD
        LD      A,(MB_BORDER)
        LD      (V_NMIBDR),A
        CALL    SAVESCR
        CALL    CLS
        CALL    PRINT
        DEFB    "FujiNet",13,13
        DEFB    "1 Return",13
        DEFB    "2 Save snapshot",13
        DEFB    "3 Reset to BASIC",13
        DEFB    "4 Reset to CONFIG",13
        DEFB    "5 CONFIG, then return",13,0
NM2:    CALL    KDIGIT
        CP      1
        JR      Z,NMRET
        CP      2
        JR      Z,NMSAVE
        LD      C,ZX_RESET_BASIC
        CP      3
        JR      Z,NMRESET
        LD      C,ZX_RESET_CONFIG
        CP      4
        JR      Z,NMRESET
        CP      5
        JR      Z,NMCFG
        JR      NM2
NMRESET:
        LD      A,ZX_CMD_RESET
        CALL    MBCARD
        JR      NM2

NMRET:  CALL    RESTSCR
        LD      A,(V_NMI7FFD)
        CALL    SET7FFD
        JP      NMIEXIT

; NMCFG: CONFIG over the program, whose 4000h-FFFFh waits in card RAM;
; CONFIG comes back through V_CFGBACK to NMBACK.
NMCFG:  CALL    CFGCHK
        JR      NZ,NC1
        CALL    HOLD
        LD      A,OP_JP
        LD      (V_CFGBACK),A
        LD      HL,CFGBACK
        LD      (V_CFGBACK+1),HL
        JP      CFGRUN
NC1:    CALL    PRINT
        DEFB    13,"CONFIG can't run here",13,0
        JR      NM2

NMBACK: XOR     A
        LD      (V_CFGBACK),A
        CALL    UNHOLD
        JR      NMRET

; SET7FFD: 7FFDh = A on a 128K, +2 or +3 not locked to 48K mode.
SET7FFD:
        LD      E,A
        CALL    IS128
        RET     NZ
        LD      A,E
        LD      BC,PORT_7FFD
        OUT     (C),A
        RET

NMSAVE: CALL    RESTSCR
        CALL    SAVESNA
        PUSH    AF
        CALL    SAVESCR
        CALL    CLS
        POP     AF
        JR      NZ,NS1
        CALL    PRINT
        DEFB    "Saved",13,0
        JR      NS2
NS1:    CALL    PRINT
        DEFB    "Not saved",13,0
NS2:    LD      HL,V_WORK
        CALL    PRSTR
        CALL    PRINT
        DEFB    13,13,"1 Return",13,0
NS3:    CALL    KDIGIT
        CP      1
        JR      NZ,NS3
        JP      NMRET

; KDIGIT: A = the key 1-6 pressed, once every one of them is up.
KDIGIT: CALL    KROWS
        CP      3Fh
        JR      NZ,KDIGIT
KD1:    CALL    KROWS
        CP      3Fh
        JR      Z,KD1
        LD      B,1
KD2:    RRA
        JR      NC,KD3
        INC     B
        JR      KD2
KD3:    LD      A,B
        RET

; KROWS: keys 1-5 in bits 0-4 and 6 in bit 5, each low while it is down.
KROWS:  LD      A,0EFh
        IN      A,(0FEh)
        AND     10h
        RLCA
        LD      B,A
        LD      A,0F7h
        IN      A,(0FEh)
        AND     1Fh
        OR      B
        RET

; SAVESCR, RESTSCR: the screen (6912 bytes) to and from card RAM.
SAVESCR:
        LD      DE,1000h
        LD      A,PG_SCREEN
        CALL    SCRPAGE
        LD      HL,4000h
        LD      BC,1000h
        LDIR
        LD      A,PG_SCREEN+1
        CALL    SCRPAGE
        LD      DE,1000h
        LD      BC,1B00h-1000h
        LDIR
        JR      SCRDONE

RESTSCR:
        LD      A,PG_SCREEN
        CALL    SCRPAGE
        LD      HL,1000h
        LD      DE,4000h
        LD      BC,1000h
        LDIR
        LD      A,PG_SCREEN+1
        CALL    SCRPAGE
        LD      HL,1000h
        LD      BC,1B00h-1000h
        LDIR
        JR      SCRDONE

; HOLD, UNHOLD: 4000h-FFFFh to and from the 12 card RAM pages at PG_HOLD.
HOLD:   LD      HL,4000h
        LD      A,PG_HOLD
HO1:    CALL    SCRPAGE
        LD      DE,1000h
        LD      BC,1000h
        LDIR
        INC     A
        LD      B,A
        LD      A,H                     ; to 0000h: done
        OR      A
        LD      A,B
        JR      NZ,HO1
        JR      SCRDONE

UNHOLD: LD      DE,4000h
        LD      A,PG_HOLD
UH1:    CALL    SCRPAGE
        LD      HL,1000h
        LD      BC,1000h
        LDIR
        INC     A
        LD      B,A
        LD      A,D
        OR      A
        LD      A,B
        JR      NZ,UH1
SCRDONE:
        LD      A,ZX_PAGE_MAILBOX
SCRPAGE:
        PUSH    BC
        LD      BC,ZX_PORT_PAGE_A
        OUT     (C),A
        POP     BC
        RET

;---------------------------------------------------------------------
; SAVESNA: the program as a .sna named V_SNAPDIR + SNAPnnn.SNA, the first
; such name no file has; the URL left in V_WORK. Z if it was written. A
; 128K .sna keeps PC apart and the stack without it; a 48K one keeps it on
; the stack, as the NMI put it. A 128K locked to 48K mode is saved as 48K.
;---------------------------------------------------------------------
SAVESNA:
        LD      B,0                     ; 256 names at most
SS0:    PUSH    BC
        CALL    SNANAME
        LD      A,4                     ; read: refused if there is no such file
        CALL    NMOPEN
        JR      NZ,SS1
        CALL    NMCLOSE
        POP     BC
        DJNZ    SS0
        PUSH    BC
SS1:    POP     BC
        CALL    SNAHEAD
        LD      A,8                     ; write
        CALL    NMOPEN
        RET     NZ
        LD      HL,V_SNAHDR
        LD      BC,27
        CALL    NWRITE
        JR      NZ,SS9
        LD      HL,4000h
        LD      BC,0C000h
        CALL    NWRITE
        JR      NZ,SS9
        CALL    IS128
        JR      NZ,SS8
        LD      HL,(V_NMISP)            ; PC, 7FFD, no TR-DOS
        LD      E,(HL)
        INC     HL
        LD      D,(HL)
        LD      (V_SNAHDR),DE
        LD      A,(V_NMI7FFD)
        LD      (V_SNAHDR+2),A
        XOR     A
        LD      (V_SNAHDR+3),A
        LD      HL,V_SNAHDR
        LD      BC,4
        CALL    NWRITE
        JR      NZ,SS9
        LD      B,0                     ; then each bank not saved yet
SS2:    LD      A,B
        CP      8
        JR      Z,SS7
        CP      2
        JR      Z,SS6
        CP      5
        JR      Z,SS6
        LD      C,A
        LD      A,(V_NMI7FFD)
        AND     07h
        CP      C
        JR      Z,SS6
        LD      A,(V_NMI7FFD)
        AND     0F0h                    ; the normal screen, still
        OR      C
        PUSH    BC
        LD      BC,PORT_7FFD
        OUT     (C),A
        LD      HL,0C000h
        LD      BC,4000h
        CALL    NWRITE
        POP     BC
        JR      NZ,SS7
SS6:    INC     B
        JR      SS2
SS7:    PUSH    AF                      ; the program's bank back
        LD      A,(V_NMI7FFD)
        AND     0F7h
        LD      BC,PORT_7FFD
        OUT     (C),A
        POP     AF
        JR      NZ,SS9
SS8:    LD      A,NFILE
        LD      E,'C'
        LD      L,0
        CALL    MBBEGIN
        JP      NMGO
SS9:    PUSH    AF
        CALL    NMCLOSE
        POP     AF
        RET

; NMOPEN: NFILE opened on V_WORK's URL in mode A; Z if it opened.
NMOPEN: PUSH    AF
        LD      A,NFILE
        LD      E,'O'
        LD      L,2
        CALL    MBBEGIN
        POP     AF
        CALL    MBPARB
        XOR     A
        CALL    MBPARB
        LD      HL,V_WORK
NMO1:   LD      A,(HL)
        CALL    MBTX
        INC     HL
        OR      A
        JR      NZ,NMO1
        JP      NMGO

; NMCLOSE: NFILE closed, whatever comes of it.
NMCLOSE:
        LD      A,NFILE
        LD      E,'C'
        LD      L,0
        CALL    MBBEGIN
        JP      MBCALL

; IS128: Z for a 128K, +2 or +3 not locked to 48K mode.
IS128:  LD      A,(MB_MODEL)
        CP      ZX_MODEL_48K
        JR      Z,I48
        LD      A,(V_NMI7FFD)
        AND     20h
        RET
I48:    OR      A                       ; ZX_MODEL_48K: NZ
        RET

; NMGO: MBCALL; Z on an ACK, NZ otherwise (no answer included).
NMGO:   CALL    MBCALL
        RET     NC
        OR      1
        RET

; NWRITE: BC bytes from HL to NFILE, 256 at a time; Z if they went.
NWRITE: LD      A,B
        OR      C
        RET     Z
        PUSH    BC
        PUSH    HL
        LD      A,B                     ; this time: BC, at most 256
        OR      A
        JR      Z,NW1
        LD      BC,256
NW1:    PUSH    BC
        LD      A,NFILE
        LD      E,'W'
        LD      L,1
        CALL    MBBEGIN
        POP     HL
        PUSH    HL
        CALL    MBPARW
        POP     BC
        POP     HL
        PUSH    BC
NW2:    LD      A,(HL)
        CALL    MBTX
        INC     HL
        DEC     BC
        LD      A,B
        OR      C
        JR      NZ,NW2
        PUSH    HL
        CALL    NMGO                    ; MBCALL takes HL
        POP     HL
        POP     DE                      ; sent
        POP     BC                      ; left
        RET     NZ
        PUSH    HL
        LD      H,B
        LD      L,C
        OR      A
        SBC     HL,DE
        LD      B,H
        LD      C,L
        POP     HL
        JR      NWRITE

; SNANAME: V_WORK = V_SNAPDIR, then SNAPnnn.SNA for the next number.
SNANAME:
        LD      HL,(V_SNAPNO)
        INC     HL
        LD      (V_SNAPNO),HL
        LD      HL,V_SNAPDIR
        LD      DE,V_WORK
SNM1:   LD      A,(HL)
        OR      A
        JR      Z,SNM2
        LD      (DE),A
        INC     HL
        INC     DE
        JR      SNM1
SNM2:   LD      HL,SNAPWORD
        LD      BC,4
        LDIR
        LD      HL,(V_SNAPNO)
        LD      BC,100
        CALL    DIGIT
        LD      BC,10
        CALL    DIGIT
        LD      A,L
        ADD     A,'0'
        LD      (DE),A
        INC     DE
        LD      HL,SNAPEXT
        LD      BC,5
        LDIR
        RET
SNAPWORD:
        DEFB    "SNAP"
SNAPEXT:
        DEFB    ".SNA",0

; DIGIT: the digit of HL in units of BC (at most 9 of them) to DE.
DIGIT:  LD      A,'0'-1
DG1:    INC     A
        OR      A
        SBC     HL,BC
        JR      NC,DG1
        ADD     HL,BC
        CP      '9'+1
        JR      C,DG2
        LD      A,'9'
DG2:    LD      (DE),A
        INC     DE
        RET

; SNAHEAD: the 27-byte .sna header at V_SNAHDR from what NMIH kept.
SNAHEAD:
        LD      A,(V_NMII)
        LD      (V_SNAHDR+0),A
        LD      HL,NMIREGS+4            ; HL' DE' BC' AF' HL DE BC
        LD      DE,V_SNAHDR+1
        LD      BC,14
        LDIR
        LD      HL,(NMIREGS)            ; IY
        LD      (V_SNAHDR+15),HL
        LD      HL,(NMIREGS+2)          ; IX
        LD      (V_SNAHDR+17),HL
        LD      A,(V_NMIIFF)
        ADD     A,A
        ADD     A,A
        LD      (V_SNAHDR+19),A         ; IFF2 in bit 2
        LD      A,(V_NMIR)
        LD      (V_SNAHDR+20),A
        LD      HL,(NMIREGS+18)         ; AF
        LD      (V_SNAHDR+21),HL
        LD      HL,(V_NMISP)
        CALL    IS128
        JR      NZ,SH1
        INC     HL                      ; a 128K .sna holds PC apart
        INC     HL
SH1:    LD      (V_SNAHDR+23),HL
        LD      A,(V_NMII)              ; the mode can't be read: I in the
        CP      40h                     ; ROM's page means IM 1, else IM 2
        LD      A,1
        JR      C,SH2
        INC     A
SH2:    LD      (V_SNAHDR+25),A
        LD      A,(V_NMIBDR)
        LD      (V_SNAHDR+26),A
        RET
