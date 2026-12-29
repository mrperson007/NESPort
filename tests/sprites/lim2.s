; bands: A 16 sprites in a row; B 8 stacked blanks hide 4; C 8 blanks in a row hide 3; D 8 behind-background hide 3; E 8 backdrop-coloured hide 3; F see BEFORE
.ifndef TALL
TALL=0
.endif
.ifndef PAL
PAL=0
.endif
.ifndef MAPPER
MAPPER=0
.endif
.segment "HEADER"
.byte "NES",$1A
.if MAPPER=9
.byte 8,16,(MAPPER&15)<<4,MAPPER&$F0
.else
.byte 2,1,(MAPPER&15)<<4,MAPPER&$F0
.endif
.byte 0,PAL,0,0,0,0,0,0
.zeropage
row: .res 1
.segment "CODE"
.if MAPPER=9
.res $2000
.endif
reset: sei
 cld
 ldx #$FF
 txs
 inx
 stx $2000
 stx $2001
 stx $4010
 lda #$40
 sta $4017
:bit $2002
 bpl :-
:bit $2002
 bpl :-
.if MAPPER=9
 lda #0
 sta $A000
 sta $B000
 sta $D000
 sta $E000
 lda #1
 sta $C000
.endif
 lda #$3F
 sta $2006
 lda #0
 sta $2006
 tax
:lda pal,x
 sta $2007
 inx
 cpx #32
 bne :-
 lda #$20
 sta $2006
 lda #0
 sta $2006
 ldy #4
 tax
 lda #4          ; opaque stripes everywhere on the right half
:txa
 and #16
 beq :+
 lda #4*(1+TALL)
:sta $2007
 inx
 bne :--
 dey
 bne :--
 ldx #0
:lda oam,x
 sta $200,x
 inx
 bne :-
:bit $2002
 bpl :-
loop: lda #0
 sta $2003
 lda #2
 sta $4014
 lda #TALL*$20
 sta $2000
 lda #0
 sta $2005
 sta $2005
 lda #$1E
 sta $2001
:bit $2002
 bpl :-
 jmp loop
nmi:
irq: rti
pal: .byte $0F,$11,$21,$31, $0F,1,1,1, $0F,1,1,1, $0F,1,1,1
     .byte $0F,$16,$27,$30, $0F,$1A,$2A,$30, $0F,$1D,$0E,$0F, $0F,$14,$24,$30
T = 1+TALL     ; tile numbers doubled for tall sprites
oam:
.if MAPPER=9
; a latch tile sets the first bank; 8 faces + a ninth sprite that is the other latch tile; 3 faces that must keep the first bank
 .byte 10,$FD,0,8
.repeat 8,i
 .byte 24,2,i&1,i*14+8
.endrepeat
 .byte 24,$FE,3,200
.repeat 3,i
 .byte 60,2,1,i*14+8
.endrepeat
.repeat 51
 .byte $FF,0,0,0
.endrepeat
.else
; five visible, 8 visible at one spot, 3 hidden: the first five stay | 10 visible before 8 blanks: all ten visible, 2 hidden
.repeat 5,i
 .byte 24,2*T,0,i*14+8
.endrepeat
.repeat 8
 .byte 24,2*T,1,90
.endrepeat
.repeat 3,i
 .byte 24,2*T,3,i*14+120
.endrepeat
.repeat 10,i
 .byte 80,2*T,i&1,i*14+8
.endrepeat
.repeat 8
 .byte 80,0,0,0
.endrepeat
.repeat 2,i
 .byte 80,2*T,3,i*14+180
.endrepeat
.repeat 28
 .byte $FF,0,0,0
.endrepeat
.endif
.segment "VEC"
.word nmi,reset,irq
.segment "CHR"
.if MAPPER=9
.include "chr9.inc"
.else
chr0:
.include "chr.inc"
.endif
