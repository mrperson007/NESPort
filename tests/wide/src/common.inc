; Shared by all the programs: start-up, the once-a-frame interrupt, and a small script that moves the camera.
; Everything is timed from the interrupt count, so each run is the same.
        .setcpu "6502"
; SMB3 keeps its scroll in these places, so the other programs do as well
cam     = $FD           ; scroll, low
camhi   = $12           ; scroll, high
camy    = $FC           ; vertical scroll, low
camyhi  = $13
tick    = $40           ; interrupts so far
ready   = $41           ; the next frame is prepared
blank   = $42           ; the screen has to be off
req     = $43           ; column or row to copy to video memory, $FF for none
lvl     = $44
count   = $45
dx      = $46
dy      = $47
sp_     = $48           ; place in the script
until   = $4A
colr    = $4B           ; rightmost/bottom and leftmost/top column/row
coll    = $4C
t       = $4D
ptr     = $4F
aptr    = $51
slot    = $53
msk     = $54
grp     = $55
adhi    = $56
tmp     = $57
tmp2    = $58
n       = $59
frame   = $5A
on      = $5B           ; the screen is on
        .ifndef shadow
shadow  = $0700         ; what the attribute tables hold
        .endif
        .segment "CODE"

reset:  sei
        cld
        ldx #$FF
        txs
        inx
        stx $2000
        stx $2001
        stx $4010
        lda #$40
        sta $4017
:       bit $2002
        bpl :-
        lda #0
        tax
:       sta $00,x
        sta $0300,x
        sta $0400,x
        sta $0500,x
        sta $0600,x
        sta $0700,x
        inx
        bne :-
        lda #$F8
:       sta $0200,x
        inx
        bne :-
        jsr sprites_init
        lda #<script
        sta sp_
        lda #>script
        sta sp_+1
        lda #$FF
        sta req
:       bit $2002
        bpl :-
        jsr board_init
        jsr junk                ; what a title screen leaves behind; it is shown for a moment, as the script says
        ldx #0
        lda #$1B
:       sta shadow,x
        inx
        bpl :-
        jsr edges
        lda #CTRL
        sta $2000
main:   lda tick                ; wait for the interrupt
:       cmp tick
        beq :-
        jsr after_nmi
        jsr step
        .ifdef THINGS
        .if THINGS
        jsr things
        .endif
        .endif
        lda #1
        sta ready
        jmp main

step:   lda count
        beq next
        dec count
        jmp move
next:   ldy #0
        lda (sp_),y
        beq do_move
        cmp #1
        beq do_load
        rts                     ; the end: stay here for good
do_move:
        iny
        lda (sp_),y
        sta dx
        iny
        lda (sp_),y
        sta dy
        iny
        lda (sp_),y
        sta count
        jsr advance
        jmp step
do_load:
        lda tick
        clc
        ldy #5
        adc (sp_),y
        sta until
        lda #1
        sta blank
        lda tick
:       cmp tick                ; the interrupt turns the screen off
        beq :-
        ldy #1
        lda (sp_),y
        sta lvl
        iny
        lda (sp_),y
        sta cam
        iny
        lda (sp_),y
        sta camhi
        iny
        lda (sp_),y
        sta camy
        lda #0
        sta camyhi
        jsr load
        jsr advance
        lda #0
        sta blank
        lda #$FF
        sta req
:       lda tick
        cmp until
        bne :-
        rts
advance:
        lda sp_
        clc
        adc #6
        sta sp_
        bcc :+
        inc sp_+1
:       rts

; cam += dx, camy += dy
add_dx: lda dx
        bmi :+
        clc
        adc cam
        sta cam
        bcc :++
        inc camhi
        rts
:       clc
        adc cam
        sta cam
        bcs :+
        dec camhi
:       rts
add_dy: lda dy
        bmi :+
        clc
        adc camy
        sta camy
        bcc :++
        inc camyhi
        rts
:       clc
        adc camy
        sta camy
        bcs :+
        dec camyhi
:       rts
; t / 8 -> A; $FF when t was negative
eighth: lda t+1
        bmi :+
        lsr
        ror t
        lsr
        ror t
        lsr
        ror t
        lda t
        rts
:       lda #$FF
        rts
; fills all video memory from $2000 with junk: numbered patterns and mixed palettes
junk:   lda $2002
        lda #$20
        sta $2006
        lda #0
        sta $2006
        lda #CTRL & $7B | $80
        sta $2000
        lda #4
        sta tmp
@table: ldx #4                  ; 4 x 240 patterns
        ldy #0
@a:     tya
        ora #$80
        sta $2007
        iny
        cpy #240
        bne @a
        ldy #0
        dex
        bne @a
        ldy #64
        lda #$1B
@c:     sta $2007
        dey
        bne @c
        dec tmp
        bne @table
        rts

nmi:    pha
        txa
        pha
        tya
        pha
        inc tick
        lda ready
        beq @off
        lda req
        cmp #$FF
        beq :+
        jsr upload
        lda #$FF
        sta req
:       lda #>$0200
        ldx #0
        stx $2003
        sta $4014
        inc frame               ; the palette changes every 32 frames
        lda frame
        and #$20
        lsr
        tax
        lda $2002
        lda #$3F
        sta $2006
        lda #0
        sta $2006
        ldy #16
:       lda bgpal,x
        sta $2007
        inx
        dey
        bne :-
        jsr show
        lda #1
        sta on
        lda #0
        sta ready
        beq @done
@off:   lda blank
        beq @done
        lda #0
        sta on
        sta $2001
@done:  pla
        tay
        pla
        tax
        pla
none:   rti

sprite_palettes:
        lda $2002
        lda #$3F
        sta $2006
        ldx #0
        lda #$10
        sta $2006
:       lda sprpal,x
        sta $2007
        inx
        cpx #16
        bne :-
        rts
