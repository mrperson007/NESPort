.if TALL
.res 64
.byte $18,$3C,$7E,$DB,$FF,$FF,$FF,$FF, 0,0,0,$24,0,0,0,0
.byte $FF,$FF,$81,$C3,$FF,$7E,$3C,$08, 0,0,$7E,$3C,0,0,0,$F0
.res 32
.res 0
.else
.res 32
.byte $3C,$7E,$DB,$FF,$FF,$81,$C3,$3E, 0,0,$24,0,0,$7E,$3C,$C0
.res 16
.endif
.if TALL
.else
.byte $FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF, $FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF
.res 48
.endif
.if TALL
 ; tiles 8,9 solid
.byte $FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF, $FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF
.byte $FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF, $FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF
.endif
.res 8192-(*-chr0)
