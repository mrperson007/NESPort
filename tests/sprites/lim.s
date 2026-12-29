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
.repeat 16,i
 .byte 24,2*T,(i&1)|((i&2)<<5)|((i&4)<<5),i*14+8
.endrepeat
.repeat 8
 .byte 64,0,0,0
.endrepeat
.repeat 4,i
 .byte 66,2*T,3,i*30+40
.endrepeat
.repeat 8,i
 .byte 100,0,0,i*8
.endrepeat
.repeat 3,i
 .byte 102,2*T,3,i*30+40
.endrepeat
.repeat 8,i
 .byte 140,4*T,$20,i*8+160
.endrepeat
.repeat 3,i
 .byte 142,2*T,3,i*30+40
.endrepeat
.repeat 8,i
 .byte 180,4*T,2,i*8
.endrepeat
.repeat 3,i
 .byte 182,2*T,3,i*30+40
.endrepeat
.repeat 3
 .byte $FF,0,0,0
.endrepeat
.segment "VEC"
.word nmi,reset,irq
.segment "CHR"
.if MAPPER=9
.include "chr9.inc"
.else
chr0:
.include "chr.inc"
.endif
