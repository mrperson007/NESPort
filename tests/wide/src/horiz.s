; A level that scrolls left and right, straight from ROM.
; NC = 64 (vertical mirroring) or 32 (horizontal), AHEAD = columns loaded beyond the screen, BAR = rows of status bar.
        .include "defs.inc"
CTRL    = $88                   ; interrupt on, sprites at $1000
LEFT    = 8*AHEAD - 8*(NC = 32)
RIGHT   = 255 + 8*AHEAD
        .include "common.inc"

board_init:
        jmp sprite_palettes
sprites_init:
        ldx #7
:       lda spr,x
        sta $0200,x
        dex
        bpl :-
        rts
spr:    .if BAR
        .byte 26,$FF,$20,200    ; sprite 0, behind the bar's solid bottom row
        .else
        .byte $F8,$FF,$20,200
        .endif
        .byte 99,$FF,0,252      ; hangs over the right edge

edges:  lda cam                 ; which columns the camera needs now
        clc
        adc #<RIGHT
        sta t
        lda camhi
        adc #>RIGHT
        sta t+1
        jsr eighth
        sta colr
        lda cam
        sec
        sbc #<LEFT
        sta t
        lda camhi
        sbc #>LEFT
        sta t+1
        jsr eighth
        sta coll
        rts

move:   lda colr
        sta n
        lda coll
        sta tmp
        jsr add_dx
        jsr edges
        lda dx
        bmi @left
        lda colr
        cmp n
        beq @no
        cmp #WIDTH
        bcs @no
        sta req
@no:    rts
@left:  lda coll
        cmp tmp
        beq @no
        cmp #$FF
        beq @no
        sta req
        rts

load:   .if BAR
        jsr bar
        .endif
        jsr edges
        lda coll
        cmp #$FF
        bne :+
        lda #0
:       .if NC = 32
        beq :+
        sec                     ; a real game draws the hidden column too when a level starts
        sbc #1
:       .endif
        sta n
@col:   lda n
        cmp #WIDTH
        bcs @end
        sta req
        jsr upload
        lda n
        inc n
        cmp colr
        bne @col
@end:   rts

        .if BAR
bar:    lda #CTRL
        sta $2000
        lda #$20                ; numbers in rows 0-2 of the first table, solid row 3 in both
        sta $2006
        lda #0
        sta $2006
        tax
:       txa
        ora #$C0
        sta $2007
        inx
        cpx #96
        bne :-
        jsr @solid
        lda #$23
        sta $2006
        lda #$C0
        sta $2006
        ldx #8
        lda #$AA
:       sta $2007
        dex
        bne :-
        lda #$24
        sta $2006
        lda #$60
        sta $2006
@solid: ldx #32
        lda #$FF
:       sta $2007
        dex
        bne :-
        rts
        .endif

; copies column `req`
upload: lda req
        and #NC-1
        sta slot
        ldx lvl
        lda req
        asl
        asl
        asl
        asl
        asl
        clc
        adc collo,x
        sta ptr
        lda req
        lsr
        lsr
        lsr
        clc
        adc colhi,x
        sta ptr+1
        lda #CTRL | 4
        sta $2000
        lda slot
        and #32
        beq :+
        lda #4
:       ora #$20
        sta adhi
        bit $2002
        sta $2006
        lda slot
        and #31
        ora #BAR*32
        sta $2006
        ldy #BAR
:       lda (ptr),y
        sta $2007
        iny
        cpy #30
        bne :-
        ; palettes for half an attribute column
        lda req
        lsr
        sta aptr
        lda #0
        asl aptr
        rol
        asl aptr
        rol
        asl aptr
        rol
        sta aptr+1
        lda aptr
        clc
        adc attlo,x
        sta aptr
        lda aptr+1
        adc atthi,x
        sta aptr+1
        ldx #$33
        lda slot
        and #2
        beq :+
        ldx #$CC
:       stx msk
        lda slot
        lsr
        lsr
        sta grp                 ; 0-15
        lda adhi
        ora #3
        sta adhi
        ldy #(BAR+3)/4
@att:   tya
        asl
        asl
        asl
        asl
        ora grp
        tax
        lda (aptr),y
        eor shadow,x            ; keep the other half
        and msk
        eor shadow,x
        sta shadow,x
        lda adhi
        sta $2006
        tya
        asl
        asl
        asl
        ora #$C0
        sta tmp2
        lda grp
        and #7
        ora tmp2
        sta $2006
        lda shadow,x
        sta $2007
        iny
        cpy #8
        bne @att
        rts
show:   bit $2002
        .if BAR
        lda #0
        sta $2005
        sta $2005
        lda #CTRL
        sta $2000
        .else
        jsr scroll
        .endif
        lda #MASK
        sta $2001
        rts
scroll: lda cam                 ; the camera hasn't moved since `step`
        sta $2005
        lda #0
        sta $2005
        lda camhi
        and #NC/64
        ora #CTRL
        sta $2000
        rts
after_nmi:
        .if BAR
        lda on
        beq @no
:       bit $2002
        bvs :-
:       bit $2002
        bvc :-
        ldx #24                 ; the scroll writes land after the end of line 28
:       dex
        bne :-
        jsr scroll
@no:
        .endif
        rts
        .include "data.inc"
        .segment "VECTORS"
        .addr nmi, reset, none
