; Boot diagnostic for an Atari with the generated single-density ATR mounted as D1.
.setcpu "6502"
DDEVIC = $0300
SIOV = $e459
RTCLO = $14
SAVMSC = $58
BUF = $0700

.segment "CODE"
.byte 0, 3
.word $2000, start
jmp start

start:
    cld
    ldx #0
    lda #0
clear:
    sta counters,x
    inx
    cpx #12
    bne clear
    lda #16
    sta sector
    jsr show

again:
    ldx #11
copy_dcb:
    lda dcb,x
    sta DDEVIC,x
    dex
    bpl copy_dcb
    lda sector
    sta DDEVIC+10
    lda RTCLO
    sta began
    jsr SIOV
    tya
    pha
    lda RTCLO
    sec
    sbc began
    sta last
    clc
    adc ticks
    sta ticks
    bcc tdone
    inc ticks+1
    bne tdone
    inc ticks+2
    bne tdone
    inc ticks+3
tdone:
    pla
    bmi bad
    ldx #127
check:
    txa
    eor sector
    cmp BUF,x
    bne bad
    dex
    bpl check
    ldx #0
    beq count
bad:
    ldx #4
count:
    ldy #4
inc_count:
    inc counters,x
    bne cycle
    inx
    dey
    bne inc_count
cycle:
    inc sector
    bne periodic
    lda #16
    sta sector
periodic:
    lda sector
    and #15
    bne again
    jsr show
    jmp again

show:
    ldy #0
title:
    lda label,y
    beq values
    sec
    sbc #32
    sta (SAVMSC),y
    iny
    bne title
values:
    ldy #40
    ldx #3
    jsr hex32
    ldy #50
    ldx #7
    jsr hex32
    ldy #60
    ldx #11
    jsr hex32
    ldy #70
    lda last
    jmp hex
hex32:
    lda counters,x
    jsr hex
    dex
    txa
    and #3
    cmp #3
    bne hex32
    rts
hex:
    stx saved_x
    pha
    lsr a
    lsr a
    lsr a
    lsr a
    tax
    lda digits,x
    sta (SAVMSC),y
    iny
    pla
    and #15
    tax
    lda digits,x
    sta (SAVMSC),y
    iny
    ldx saved_x
    rts

dcb:
.byte $31,1,$52,$40
.word BUF
.byte 15,0
.word 128,0
label:
.asciiz "GOOD      ERRORS    SIO TICKS LAST"
digits:
.byte $10,$11,$12,$13,$14,$15,$16,$17,$18,$19,$21,$22,$23,$24,$25,$26
counters:
.res 8,0
ticks:
.res 4,0
sector: .byte 0
began: .byte 0
last: .byte 0
saved_x: .byte 0
