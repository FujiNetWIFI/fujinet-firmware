;=====================================================================
; BASIC.ASM -- page 2 of the FujiNet ROM: the % statements, extending
; 48 BASIC the way Interface 1 and SpectraNet do. RST8H brings each
; "Nonsense in BASIC" here; a statement that starts with a name in
; CMDTAB runs in the syntax pass and again at run time. It parses its
; arguments with the ROM's SCANNING, calls STEND, and only at run time
; goes on to do its work and leave through DONE.
;=====================================================================

        SECTION page2
        ORG     2000h

        JP      BASCMD                  ; from RST8H

; Spectrum ROM routines (see TEMP_PTR2)
PRINT_A   EQU   0010h
GET_CHAR  EQU   0018h
NEXT_CHAR EQU   0020h
CLS_LOWER EQU   0D6Eh
ERRMSG_RET EQU  1349h
CHAN_OPEN EQU   1601h
SET_MIN   EQU   16B0h
SET_WORK  EQU   16BFh
SET_STK   EQU   16C5h
MAKE_ROOM EQU   1655h
RECLAIM_2 EQU   19E8h
LINE_ADDR EQU   196Eh
E_LINE_NO EQU   19FBh
OUT_NUM_1 EQU   1A1Bh
STMT_RET  EQU   1B76h
STMT_NEXT EQU   1BF4h
EXPT_1NUM EQU   1C82h
EXPT_EXP  EQU   1C8Ch
FIND_INT1 EQU   1E94h
FIND_INT2 EQU   1E99h
STK_FETCH EQU   2BF1h

; system variables
DEFADD  EQU     5C0Bh
STRMS0  EQU     5C16h                   ; stream 0's channel
STRMS3  EQU     5C1Ch                   ; stream 3's
CHANS   EQU     5C4Fh
PROG    EQU     5C53h
ERR_SP  EQU     5C3Dh
X_PTR   EQU     5C5Fh
PPC     EQU     5C45h

; error codes
ERR_INT EQU     0Ah                     ; B Integer out of range
ERR_C   EQU     0Bh                     ; C Nonsense in BASIC
ERR_IO  EQU     12h                     ; J Invalid I/O device
ERR_STREAM EQU  17h                     ; O Invalid stream
ERR_ROOM EQU    03h                     ; 4 Out of memory (no RST 8 of its own)
ERR_BREAK EQU   0Ch                     ; D BREAK - CONT repeats
TK_CODE EQU     0AFh
ERR_FN  EQU     1Ch                     ; ours: not 8, 14h or FFh at 1349h

NDEV_EOF EQU    136                     ; an N: unit's STATUS error at the end of a file

; GET_ADAPTERCONFIG's reply
AC_SSID EQU     0
AC_HOSTNAME EQU 33
AC_IP   EQU     97
AC_GATEWAY EQU  101
AC_NETMASK EQU  105
AC_DNS  EQU     109
AC_MAC  EQU     113
AC_VERSION EQU  125

;---------------------------------------------------------------------
; BASCMD: CH_ADD back to the start of the statement the ROM gave up on,
; then the statement name looked up. The statement is SUBPPC of the edit
; line (the syntax pass, and a direct command) or of line PPC.
;---------------------------------------------------------------------
BASCMD: LD      A,(MB_MODEL)            ; +3 BASIC scans with its own ROM 1,
        CP      ZX_MODEL_PLUS3          ; only reporting through ROM 3: not ours
        JR      NZ,BS0
        BIT     4,(IY+1)                ; FLAGS: 128 or +3 BASIC
        JP      NZ,ROMERR
BS0:    LD      (IY+0),ERR_C            ; should none of ours match
        LD      HL,(CH_ADD)
        LD      (V_CHSAVE),HL
        POP     HL                      ; the RST 8's return
        LD      A,1
        LD      (V_INTERP),A
        BIT     7,(IY+1)                ; FLAGS: syntax pass
        JR      NZ,BS1
        LD      (IY+0Ch),0FFh           ; PPC: the edit line
BS1:    LD      B,(IY+0Dh)              ; SUBPPC
        BIT     7,(IY+0Ch)
        JR      Z,BS2
        PUSH    BC
        RST     10h                     ; CH_ADD past any line number
        DEFW    E_LINE_NO
        RST     10h                     ; HL = the line's first character
        DEFW    GET_CHAR
        POP     BC
        JR      BS3
BS2:    LD      HL,(PPC)
        PUSH    BC
        RST     10h                     ; HL = the line, Z if there
        DEFW    LINE_ADDR
        POP     BC
        JR      NZ,NOTOURS
        INC     HL                      ; past its number and length
        INC     HL
        INC     HL
        INC     HL
BS3:    CALL    FINDST
        JR      NZ,NOTOURS
BS4:    LD      A,(HL)                  ; past spaces after a ':'
        CP      ' '
        JR      NZ,BS5
        INC     HL
        JR      BS4
BS5:    DEC     HL
        LD      (CH_ADD),HL
        RST     10h
        DEFW    SET_WORK
        CALL    MATCH                   ; returns only if no name matches
NOTOURS:
        LD      HL,(V_CHSAVE)
        LD      (CH_ADD),HL
        LD      A,ERR_C
        JP      REPORT

; FINDST: HL = statement B of the line whose text starts at HL. NZ if
; the line ends first.
FINDST: LD      C,0                     ; quotes seen
FS1:    DEC     B
        RET     Z
FS2:    LD      A,(HL)
        INC     HL
        CP      22h
        JR      NZ,FS3
        INC     C
        JR      FS2
FS3:    BIT     0,C
        JR      NZ,FS2                  ; in a string
        CP      0Eh                     ; a number's hidden form
        JR      NZ,FS4
        LD      DE,5
        ADD     HL,DE
        JR      FS2
FS4:    CP      ':'
        JR      Z,FS1
        CP      0CBh                    ; THEN
        JR      Z,FS1
        CP      0Dh
        JR      NZ,FS2
        OR      A
        RET

; MATCH: the name at CH_ADD+1 against CMDTAB, letters in either case.
; A match jumps to its statement with CH_ADD and A on the character
; after the name. 128 BASIC turns typed keywords into tokens, so a name
; may end in one, with nothing needed after it.
MATCH:  LD      HL,CMDTAB
MA1:    LD      A,(HL)
        OR      A
        RET     Z
        PUSH    HL
        LD      DE,(CH_ADD)
        INC     DE
MA2:    LD      A,(DE)
        CP      'A'
        JR      C,MA3
        CP      'Z'+1
        JR      NC,MA3
        OR      20h
MA3:    CP      (HL)
        JR      NZ,MA4
        INC     HL
        INC     DE
        JR      MA2
MA4:    LD      C,A
        LD      A,(HL)
        OR      A                       ; the whole name, then a separator
        JR      NZ,MA5
        DEC     HL
        LD      A,(HL)
        INC     HL
        CP      0A5h
        JR      NC,MA6
        LD      A,C
        CP      ' '
        JR      Z,MA6
        CP      22h
        JR      Z,MA6
        CP      '#'
        JR      Z,MA6
        CALL    ISEND
        JR      Z,MA6
MA5:    POP     HL
MA7:    LD      A,(HL)                  ; the next entry
        INC     HL
        OR      A
        JR      NZ,MA7
        INC     HL
        INC     HL
        JR      MA1
MA6:    POP     BC
        LD      (CH_ADD),DE
        INC     HL
        LD      A,(HL)
        INC     HL
        LD      H,(HL)
        LD      L,A
        LD      A,(DE)
        JP      (HL)

CMDTAB: DEFB    "%info",0
        DEFW    CMD_INFO
        DEFB    "%hosts",0
        DEFW    CMD_HOSTS
        DEFB    "%host",0
        DEFW    CMD_HOST
        DEFB    "%devices",0
        DEFW    CMD_DEVICES
        DEFB    "%mount",0
        DEFW    CMD_MOUNT
        DEFB    "%umount",0
        DEFW    CMD_UMOUNT
        DEFB    "%cat",0
        DEFW    CMD_CAT
        DEFB    "%boot",0
        DEFW    CMD_BOOT
        DEFB    "%config",0
        DEFW    CMD_CONFIG
        DEFB    "%card",0
        DEFW    CMD_CARD
        DEFB    "%lprint",0
        DEFW    CMD_LPRINT
        DEFB    "%open",0
        DEFW    CMD_OPEN
        DEFB    "%close",0
        DEFW    CMD_CLOSE
        DEFB    "%aload",0
        DEFW    CMD_ALOAD
        DEFB    "%asave",0
        DEFW    CMD_ASAVE
        DEFB    "%snapdir",0
        DEFW    CMD_SNAPDIR
        DEFB    "%time",0
        DEFW    CMD_TIME
        DEFB    "%wifi",0
        DEFW    CMD_WIFI
        DEFB    "%scan",0
        DEFW    CMD_SCAN
        DEFB    "%",0CFh,0              ; CAT, as 128 BASIC tokenizes it
        DEFW    CMD_CAT
        DEFB    "%",0E0h,0              ; LPRINT
        DEFW    CMD_LPRINT
        DEFB    "%",0D3h,0              ; OPEN #
        DEFW    CMD_OPEN
        DEFB    "%",0D4h,0              ; CLOSE #
        DEFW    CMD_CLOSE
        DEFB    0

;---------------------------------------------------------------------
; Parsing, in both passes.
;   ISEND  Z if A ends the statement
;   NUM1   a numeric expression          STR1  a string expression
;   COMMA  A must be ',': step past it
;   STEND  the statement must end here; in the syntax pass, DONE
;---------------------------------------------------------------------
ISEND:  CP      0Dh
        RET     Z
        CP      ':'
        RET

NUM1:   RST     10h
        DEFW    EXPT_1NUM
        RET

STR1:   RST     10h
        DEFW    EXPT_EXP
        RET

COMMA:  CP      ','
        JR      NZ,ERRC
        RST     10h
        DEFW    NEXT_CHAR
        RET

STEND:  RST     10h
        DEFW    GET_CHAR
        CALL    ISEND
        JR      NZ,ERRC
        BIT     7,(IY+1)
        RET     NZ

; DONE: the statement went well: on to the next one in the ROM, which
; checks BREAK first at run time.
DONE:   LD      SP,(ERR_SP)
        LD      (IY+0),0FFh
        XOR     A
        LD      (V_INTERP),A
        LD      HL,STMT_NEXT
        BIT     7,(IY+1)
        JR      Z,DN1
        LD      HL,STMT_RET
DN1:    PUSH    HL
        JP      EXIT_EI

ERRC:   LD      A,ERR_C

; REPORT: the ROM's report A, its ? at CH_ADD, through the ROM's own
; RST 8 that reports it; codes 3 and 0Fh have none, so as ERROR-2 does.
REPORT: LD      C,A
        ADD     A,A
        LD      E,A
        LD      D,0
        LD      HL,ERRTAB
        ADD     HL,DE
        LD      E,(HL)
        INC     HL
        LD      D,(HL)
        XOR     A
        LD      (V_INTERP),A
        LD      A,D
        OR      E
        JR      Z,RP1
        PUSH    DE                      ; the byte after that RST 8
        LD      HL,000Bh
        PUSH    HL
        LD      HL,(CH_ADD)
        JP      EXIT
RP1:    LD      HL,(CH_ADD)
        LD      (X_PTR),HL
        LD      (IY+0),C
        LD      SP,(ERR_SP)
        LD      HL,SET_STK
        PUSH    HL
        JP      EXIT

ERRTAB: DEFW    1DD9h,0671h,2A21h,0,0C87h,31AEh,1F39h,15E5h
        DEFW    1CEFh,34E8h,046Dh,1C8Bh,0553h,1E09h,0643h,0
        DEFW    21D5h,1D85h,15C5h,2245h,1B7Ch,1EDBh,1BEDh,160Fh
        DEFW    2813h,288Ch,0807h

; FNERR: report the message after the CALL, at run time, as the ROM
; reports its own (MAIN-4 from 1313h, then on at 1349h).
FNERR:  POP     HL
        PUSH    HL
        LD      (IY+0),ERR_FN
        XOR     A
        LD      (V_INTERP),A
        RES     5,(IY+1)                ; FLAGS: no key
        LD      H,A
        LD      L,A
        LD      (IY+37h),A              ; FLAGX
        LD      (IY+26h),A              ; X_PTR
        LD      (DEFADD),HL
        INC     L
        LD      (STRMS0),HL             ; stream 0 back on the keyboard
        RST     10h
        DEFW    SET_MIN
        RST     10h
        DEFW    CLS_LOWER
        SET     5,(IY+2)                ; TV_FLAG: the lower screen is in use
        POP     HL
        CALL    OUTSTR
        LD      SP,(ERR_SP)
        INC     SP                      ; past MAIN-4
        INC     SP
        LD      HL,ERRMSG_RET
        PUSH    HL
        JP      EXIT

;---------------------------------------------------------------------
; Run time.
;   GETSTR  the string argument to V_WORK, NUL-ended, at most 255 bytes;
;           HL = V_WORK
;   SLOT    A = the number argument less 1, B if not 1-8
;   SCREEN  print to the upper screen, as PRINT does
;   OUTCH   A        OUTSTR  the NUL-ended string at HL    OUTCR  a new line
;   OUTNSTR HL, at most B bytes   OUTMSG  the NUL-ended string after the CALL
;   OUTDEC  A in decimal
;---------------------------------------------------------------------
GETSTR: RST     10h                     ; DE = the string, BC = its length
        DEFW    STK_FETCH
        LD      A,B
        OR      A
        JR      Z,GS1
        LD      BC,255
GS1:    EX      DE,HL
        LD      DE,V_WORK
        LD      A,B
        OR      C
        JR      Z,GS2
        LDIR
GS2:    XOR     A
        LD      (DE),A
        LD      HL,V_WORK
        RET

SLOT:   RST     10h
        DEFW    FIND_INT1
        DEC     A
        CP      8
        RET     C
        LD      A,ERR_INT
        JP      REPORT

SCREEN: LD      A,2
        RST     10h
        DEFW    CHAN_OPEN
        RET

OUTCH:   RST     10h
        DEFW    PRINT_A
        RET

OUTCR:     LD      A,0Dh
        JR      OUTCH

OUTSTR:  LD      A,(HL)
        OR      A
        RET     Z
        PUSH    HL
        CALL    OUTCH
        POP     HL
        INC     HL
        JR      OUTSTR

OUTNSTR: LD      A,(HL)
        OR      A
        RET     Z
        PUSH    HL
        PUSH    BC
        CALL    OUTCH
        POP     BC
        POP     HL
        INC     HL
        DJNZ    OUTNSTR
        RET

OUTMSG:  EX      (SP),HL
        CALL    OUTSTR
        INC     HL
        EX      (SP),HL
        RET

OUTDEC:  LD      C,A
        LD      B,0
        RST     10h
        DEFW    OUT_NUM_1
        RET

; OUTIP: the 4 bytes at HL as a dotted address.
OUTIP:   LD      B,4
PI1:    PUSH    BC
        LD      A,(HL)
        PUSH    HL
        CALL    OUTDEC
        POP     HL
        INC     HL
        POP     BC
        DEC     B
        RET     Z
        PUSH    BC
        PUSH    HL
        LD      A,'.'
        CALL    OUTCH
        POP     HL
        POP     BC
        JR      PI1

; OUTHEX: A as two hex digits.
OUTHEX:  PUSH    AF
        RRCA
        RRCA
        RRCA
        RRCA
        CALL    PH1
        POP     AF
PH1:    AND     0Fh
        ADD     A,90h
        DAA
        ADC     A,40h
        DAA
        JR      OUTCH

;---------------------------------------------------------------------
; FujiNet calls: FNGO sends the request MBBEGIN started and returns
; only on an ACK; FNSTR sends HL's string with its NUL as the payload.
;---------------------------------------------------------------------
FNGO:   CALL    MBCALL
        JR      C,FNDEAD
        RET     Z
        CALL    FNERR
        DEFB    "FujiNet refused",0
FNDEAD: CALL    FNERR
        DEFB    "FujiNet not answering",0

FNSTR:  LD      A,(HL)
        CALL    MBTX
        INC     HL
        OR      A
        JR      NZ,FNSTR
        RET

; FNSLOTS: E = READ_HOST_SLOTS or READ_DEVICE_SLOTS into V_TABLE;
; BC = the length.
FNSLOTS:
        LD      A,MB_DEV_FUJI
        LD      L,0
        CALL    MBBEGIN
        CALL    FNGO
        LD      BC,(MB_RXLEN)
        PUSH    BC
        LD      HL,MB_REPLY
        LD      DE,V_TABLE
        LDIR
        POP     BC
        RET

; FNSEND: E = WRITE_HOST_SLOTS or WRITE_DEVICE_SLOTS, BC bytes of
; V_TABLE.
FNSEND: LD      A,MB_DEV_FUJI
        LD      L,0
        PUSH    BC
        CALL    MBBEGIN
        POP     BC
        LD      HL,V_TABLE
FD1:    LD      A,(HL)
        CALL    MBTX
        INC     HL
        DEC     BC
        LD      A,B
        OR      C
        JR      NZ,FD1
        JP      FNGO

F_MOUNT_HOST    EQU 0F9h
F_MOUNT_IMAGE   EQU 0F8h
F_OPEN_DIR      EQU 0F7h
F_READ_DIR      EQU 0F6h
F_CLOSE_DIR     EQU 0F5h
F_READ_HOSTS    EQU 0F4h
F_WRITE_HOSTS   EQU 0F3h
F_READ_DEVS     EQU 0F2h
F_WRITE_DEVS    EQU 0F1h
F_UNMOUNT_IMAGE EQU 0E9h
F_ADAPTER       EQU 0E8h
F_SET_PATH      EQU 0E2h
F_GET_SSID      EQU 0FEh
F_SCAN          EQU 0FDh
F_SCAN_RESULT   EQU 0FCh
F_SET_SSID      EQU 0FBh
F_WIFI_STATUS   EQU 0FAh
DEV_CLOCK       EQU 45h
CLK_ISO_LOCAL   EQU 'I'
SSIDLEN EQU     33                      ; SSIDConfig: 33 of name, 64 of password
PASSLEN EQU     64

HOSTLEN EQU     32                      ; a host slot
DEVLEN  EQU     38                      ; a device slot: host, mode, 36 of name

; FNHOST: MOUNT_HOST A.
FNHOST: PUSH    AF
        LD      A,MB_DEV_FUJI
        LD      E,F_MOUNT_HOST
        LD      L,1
        CALL    MBBEGIN
        POP     AF
        CALL    MBPARB
        JP      FNGO

;=====================================================================
; The statements.
;=====================================================================

; %info: the adapter's settings.
CMD_INFO:
        CALL    STEND
        CALL    SCREEN
        LD      A,MB_DEV_FUJI
        LD      E,F_ADAPTER
        LD      L,0
        CALL    MBBEGIN
        CALL    FNGO
        CALL    OUTMSG
        DEFB    "SSID     ",0
        LD      HL,MB_REPLY+AC_SSID
        LD      B,32
        CALL    OUTNSTR
        CALL    OUTMSG
        DEFB    13,"Hostname ",0
        LD      HL,MB_REPLY+AC_HOSTNAME
        LD      B,23
        CALL    OUTNSTR
        CALL    OUTMSG
        DEFB    13,"IP       ",0
        LD      HL,MB_REPLY+AC_IP
        CALL    OUTIP
        CALL    OUTMSG
        DEFB    13,"Gateway  ",0
        LD      HL,MB_REPLY+AC_GATEWAY
        CALL    OUTIP
        CALL    OUTMSG
        DEFB    13,"Netmask  ",0
        LD      HL,MB_REPLY+AC_NETMASK
        CALL    OUTIP
        CALL    OUTMSG
        DEFB    13,"DNS      ",0
        LD      HL,MB_REPLY+AC_DNS
        CALL    OUTIP
        CALL    OUTMSG
        DEFB    13,"MAC      ",0
        LD      HL,MB_REPLY+AC_MAC
        LD      B,6
IN1:    PUSH    BC
        LD      A,(HL)
        PUSH    HL
        CALL    OUTHEX
        POP     HL
        INC     HL
        POP     BC
        DEC     B
        JR      Z,IN2
        PUSH    BC
        PUSH    HL
        LD      A,':'
        CALL    OUTCH
        POP     HL
        POP     BC
        JR      IN1
IN2:    CALL    OUTMSG
        DEFB    13,"Version  ",0
        LD      HL,MB_REPLY+AC_VERSION
        LD      B,15
        CALL    OUTNSTR
        CALL    OUTCR
        JP      DONE

; %hosts: the host slots.
CMD_HOSTS:
        CALL    STEND
        CALL    SCREEN
        LD      E,F_READ_HOSTS
        CALL    FNSLOTS
        LD      HL,V_TABLE
        LD      B,1
HS1:    PUSH    BC
        PUSH    HL
        LD      A,B
        CALL    OUTDEC
        LD      A,' '
        CALL    OUTCH
        POP     HL
        PUSH    HL
        LD      A,(HL)
        OR      A
        JR      NZ,HS2
        LD      A,'-'
        CALL    OUTCH
        JR      HS3
HS2:    LD      B,30
        CALL    OUTNSTR
HS3:    CALL    OUTCR
        POP     HL
        LD      DE,HOSTLEN
        ADD     HL,DE
        POP     BC
        INC     B
        LD      A,B
        CP      9
        JR      NZ,HS1
        JP      DONE

; %host n,"name": set host slot n.
CMD_HOST:
        CALL    NUM1
        CALL    COMMA
        CALL    STR1
        CALL    STEND
        CALL    GETSTR
        CALL    SLOT
        LD      (V_ARG0),A
        LD      E,F_READ_HOSTS
        CALL    FNSLOTS
        LD      (V_LEN),BC
        LD      A,(V_ARG0)              ; HL = the slot
        RRCA
        RRCA
        RRCA
        LD      L,A
        LD      H,V_TABLE / 256
        LD      D,H
        LD      E,L
        PUSH    HL
        INC     DE
        LD      (HL),0
        LD      BC,HOSTLEN-1
        LDIR
        POP     DE
        LD      HL,V_WORK
        LD      B,HOSTLEN-1
HT1:    LD      A,(HL)
        OR      A
        JR      Z,HT2
        LD      (DE),A
        INC     HL
        INC     DE
        DJNZ    HT1
HT2:    LD      E,F_WRITE_HOSTS
        LD      BC,(V_LEN)
        CALL    FNSEND
        JP      DONE

; %devices: the device slots.
CMD_DEVICES:
        CALL    STEND
        CALL    SCREEN
        LD      E,F_READ_DEVS
        CALL    FNSLOTS
        LD      HL,V_TABLE
        LD      B,1
DV1:    PUSH    BC
        PUSH    HL
        LD      A,B
        CALL    OUTDEC
        LD      A,' '
        CALL    OUTCH
        POP     HL
        PUSH    HL
        LD      A,(HL)                  ; host slot
        INC     A
        JR      Z,DV2
        INC     HL
        INC     HL
        LD      A,(HL)
        OR      A
        JR      NZ,DV3
DV2:    LD      A,'-'
        CALL    OUTCH
        JR      DV5
DV3:    POP     HL
        PUSH    HL
        LD      A,(HL)
        INC     A
        CALL    OUTDEC
        LD      A,':'
        CALL    OUTCH
        POP     HL
        PUSH    HL
        INC     HL
        LD      A,(HL)                  ; mode: 2 is write
        LD      C,'R'
        AND     2
        JR      Z,DV4
        LD      C,'W'
DV4:    LD      A,C
        CALL    OUTCH
        LD      A,' '
        CALL    OUTCH
        POP     HL
        PUSH    HL
        INC     HL
        INC     HL
        LD      B,26
        CALL    OUTNSTR
DV5:    CALL    OUTCR
        POP     HL
        LD      DE,DEVLEN
        ADD     HL,DE
        POP     BC
        INC     B
        LD      A,B
        CP      9
        JR      NZ,DV1
        JP      DONE

; %mount d,h,"path": device slot d to the file at path on host slot h.
CMD_MOUNT:
        CALL    NUM1
        CALL    COMMA
        CALL    NUM1
        CALL    COMMA
        CALL    STR1
        CALL    STEND
        CALL    GETSTR
        CALL    SLOT
        LD      (V_ARG1),A
        CALL    SLOT
        LD      (V_ARG0),A
        LD      A,(V_ARG1)
        CALL    FNHOST
        LD      A,MB_DEV_FUJI
        LD      E,F_SET_PATH
        LD      L,3
        CALL    MBBEGIN
        LD      A,(V_ARG0)
        CALL    MBPARB
        LD      A,(V_ARG1)
        CALL    MBPARB
        LD      A,1                     ; read
        CALL    MBPARB
        LD      HL,V_WORK
        CALL    FNSTR
        CALL    FNGO
        JP      DONE

; %umount d: empty device slot d.
CMD_UMOUNT:
        CALL    NUM1
        CALL    STEND
        CALL    SLOT
        LD      (V_ARG0),A
        LD      A,MB_DEV_FUJI
        LD      E,F_UNMOUNT_IMAGE
        LD      L,1
        CALL    MBBEGIN
        LD      A,(V_ARG0)
        CALL    MBPARB
        CALL    MBCALL                  ; refused if nothing was mounted: fine
        LD      E,F_READ_DEVS
        CALL    FNSLOTS
        LD      (V_LEN),BC
        LD      A,(V_ARG0)
        LD      HL,V_TABLE
        LD      DE,DEVLEN
        OR      A
UM1:    JR      Z,UM2
        ADD     HL,DE
        DEC     A
        JR      UM1
UM2:    LD      (HL),0FFh               ; no host
        INC     HL
        LD      D,H
        LD      E,L
        INC     DE
        LD      (HL),0
        LD      BC,DEVLEN-2
        LDIR
        LD      E,F_WRITE_DEVS
        LD      BC,(V_LEN)
        CALL    FNSEND
        JP      DONE

; %cat [h[,"path"]]: the directory at path (else /) on host slot h
; (else 1).
CMD_CAT:
        LD      HL,V_NARGS
        LD      (HL),0
        CALL    ISEND
        JR      Z,CA1
        CALL    NUM1
        LD      HL,V_NARGS
        INC     (HL)
        CP      ','
        JR      NZ,CA1
        CALL    COMMA
        CALL    STR1
        LD      HL,V_NARGS
        INC     (HL)
CA1:    CALL    STEND
        LD      HL,'/'
        LD      (V_WORK),HL
        LD      A,(V_NARGS)
        CP      2
        CALL    NC,GETSTR
        XOR     A
        LD      (V_ARG0),A
        LD      A,(V_NARGS)
        OR      A
        JR      Z,CA2
        CALL    SLOT
        LD      (V_ARG0),A
CA2:    CALL    SCREEN
        LD      A,(V_ARG0)
        CALL    FNHOST
        LD      A,MB_DEV_FUJI
        LD      E,F_OPEN_DIR
        LD      L,1
        CALL    MBBEGIN
        LD      A,(V_ARG0)
        CALL    MBPARB
        LD      HL,V_WORK
        CALL    FNSTR
        XOR     A                       ; no filter
        CALL    MBTX
        CALL    FNGO
CA3:    LD      A,MB_DEV_FUJI
        LD      E,F_READ_DIR
        LD      L,2
        CALL    MBBEGIN
        LD      A,31
        CALL    MBPARB
        XOR     A
        CALL    MBPARB
        CALL    FNGO
        LD      HL,MB_REPLY
        LD      A,(HL)
        CP      7Fh                     ; the end
        JR      Z,CA4
        LD      B,31
        CALL    OUTNSTR
        CALL    OUTCR
        JR      CA3
CA4:    LD      A,MB_DEV_FUJI
        LD      E,F_CLOSE_DIR
        LD      L,0
        CALL    MBBEGIN
        CALL    FNGO
        JP      DONE

; %boot [d]: boot device slot d (else 1) now.
CMD_BOOT:
        CALL    OPTSLOT
        CALL    MOUNTIMG
        LD      A,(MB_BOOTSTATE)
        CP      MB_BOOT_READY
        JR      NZ,BT1
        LD      A,(MB_KIND)
        OR      A
        JR      Z,BT1
        LD      A,ZX_CMD_RESET
        LD      C,ZX_RESET_STAGED
        CALL    MBCARD
        CALL    FNERR
        DEFB    "The card cannot boot it",0
BT1:    CALL    FNERR
        DEFB    "No boot image",0

; OPTSLOT: an optional slot number, then the statement's end; V_ARG0 =
; the slot less 1, 0 if none.
OPTSLOT:
        LD      HL,V_NARGS
        LD      (HL),0
        CALL    ISEND
        JR      Z,OS1
        CALL    NUM1
        LD      HL,V_NARGS
        INC     (HL)
OS1:    CALL    STEND
        XOR     A
        LD      (V_ARG0),A
        LD      A,(V_NARGS)
        OR      A
        RET     Z
        CALL    SLOT
        LD      (V_ARG0),A
        RET

; MOUNTIMG: MOUNT_IMAGE slot V_ARG0, read: the FujiNet sends the card it.
MOUNTIMG:
        LD      A,MB_DEV_FUJI
        LD      E,F_MOUNT_IMAGE
        LD      L,2
        CALL    MBBEGIN
        LD      A,(V_ARG0)
        CALL    MBPARB
        LD      A,1
        CALL    MBPARB
        JP      FNGO

; %config: reset into CONFIG.
CMD_CONFIG:
        CALL    STEND
        LD      A,ZX_CMD_RESET
        LD      C,ZX_RESET_CONFIG
        CALL    MBCARD
        CALL    FNERR
        DEFB    "The card cannot reset",0

; %card [n]: show the card's settings, or set them to n: 1 % statements,
; 2 ZX Printer, 4 Kempston, 8 SpectraNet.
CMD_CARD:
        LD      HL,V_NARGS
        LD      (HL),0
        CALL    ISEND
        JR      Z,CD1
        CALL    NUM1
        LD      HL,V_NARGS
        INC     (HL)
CD1:    CALL    STEND
        LD      A,(V_NARGS)
        OR      A
        JR      Z,CD2
        RST     10h
        DEFW    FIND_INT1
        LD      C,A                     ; set these
        CPL
        AND     0Fh
        LD      B,A                     ; clear the rest
        LD      A,ZX_CMD_SETTINGS
        CALL    MBCARD2
        JP      DONE
CD2:    CALL    SCREEN
        CALL    OUTMSG
        DEFB    "Card settings ",0
        LD      A,(MB_SETTINGS)
        CALL    OUTDEC
        CALL    OUTMSG
        DEFB    13,"Forced off    ",0
        LD      A,(MB_FORCED)
        CALL    OUTDEC
        CALL    OUTCR
        JP      DONE

; %lprint: LPRINT and LLIST (stream 3, channel P) print on the FujiNet
; printer as text. NEW puts channel P back.
CMD_LPRINT:
        CALL    STEND
        CALL    INSTALL
        XOR     A
        LD      (V_CHSKIP),A
        LD      HL,(STRMS3)
        LD      A,H
        OR      L
        JR      Z,LP1
        DEC     HL
        LD      DE,(CHANS)
        ADD     HL,DE                   ; stream 3's channel record
        PUSH    HL
        LD      DE,4
        ADD     HL,DE
        LD      A,(HL)                  ; its name
        POP     HL
        CP      'P'
        JR      NZ,LP1
        LD      (HL),CHVEC & 0FFh       ; its output routine
        INC     HL
        LD      (HL),CHVEC / 256
        JP      DONE
LP1:    LD      A,ERR_IO
        JP      REPORT

; %open #s,"url"[,mode[,trans]]: stream s (4-9) to N: unit s-3, opened
; on url with N: mode (else 12, read and write) and translation (else 3:
; CR LF on the network, ENTER here). PRINT #, INPUT # and INKEY$ # use it.
CMD_OPEN:
        CALL    HASHNUM
        CALL    COMMA
        CALL    STR1
        LD      HL,V_NARGS
        LD      (HL),0
        CP      ','
        JR      NZ,OP1
        CALL    COMMA
        CALL    NUM1
        LD      HL,V_NARGS
        INC     (HL)
        CP      ','
        JR      NZ,OP1
        CALL    COMMA
        CALL    NUM1
        LD      HL,V_NARGS
        INC     (HL)
OP1:    CALL    STEND
        LD      HL,0C03h                ; V_ARG0 translation 3, V_ARG1 mode 12
        LD      (V_ARG0),HL
        LD      A,(V_NARGS)
        CP      2
        JR      C,OP2
        RST     10h
        DEFW    FIND_INT1
        LD      (V_ARG0),A
OP2:    LD      A,(V_NARGS)
        OR      A
        JR      Z,OP3
        RST     10h
        DEFW    FIND_INT1
        LD      (V_ARG1),A
OP3:    CALL    GETSTR
        CALL    STREAM
        CALL    DETACH                  ; whatever it had
        LD      A,(V_STREAM)
        SUB     3
        ADD     A,MB_DEV_FUJI
        LD      E,'O'
        LD      L,2
        CALL    MBBEGIN
        LD      A,(V_ARG1)
        CALL    MBPARB
        LD      A,(V_ARG0)
        CALL    MBPARB
        LD      HL,V_WORK
        CALL    FNSTR
        CALL    FNGO
        CALL    INSTALL
        LD      A,(V_STREAM)            ; nothing read or printed yet
        SUB     4
        LD      C,A
        LD      B,0
        LD      HL,V_IPOS
        ADD     HL,BC
        LD      (HL),B
        LD      HL,V_ILEN
        ADD     HL,BC
        LD      (HL),B
        INC     A
        LD      HL,V_OUNIT
        CP      (HL)
        JR      NZ,OP4
        INC     HL                      ; V_OLEN
        LD      (HL),B
OP4:    LD      HL,(PROG)               ; a record before the channels' end
        DEC     HL
        LD      BC,6
        RST     10h
        DEFW    MAKE_ROOM
        INC     HL
        PUSH    HL
        LD      (HL),NOUTVEC & 0FFh
        INC     HL
        LD      (HL),NOUTVEC / 256
        INC     HL
        LD      (HL),NINVEC & 0FFh
        INC     HL
        LD      (HL),NINVEC / 256
        INC     HL
        LD      (HL),'N'
        INC     HL
        LD      A,(V_STREAM)
        SUB     3
        LD      (HL),A
        POP     HL
        LD      DE,(CHANS)
        OR      A
        SBC     HL,DE
        INC     HL
        PUSH    HL                      ; its offset, as STRMS keeps it
        LD      A,(V_STREAM)
        CALL    STRENT
        POP     DE
        LD      (HL),E
        INC     HL
        LD      (HL),D
        JP      DONE

; %close #s: stream s's network channel closed and taken away.
CMD_CLOSE:
        CALL    HASHNUM
        CALL    STEND
        CALL    STREAM
        CALL    DETACH
        JP      DONE

; HASHNUM: a number after a '#', which OPEN # and CLOSE # tokens hold.
HASHNUM:
        RST     10h
        DEFW    GET_CHAR
        CP      '#'
        JP      NZ,NUM1
        RST     10h
        DEFW    NEXT_CHAR
        JP      NUM1

; STREAM: the stream argument, 4-9 (O otherwise), in V_STREAM. N8 is the
; file statements'.
STREAM: RST     10h
        DEFW    FIND_INT1
        CP      4
        JR      C,SM1
        CP      10
        JR      NC,SM1
        LD      (V_STREAM),A
        RET
SM1:    LD      A,ERR_STREAM
        JP      REPORT

; STRENT: HL = stream A's STRMS entry.
STRENT: ADD     A,A
        LD      L,A
        LD      H,0
        LD      DE,STRMS0
        ADD     HL,DE
        RET

; DETACH: stream V_STREAM's channel off. A network channel is closed and
; its record reclaimed, every offset past it moved down.
DETACH: LD      A,(V_STREAM)
        CALL    STRENT
        LD      E,(HL)
        INC     HL
        LD      D,(HL)
        LD      A,D
        OR      E
        RET     Z
        LD      (HL),0
        DEC     HL
        LD      (HL),0
        LD      (V_LEN),DE
        LD      HL,(CHANS)
        ADD     HL,DE
        DEC     HL                      ; the record
        PUSH    HL
        LD      DE,4
        ADD     HL,DE
        LD      A,(HL)
        INC     HL
        LD      C,(HL)
        POP     HL
        CP      'N'
        RET     NZ                      ; not ours: only detached
        PUSH    HL
        LD      A,C
        LD      (V_NUNIT),A
        LD      HL,V_OUNIT
        CP      (HL)
        CALL    Z,OFLUSH
        LD      A,(V_NUNIT)
        ADD     A,MB_DEV_FUJI
        LD      E,'C'
        LD      L,0
        CALL    MBBEGIN
        CALL    MBCALL                  ; closed, whatever it says
        POP     HL
        LD      BC,6
        RST     10h
        DEFW    RECLAIM_2
        LD      HL,STRMS0-6             ; streams -3 to 15
        LD      B,19
DT1:    LD      E,(HL)
        INC     HL
        LD      D,(HL)
        PUSH    HL
        LD      HL,(V_LEN)
        OR      A
        SBC     HL,DE                   ; carry: past the record
        JR      NC,DT2
        EX      DE,HL
        LD      DE,6
        OR      A
        SBC     HL,DE
        EX      DE,HL
        POP     HL
        LD      (HL),D
        DEC     HL
        LD      (HL),E
        INC     HL
        PUSH    HL
DT2:    POP     HL
        INC     HL
        DJNZ    DT1
        RET

; NOPEN: unit A opened on V_WORK's URL in mode C, no translation.
NOPEN:  PUSH    BC
        LD      E,'O'
        LD      L,2
        CALL    MBBEGIN
        POP     BC
        LD      A,C
        CALL    MBPARB
        XOR     A
        CALL    MBPARB
        LD      HL,V_WORK
        CALL    FNSTR
        JP      FNGO

; NCLOSE: unit A closed; refused if what it wrote didn't go.
NCLOSE: LD      E,'C'
        LD      L,0
        CALL    MBBEGIN
        JP      FNGO

; ADDR: a file statement's address argument, fetched at run time, into
; V_ADDR; 4000h or above, so it misses the window.
ADDR:   RST     10h
        DEFW    FIND_INT2
        LD      (V_ADDR),BC
        LD      A,B
        CP      40h
        RET     NC
        LD      A,ERR_INT
        JP      REPORT

; CODEARG: CODE or ',' after the URL.
CODEARG:
        CP      TK_CODE
        JR      Z,CA9
        CP      ','
        JP      NZ,ERRC
CA9:    RST     10h
        DEFW    NEXT_CHAR
        RET

; %aload "url" CODE a: the file at url into memory from a.
CMD_ALOAD:
        CALL    STR1
        CALL    CODEARG
        CALL    NUM1
        CALL    STEND
        CALL    ADDR
        CALL    GETSTR
        LD      A,NFILE
        LD      C,4                     ; read
        CALL    NOPEN
AL1:    LD      A,NFILE                 ; what is there to read?
        LD      E,'S'
        LD      L,0
        CALL    MBBEGIN
        CALL    FNGO
        LD      HL,(MB_REPLY)
        LD      A,H
        OR      L
        JR      NZ,AL2
        LD      A,(MB_REPLY+3)          ; the end
        CP      NDEV_EOF
        JR      Z,AL4
        LD      A,(MB_REPLY+2)
        OR      A
        JR      Z,AL4
        CALL    KBREAK                  ; connected, nothing yet: wait, as LOAD does
        JR      NZ,AL1
        LD      A,NFILE
        CALL    NCLOSE
        LD      A,ERR_BREAK
        JP      REPORT
AL2:    LD      DE,512+1                ; at most 512 at a time
        OR      A
        SBC     HL,DE
        ADD     HL,DE
        JR      C,AL3
        LD      HL,512
AL3:    PUSH    HL
        LD      A,NFILE
        LD      E,'R'
        LD      L,1
        CALL    MBBEGIN
        POP     HL
        CALL    MBPARW
        CALL    FNGO
        LD      BC,(MB_RXLEN)
        LD      HL,(V_ADDR)             ; room for it below 10000h?
        ADD     HL,BC
        JR      C,AL5
        LD      DE,(V_ADDR)
        LD      (V_ADDR),HL
        LD      HL,MB_REPLY
        LD      A,B
        OR      C
        JR      Z,AL1
        LDIR
        JR      AL1
AL4:    LD      A,NFILE
        CALL    NCLOSE
        JP      DONE
AL5:    LD      A,NFILE
        CALL    NCLOSE
        LD      A,ERR_ROOM
        JP      REPORT

; %asave "url" CODE a,n: n bytes from a to the file at url.
CMD_ASAVE:
        CALL    STR1
        CALL    CODEARG
        CALL    NUM1
        CALL    COMMA
        CALL    NUM1
        CALL    STEND
        RST     10h
        DEFW    FIND_INT2
        LD      (V_LEN),BC
        CALL    ADDR
        CALL    GETSTR
        LD      A,NFILE
        LD      C,8                     ; write
        CALL    NOPEN
AS1:    LD      HL,(V_LEN)
        LD      A,H
        OR      L
        JR      Z,AS4
        LD      BC,256
        OR      A
        SBC     HL,BC
        ADD     HL,BC
        JR      NC,AS2
        LD      B,H
        LD      C,L
AS2:    OR      A
        SBC     HL,BC
        LD      (V_LEN),HL
        PUSH    BC
        LD      A,NFILE
        LD      E,'W'
        LD      L,1
        CALL    MBBEGIN
        POP     HL
        PUSH    HL
        CALL    MBPARW
        POP     BC
        LD      HL,(V_ADDR)
AS3:    LD      A,(HL)
        CALL    MBTX
        INC     HL
        DEC     BC
        LD      A,B
        OR      C
        JR      NZ,AS3
        LD      (V_ADDR),HL
        CALL    FNGO
        JR      AS1
AS4:    LD      A,NFILE
        CALL    NCLOSE
        JP      DONE

; %snapdir "url": where the NMI menu saves snapshots (N:SD:///zx/ at
; power on), SNAPnnn.SNA added.
CMD_SNAPDIR:
        CALL    STR1
        CALL    STEND
        CALL    GETSTR
        LD      DE,V_SNAPDIR
        LD      B,63
        CALL    COPYZ
        XOR     A
        LD      (DE),A
        JP      DONE

; %time: the FujiNet's local date and time.
CMD_TIME:
        CALL    STEND
        CALL    SCREEN
        LD      A,DEV_CLOCK
        LD      E,CLK_ISO_LOCAL
        LD      L,0
        CALL    MBBEGIN
        CALL    FNGO
        LD      HL,MB_REPLY
        LD      A,(MB_RXLEN)
        OR      A
        JR      Z,TM1
        LD      B,A
        CALL    OUTNSTR
TM1:    CALL    OUTCR
        JP      DONE

; %wifi ["ssid","password"]: the network the FujiNet uses, or join one.
CMD_WIFI:
        LD      HL,V_NARGS
        LD      (HL),0
        CALL    ISEND
        JR      Z,WF1
        CALL    STR1
        CALL    COMMA
        CALL    STR1
        LD      HL,V_NARGS
        INC     (HL)
WF1:    CALL    STEND
        LD      A,(V_NARGS)
        OR      A
        JR      Z,WF3
        LD      HL,V_TABLE              ; SSIDConfig, padded with NULs
        LD      DE,V_TABLE+1
        LD      BC,SSIDLEN+PASSLEN-1
        LD      (HL),0
        LDIR
        CALL    GETSTR                  ; the password
        LD      DE,V_TABLE+SSIDLEN
        LD      B,PASSLEN-1
        CALL    COPYZ
        CALL    GETSTR                  ; the name
        LD      DE,V_TABLE
        LD      B,SSIDLEN-1
        CALL    COPYZ
        LD      E,F_SET_SSID
        LD      BC,SSIDLEN+PASSLEN
        CALL    FNSEND
        JP      DONE
WF3:    CALL    SCREEN
        LD      A,MB_DEV_FUJI
        LD      E,F_GET_SSID
        LD      L,0
        CALL    MBBEGIN
        CALL    FNGO
        CALL    OUTMSG
        DEFB    "SSID   ",0
        LD      HL,MB_REPLY
        LD      B,SSIDLEN-1
        CALL    OUTNSTR
        LD      A,MB_DEV_FUJI
        LD      E,F_WIFI_STATUS
        LD      L,0
        CALL    MBBEGIN
        CALL    FNGO
        CALL    OUTMSG
        DEFB    13,"Status ",0
        LD      A,(MB_REPLY)
        CP      3                       ; WL_CONNECTED
        JR      NZ,WF4
        CALL    OUTMSG
        DEFB    "connected",13,0
        JP      DONE
WF4:    CALL    OUTMSG
        DEFB    "not connected",13,0
        JP      DONE

; COPYZ: at most B bytes of HL's NUL-ended string to DE.
COPYZ:  LD      A,(HL)
        OR      A
        RET     Z
        LD      (DE),A
        INC     HL
        INC     DE
        DJNZ    COPYZ
        RET

; %scan: the networks the FujiNet can see, with their signal.
CMD_SCAN:
        CALL    STEND
        CALL    SCREEN
        LD      A,MB_DEV_FUJI
        LD      E,F_SCAN
        LD      L,0
        CALL    MBBEGIN
        CALL    FNGO
        LD      A,(MB_REPLY)
        LD      (V_ARG1),A
        XOR     A
        LD      (V_ARG0),A
SC9:    LD      A,(V_ARG0)
        LD      HL,V_ARG1
        CP      (HL)
        JP      Z,DONE
        LD      A,MB_DEV_FUJI
        LD      E,F_SCAN_RESULT
        LD      L,1
        CALL    MBBEGIN
        LD      A,(V_ARG0)
        CALL    MBPARB
        CALL    FNGO
        LD      HL,MB_REPLY
        LD      B,26
        CALL    OUTNSTR
        LD      A,' '
        CALL    OUTCH
        LD      A,(MB_REPLY+SSIDLEN)    ; signal, dBm
        OR      A
        JP      P,SC8
        PUSH    AF
        LD      A,'-'
        CALL    OUTCH
        POP     AF
        NEG
SC8:    CALL    OUTDEC
        CALL    OUTCR
        LD      HL,V_ARG0
        INC     (HL)
        JR      SC9

        DEFS    1000h-$,0FFh
