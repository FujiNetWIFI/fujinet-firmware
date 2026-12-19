;=====================================================================
; BASCORE.INC -- page 0's part of the % statements, which extend 48
; BASIC the way Interface 1 and SpectraNet do: the way in, and what
; every statement page shares. RST8H brings each "Nonsense in BASIC" to
; BASCMD; a statement that starts with a name in CMDTAB runs from the
; ROM page its entry names, shown in slot 2.
;=====================================================================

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
CLASS_01  EQU   1C1Fh
LET       EQU   2AFFh
STK_STORE EQU   2AB6h
STACK_BC  EQU   2D2Bh
BC_SPACES EQU   0030h

; system variables
DEFADD  EQU     5C0Bh
STRMS0  EQU     5C16h                   ; stream 0's channel
STRMS3  EQU     5C1Ch                   ; stream 3's
CHANS   EQU     5C4Fh
PROG    EQU     5C53h
ERR_SP  EQU     5C3Dh
X_PTR   EQU     5C5Fh
PPC     EQU     5C45h
DEST    EQU     5C4Dh
FLAGX   EQU     5C71h
STRLEN  EQU     5C72h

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
; A match jumps to its statement, its page in slot 2, with CH_ADD and A
; on the character after the name. 128 BASIC turns typed keywords into
; tokens, so a name may end in one, with nothing needed after it.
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
        INC     HL
        JR      MA1
MA6:    POP     BC
        LD      (CH_ADD),DE
        INC     HL
        LD      A,(HL)                  ; its page
        LD      BC,ZX_PORT_PAGE_B
        OUT     (C),A
        INC     HL
        LD      A,(HL)
        INC     HL
        LD      H,(HL)
        LD      L,A
        LD      A,(DE)
        JP      (HL)

; CMDTAB: each entry a name, 0, its statement's ROM page and address.
CMDTAB: DEFB    "%info",0,ROMPG2
        DEFW    CMD_INFO
        DEFB    "%hosts",0,ROMPG2
        DEFW    CMD_HOSTS
        DEFB    "%host",0,ROMPG2
        DEFW    CMD_HOST
        DEFB    "%devices",0,ROMPG2
        DEFW    CMD_DEVICES
        DEFB    "%mount",0,ROMPG2
        DEFW    CMD_MOUNT
        DEFB    "%umount",0,ROMPG2
        DEFW    CMD_UMOUNT
        DEFB    "%cat",0,ROMPG2
        DEFW    CMD_CAT
        DEFB    "%boot",0,ROMPG2
        DEFW    CMD_BOOT
        DEFB    "%config",0,ROMPG2
        DEFW    CMD_CONFIG
        DEFB    "%card",0,ROMPG2
        DEFW    CMD_CARD
        DEFB    "%lprint",0,ROMPG2
        DEFW    CMD_LPRINT
        DEFB    "%open",0,ROMPG2
        DEFW    CMD_OPEN
        DEFB    "%close",0,ROMPG2
        DEFW    CMD_CLOSE
        DEFB    "%aload",0,ROMPG2
        DEFW    CMD_ALOAD
        DEFB    "%asave",0,ROMPG2
        DEFW    CMD_ASAVE
        DEFB    "%snapdir",0,ROMPG2
        DEFW    CMD_SNAPDIR
        DEFB    "%time",0,ROMPG2
        DEFW    CMD_TIME
        DEFB    "%wifi",0,ROMPG2
        DEFW    CMD_WIFI
        DEFB    "%scan",0,ROMPG2
        DEFW    CMD_SCAN
        DEFB    "%status",0,ROMPG2
        DEFW    CMD_STATUS
        DEFB    "%read",0,ROMPG2
        DEFW    CMD_READ
        DEFB    "%json",0,ROMPG2
        DEFW    CMD_JSON
        DEFB    "%html",0,ROMPG2
        DEFW    CMD_HTML
        DEFB    "%xml",0,ROMPG2
        DEFW    CMD_XML
        DEFB    "%query",0,ROMPG2
        DEFW    CMD_QUERY
        DEFB    "%accept",0,ROMPG2
        DEFW    CMD_ACCEPT
        DEFB    "%login",0,ROMPG2
        DEFW    CMD_LOGIN
        DEFB    "%http",0,ROMPG2
        DEFW    CMD_HTTP
        DEFB    "%",0CFh,0,ROMPG2       ; CAT, as 128 BASIC tokenizes it
        DEFW    CMD_CAT
        DEFB    "%",0E0h,0,ROMPG2       ; LPRINT
        DEFW    CMD_LPRINT
        DEFB    "%",0D3h,0,ROMPG2       ; OPEN #
        DEFW    CMD_OPEN
        DEFB    "%",0D4h,0,ROMPG2       ; CLOSE #
        DEFW    CMD_CLOSE
        DEFB    "%",0E3h,0,ROMPG2       ; READ
        DEFW    CMD_READ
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
; reports its own (MAIN-4 from 1313h, then on at 1349h). FNERRN: the
; message at HL, then the number A.
FNERR:  POP     HL
        XOR     A
FNERRN: LD      (V_ERRNO),A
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
        LD      A,(V_ERRNO)
        OR      A
        CALL    NZ,OUTDEC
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
; only on an ACK; a request an N: unit refuses reports the unit's own
; error. FNSTR sends HL's string with its NUL as the payload, FNTEXT
; without it.
;---------------------------------------------------------------------
FNGO:   CALL    MBCALL
        JR      C,FNDEAD
        RET     Z
        LD      A,(MB_LASTDEV)
        SUB     MB_DEV_FUJI+1
        CP      8
        JR      NC,FNREF                ; not an N: unit
        ADD     A,MB_DEV_FUJI+1
        LD      E,'S'
        LD      L,0
        CALL    MBBEGIN
        CALL    MBCALL
        JR      C,FNDEAD
        JR      NZ,FNREF
        LD      A,(MB_REPLY+3)
        CP      128                     ; codes from 128 up are errors
        JR      C,FNREF
        LD      HL,NETERR
        JP      FNERRN
FNREF:  CALL    FNERR
        DEFB    "FujiNet refused",0
FNDEAD: CALL    FNERR
        DEFB    "FujiNet not answering",0
NETERR: DEFB    "Network error ",0

FNTEXT: LD      A,(HL)
        OR      A
        RET     Z
        CALL    MBTX
        INC     HL
        JR      FNTEXT

FNSTR:  LD      A,(HL)
        CALL    MBTX
        INC     HL
        OR      A
        JR      NZ,FNSTR
        RET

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

; COPYZ: at most B bytes of HL's NUL-ended string to DE.
COPYZ:  LD      A,(HL)
        OR      A
        RET     Z
        LD      (DE),A
        INC     HL
        INC     DE
        DJNZ    COPYZ
        RET

;---------------------------------------------------------------------
; Variables a statement sets, as INPUT does. NUMVAR or STRVAR takes the
; name at CH_ADD (CLASS_01 keeps where it is in DEST), C Nonsense if it
; is the wrong kind; at run time SETNUM gives a number one BC, SETSTR a
; string one BC bytes at DE in the Spectrum's RAM, through the ROM's
; LET. KEEPVAR and BACKVAR keep the name across an argument after it,
; whose SCANNING changes FLAGS.
;---------------------------------------------------------------------
NUMVAR: CALL    VARNAME
        RET     NZ
        JP      ERRC

STRVAR: CALL    VARNAME
        RET     Z
        JP      ERRC

VARNAME:
        RST     10h
        DEFW    CLASS_01
        BIT     6,(IY+1)                ; FLAGS: a number
        RET

SETNUM: RST     10h
        DEFW    STACK_BC
        RST     10h
        DEFW    LET
        RET

SETSTR: XOR     A
        RST     10h
        DEFW    STK_STORE
        RST     10h
        DEFW    LET
        RET

KEEPVAR:
        LD      HL,(DEST)
        LD      (V_DEST),HL
        LD      HL,(STRLEN)
        LD      (V_DEST+2),HL
        LD      A,(FLAGX)
        LD      (V_DEST+4),A
        LD      A,(IY+1)
        LD      (V_DEST+5),A
        RET

BACKVAR:
        LD      HL,(V_DEST)
        LD      (DEST),HL
        LD      HL,(V_DEST+2)
        LD      (STRLEN),HL
        LD      A,(V_DEST+4)
        LD      (FLAGX),A
        RES     6,(IY+1)
        LD      A,(V_DEST+5)
        AND     40h
        OR      (IY+1)
        LD      (IY+1),A
        RET

;---------------------------------------------------------------------
; A stream's N: unit.
;   SUNIT   the stream argument (STREAM): its unit in V_NUNIT and A
;   NBEGIN  request E with L parameters to unit V_NUNIT
;   IBCLEAR the bytes V_IBUF holds for unit V_NUNIT dropped
;---------------------------------------------------------------------
SUNIT:  CALL    STREAM
        SUB     3
        LD      (V_NUNIT),A
        RET

NBEGIN: LD      A,(V_NUNIT)
        ADD     A,MB_DEV_FUJI
        JP      MBBEGIN

IBCLEAR:
        CALL    IBUNIT
        LD      HL,V_IPOS
        ADD     HL,BC
        LD      (HL),B
        LD      HL,V_ILEN
        ADD     HL,BC
        LD      (HL),B
        RET

; IBUNIT: BC = unit V_NUNIT less 1.
IBUNIT: LD      A,(V_NUNIT)
        DEC     A
        LD      C,A
        LD      B,0
        RET

; IBLEFT: A = how many bytes V_IBUF holds for unit V_NUNIT; HL = its
; V_IPOS entry, BC as IBUNIT.
IBLEFT: CALL    IBUNIT
        LD      HL,V_ILEN
        ADD     HL,BC
        LD      A,(HL)
        LD      HL,V_IPOS
        ADD     HL,BC
        SUB     (HL)
        RET

;---------------------------------------------------------------------
; WSREAD: at most V_WANT bytes from unit V_NUNIT into the workspace:
; those V_IBUF holds, then those the FujiNet has waiting, 512 at a
; time. It never waits. DE = where they start, BC = how many.
;---------------------------------------------------------------------
WSREAD: LD      HL,0
        LD      (V_GOT),HL
        LD      HL,(V_WANT)
        LD      A,H
        OR      L
        JR      Z,WR4
        CALL    IBLEFT
        JR      Z,WR2
        PUSH    HL
        LD      L,A
        LD      H,0
        CALL    MINWANT
        POP     HL
        LD      E,(HL)                  ; the first byte left
        LD      A,E
        ADD     A,C
        LD      (HL),A                  ; taken
        PUSH    BC
        CALL    IBUNIT
        CALL    IBUF
        POP     BC
        LD      D,0
        ADD     HL,DE
        CALL    WSPUT
WR2:    LD      HL,(V_WANT)
        LD      A,H
        OR      L
        JR      Z,WR4
        LD      E,'S'
        LD      L,0
        CALL    NBEGIN
        CALL    FNGO
        LD      HL,(MB_REPLY)           ; waiting
        LD      A,H
        OR      L
        JR      Z,WR4
        LD      DE,512+1                ; at most 512 at a time
        OR      A
        SBC     HL,DE
        ADD     HL,DE
        JR      C,WR3
        LD      HL,512
WR3:    CALL    MINWANT
        PUSH    BC
        LD      E,'R'
        LD      L,1
        CALL    NBEGIN
        POP     HL
        CALL    MBPARW
        CALL    FNGO
        LD      BC,(MB_RXLEN)
        LD      A,B
        OR      C
        JR      Z,WR4
        LD      HL,MB_REPLY
        CALL    WSPUT
        JR      WR2
WR4:    LD      DE,(V_WSTART)
        LD      BC,(V_GOT)
        RET

; MINWANT: BC = the smaller of HL and V_WANT.
MINWANT:
        LD      DE,(V_WANT)
        OR      A
        SBC     HL,DE
        ADD     HL,DE
        JR      C,MW1
        EX      DE,HL
MW1:    LD      B,H
        LD      C,L
        RET

; WSPUT: BC (not 0) bytes from HL to a new space at the workspace's end,
; after the last; V_GOT, V_WANT and V_WSTART kept.
WSPUT:  PUSH    HL
        PUSH    BC
        RST     10h
        DEFW    BC_SPACES               ; DE = the space
        POP     BC
        LD      HL,(V_GOT)
        LD      A,H
        OR      L
        JR      NZ,WP1
        LD      (V_WSTART),DE
WP1:    ADD     HL,BC
        LD      (V_GOT),HL
        LD      HL,(V_WANT)
        OR      A
        SBC     HL,BC
        LD      (V_WANT),HL
        POP     HL
        LDIR
        RET
