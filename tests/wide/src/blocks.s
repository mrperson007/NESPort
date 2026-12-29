; MMC3, horizontal mirroring, a status bar from line 192 split by the cartridge's interrupt, and the level kept in cartridge
; RAM the way Super Mario Bros. 3 does it: $6000, $1B0 bytes per screen, 27 rows of 16 blocks. A block's four patterns come
; from a 1 KB table in ROM (upper left, lower left, upper right, lower right), its palette is the top two bits of its number.
; With DECOY = 1 the level drawn sits at $7000 instead and $6000 has another one, which must not be believed.
        .include "defs.inc"
CTRL    = $A0
MASK    = $18
SRC     = $6000 + $1000*DECOY
        .if THINGS
shadow  = $0480
        .else
shadow  = $0600                 ; 14 rows of 8 attribute bytes
        .endif
buf     = $0300                 ; 54 patterns
abuf    = $0340                 ; 14 attribute bytes
ids     = $0350                 ; 27 blocks (and a spare one)
        .include "common.inc"

bankreg:                        ; X = register, A = bank
        stx $8000
        sta $8001
        rts
board_init:
        lda #1
        sta $A000
        lda #$80
        sta $A001
        sta $E000
        ldx #5
:       lda firstbanks,x
        jsr bankreg
        dex
        bpl :-
        ldx #6
        lda #0
        jsr bankreg
        lda #SCREENS-1
        sta $22                 ; last screen of the level
        cli
        jmp sprite_palettes
firstbanks:
        .byte 0,2,12,13,14,15
sprites_init:
        ldx #3
:       lda spr,x
        sta $0204,x
        dex
        bpl :-
after_nmi:
        rts
spr:    .byte 99,$FF,0,252      ; 16 lines tall here

edges:  lda cam
        clc
        adc #255
        sta t
        lda camhi
        adc #0
        sta t+1
        jsr eighth
        sta colr
        lda cam
        clc
        adc #8
        sta t
        lda camhi
        adc #0
        sta t+1
        jsr eighth
        sta coll
        rts
move:   lda colr
        sta n
        lda coll
        sta tmp
        jsr add_dy
        jsr add_dx
        jsr edges
        lda dx
        bmi @left
        lda colr
        cmp n
        beq @no
        bne @go
@left:  lda coll
        cmp tmp
        beq @no
@go:    cmp #WIDTH
        bcs @no
        sta req
        jmp prep
@no:    rts

load:   lda lvl
        jsr copy_level
        .if ENDS                ; the first solid block of each palette
        lda #$40                ; "the player" stands near the start
        sta $90
        ldx #3
:       lda @solid,x
        sta $7E94,x
        dex
        bpl :-
        bmi :+
@solid: .byte $25,$50,$A0,$E2
:
        .endif
        .if THINGS
        jsr things_load
        .endif
        ldx #7                  ; tables: bank 1 for level 0, bank 2 for level 1
        ldy lvl
        iny
        tya
        jsr bankreg
        sty $070A
        jsr status_bar
        jsr edges
        lda coll
        beq @c0
        sec
        sbc #1
@c0:    sta n
@col:   lda n
        cmp #WIDTH
        bcs @end
        sta req
        jsr prep
        jsr upload
        lda n
        inc n
        cmp colr
        bne @col
@end:   rts

copy_level:                     ; level A to SRC; a decoy program puts the other one at $6000
        tax
        .if DECOY
        pha
        eor #1
        tax
        lda #$60
        jsr @go
        pla
        tax
        .endif
        lda #>SRC
@go:    sta ptr+1
        lda #0
        sta ptr
        sta aptr
        lda levels,x
        sta aptr+1
        ldx #11                 ; 2592 bytes, rounded up
        ldy #0
:       lda (aptr),y
        sta (ptr),y
        iny
        bne :-
        inc aptr+1
        inc ptr+1
        dex
        bne :-
        rts
levels: .byte $80,$90

status_bar:                     ; rows 24-29 of the lower table
        lda #CTRL
        sta $2000
        lda #$2B
        sta $2006
        lda #0
        sta $2006
        tax
:       txa
        .if BAR                 ; plain at the right edge only, like the real game
        and #31
        cmp #28
        txa
        bcc :+
        lda #$1F                ; (becomes $9F, a solid tile in this program)
:       .endif
        eor #$80
        sta $2007
        inx
        cpx #192
        .if BAR
        bne :--
        .else
        bne :-
        .endif
        lda #$2B
        sta $2006
        lda #$F0
        sta $2006
        ldx #16
        lda #$55
:       sta $2007
        dex
        bne :-
        rts

prep:   ; column `req` from cartridge RAM into buf and abuf
        lda req
        lsr
        tax                     ; block column
        lsr
        lsr
        lsr
        lsr
        tay
        txa
        and #15
        clc
        adc scrlo,y
        sta ptr
        lda scrhi,y
        adc #0
        sta ptr+1
        ldx #0
        ldy #0
@id:    lda (ptr),y
        sta ids,x
        lda ptr
        clc
        adc #16
        sta ptr
        bcc :+
        inc ptr+1
:       inx
        cpx #27
        bne @id
        lda #0
        sta ids+27
        ldy #0
        lda req
        lsr
        bcs @right
@l:     ldx ids,y
        lda $A000,x
        sta tmp
        lda $A100,x
        jsr @put
        bne @l
        beq @attr
@right: ldx ids,y
        lda $A200,x
        sta tmp
        lda $A300,x
        jsr @put
        bne @right
@attr:  ldx #0
@a1:    txa                     ; upper table: rows 0-14
        asl
        tay
        jsr @pair
        cpx #7
        bne :+
        and #$0F                ; row 15 isn't there
:       sta abuf,x
        inx
        cpx #8
        bne @a1
@a2:    txa                     ; lower table: rows 15-26
        asl
        tay
        dey
        jsr @pair
        sta abuf,x
        inx
        cpx #14
        bne @a2
        ldy #$33                ; keep the other half of each byte
        lda req
        and #2
        beq :+
        ldy #$CC
:       sty msk
        lda req
        and #31
        lsr
        lsr
        tax                     ; index into shadow, then + 8 per row
        ldy #0
@m:     lda abuf,y
        eor shadow,x
        and msk
        eor shadow,x
        sta shadow,x
        sta abuf,y
        txa
        clc
        adc #8
        tax
        iny
        cpy #14
        bne @m
        rts
@put:   pha
        tya
        asl
        tax
        pla
        sta buf+1,x
        lda tmp
        sta buf,x
        iny
        cpy #27
        rts
@pair:  lda ids,y               ; blocks y and y+1 -> an attribute byte
        rol
        rol
        rol
        and #3
        sta tmp
        lda ids+1,y
        rol
        rol
        rol
        and #3
        stx slot
        tax
        lda low,x
        asl
        asl
        asl
        asl
        ldx tmp
        ora low,x
        ldx slot
        rts
low:    .byte $00,$05,$0A,$0F
scrlo:  .repeat SCREENS, i
        .byte <(SRC + i*$1B0)
        .endrepeat
scrhi:  .repeat SCREENS, i
        .byte >(SRC + i*$1B0)
        .endrepeat

upload: lda req
        and #31
        sta slot
        lda #CTRL | 4
        sta $2000
        bit $2002
        lda #$20
        sta $2006
        lda slot
        sta $2006
        ldx #0
:       lda buf,x
        sta $2007
        lda buf+1,x
        sta $2007
        inx
        inx
        cpx #30
        bne :-
        lda #$28
        sta $2006
        lda slot
        sta $2006
:       lda buf,x
        sta $2007
        lda buf+1,x
        sta $2007
        inx
        inx
        cpx #54
        bne :-
        lda slot
        lsr
        lsr
        ora #$C0
        tax
        ldy #0
@hi:    lda #$23
        sta $2006
        stx $2006
        lda abuf,y
        sta $2007
        txa
        clc
        adc #8
        tax
        iny
        cpy #8
        bne @hi
        txa
        ora #$C0
        tax
@lo:    lda #$2B
        sta $2006
        stx $2006
        lda abuf,y
        sta $2007
        txa
        clc
        adc #8
        tax
        iny
        cpy #14
        bne @lo
        rts

show:   ldx #0                  ; graphics: two sets that swap every 16 frames
        stx $8000
        lda frame
        and #$10
        lsr
        lsr
        sta $8001
        inx
        stx $8000
        ora #2
        sta $8001
        lda #192
        sta $C000
        sta $C001
        sta $E000
        sta $E001
        bit $2002
        lda cam
        sta $2005
        lda camy
        sta $2005
        lda #CTRL
        sta $2000
        lda #MASK
        sta $2001
        rts

        .if BLANK
irq:    pha                     ; the way and the timing of the real game: picture off for about a line, so that it comes back
        txa                     ; sometimes just before line 194 begins and sometimes just after
        pha
        sta $E000
        ldx #23
:       dex
        bne :-
        stx $2001
        lda #$0B
        sta $2006
        stx $2006
        stx $8000
        lda #8
        sta $8001
        inx
        stx $8000
        lda #10
        sta $8001
        ldx #12
:       dex
        bne :-
        nop
        lda #MASK
        sta $2001
        lda #CTRL
        sta $2000
        bit $00
        lda $2002
        lda #0
        sta $2005
        lda #$EF
        sta $2005
        pla
        tax
        pla
        rti
        .else
irq:    pha
        txa
        pha
        sta $E000
        ldx #13                 ; the last writes land between line 192 and 193
:       dex
        bne :-
        stx $8000
        inx
        bit $2002
        lda #$1B                ; row 24 of the lower table, line 1 of it
        sta $2006
        lda #193
        sta $2005
        lda #0
        sta $2005
        sta $2006
        lda #8
        sta $8001
        stx $8000
        lda #10
        sta $8001
        pla
        tax
        pla
        rti
        .endif
        .if THINGS
        .include "things.inc"
        .endif
        .include "data.inc"
        .segment "VECTORS"
        .addr nmi, reset, irq
