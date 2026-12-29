; A still picture for the sprite limit: 12 numbered sprites on one line; two rows where 8 blank sprites hide 4 others on
; purpose; ten on a line at the right edge. TALL = 1 does it with 8x16 sprites. Every frame the program also writes down what a
; game can notice (when sprite 0 is hit, when the ninth sprite is flagged, what $2004 reads) as numbers at the bottom.
        .include "defs.inc"
CTRL    = $88 | (TALL * $20)
MASK    = $1E
        .include "common.inc"
res     = $0300                 ; the numbers to show
board_init:
        jmp sprite_palettes
sprites_init:
        ldx #0
:       lda oam,x
        sta $0200,x
        inx
        bne :-
move:
edges:  rts
load:   lda $2002
        lda #$20
        sta $2006
        ldx #0
        stx $2006
        lda #<bg
        sta ptr
        lda #>bg
        sta ptr+1
        ldx #4
        ldy #0
:       lda (ptr),y
        sta $2007
        iny
        bne :-
        inc ptr+1
        dex
        bne :-
upload: rts
show:   bit $2002
        lda #$23
        sta $2006
        lda #$44
        sta $2006
        ldx #0
:       lda res,x
        sta $2007
        inx
        cpx #8
        bne :-
        lda #0
        sta $2005
        sta $2005
        lda #CTRL
        sta $2000
        lda #MASK
        sta $2001
        rts
after_nmi:
        lda on
        beq @no
        ldx #0
        ldy #0
:       bit $2002               ; wait for the flags to be cleared
        bvs :-
:       inx
        bne :+
        iny
:       bit $2002
        bvc :--
        stx res
        sty res+1
        ldx #0
        ldy #0
:       inx
        bne :+
        iny
:       lda $2002
        and #$20
        beq :--
        stx res+2
        sty res+3
        ldx #0                  ; 256 readings of sprite memory while the picture is drawn
        stx tmp
        stx tmp2
:       lda $2004
        clc
        adc tmp
        rol
        sta tmp
        lda tmp2
        adc $2004
        sta tmp2
        inx
        bne :-
        lda tmp
        sta res+4
        lda tmp2
        sta res+5
        lda $2002
        and #$E0
        sta res+6
@no:    rts
        .include "data.inc"
        .segment "VECTORS"
        .addr nmi, reset, none
