; A small original game to try NESPort with: walk (left, right) and jump (A) through a level of eight screens. Built by make.py. MIT licence like the rest.
; The usual way of the NES: two screens of video memory, one new column of the level drawn in every vertical blank while the camera moves.
.segment "HEADER"
        .byte "NES", $1A, 2, 1, 1, 0
.zeropage
ready:  .res 1          ; the picture is prepared; the interrupt may show it
cam:    .res 2          ; camera, pixels
x_pos:  .res 2          ; the robot, pixels in the level
y_pos:  .res 2          ; fraction, pixels (its feet)
y_vel:  .res 2
pad:    .res 1
flip:   .res 1
seen:   .res 1          ; camera column last drawn for
col:    .res 1          ; column of the level to draw
draw:   .res 1
ptr:    .res 2
tmp:    .res 2
time:   .res 1
oam:    .res 1
SLIMES = 9
.code
reset:  sei
        cld
        ldx #$FF
        txs
        inx
        stx $2000
        stx $2001
        lda #$40
        sta $4017
@w1:    bit $2002
        bpl @w1
        txa
@clr:   sta $00,x
        sta $0200,x
        inx
        bne @clr
@w2:    bit $2002
        bpl @w2
        lda #$3F
        sta $2006
        lda #0
        sta $2006
        tax
@pal:   lda palette,x
        sta $2007
        inx
        cpx #32
        bne @pal
@fill:  jsr column              ; the first two screens
        inc col
        lda col
        cmp #64
        bne @fill
        lda #40
        sta x_pos
        lda #100
        sta y_pos+1
        lda #$80
        sta $2000
main:   lda ready
        bne main
        inc time
        jsr read_pad
        jsr move
        jsr camera
        jsr sprites
        lda #1
        sta ready
        jmp main

read_pad:
        lda #1
        sta $4016
        sta pad
        lsr a
        sta $4016
@bit:   lda $4016
        lsr a
        rol pad
        bcc @bit
        rts

move:   lda pad
        and #1                  ; right
        beq @left
        lda x_pos+1
        cmp #7
        bcc @right
        lda x_pos
        cmp #$E0
        bcs @left
@right: lda x_pos
        clc
        adc #2
        sta x_pos
        bcc :+
        inc x_pos+1
:       lda #0
        sta flip
@left:  lda pad
        and #2
        beq @fall
        lda x_pos+1
        bne @go
        lda x_pos
        cmp #10
        bcc @fall
@go:    lda x_pos
        sec
        sbc #2
        sta x_pos
        bcs :+
        dec x_pos+1
:       lda #$40
        sta flip
@fall:  lda y_vel               ; gravity
        clc
        adc #$38
        sta y_vel
        bcc :+
        inc y_vel+1
:       lda y_pos
        clc
        adc y_vel
        sta y_pos
        lda y_pos+1
        adc y_vel+1
        sta y_pos+1
        lda x_pos               ; the ground under the robot's middle
        clc
        adc #8
        sta tmp
        lda x_pos+1
        adc #0
        sta tmp+1
        jsr ground_at
        cmp y_pos+1
        beq @land
        bcs @air
@land:  ldx y_vel+1
        bmi @air
        sta y_pos+1
        lda #0
        sta y_vel
        sta y_vel+1
        lda pad
        bpl @air
        lda #$FB                ; jump
        sta y_vel+1
@air:   rts

ground_at:                      ; tmp: place in the level -> A: height of the ground
        lda tmp+1
        sta ptr
        lda tmp
        .repeat 4
        lsr ptr
        ror a
        .endrepeat
        tax
        lda ground,x
        rts

camera: lda x_pos
        sec
        sbc #120
        sta cam
        lda x_pos+1
        sbc #0
        sta cam+1
        bcs :+
        lda #0
        sta cam
        sta cam+1
:       lda cam+1
        cmp #7
        bcc :+
        lda #7
        sta cam+1
        lda #0
        sta cam
:       lda cam+1               ; a new column?
        sta tmp
        lda cam
        .repeat 3
        lsr tmp
        ror a
        .endrepeat
        cmp seen
        beq @done
        bcc @back
        inc seen
        lda seen
        clc
        adc #47
        bcs @done
        bcc @new
@back:  dec seen
        lda seen
        sec
        sbc #16
        bcc @done
@new:   sta col
        inc draw
@done:  rts

sprites:
        lda #0
        sta oam
        lda x_pos
        sec
        sbc cam
        sta tmp
        lda y_pos+1
        sec
        sbc #17
        ldx #0
        ldy flip
        jsr sprite16
        ldx #SLIMES-1
@slime: txa
        pha
        asl a
        tay
        lda time                ; each walks up and down 64 pixels
        and #$7F
        cmp #$40
        bcc :+
        eor #$7F
:       clc
        adc slimes,y
        sta tmp
        lda slimes+1,y
        adc #0
        sta tmp+1
        jsr ground_at
        sec
        sbc #17
        pha
        lda tmp
        sec
        sbc cam
        sta tmp
        lda tmp+1
        sbc cam+1
        bne @off
        lda tmp
        cmp #$F0
        bcs @off
        pla
        ldx #4
        ldy #1
        jsr sprite16
        jmp @next
@off:   pla
@next:  pla
        tax
        dex
        bpl @slime
        ldx oam
        lda #$F8
@hide:  sta $0200,x
        inx
        inx
        inx
        inx
        bne @hide
        rts

sprite16:                       ; A = top, tmp = left, X = first pattern, Y = colours and mirroring
        sta ptr
        sty ptr+1
        stx tmp+1               ; the pattern
        ldx oam
        ldy #0
@part:  lda ptr
        cpy #2
        bcc :+
        adc #7
:       sta $0200,x
        tya
        bit ptr+1
        bvc :+
        eor #1
:       clc
        adc tmp+1
        sta $0201,x
        lda ptr+1
        sta $0202,x
        tya
        lsr a
        lda tmp
        bcc :+
        adc #7
:       sta $0203,x
        inx
        inx
        inx
        inx
        iny
        cpy #4
        bne @part
        stx oam
        rts

column: lda #$04                ; draws column col of the level: 30 patterns downwards, then the colours beside them
        sta $2000
        lda col
        sta ptr
        lda #0
        .repeat 5
        asl ptr
        rol a
        .endrepeat
        clc
        adc #>cols
        sta ptr+1
        lda col
        and #$20
        lsr a
        lsr a
        lsr a
        ora #$20
        sta $2006
        sta tmp
        lda col
        and #$1F
        sta $2006
        ldy #0
@down:  lda (ptr),y
        sta $2007
        iny
        cpy #30
        bne @down
        lda col
        and #$FC
        asl a
        sta ptr
        lda #0
        rol a
        clc
        adc #>attr
        sta ptr+1
        lda tmp
        ora #3
        sta tmp
        lda col
        and #$1F
        lsr a
        lsr a
        ora #$C0
        tax
        ldy #0
@attr:  lda tmp
        sta $2006
        stx $2006
        lda (ptr),y
        sta $2007
        txa
        clc
        adc #8
        tax
        iny
        cpy #8
        bne @attr
        rts

nmi:    pha
        txa
        pha
        tya
        pha
        lda ready
        beq @late
        lda #0
        sta $2003
        lda #2
        sta $4014
        lda draw
        beq :+
        jsr column
        lda #0
        sta draw
:       bit $2002
        lda cam
        sta $2005
        lda #0
        sta $2005
        lda cam+1
        and #1
        ora #$88                ; sprites from the second set of patterns
        sta $2000
        lda #$1E
        sta $2001
        lda #0
        sta ready
@late:  pla
        tay
        pla
        tax
        pla
irq:    rti

palette: .byte $21,$30,$31,$10, $21,$2A,$17,$07, $21,$1A,$29,$0A, $21,$28,$38,$16
         .byte $21,$30,$16,$0F, $21,$25,$30,$05, $21,$30,$16,$0F, $21,$30,$16,$0F
ground: .incbin "ground.bin"
slimes: .incbin "slimes.bin"
.align 256
cols:   .incbin "cols.bin"
attr:   .incbin "attr.bin"
.segment "VECTORS"
        .word nmi, reset, irq
.segment "CHARS"
        .incbin "chr.bin"
