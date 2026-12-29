; A few things that walk about, kept in memory the way Super Mario Bros. 3 keeps its enemies: five slots, a list with column and row,
; woken when the camera comes near and put to sleep when it leaves, drawn only where they are on the 256 pixel screen.
state   = $0661
kind    = $0671
from    = $0659
hidden  = $0651
posx    = $91
posxh   = $76
posy    = $A3
dir     = $5D           ; 0: the camera last went right
cur     = $CD
lookl   = $5E
lookh   = $5F
item    = $60
page8   = $071F
pagea   = $0720
nextpg  = $0580
awake   = $7B10
list    = $7B41                 ; the byte before it is something else, as in the real game
starts  = $7B00
drawnx  = $0680         ; what the checker reads: where each thing was drawn, and whether it was
drawnh  = $0688
drawn   = $0690
flashx  = $0698         ; an effect, placed with 8 bits only
flasht  = $0699

things: lda dx
        beq :++
        ldx #0
        asl
        bcc :+
        inx
:       stx dir
:       lda cam                 ; "the player" stays in the middle
        clc
        adc #$78
        sta $90
        lda camhi
        adc #0
        sta $75
        lda #$78
        sta $AB
        ldx #8                  ; an empty picture, but for the fixed sprite
        lda #$F8
:       sta $0200,x
        inx
        inx
        inx
        inx
        bne :-
        dec flasht
        bpl :+
        lda #40
        sta flasht
        lda cam
        clc
        adc #$50
        sta flashx
:       lda #3
        sta page8
        jsr set8
        jsr things_step
        ldy #1
        sty pagea
        jsr seta
        jsr scores
        jsr effects
        lda nextpg
        ldx lvl                 ; the level's tables again
        inx
        stx pagea
        jsr seta
        lda #0
        sta page8
set8:   lda #6
        sta $8000
        lda page8
        sta $8001
        rts
seta:   lda #7
        sta $8000
        lda pagea
        sta $8001
scores: rts
effects:
        lda flasht
        cmp #25                 ; for its first moments, so it never leaves the screen by itself
        bcc :+
        lda #60
        sta $02F8
        lda #$FF
        sta $02F9
        lda #1
        sta $02FA
        lda flashx
        sec
        sbc cam
        sta $02FB
:       rts
things_load:
        lda #0
        sta $0561
        ldx #1
        stx list-1
        dex
:       lda things_list,x
        sta list,x
        inx
        cpx #144
        bne :-
        ldx #47
        lda #0
:       sta awake,x
        dex
        bpl :-
        ldx #7
:       sta state,x
        sta drawn,x
        dex
        bpl :-
        ldx #15
:       lda things_starts,x
        sta starts,x
        dex
        bpl :-
        rts

        .segment "OBJ"
endl    = $62
endh    = $63
things_step:
        lda $0561               ; 0: the level is new, wake everything on its first screen
        bne :+
        jmp first
:       jsr spawn
        ldx #4
@each:  stx cur
        lda #0
        sta drawn,x
        lda state,x
        beq @next
        cmp #2
        bcs @alive
        inc state,x             ; first a frame to get ready
        bne @next
@alive: lda frame
        lsr
        bcs :+
        lda posx,x              ; to the left, half a pixel a frame
        bne @lo
        dec posxh,x
@lo:    dec posx,x
:       jsr look
        jsr draw
        jsr sleep
@next:  ldx cur
        dex
        bpl @each
        rts

first:  dec $0561
        lda cam
        pha
        lda camhi
        pha
        lda aheadl              ; one screen and a bit, worked out from the same table as in the real game
        sec
        sbc aheadl+1
        clc
        adc cam
        and #$F0
        sta endl
        lda camhi
        adc aheadh
        sta endh
        lda #1
        sta dir
        lda cam
        sec
        sbc #16
        sta cam
        bcs @on
        dec camhi
@on:    lda cam
        clc
        adc #16
        and #$F0
        sta cam
        bcc :+
        inc camhi
:       jsr spawn
        lda endh
        cmp camhi
        bne @on
        lda endl
        cmp cam
        bne @on
        pla
        sta camhi
        pla
        sta cam
        rts

look:   lda #0
        sta hidden,x
        lda posx,x
        cmp cam
        lda posxh,x
        sbc camhi
        beq :+
        lda #$80
        sta hidden,x
:       lda posx,x
        clc
        adc #8
        sta tmp
        lda posxh,x
        adc #0
        sta tmp2
        lda tmp
        cmp cam
        lda tmp2
        sbc camhi
        beq :+
        lda hidden,x
        ora #$40
        sta hidden,x
:       rts
draw:   lda posx,x
        sta drawnx,x
        lda posxh,x
        sta drawnh,x
        inc drawn,x
        txa
        asl
        asl
        asl
        adc #$10
        tay
        lda posx,x
        sec
        sbc cam
        sta tmp
        lda hidden,x
        bmi :+
        lda posy,x
        sta $0200,y
        lda kind,x
        sta $0201,y
        lsr
        and #3
        sta $0202,y
        lda tmp
        sta $0203,y
:       lda hidden,x
        and #$40
        bne :+
        lda posy,x
        sta $0204,y
        lda kind,x
        sta $0205,y
        lsr
        and #3
        ora #$40
        sta $0206,y
        lda tmp
        clc
        adc #8
        sta $0207,y
:       rts

aheadl: .byte $10,$E0           ; 16 pixels beyond the right edge, 32 beyond the left one
aheadh: .byte $01,$FF
spawn:  ldy dir
        lda cam
        clc
        adc aheadl,y
        and #$F0
        sta lookl
        lda camhi
        adc aheadh,y
        sta lookh
        cmp $22
        beq :+
        bcs @out
:       tax
        lda starts,x
        bmi @out
        sta item
@each:  ldx item
        txa
        asl
        clc
        adc item
        tay
        lda list,y
        cmp #$FF
        beq @out
        lda list+1,y
        lsr
        lsr
        lsr
        lsr
        cmp lookh
        bne @out
        lda awake,x
        bmi @skip
        lda list+1,y
        asl
        asl
        asl
        asl
        cmp lookl
        beq @wake
@skip:  inc item
        bne @each
@out:   rts
@wake:  ldx #4
:       lda state,x
        beq :+
        dex
        bpl :-
        rts                     ; all five taken
:       lda lookl
        sta posx,x
        lda lookh
        sta posxh,x
        lda list,y
        sta kind,x
        lda list+2,y
        sta posy,x
        ldy item
        tya
        sta from,x
        lda #$80
        sta awake,y
        inc state,x
        rts

farl:   .byte $20,$D0,$80,$80,$40,$B0
farh:   .byte $01,$FF,$01,$FF,$01,$FF
        lda #4                  ; (the wider distance, unused here)
        bne :+
sleep:  lda #0
:       sta tmp
        lda hidden,x
        beq @stay
        ldy tmp                 ; past the right limit?
        lda cam
        clc
        adc farl,y
        sta tmp2
        lda camhi
        adc farh,y
        sta item
        lda tmp2
        cmp posx,x
        lda item
        sbc posxh,x
        bmi @gone
        lda cam                 ; past the left one?
        clc
        adc farl+1,y
        sta tmp2
        lda camhi
        adc farh+1,y
        sta item
        lda posx,x
        cmp tmp2
        lda posxh,x
        sbc item
        bpl @stay
@gone:  ldy from,x
        lda #0
        sta awake,y
        sta state,x
@stay:  rts
        .segment "CODE"
