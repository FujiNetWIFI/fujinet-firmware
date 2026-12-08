; arbios.asm -- the Supercharger BIOS the cart serves for an AR game, adapted from Stella's
; src/tools/scrom.asm, itself based on routines by Eckhard Stolberg:
;
;   Copyright (c) 1995-2026 by Bradford W. Mott, Stephen Anthony and the Stella Team.
;   Stella is free software, under the GNU General Public License, version 2 or later.
;
; Stella loads a game when the CPU reaches the load code, and writes the load's header into
; the console's RAM itself; a cart can do neither. So the request is a store to $FFF9 from
; zero page, the cart copies the load while this waits there, and the header comes back from
; HANDOFF (vcsar.h). Stella's progress bars are left out.

        CPU     6502

LOADNO  EQU     $80             ; the load wanted; then the load's bank byte
GAMEJMP EQU     $FA             ; CMP $FFF8 / JMP start, run from here to switch banks
START   EQU     $FE             ; the load's start address, JMP's operand
WAITER  EQU     $E0             ; the request and the wait, run from here
HANDOFF EQU     $FFF0           ; the load's bank byte, start low, start high

        ORG     $F800

; Multi-load entry: the game leaves the load it wants at $FA.
MULTI:  lda     $FA
        sta     LOADNO
        jmp     CLRP7

        ORG     $F80A

; Power-on entry: clear page zero (the TIA and RAM), so the first load is load 0.
RESET:  sei
        cld
        ldy     #$00
        ldx     #$00
ILCLR:  sty     $00,x
        inx
        bne     ILCLR
        jmp     LOAD

; Clear page 7 of RAM bank 1, as the real BIOS does (the stars).
CLRP7:  ldx     #$00
        lda     $F006,x
        lda     $FFF8
        ldx     #$00
MLCLR3: lda     $F000
        nop
        lda     $F700,x
        dex
        bne     MLCLR3

LOAD:   ldx     #WAITEND-WAITCOD-1
CPYW:   lda     WAITCOD,x
        sta     WAITER,x
        dex
        bpl     CPYW
        lda     LOADNO
        jmp     WAITER

LOADED: lda     HANDOFF
        sta     LOADNO
        lda     HANDOFF+1
        sta     START
        lda     HANDOFF+2
        sta     START+1

; Copy the bank switch into page zero.
        ldx     #$03
COPY:   ldy     CODE,x
        sty     GAMEJMP,x
        dex
        bpl     COPY

; Clear the TIA and some of RAM, as the real BIOS does.
        ldy     #$00
        ldx     #$28
MLCLR1: sty     $04,x
        dex
        bpl     MLCLR1
        ldx     #$1C
MLCLR2: sty     $81,x
        dex
        bpl     MLCLR2

; Hold the load's bank byte for $FFF8, set up the registers and start the game.
        ldx     LOADNO
        cmp     $F000,x
        lda     #$9A
        ldx     #$FF
        ldy     #$00
        txs
        jmp     GAMEJMP

CODE:   DB      $CD, $F8, $FF   ; CMP $FFF8
        DB      $4C             ; JMP START

; The request and the wait, copied to WAITER: the cart takes the load number off the bus
; at $FFF9 and copies the load while this counts, about a millisecond.
WAITCOD:
        PHASE   WAITER
        sta     $FFF9
        ldx     #$00
WLOOP:  dex
        bne     WLOOP
        jmp     LOADED
        DEPHASE
WAITEND:

        ORG     HANDOFF
        DB      $00, $00, $00

        ORG     $FFFC
        DW      RESET
        DW      RESET

        END
