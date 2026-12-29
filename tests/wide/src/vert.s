; A level that scrolls up and down. NC = 32: horizontal mirroring, a ring of 60 rows. NC = 64: vertical mirroring, a ring
; of 30 rows with real columns on both sides of the screen; the camera then moves by whole rows.
        .include "defs.inc"
CTRL    = $88
MASK    = $1E
RING    = 60 - 30*(NC = 64)
DOWN    = 239 + 8*(NC = 32)
        .include "common.inc"
board_init:
        jmp sprite_palettes
sprites_init:
        ldx #3
:       lda spr,x
        sta $0204,x
        dex
        bpl :-
after_nmi:
        rts
spr:    .byte 99,$FF,0,252

edges:  lda camy
        clc
        adc #<DOWN
        sta t
        lda camyhi
        adc #>DOWN
        sta t+1
        jsr eighth
        sta colr
        lda camy
        sta t
        lda camyhi
        sta t+1
        jsr eighth
        sta coll
        rts
move:   lda colr
        sta n
        lda coll
        sta tmp
        jsr add_dy
        jsr edges
        lda dy
        bmi @up
        lda colr
        cmp n
        beq @no
        cmp #HEIGHT
        bcs @no
        sta req
@no:    rts
@up:    lda coll
        cmp tmp
        beq @no
        sta req
        rts
load:   jsr edges
        lda coll
        sta n
@row:   lda n
        sta req
        jsr upload
        lda n
        inc n
        cmp colr
        bne @row
        ; palettes depend on the column only, so the tables stay as they are
        ldx #0
@tab:   lda athi,x
        sta $2006
        lda #$C0
        sta $2006
        ldy #64
        stx tmp
        txa
        and #NC/64
        asl
        asl
        asl
        sta tmp2
@at:    tya                     ; 64..1, so column = -y & 7
        eor #$FF
        clc
        adc #1
        and #7
        ora tmp2
        tax
        lda attrow,x
        sta $2007
        dey
        bne @at
        ldx tmp
        inx
        cpx #4
        bne @tab
        rts
athi:   .byte $23,$27,$2B,$2F

upload: lda #CTRL
        sta $2000
        lda req
@mod:   cmp #RING
        bcc :+
        sbc #RING
        bcs @mod
:       ldx #$20
        cmp #30
        bcc :+
        sbc #30
        ldx #$28
:       stx adhi
        ldx #0
        stx tmp
        asl
        asl
        asl
        asl
        rol tmp
        asl
        rol tmp
        sta slot
        lda tmp
        ora adhi
        sta adhi
        ; source: rows + req * NC
        lda #0
        sta ptr
        lda req
        lsr
        ror ptr
        lsr
        ror ptr
        .if NC = 32
        lsr
        ror ptr
        .endif
        clc
        adc #>rows
        sta ptr+1
        bit $2002
        lda adhi
        sta $2006
        lda slot
        sta $2006
        ldy #0
:       lda (ptr),y
        sta $2007
        iny
        cpy #32
        bne :-
        .if NC = 64
        lda adhi
        ora #4
        sta $2006
        lda slot
        sta $2006
:       lda (ptr),y
        sta $2007
        iny
        cpy #64
        bne :-
        .endif
        rts

show:   bit $2002
        lda cam
        sta $2005
        ; camera row in the ring
        lda camy
        sta t
        lda camyhi
        sta t+1
        ldx #CTRL
@sub:   lda t                   ; t %= RING * 8, turning tables on the way
        sec
        sbc #240
        tay
        lda t+1
        sbc #0
        bcc @ok
        sta t+1
        sty t
        .if NC = 32
        txa
        eor #2
        tax
        .endif
        jmp @sub
@ok:    lda t
        sta $2005
        stx $2000
        lda #MASK
        sta $2001
        rts
        .include "data.inc"
        .segment "VECTORS"
        .addr nmi, reset, none
