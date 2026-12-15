;=====================================================================
; PRNTEST.ASM -- a program at 8000h that puts a line on the screen and
; COPYs the screen to the ZX Printer through the Spectrum's own ROM; the
; card sends the dots to the FujiNet printer. run.sh's printout check
; reads the line back out of the bands.
;=====================================================================

        ORG     8000h
SCRVARS EQU     0FE00h
COPY    EQU     0EACh                   ; the ROM's COPY: 176 dot rows to port FBh

        DI
        LD      SP,0FF00h
        CALL    CLS
        CALL    PRINT
        DEFB    "FUJINET ZX PRINTER OK",0
        CALL    COPY
        CALL    NEWLN
        CALL    NEWLN
        CALL    PRINT
        DEFB    "PRNTEST DONE",0
        DI
        HALT

        INCLUDE "zxscreen.inc"
FONT:
        INCLUDE "font.inc"
