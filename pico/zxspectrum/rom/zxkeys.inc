;=====================================================================
; ZXKEYS.INC -- the keyboard, read from the ports, no ROM.
;
;   KBREAK  Z if BREAK (CAPS SHIFT + SPACE) is down
;   KNONE   wait until no key is down
;=====================================================================

KBREAK: LD      BC,0FEFEh
        IN      A,(C)
        AND     01h
        RET     NZ
        LD      B,07Fh
        IN      A,(C)
        AND     01h
        RET

KNONE:  XOR     A
        IN      A,(0FEh)                ; A = 0: every row at once
        CPL
        AND     1Fh
        JR      NZ,KNONE
        RET
