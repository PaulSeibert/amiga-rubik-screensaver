; blitfill.s - the classic blitter polygon fill: the full-screen (4 plane) renderer's filler
; on a 68000 (render.c: render_blitter_init), and the `rubik BENCH` comparison with fill.s.
;
; Per quad (all four vertices inside the buffer, at least two rows tall; otherwise it returns 1
; and the CPU filler does it):
;   1. each non-horizontal edge, top to bottom, as a blitter line into the scratch plane:
;      XOR (minterm $4A), SING (one dot per row), the first dot written to a dummy word
;      (BLTDPT = dummy, BLTCPT = the plane: the blitter writes its first dot to BLTDPT), so an
;      edge owns rows (ytop, ybottom] and every row gets an even number of dots;
;   2. area fill of the bounding box (descending, inclusive fill), scratch -> scratch;
;   3. per destination plane, a masked copy of the bounding box: D = A|C (pen bit 1),
;      ~A&C (0), or AB|~AC with B = a checkerboard plane ($AAAA/$5555 rows; the row phase is
;      picked by starting B one row lower);
;   4. clear the scratch bounding box (D only), so the next quad starts on zeros.
; The CPU waits for the blitter before each blit. Everything is computed before the first
; wait, so that part overlaps the previous quad's last blit; with flags bit 0 clear it also
; returns without waiting for the last blit (the caller's next work overlaps it).
;
; int blit_quad(const short *x a0, const short *y a1, const UWORD *pw a2, BlitCfg *c a3)
;   pw = pattern words of row parity 0, one per plane. Returns 0 = queued, 1 = not handled.

; BlitCfg (src/render.h)
CF_PLANES equ   0
CF_SCR  equ     16
CF_PAT  equ     20
CF_DUMMY equ    24
CF_CUST equ     28
CF_ROWT equ     32
CF_BPR  equ     36
CF_W    equ     40
CF_H    equ     44
CF_DEPTH equ    48
CF_FLAGS equ    52
CF_WAITS equ    56

; custom chip registers
DMACONR equ     $002
BLTCON0 equ     $040
BLTCON1 equ     $042
BLTAFWM equ     $044
BLTCPT  equ     $048
BLTBPT  equ     $04C
BLTAPT  equ     $050
BLTDPT  equ     $054
BLTSIZE equ     $058
BLTCMOD equ     $060
BLTBMOD equ     $062
BLTAMOD equ     $064
BLTDMOD equ     $066
BLTBDAT equ     $072
BLTADAT equ     $074

; work area (a6): 4 line records of 16 bytes, then the quad's box
; line record: +0 BLTCPT.l, +4 BLTCON0.w, +6 BLTCON1.w, +8 BLTAPTL.w, +10 BLTBMOD.w,
;              +12 BLTAMOD.w, +14 BLTSIZE.w
W_PW    equ     64              ; pattern words (long)
W_OFF   equ     68              ; byte offset of the box's first word (long)
W_FOFF  equ     72              ; ... and of its last word (long)
W_X0    equ     76
W_X1    equ     78
W_Y0    equ     80
W_Y1    equ     82
W_SIZE  equ     84              ; BLTSIZE of the box
W_MOD   equ     86              ; modulo of the box
W_YS    equ     88              ; the four y values, the top vertices one row higher

        section .text,code
        xdef    _blit_quad

WAITB   macro                           ; wait until the blitter is idle, counting polls
        tst.b   DMACONR(a5)             ; (early Agnus: the first read can be early)
.w\@:   btst    #6,DMACONR(a5)          ; BBUSY = bit 14 = bit 6 of the high byte
        beq.s   .d\@
        addq.l  #1,CF_WAITS(a4)
        bra.s   .w\@
.d\@:
        endm

UPTOP   macro                           ; \1 = a y; d4 = ymin: (a1)+ = y, or y - 1 on the top row
        cmp.w   d4,\1
        bne.s   .u\@
        subq.w  #1,\1
.u\@:   move.w  \1,(a1)+
        endm

; one edge from vertex \1 to vertex \2 (byte offsets into x[] / y[]) -> a line record at (a3)+
LINE    macro
        move.w  \1(a0),d0               ; xa
        move.w  \1(a1),d1               ; ya
        move.w  \2(a0),d2               ; xb
        move.w  \2(a1),d3               ; yb
        cmp.w   d1,d3
        beq     .z\@                    ; horizontal: no dots
        bgt.s   .t\@
        exg     d0,d2                   ; draw it top to bottom
        exg     d1,d3
.t\@:   sub.w   d1,d3                   ; dy > 0
        sub.w   d0,d2                   ; dx
        moveq   #0,d6
        move.w  d1,d6
        add.w   d6,d6
        move.w  0(a2,d6.w),d6           ; row offset of ya
        move.w  d0,d5
        lsr.w   #3,d5
        and.w   #$FFFE,d5
        add.w   d5,d6
        add.l   CF_SCR(a4),d6
        move.l  d6,(a3)+                ; BLTCPT: the word holding the start dot
        move.w  d0,d4
        and.w   #15,d4
        ror.w   #4,d4                   ; start bit << 12
        move.w  d4,d5
        or.w    #$0B4A,d5               ; A C D, D = A xor C
        move.w  d5,(a3)+                ; BLTCON0
        tst.w   d2
        bpl.s   .r\@
        neg.w   d2
        moveq   #8,d5                   ; going left: y-major SUL, x-major AUL
        moveq   #4,d7
        bra.s   .o\@
.r\@:   moveq   #0,d5
        moveq   #0,d7
.o\@:   cmp.w   d2,d3                   ; dy >= |dx|: y-major, long = dy, short = |dx|
        bge.s   .c\@
        move.w  d7,d5
        or.w    #16,d5                  ; x-major: SUD, long = |dx|, short = dy
        exg     d2,d3
.c\@:   or.w    #3,d5                   ; SING | LINE
        or.w    d4,d5                   ; texture shift = start bit
        add.w   d2,d2
        add.w   d2,d2                   ; 4 * short = BLTBMOD
        move.w  d3,d6
        add.w   d6,d6                   ; 2 * long
        move.w  d2,d7
        sub.w   d6,d7                   ; 4 short - 2 long = BLTAPTL
        bpl.s   .p\@
        or.w    #$40,d5                 ; SIGN
.p\@:   move.w  d5,(a3)+                ; BLTCON1
        move.w  d7,(a3)+                ; BLTAPTL
        sub.w   d6,d7                   ; 4 short - 4 long = BLTAMOD
        move.w  d2,(a3)+                ; BLTBMOD
        move.w  d7,(a3)+                ; BLTAMOD
        addq.w  #1,d3
        lsl.w   #6,d3
        addq.w  #2,d3
        move.w  d3,(a3)+                ; BLTSIZE: long + 1 dots, width 2
.z\@:
        endm

_blit_quad:
        movem.l d2-d7/a2-a6,-(sp)
        move.l  a3,a4
        lea     bwork,a6
        move.l  a2,W_PW(a6)
        ; all four vertices inside the buffer (unsigned compares also catch negatives)
        movem.w (a0),d0-d3
        move.w  CF_W+2(a4),d4
        cmp.w   d4,d0
        bhs     .no
        cmp.w   d4,d1
        bhs     .no
        cmp.w   d4,d2
        bhs     .no
        cmp.w   d4,d3
        bhs     .no
        move.w  d0,d4                   ; xmin / xmax
        move.w  d0,d5
        cmp.w   d1,d4
        ble.s   .a1
        move.w  d1,d4
.a1:    cmp.w   d1,d5
        bge.s   .a2
        move.w  d1,d5
.a2:    cmp.w   d2,d4
        ble.s   .a3
        move.w  d2,d4
.a3:    cmp.w   d2,d5
        bge.s   .a4
        move.w  d2,d5
.a4:    cmp.w   d3,d4
        ble.s   .a5
        move.w  d3,d4
.a5:    cmp.w   d3,d5
        bge.s   .a6
        move.w  d3,d5
.a6:    move.w  d4,W_X0(a6)
        move.w  d5,W_X1(a6)
        movem.w (a1),d0-d3
        move.w  CF_H+2(a4),d4
        cmp.w   d4,d0
        bhs     .no
        cmp.w   d4,d1
        bhs     .no
        cmp.w   d4,d2
        bhs     .no
        cmp.w   d4,d3
        bhs     .no
        move.w  d0,d4                   ; ymin / ymax
        move.w  d0,d5
        cmp.w   d1,d4
        ble.s   .b1
        move.w  d1,d4
.b1:    cmp.w   d1,d5
        bge.s   .b2
        move.w  d1,d5
.b2:    cmp.w   d2,d4
        ble.s   .b3
        move.w  d2,d4
.b3:    cmp.w   d2,d5
        bge.s   .b4
        move.w  d2,d5
.b4:    cmp.w   d3,d4
        ble.s   .b5
        move.w  d3,d4
.b5:    cmp.w   d3,d5
        bge.s   .b6
        move.w  d3,d5
.b6:    cmp.w   d4,d5
        beq     .no                     ; one row: the CPU filler's job
        tst.w   d4
        beq     .no                     ; touches row 0: no row above for the extra top row (CPU)
        move.w  d4,W_Y0(a6)
        move.w  d5,W_Y1(a6)
        ; An edge owns the rows (ytop, ybottom], so a quad would lose its top row, which the CPU
        ; filler draws. The vertices on the top row move up one row for the edges: they then own
        ; rows ymin..ymax (each edge's first dot, on row ymin-1, goes to the dummy word).
        lea     W_YS(a6),a1
        UPTOP   d0
        UPTOP   d1
        UPTOP   d2
        UPTOP   d3
        lea     W_YS(a6),a1

        ; the edges
        move.l  CF_ROWT(a4),a2
        move.l  a6,a3
        LINE    0,2
        LINE    2,4
        LINE    4,6
        LINE    6,0

        ; the box: words wl..wr, rows ymin..ymax
        move.w  W_X0(a6),d0
        lsr.w   #4,d0                   ; wl
        move.w  W_X1(a6),d2
        lsr.w   #4,d2                   ; wr
        move.w  d2,d4
        sub.w   d0,d4
        addq.w  #1,d4                   ; words
        move.w  W_Y1(a6),d3
        move.w  d3,d5
        sub.w   W_Y0(a6),d5
        addq.w  #1,d5                   ; rows
        lsl.w   #6,d5
        or.w    d4,d5
        move.w  d5,W_SIZE(a6)
        move.w  CF_BPR+2(a4),d5
        sub.w   d4,d5
        sub.w   d4,d5
        move.w  d5,W_MOD(a6)
        moveq   #0,d6
        move.w  W_Y0(a6),d6
        add.w   d6,d6
        move.w  0(a2,d6.w),d6
        add.w   d0,d6
        add.w   d0,d6
        move.l  d6,W_OFF(a6)
        moveq   #0,d6
        move.w  d3,d6
        add.w   d6,d6
        move.w  0(a2,d6.w),d6
        add.w   d2,d6
        add.w   d2,d6
        move.l  d6,W_FOFF(a6)

        ; ---- the blits
        move.l  CF_CUST(a4),a5
        move.l  CF_DUMMY(a4),d7
        move.l  a6,a2                   ; line records
        WAITB                           ; the previous quad's last blit
        moveq   #-1,d0
        move.l  d0,BLTAFWM(a5)          ; both masks
        move.w  #$8000,BLTADAT(a5)
        move.w  d0,BLTBDAT(a5)          ; line texture: solid
        move.w  CF_BPR+2(a4),d0
        move.w  d0,BLTCMOD(a5)
        move.w  d0,BLTDMOD(a5)
.ln:    cmp.l   a3,a2
        bhs.s   .fill
        WAITB
        move.l  (a2)+,BLTCPT(a5)
        move.l  d7,BLTDPT(a5)           ; first dot -> dummy
        move.l  (a2)+,BLTCON0(a5)       ; BLTCON0 + BLTCON1
        move.w  (a2)+,BLTAPT+2(a5)
        move.l  (a2)+,BLTBMOD(a5)       ; BLTBMOD + BLTAMOD
        move.w  (a2)+,BLTSIZE(a5)
        bra.s   .ln

.fill:  move.l  CF_SCR(a4),d0
        add.l   W_FOFF(a6),d0           ; descending: from the last word
        move.w  W_MOD(a6),d1
        WAITB
        move.l  #$09F0000A,BLTCON0(a5)  ; A D, D = A; DESC + inclusive fill
        move.l  d0,BLTAPT(a5)
        move.l  d0,BLTDPT(a5)
        move.w  d1,BLTAMOD(a5)
        move.w  d1,BLTDMOD(a5)
        move.w  W_SIZE(a6),BLTSIZE(a5)

        ; masked copy into each plane
        move.l  W_OFF(a6),d6
        move.l  CF_SCR(a4),d5
        add.l   d6,d5                   ; A: the filled shape
        move.l  W_PW(a6),a1
        lea     CF_PLANES(a4),a0
        move.w  CF_DEPTH+2(a4),d4
        subq.w  #1,d4
.cp:    move.w  (a1)+,d0                ; this plane's pattern on even rows
        move.l  (a0)+,d2
        add.l   d6,d2                   ; C and D
        WAITB
        move.l  d5,BLTAPT(a5)
        move.l  d2,BLTCPT(a5)
        move.l  d2,BLTDPT(a5)
        move.w  d1,BLTCMOD(a5)
        move.w  d1,BLTAMOD(a5)
        move.w  d1,BLTDMOD(a5)
        tst.w   d0
        beq.s   .clr
        cmp.w   #$FFFF,d0
        beq.s   .set
        move.l  CF_PAT(a4),d3           ; checker: B = the pattern plane, phase by row
        add.l   d6,d3
        cmp.w   #$AAAA,d0
        beq.s   .ph
        add.l   CF_BPR(a4),d3
.ph:    move.l  d3,BLTBPT(a5)
        move.w  d1,BLTBMOD(a5)
        move.l  #$0FCA0000,BLTCON0(a5)  ; A B C D, D = AB + ~AC
        bra.s   .go
.clr:   move.l  #$0B0A0000,BLTCON0(a5)  ; A C D, D = ~A C
        bra.s   .go
.set:   move.l  #$0BFA0000,BLTCON0(a5)  ; A C D, D = A + C
.go:    move.w  W_SIZE(a6),BLTSIZE(a5)
        dbra    d4,.cp

        ; clear the scratch box for the next quad
        WAITB
        move.l  #$01000000,BLTCON0(a5)  ; D only, D = 0
        move.l  d5,BLTDPT(a5)
        move.w  d1,BLTDMOD(a5)
        move.w  W_SIZE(a6),BLTSIZE(a5)
        btst    #0,CF_FLAGS+3(a4)
        beq.s   .ok
        WAITB
.ok:    moveq   #0,d0
        movem.l (sp)+,d2-d7/a2-a6
        rts
.no:    moveq   #1,d0
        movem.l (sp)+,d2-d7/a2-a6
        rts

        section .bss,bss
bwork:  ds.b    96
