; fill.s - Rubik's convex quad filler in 68000 assembly (vasm, Motorola syntax).
;
; Gives the same pixels as fill_quad_c() in render.c (the C version stays as the reference
; and as the fallback), several times faster on a 7 MHz 68000:
;   - no xl[]/xr[] arrays: the quad is split at its top and bottom vertex into two edge
;     chains, each walked by one DDA in a register. The DDA is the C version's 24.8 value
;     shifted left by 11, so its high word is 8*x + 0..7 and `and.w #-8` gives the table
;     index 8*x (16.16 needs no shift to read the integer part);
;   - rows between vertex rows run in a register-only loop; a vertex row (an "event")
;     merges in the x of the vertex there and switches that chain to its next edge;
;   - the four edge steps are computed once per quad, straight-line;
;   - one table lookup per edge end gives word offset and edge mask; two planes are written
;     together, word by word, with a computed jump into unrolled moves for the inner words;
;   - pattern longs hold both row parities (low word = this row), `swap` per row;
;   - per quad, the common case (all four vertices on different rows, inside the buffer
;     vertically) takes a straight-line fast path: it knows the chain shapes from where the
;     bottom vertex sits, so it builds "rows, event, rows, event, rows" and calls a plain row
;     loop three times. One-row quads (points, lines) take their own short path. The rest
;     (clipped at the top or bottom, shared rows, horizontal edges) take the generic path,
;     which walks the chains event by event.
; Measured on WinUAE A500 KS1.3 (rubik BENCH, 272x136x2): fills 3.4x faster mid-twist, 3.8x at
; rest; the filler alone 3.1x (16-row sticker) to 3.9x (126-row face), 1.8x on a 4-row quad.
;
; Exactness, in terms of the C version: per row the C filler takes the min and max of every
; edge's DDA value on that row (an edge starts at x_upper + 1/2 and steps by
; (dx*recip[dy])>>7 in 24.8) and of both ends of horizontal edges. On a y-monotone quad a
; row strictly between vertex rows is crossed by one edge of each chain, and a vertex row
; also gets the x of each vertex on it, except a bottom vertex whose two edges both end in
; it. The top row needs no merge when at most two vertices are on it (the chains start at
; them), the bottom row only when a horizontal edge lies on it. Quads this routine leaves to
; the C version (returns 1): coordinates outside -1024..1023, taller than 256 rows (the C
; version clamps dy there), or not y-monotone (the vertex opposite the top one is above
; both of its neighbours: concave or twisted quads).
;
; Calls (bebbo GCC register arguments, see render.c):
;   int  fill_setup(UBYTE **planes a0, const short *recip a1, long bpr d0, long w d1, long h d2,
;                   long depth d3)                              -> 1 = ok, 0 = not usable
;   int  fill_quad_asm(const short *x a0, const short *y a1, const UWORD *pw a2)
;                                  -> 0 = done (drawn or nothing to draw), 1 = use the C filler
; pw = cf->pw[t]: 8 words, [row parity][plane].

MAXW    equ     320             ; widest buffer (unrolled inner-word moves below cover it)

; ---- per-vertex tables, 4 bytes per vertex, indexed by 4*i: within d8(a6,Xn) reach ----
VY      equ     -16             ; y (word)
X8      equ     -32             ; 8*x (word)
EVR     equ     -48             ; row of the event at this vertex: y, but ymax+1 for a bottom
                                ;   vertex when the bottom row needs no merge (word)
SA      equ     -64             ; step of the edge i -> i+1 when it goes down (long)
SB      equ     -80             ; step of the edge i -> i-1 when it goes down (long)
VX      equ     -96             ; x (word)
; ---- variables ----
V_IA    equ     -98             ; chain A (forward): 4 * index of the lower vertex of its edge
V_IB    equ     -100            ; chain B (backward)
V_YLOA  equ     -102            ; event row of that vertex
V_YLOB  equ     -104
V_EVY   equ     -106            ; row of the next event
V_YE1   equ     -108            ; row where the row loop ends
V_YMIN  equ     -110
V_YMAX  equ     -112
V_YS    equ     -114            ; first row drawn: max(ymin, 0)
V_T     equ     -116            ; 4 * index of the top vertex
V_CLIP  equ     -118            ; 1: some x may lie outside 0..w-1
V_GRP   equ     -120            ; first plane of the next plane group
V_BOT   equ     -122            ; 1: the bottom row is drawn here, after the row loop
V_TOP   equ     -124            ; 1: the top row is drawn here, before the row loop
V_BOTL  equ     -126            ; 8 * min / max x of the vertices on the bottom row
V_BOTR  equ     -128
V_TOPL  equ     -130            ; 8 * min / max x of the vertices on the top row
V_TOPR  equ     -132
V_W8    equ     -134            ; 8 * (w - 1)
V_W     equ     -136
V_H     equ     -138
V_DEPTH equ     -140
V_XFA   equ     -144            ; chain A's DDA on the first row of the loop (long)
V_XFB   equ     -148
V_SLA   equ     -152            ; and its step
V_SLB   equ     -156
V_IA0   equ     -158            ; chain state on the first row of the loop, for each group
V_IB0   equ     -160
V_YLOA0 equ     -162
V_YLOB0 equ     -164
V_Y0    equ     -166            ; first row of the row loop
V_PW    equ     -170            ; pattern words (long)
V_DELTA equ     -174            ; second plane of a pair minus the first (long)
V_BPR   equ     -178            ; bytes per row (long)
V_RECIP equ     -182            ; render.c's recip[] (long)
V_ROWOFF equ    -186            ; V_Y0 * bpr (long)
V_PLANES equ    -202            ; 4 plane pointers
; ---- the fast path's program: rows, event, rows, event, rows ----
F_XF0   equ     -206            ; both DDAs on the top row (long)
F_SLA   equ     -210            ; first steps of chain A / B (long)
F_SLB   equ     -214
F_N1    equ     -216            ; rows before event 1, between the events, after event 2
F_N2    equ     -218
F_N3    equ     -220
F_E1C   equ     -222            ; event 1: 0 = chain A switches, 1 = chain B
F_E1Y   equ     -224            ;   its row
F_E1X8  equ     -226            ;   8 * x of the vertex there
F_E1XF  equ     -230            ;   the chain's DDA a row below it (long)
F_E1SL  equ     -234            ;   and its new step (long)
F_E2C   equ     -236            ; event 2, the same
F_E2Y   equ     -238
F_E2X8  equ     -240
F_E2XF  equ     -244
F_E2SL  equ     -248
V_LROW  equ     -252            ; row loop of this plane group: DDA rows (long)
V_LSP   equ     -256            ;   and its entry for one row with d4/d5 given (long)
VARSIZE equ     256

        section .text,code

        xdef    _fill_setup
        xdef    _fill_quad_asm
        xdef    _fill_planes

; ---------------------------------------------------------------- span writers
; In: d4 = 8*L, d5 = 8*R (0 <= L <= R <= w-1), a0 = row of the (first) plane, d2 (d3) =
; pattern of this row in the low word. Uses d4-d6, a1 (a2). xtab entry at 8*x: LM.w, b.w,
; RM.w, b.w (b = byte offset of the word holding x). Each write: old ^ ((old ^ pat) & mask).

SPAN2   macro
        move.l  0(a6,d4.w),d4           ; LM : b0
        move.l  4(a6,d5.w),d5           ; RM : b1
        lea     0(a0,d4.w),a1
        move.l  a1,a2
        adda.l  V_DELTA(a6),a2
        sub.w   d4,d5                   ; bytes from the first word to the last
        bne     .m\@
        swap    d4
        swap    d5
        and.w   d5,d4                   ; one word: both masks
        move.w  (a1),d6
        eor.w   d2,d6
        and.w   d4,d6
        eor.w   d6,(a1)
        move.w  (a2),d6
        eor.w   d3,d6
        and.w   d4,d6
        eor.w   d6,(a2)
        bra     .d\@
.m\@:
        swap    d4
        move.w  (a1),d6
        eor.w   d2,d6
        and.w   d4,d6
        eor.w   d6,(a1)+
        move.w  (a2),d6
        eor.w   d3,d6
        and.w   d4,d6
        eor.w   d6,(a2)+
        move.w  d5,d6                   ; inner words = d5/2 - 1, 4 bytes of code each
        add.w   d6,d6
        neg.w   d6
        jmp     (.e\@+4,pc,d6.w)
        rept    MAXW/16-1
        move.w  d2,(a1)+
        move.w  d3,(a2)+
        endr
.e\@:
        swap    d5
        move.w  (a1),d6
        eor.w   d2,d6
        and.w   d5,d6
        eor.w   d6,(a1)
        move.w  (a2),d6
        eor.w   d3,d6
        and.w   d5,d6
        eor.w   d6,(a2)
.d\@:
        endm

SPAN1   macro
        move.l  0(a6,d4.w),d4
        move.l  4(a6,d5.w),d5
        lea     0(a0,d4.w),a1
        sub.w   d4,d5
        bne     .m\@
        swap    d4
        swap    d5
        and.w   d5,d4
        move.w  (a1),d6
        eor.w   d2,d6
        and.w   d4,d6
        eor.w   d6,(a1)
        bra     .d\@
.m\@:
        swap    d4
        move.w  (a1),d6
        eor.w   d2,d6
        and.w   d4,d6
        eor.w   d6,(a1)+
        move.w  d5,d6                   ; inner words = d5/2 - 1, 2 bytes of code each
        neg.w   d6
        jmp     (.e\@+2,pc,d6.w)
        rept    MAXW/16-1
        move.w  d2,(a1)+
        endr
.e\@:
        swap    d5
        move.w  (a1),d6
        eor.w   d2,d6
        and.w   d5,d6
        eor.w   d6,(a1)
.d\@:
        endm

; ---------------------------------------------------------------- chain switch at an event
; The chain's edge ends on this row (d6 = y): merge the x of its lower vertex (and of the
; vertices joined to it by horizontal edges) into d4/d5, then start the next edge there.
; \1 = addq / subq (direction), \2 = DDA register, \3 = step register, \4 = SA / SB,
; \5 = V_Ix, \6 = V_YLOx. Uses d7, a1.
SWITCH  macro
        move.w  \5(a6),d7               ; 4i
.s\@:
        move.w  X8(a6,d7.w),\2
        cmp.w   \2,d4
        ble     .s1\@
        move.w  \2,d4
.s1\@:
        cmp.w   \2,d5
        bge     .s2\@
        move.w  \2,d5
.s2\@:
        move.w  d7,a1                   ; 4i
        \1.w    #4,d7
        and.w   #12,d7                  ; 4j
        cmp.w   VY(a6,d7.w),d6
        beq     .s\@                    ; horizontal edge: its far end is on this row too
        move.w  d7,\5(a6)
        move.w  EVR(a6,d7.w),\6(a6)
        move.w  a1,d7
        move.l  \4(a6,d7.w),\3          ; step of the edge from i
        addq.w  #4,\2                   ; DDA start: (8 x_i + 4) << 16
        swap    \2
        clr.w   \2
        endm

; ---------------------------------------------------------------- the row loop
; Draws rows V_Y0 .. V_YE1-1 of one plane group. Registers: d0/d1 = DDA of chain A/B,
; d2/d3 = patterns, a0 = row, a3 = bpr, a4/a5 = DDA steps, d7 = rows before the next event
; minus 1 (-1: the first row is an event). \1 = span macro, \2 = 1: clip x, \3 = 1: two
; planes. Returns (rts) with the DDAs d0/d1 on row V_YE1.
ROWLOOP macro
        tst.w   d7
        bmi     .ev\@
.row\@:
        move.l  d0,d4
        swap    d4
        move.l  d1,d5
        swap    d5
        cmp.w   d4,d5
        bge     .o\@
        exg     d4,d5
.o\@:
        and.w   #-8,d4
        and.w   #-8,d5
.sp\@:
        if \2
        tst.w   d4
        bpl     .c1\@
        moveq   #0,d4
.c1\@:
        cmp.w   V_W8(a6),d5
        ble     .c2\@
        move.w  V_W8(a6),d5
.c2\@:
        cmp.w   d4,d5
        blt     .nx\@
        endif
        \1
.nx\@:
        swap    d2
        if \3
        swap    d3
        endif
        add.l   a4,d0
        add.l   a5,d1
        adda.l  a3,a0
        dbra    d7,.row\@
; event: a vertex row of chain A or B, or the end
.ev\@:
        move.w  V_EVY(a6),d6
        cmp.w   V_YE1(a6),d6
        beq     .x\@
        move.l  d0,d4
        swap    d4
        move.l  d1,d5
        swap    d5
        cmp.w   d4,d5
        bge     .eo\@
        exg     d4,d5
.eo\@:
        and.w   #-8,d4
        and.w   #-8,d5
        cmp.w   V_YLOA(a6),d6
        bne     .na\@
        SWITCH  addq,d0,a4,SA,V_IA,V_YLOA
.na\@:
        cmp.w   V_YLOB(a6),d6
        bne     .ne\@
        SWITCH  subq,d1,a5,SB,V_IB,V_YLOB
.ne\@:
        move.w  V_YLOA(a6),d7           ; next event: min(yloA, yloB, loop end)
        cmp.w   V_YLOB(a6),d7
        ble     .n1\@
        move.w  V_YLOB(a6),d7
.n1\@:
        cmp.w   V_YE1(a6),d7
        ble     .nk\@
        move.w  V_YE1(a6),d7
.nk\@:
        move.w  d7,V_EVY(a6)
        sub.w   d6,d7
        subq.w  #1,d7                   ; plain rows before it, minus 1
        bra     .sp\@
.x\@:
        rts
        endm

loop2n: ROWLOOP SPAN2,0,1
loop2c: ROWLOOP SPAN2,1,1
loop1n: ROWLOOP SPAN1,0,0
loop1c: ROWLOOP SPAN1,1,0

; ---------------------------------------------------------------- plain row loops (fast path)
; d7 + 1 rows, then rts. Entry \4r: L/R from the DDAs; entry \4s: d4/d5 given (8x, masked).
; Same registers as ROWLOOP; keeps d0-d3/a0/a3-a5 as the state for the next call.
DLOOP   macro
\4r:
        move.l  d0,d4
        swap    d4
        move.l  d1,d5
        swap    d5
        cmp.w   d4,d5
        bge     .o\@
        exg     d4,d5
.o\@:
        and.w   #-8,d4
        and.w   #-8,d5
\4s:
        if \2
        tst.w   d4
        bpl     .c1\@
        moveq   #0,d4
.c1\@:
        cmp.w   V_W8(a6),d5
        ble     .c2\@
        move.w  V_W8(a6),d5
.c2\@:
        cmp.w   d4,d5
        blt     .nx\@
        endif
        \1
.nx\@:
        swap    d2
        if \3
        swap    d3
        endif
        add.l   a4,d0
        add.l   a5,d1
        adda.l  a3,a0
        dbra    d7,\4r
        rts
        endm

        DLOOP   SPAN2,0,1,f2n
        DLOOP   SPAN2,1,1,f2c
        DLOOP   SPAN1,0,0,f1n
        DLOOP   SPAN1,1,0,f1c

; ---------------------------------------------------------------- one span, all planes
; In: d4 = L, d5 = R (x, unclipped), d6 = row (0..h-1). Uses d0-d7, a0-a2.
onespan:
        tst.w   d4
        bpl     .1
        moveq   #0,d4
.1:     move.w  V_W(a6),d7
        subq.w  #1,d7
        cmp.w   d7,d5
        ble     .2
        move.w  d7,d5
.2:     cmp.w   d4,d5
        blt     .x
        lsl.w   #3,d4
        lsl.w   #3,d5
        move.l  0(a6,d4.w),d4           ; LM : b0
        move.l  4(a6,d5.w),d5           ; RM : b1
        move.w  d6,d0
        mulu.w  V_BPR+2(a6),d0
        add.w   d4,d0                   ; byte offset of the first word in a plane
        ext.l   d0                      ; (fill_setup: a plane is < 32 KB)
        sub.w   d4,d5                   ; bytes to the last word
        swap    d4                      ; LM
        move.l  d5,d1
        swap    d1                      ; RM
        tst.w   d5
        bne     .3
        and.w   d1,d4                   ; one word: both masks
.3:     move.l  V_PW(a6),a2
        and.w   #1,d6
        lsl.w   #3,d6
        adda.w  d6,a2                   ; patterns of this row's parity
        lea     V_PLANES(a6),a0
        move.w  V_DEPTH(a6),d7
        subq.w  #1,d7
.p:     move.l  (a0)+,a1
        adda.l  d0,a1
        move.w  (a2)+,d2                ; pattern
        move.w  (a1),d6
        eor.w   d2,d6
        and.w   d4,d6
        tst.w   d5
        bne     .4
        eor.w   d6,(a1)
        bra     .n
.4:     eor.w   d6,(a1)+
        move.w  d5,d3
        lsr.w   #1,d3
        subq.w  #2,d3                   ; inner words - 1
        bmi     .6
.5:     move.w  d2,(a1)+
        dbra    d3,.5
.6:     move.w  (a1),d6
        eor.w   d2,d6
        and.w   d1,d6
        eor.w   d6,(a1)
.n:     dbra    d7,.p
.x:     rts

; ---------------------------------------------------------------- fast path helpers
; step of the edge from vertex \1 down to vertex \2 (4i registers) -> d4. Uses d5, a5 = recip.
SLOPE   macro
        move.w  VY(a6,\2.w),d4
        sub.w   VY(a6,\1.w),d4          ; dy (1..255)
        add.w   d4,d4
        move.w  0(a5,d4.w),d4           ; recip[dy]
        move.w  VX(a6,\2.w),d5
        sub.w   VX(a6,\1.w),d5          ; dx
        muls.w  d5,d4
        and.w   #$FF80,d4               ; ((dx * recip) >> 7) << 11
        lsl.l   #4,d4
        endm

; event at vertex \3 (chain \2: 0 = A, 1 = B), whose next edge goes down to vertex \4
EVSET   macro                           ; \1 = F_E1 / F_E2
        move.w  #\2,\1C(a6)
        move.w  VY(a6,\3.w),\1Y(a6)
        SLOPE   \3,\4
        move.l  d4,\1SL(a6)
        move.w  VX(a6,\3.w),d5
        lsl.w   #3,d5
        move.w  d5,\1X8(a6)
        addq.w  #4,d5                   ; DDA at the vertex: (8x + 4) << 16, plus a step
        swap    d5
        clr.w   d5
        add.l   d4,d5
        move.l  d5,\1XF(a6)
        endm

; draw the event row (the DDAs and the vertex x), then switch the chain to its next edge
FEVENT  macro                           ; \1 = F_E1 / F_E2
        move.l  d0,d4
        swap    d4
        move.l  d1,d5
        swap    d5
        cmp.w   d4,d5
        bge     .o\@
        exg     d4,d5
.o\@:   and.w   #-8,d4
        and.w   #-8,d5
        move.w  \1X8(a6),d6
        cmp.w   d6,d4
        ble     .l\@
        move.w  d6,d4
.l\@:   cmp.w   d6,d5
        bge     .r\@
        move.w  d6,d5
.r\@:   moveq   #0,d7
        move.l  V_LSP(a6),a1
        jsr     (a1)
        tst.w   \1C(a6)
        bne     .b\@
        move.l  \1XF(a6),d0
        move.l  \1SL(a6),a4
        bra     .e\@
.b\@:   move.l  \1XF(a6),d1
        move.l  \1SL(a6),a5
.e\@:
        endm

; ---------------------------------------------------------------- fill_quad_asm
_fill_quad_asm:
        movem.l d2-d7/a2-a6,-(sp)
        lea     xtab,a6
        move.l  a2,V_PW(a6)
        movem.w (a1),d0-d3              ; y0..y3
        move.w  d0,d4                   ; ymin
        move.w  d0,d5                   ; ymax
        moveq   #0,d6                   ; 4 * index of the (first) top vertex
        moveq   #0,d7                   ; 4 * index of the (first) bottom vertex
        cmp.w   d4,d1
        bge     .t1
        move.w  d1,d4
        moveq   #4,d6
.t1:    cmp.w   d5,d1
        ble     .u1
        move.w  d1,d5
        moveq   #4,d7
.u1:    cmp.w   d4,d2
        bge     .t2
        move.w  d2,d4
        moveq   #8,d6
.t2:    cmp.w   d5,d2
        ble     .u2
        move.w  d2,d5
        moveq   #8,d7
.u2:    cmp.w   d4,d3
        bge     .t3
        move.w  d3,d4
        moveq   #12,d6
.t3:    cmp.w   d5,d3
        ble     .u3
        move.w  d3,d5
        moveq   #12,d7
.u3:    tst.w   d5
        bmi     .done                   ; all above the buffer
        cmp.w   V_H(a6),d4
        bge     .done                   ; all below
        cmp.w   d4,d5
        beq     .onerow
        move.w  d0,VY(a6)
        move.w  d1,VY+4(a6)
        move.w  d2,VY+8(a6)
        move.w  d3,VY+12(a6)
        tst.w   d4                      ; fast path: inside the buffer vertically and
        bmi     .generic                ;   four different rows
        cmp.w   V_H(a6),d5
        bge     .generic
        cmp.w   d0,d1
        beq     .generic
        cmp.w   d0,d2
        beq     .generic
        cmp.w   d0,d3
        beq     .generic
        cmp.w   d1,d2
        beq     .generic
        cmp.w   d1,d3
        beq     .generic
        cmp.w   d2,d3
        bne     .fast
.generic:
        ifd     FILLSTATS
        addq.l  #1,_fill_stats+4
        endif
        cmp.w   #-1024,d4
        blt     .fallback
        cmp.w   #1023,d5
        bgt     .fallback
        move.w  d5,d7
        sub.w   d4,d7
        cmp.w   #256,d7
        bgt     .fallback
        move.w  d6,d7                   ; y-monotone? (opposite vertex not above both neighbours)
        eor.w   #8,d7
        move.w  VY(a6,d7.w),d7
        move.w  d6,d0
        addq.w  #4,d0
        and.w   #12,d0
        cmp.w   VY(a6,d0.w),d7
        bge     .mono
        move.w  d6,d0
        subq.w  #4,d0
        and.w   #12,d0
        cmp.w   VY(a6,d0.w),d7
        blt     .fallback
.mono:  move.w  d4,V_YMIN(a6)
        move.w  d5,V_YMAX(a6)
        move.w  d6,V_T(a6)
        movem.w (a0),d0-d3              ; x0..x3
        move.w  d0,d4                   ; xmin
        move.w  d0,d5                   ; xmax
        cmp.w   d4,d1
        bge     .x1
        move.w  d1,d4
.x1:    cmp.w   d4,d2
        bge     .x2
        move.w  d2,d4
.x2:    cmp.w   d4,d3
        bge     .x3
        move.w  d3,d4
.x3:    cmp.w   d5,d1
        ble     .x4
        move.w  d1,d5
.x4:    cmp.w   d5,d2
        ble     .x5
        move.w  d2,d5
.x5:    cmp.w   d5,d3
        ble     .x6
        move.w  d3,d5
.x6:    cmp.w   #-1024,d4
        blt     .fallback
        cmp.w   #1023,d5
        bgt     .fallback
        tst.w   d5
        bmi     .done                   ; all left of the buffer (DDA values <= xmax)
        cmp.w   V_W(a6),d4
        bgt     .done                   ; all right of it (DDA values >= xmin - 1)
        moveq   #1,d7                   ; no clipping when 1 <= xmin and xmax <= w-1
        tst.w   d4
        ble     .clp
        cmp.w   V_W(a6),d5
        bge     .clp
        moveq   #0,d7
.clp:   move.w  d7,V_CLIP(a6)
        lsl.w   #3,d0                   ; 8x table
        move.w  d0,X8(a6)
        lsl.w   #3,d1
        move.w  d1,X8+4(a6)
        lsl.w   #3,d2
        move.w  d2,X8+8(a6)
        lsl.w   #3,d3
        move.w  d3,X8+12(a6)
        bra     .edges

.onerow:                                ; all four on one row: from min x to max x
        ifd     FILLSTATS
        addq.l  #1,_fill_stats+8
        endif
        move.w  d4,d6                   ; the row
        movem.w (a0),d0-d3
        move.w  d0,d4                   ; min
        move.w  d0,d5                   ; max
        cmp.w   d4,d1
        bge     .o1
        move.w  d1,d4
.o1:    cmp.w   d4,d2
        bge     .o2
        move.w  d2,d4
.o2:    cmp.w   d4,d3
        bge     .o3
        move.w  d3,d4
.o3:    cmp.w   d5,d1
        ble     .o4
        move.w  d1,d5
.o4:    cmp.w   d5,d2
        ble     .o5
        move.w  d2,d5
.o5:    cmp.w   d5,d3
        ble     .o6
        move.w  d3,d5
.o6:    bsr     onespan
        bra     .done

; the four edges: step of each edge that goes down, for the chain that walks it down
EDGE    macro                           ; \1 = 4i, \2 = 4j (j = i + 1), \3/\4 = x_i / x_j regs
        move.w  VY+\2(a6),d4
        sub.w   VY+\1(a6),d4            ; dy
        beq     .z\@
        bmi     .b\@
        move.w  \4,d5
        sub.w   \3,d5                   ; dx (down from i)
        add.w   d4,d4
        move.w  0(a5,d4.w),d4           ; recip[dy]
        muls.w  d5,d4
        and.w   #$FF80,d4               ; ((dx * recip) >> 7) << 11
        lsl.l   #4,d4
        move.l  d4,SA+\1(a6)            ; chain A, from i
        bra     .z\@
.b\@:   neg.w   d4
        move.w  \3,d5
        sub.w   \4,d5                   ; dx (down from j)
        add.w   d4,d4
        move.w  0(a5,d4.w),d4
        muls.w  d5,d4
        and.w   #$FF80,d4
        lsl.l   #4,d4
        move.l  d4,SB+\2(a6)            ; chain B, from j
.z\@:
        endm

.edges: move.l  V_RECIP(a6),a5
        movem.w (a0),d0-d3              ; x again
        EDGE    0,4,d0,d1
        EDGE    4,8,d1,d2
        EDGE    8,12,d2,d3
        EDGE    12,0,d3,d0

        ; rows drawn
        move.w  V_YMIN(a6),d0
        bpl     .ys
        moveq   #0,d0
.ys:    move.w  d0,V_YS(a6)
        move.w  V_YMAX(a6),d1
        move.w  V_H(a6),d2
        subq.w  #1,d2
        cmp.w   d2,d1
        ble     .ye
        move.w  d2,d1
.ye:    addq.w  #1,d1
        move.w  d1,V_YE1(a6)

        ; event rows: y, but a bottom vertex gets ymax + 1 unless its row needs a merge
        move.w  VY(a6),EVR(a6)
        move.w  VY+4(a6),EVR+4(a6)
        move.w  VY+8(a6),EVR+8(a6)
        move.w  VY+12(a6),EVR+12(a6)
        clr.w   V_BOT(a6)
        move.w  V_YMAX(a6),d0
        moveq   #12,d7                  ; any horizontal edge on the bottom row?
.bh:    cmp.w   VY(a6,d7.w),d0
        bne     .bn
        move.w  d7,d1
        addq.w  #4,d1
        and.w   #12,d1
        cmp.w   VY(a6,d1.w),d0
        bne     .bn
        move.w  #1,V_BOT(a6)
.bn:    subq.w  #4,d7
        bpl     .bh
        tst.w   V_BOT(a6)
        bne     .bset
        move.w  d0,d1
        addq.w  #1,d1                   ; no merge: the bottom row is a plain row
        moveq   #12,d7
.be:    cmp.w   VY(a6,d7.w),d0
        bne     .be1
        move.w  d1,EVR(a6,d7.w)
.be1:   subq.w  #4,d7
        bpl     .be
        bra     .bdone
.bset:  cmp.w   V_YE1(a6),d0            ; bottom row drawn? (ymax < h)
        blt     .bmerge
        clr.w   V_BOT(a6)               ; clipped off: nothing to merge
        bra     .bdone
.bmerge:
        move.w  #32767,d4               ; the vertices on it that have a neighbour on it
        move.w  #-32768,d5
        moveq   #12,d7
.bm:    cmp.w   VY(a6,d7.w),d0
        bne     .bm1
        move.w  d7,d1
        addq.w  #4,d1
        and.w   #12,d1
        cmp.w   VY(a6,d1.w),d0
        beq     .bm2
        move.w  d7,d1
        subq.w  #4,d1
        and.w   #12,d1
        cmp.w   VY(a6,d1.w),d0
        bne     .bm1
.bm2:   move.w  X8(a6,d7.w),d1
        cmp.w   d1,d4
        ble     .bm3
        move.w  d1,d4
.bm3:   cmp.w   d1,d5
        bge     .bm1
        move.w  d1,d5
.bm1:   subq.w  #4,d7
        bpl     .bm
        move.w  d4,V_BOTL(a6)
        move.w  d5,V_BOTR(a6)
        move.w  d0,V_YE1(a6)            ; the row loop ends before the bottom row
.bdone:

        ; the top row: needs its own merge when three vertices are on it
        clr.w   V_TOP(a6)
        move.w  V_YMIN(a6),d0
        bmi     .tdone                  ; clipped off
        moveq   #0,d1                   ; vertices on the top row
        moveq   #12,d7
.tc:    cmp.w   VY(a6,d7.w),d0
        bne     .tc1
        addq.w  #1,d1
.tc1:   subq.w  #4,d7
        bpl     .tc
        cmp.w   #3,d1
        blt     .tdone
        move.w  #1,V_TOP(a6)
        move.w  #32767,d4
        move.w  #-32768,d5
        moveq   #12,d7
.tm:    cmp.w   VY(a6,d7.w),d0
        bne     .tm1
        move.w  X8(a6,d7.w),d1
        cmp.w   d1,d4
        ble     .tm2
        move.w  d1,d4
.tm2:   cmp.w   d1,d5
        bge     .tm1
        move.w  d1,d5
.tm1:   subq.w  #4,d7
        bpl     .tm
        move.w  d4,V_TOPL(a6)
        move.w  d5,V_TOPR(a6)
.tdone:

; first edge of each chain that reaches row ys, and its DDA value there
CHAININIT macro                         ; \1 = addq / subq, \2 = SA / SB, \3 = V_IA0 / V_IB0,
        move.w  V_T(a6),d7              ;   \4 = V_YLOx0, \5 = V_SLx, \6 = V_XFx
.a\@:   move.w  d7,d6
        \1.w    #4,d6
        and.w   #12,d6                  ; 4j
        move.w  VY(a6,d6.w),d0
        cmp.w   VY(a6,d7.w),d0
        beq     .n\@                    ; horizontal
        cmp.w   V_YS(a6),d0
        bge     .f\@                    ; reaches row ys
.n\@:   move.w  d6,d7
        bra     .a\@
.f\@:   move.w  d6,\3(a6)
        move.w  EVR(a6,d6.w),\4(a6)
        move.l  \2(a6,d7.w),d0          ; step
        move.l  d0,\5(a6)
        move.w  X8(a6,d7.w),d1
        addq.w  #4,d1
        swap    d1
        clr.w   d1                      ; DDA at the upper vertex
        move.w  V_YS(a6),d2
        sub.w   VY(a6,d7.w),d2          ; rows above ys (clipped): xf += step * n (mod 2^32)
        beq     .s\@
        move.l  d0,d3
        swap    d3
        mulu.w  d2,d3
        swap    d3
        clr.w   d3
        mulu.w  d2,d0
        add.l   d3,d0
        add.l   d0,d1
.s\@:   move.l  d1,\6(a6)
        endm

        CHAININIT addq,SA,V_IA0,V_YLOA0,V_SLA,V_XFA
        CHAININIT subq,SB,V_IB0,V_YLOB0,V_SLB,V_XFB

        ; the row loop starts at ys, or a row later when the top row is drawn on its own
        move.w  V_YS(a6),d0
        tst.w   V_TOP(a6)
        beq     .y0
        move.w  d0,d6                   ; top row, all planes
        move.w  V_TOPL(a6),d4
        asr.w   #3,d4
        move.w  V_TOPR(a6),d5
        asr.w   #3,d5
        bsr     onespan
        move.l  V_SLA(a6),d0            ; the DDAs a row on
        add.l   d0,V_XFA(a6)
        move.l  V_SLB(a6),d0
        add.l   d0,V_XFB(a6)
        move.w  V_YS(a6),d0
        addq.w  #1,d0
.y0:    move.w  d0,V_Y0(a6)
        mulu.w  V_BPR+2(a6),d0
        move.l  d0,V_ROWOFF(a6)

        ; draw each plane group: pairs of planes, then a single one
        clr.w   V_GRP(a6)
.grp:   move.w  V_GRP(a6),d7            ; first plane of this group
        move.w  V_DEPTH(a6),d6
        sub.w   d7,d6                   ; planes left
        ble     .bottom
        move.l  V_PW(a6),a1
        move.w  V_Y0(a6),d0
        and.w   #1,d0
        lsl.w   #3,d0
        add.w   d7,d0
        add.w   d7,d0                   ; pw[parity][plane]
        move.w  d0,d1
        eor.w   #8,d1                   ; pw[other parity][plane]
        move.w  0(a1,d1.w),d2
        swap    d2
        move.w  0(a1,d0.w),d2           ; low word: this row
        move.w  2(a1,d1.w),d3
        swap    d3
        move.w  2(a1,d0.w),d3
        move.w  d7,d0
        lsl.w   #2,d0
        lea     V_PLANES(a6),a1
        move.l  0(a1,d0.w),a0
        move.l  4(a1,d0.w),d1
        sub.l   a0,d1
        move.l  d1,V_DELTA(a6)
        adda.l  V_ROWOFF(a6),a0
        move.l  V_XFA(a6),d0
        move.l  V_XFB(a6),d1
        move.l  V_SLA(a6),a4
        move.l  V_SLB(a6),a5
        move.l  V_BPR(a6),a3
        move.w  V_IA0(a6),V_IA(a6)
        move.w  V_IB0(a6),V_IB(a6)
        move.w  V_YLOA0(a6),d4
        move.w  d4,V_YLOA(a6)
        move.w  V_YLOB0(a6),d5
        move.w  d5,V_YLOB(a6)
        cmp.w   d5,d4                   ; first event: min(yloA, yloB, loop end)
        ble     .g1
        move.w  d5,d4
.g1:    cmp.w   V_YE1(a6),d4
        ble     .g2
        move.w  V_YE1(a6),d4
.g2:    move.w  d4,V_EVY(a6)
        move.w  d4,d7
        sub.w   V_Y0(a6),d7
        subq.w  #1,d7                   ; plain rows before it, minus 1 (may be -1)
        cmp.w   #2,d6
        blt     .one
        addq.w  #2,V_GRP(a6)
        tst.w   V_CLIP(a6)
        bne     .p2c
        bsr     loop2n
        bra     .grp
.p2c:   bsr     loop2c
        bra     .grp
.one:   addq.w  #1,V_GRP(a6)
        tst.w   V_CLIP(a6)
        bne     .p1c
        bsr     loop1n
        bra     .grp
.p1c:   bsr     loop1c
        bra     .grp

.bottom:                                ; the bottom row, when it needs a merge
        tst.w   V_BOT(a6)
        beq     .done
        move.l  d0,d4                   ; the DDAs are on that row now
        swap    d4
        move.l  d1,d5
        swap    d5
        cmp.w   d4,d5
        bge     .bo
        exg     d4,d5
.bo:    and.w   #-8,d4
        and.w   #-8,d5
        cmp.w   V_BOTL(a6),d4
        ble     .bo1
        move.w  V_BOTL(a6),d4
.bo1:   cmp.w   V_BOTR(a6),d5
        bge     .bo2
        move.w  V_BOTR(a6),d5
.bo2:   asr.w   #3,d4
        asr.w   #3,d5
        move.w  V_YMAX(a6),d6
        bsr     onespan

.done:  moveq   #0,d0
        movem.l (sp)+,d2-d7/a2-a6
        rts
.fallback:
        moveq   #1,d0
        movem.l (sp)+,d2-d7/a2-a6
        rts

; ---- fast path: rows ymin..ymax all inside the buffer, four different rows, so the top
; and bottom vertex are single, there are no horizontal edges, and the two middle vertices
; give two events on different rows. d4 = ymin, d5 = ymax, d6 = 4T, d7 = 4B.
.fast:
        ifd     FILLSTATS
        addq.l  #1,_fill_stats
        endif
        move.w  d4,V_YMIN(a6)
        move.w  d5,V_YMAX(a6)
        movem.w (a0),d0-d3              ; x0..x3
        move.w  d0,VX(a6)
        move.w  d1,VX+4(a6)
        move.w  d2,VX+8(a6)
        move.w  d3,VX+12(a6)
        move.w  d0,d4                   ; xmin
        move.w  d0,d5                   ; xmax
        cmp.w   d4,d1
        bge     .fx1
        move.w  d1,d4
.fx1:   cmp.w   d4,d2
        bge     .fx2
        move.w  d2,d4
.fx2:   cmp.w   d4,d3
        bge     .fx3
        move.w  d3,d4
.fx3:   cmp.w   d5,d1
        ble     .fx4
        move.w  d1,d5
.fx4:   cmp.w   d5,d2
        ble     .fx5
        move.w  d2,d5
.fx5:   cmp.w   d5,d3
        ble     .fx6
        move.w  d3,d5
.fx6:   tst.w   d4                      ; no clipping when 1 <= xmin and xmax <= w-1
        ble     .fclp
        cmp.w   V_W(a6),d5
        bge     .fclp
        clr.w   V_CLIP(a6)
        bra     .fcase
.fclp:  cmp.w   #-1024,d4
        blt     .fallback
        cmp.w   #1023,d5
        bgt     .fallback
        tst.w   d5
        bmi     .done                   ; all left of the buffer
        cmp.w   V_W(a6),d4
        bgt     .done                   ; all right of it
        move.w  #1,V_CLIP(a6)
.fcase: move.l  V_RECIP(a6),a5
        move.w  d7,d0                   ; where is the bottom vertex, seen from the top one?
        sub.w   d6,d0
        and.w   #12,d0
        cmp.w   #8,d0
        beq     .fopp
        cmp.w   #4,d0
        beq     .fnext
        ; bottom = T-1: chain A is T, T+1, T+2, B; chain B is the edge T-B
        move.w  d6,d1
        addq.w  #4,d1
        and.w   #12,d1                  ; P1
        move.w  d1,d2
        addq.w  #4,d2
        and.w   #12,d2                  ; P2
        move.w  VY(a6,d1.w),d0
        cmp.w   VY(a6,d2.w),d0
        bgt     .fallback               ; not y-monotone
        SLOPE   d6,d1
        move.l  d4,F_SLA(a6)
        SLOPE   d6,d7
        move.l  d4,F_SLB(a6)
        EVSET   F_E1,0,d1,d2
        EVSET   F_E2,0,d2,d7
        bra     .fcount
.fnext: ; bottom = T+1: chain A is the edge T-B; chain B is T, T-1, T-2, B
        move.w  d6,d1
        subq.w  #4,d1
        and.w   #12,d1                  ; Q1
        move.w  d1,d2
        subq.w  #4,d2
        and.w   #12,d2                  ; Q2
        move.w  VY(a6,d1.w),d0
        cmp.w   VY(a6,d2.w),d0
        bgt     .fallback               ; not y-monotone
        SLOPE   d6,d7
        move.l  d4,F_SLA(a6)
        SLOPE   d6,d1
        move.l  d4,F_SLB(a6)
        EVSET   F_E1,1,d1,d2
        EVSET   F_E2,1,d2,d7
        bra     .fcount
.fopp:  ; bottom opposite: chain A is T, T+1, B; chain B is T, T-1, B
        move.w  d6,d1
        addq.w  #4,d1
        and.w   #12,d1                  ; P
        move.w  d6,d2
        subq.w  #4,d2
        and.w   #12,d2                  ; Q
        SLOPE   d6,d1
        move.l  d4,F_SLA(a6)
        SLOPE   d6,d2
        move.l  d4,F_SLB(a6)
        move.w  VY(a6,d1.w),d0
        cmp.w   VY(a6,d2.w),d0
        bgt     .fqp
        EVSET   F_E1,0,d1,d7            ; P first
        EVSET   F_E2,1,d2,d7
        bra     .fcount
.fqp:   EVSET   F_E1,1,d2,d7            ; Q first
        EVSET   F_E2,0,d1,d7
.fcount:
        move.w  F_E1Y(a6),d0            ; rows before, between and after the events
        move.w  d0,d1
        sub.w   V_YMIN(a6),d0
        move.w  d0,F_N1(a6)
        move.w  F_E2Y(a6),d0
        move.w  d0,d2
        sub.w   d1,d0
        subq.w  #1,d0
        move.w  d0,F_N2(a6)
        move.w  V_YMAX(a6),d0
        sub.w   d2,d0
        move.w  d0,F_N3(a6)
        move.w  VX(a6,d6.w),d0          ; both DDAs start at the top vertex
        lsl.w   #3,d0
        addq.w  #4,d0
        swap    d0
        clr.w   d0
        move.l  d0,F_XF0(a6)
        move.w  V_YMIN(a6),d0
        move.w  d0,V_Y0(a6)
        mulu.w  V_BPR+2(a6),d0
        move.l  d0,V_ROWOFF(a6)
        clr.w   V_GRP(a6)
.fgrp:  move.w  V_GRP(a6),d7            ; first plane of this group
        move.w  V_DEPTH(a6),d6
        sub.w   d7,d6                   ; planes left
        ble     .done
        move.l  V_PW(a6),a1
        move.w  V_Y0(a6),d0
        and.w   #1,d0
        lsl.w   #3,d0
        add.w   d7,d0
        add.w   d7,d0                   ; pw[parity][plane]
        move.w  d0,d1
        eor.w   #8,d1                   ; pw[other parity][plane]
        move.w  0(a1,d1.w),d2
        swap    d2
        move.w  0(a1,d0.w),d2           ; low word: this row
        move.w  2(a1,d1.w),d3
        swap    d3
        move.w  2(a1,d0.w),d3
        move.w  d7,d0
        lsl.w   #2,d0
        lea     V_PLANES(a6),a1
        move.l  0(a1,d0.w),a0
        move.l  4(a1,d0.w),d1
        sub.l   a0,d1
        move.l  d1,V_DELTA(a6)
        adda.l  V_ROWOFF(a6),a0
        cmp.w   #2,d6
        blt     .f1
        addq.w  #2,V_GRP(a6)
        lea     f2nr,a1
        lea     f2ns,a2
        tst.w   V_CLIP(a6)
        beq     .fsel
        lea     f2cr,a1
        lea     f2cs,a2
        bra     .fsel
.f1:    addq.w  #1,V_GRP(a6)
        lea     f1nr,a1
        lea     f1ns,a2
        tst.w   V_CLIP(a6)
        beq     .fsel
        lea     f1cr,a1
        lea     f1cs,a2
.fsel:  move.l  a1,V_LROW(a6)
        move.l  a2,V_LSP(a6)
        move.l  F_XF0(a6),d0
        move.l  d0,d1
        move.l  F_SLA(a6),a4
        move.l  F_SLB(a6),a5
        move.l  V_BPR(a6),a3
        move.w  F_N1(a6),d7
        subq.w  #1,d7
        jsr     (a1)                    ; rows down to event 1
        FEVENT  F_E1
        move.w  F_N2(a6),d7
        subq.w  #1,d7
        bmi     .fg1
        move.l  V_LROW(a6),a1
        jsr     (a1)                    ; rows between the events
.fg1:   FEVENT  F_E2
        move.w  F_N3(a6),d7
        subq.w  #1,d7
        move.l  V_LROW(a6),a1
        jsr     (a1)                    ; rows down to the bottom
        bra     .fgrp

; ---------------------------------------------------------------- fill_planes
; void fill_planes(UBYTE **planes a0): new plane pointers, everything else as at fill_setup
; (the double-buffered full screen draws into each screen bitmap in turn).
_fill_planes:
        move.l  a6,-(sp)
        lea     xtab,a6
        move.l  (a0)+,V_PLANES(a6)
        move.l  (a0)+,V_PLANES+4(a6)
        move.l  (a0)+,V_PLANES+8(a6)
        move.l  (a0),V_PLANES+12(a6)
        move.l  (sp)+,a6
        rts

; ---------------------------------------------------------------- fill_setup
_fill_setup:
        movem.l d2-d7/a2-a6,-(sp)
        lea     xtab,a6
        move.l  (a0)+,V_PLANES(a6)
        move.l  (a0)+,V_PLANES+4(a6)
        move.l  (a0)+,V_PLANES+8(a6)
        move.l  (a0),V_PLANES+12(a6)
        move.l  a1,V_RECIP(a6)
        move.l  d0,V_BPR(a6)
        move.w  d1,V_W(a6)
        move.w  d2,V_H(a6)
        move.w  d3,V_DEPTH(a6)
        moveq   #0,d0
        cmp.l   #MAXW,d1
        bgt     .fail
        tst.l   d1
        ble     .fail
        cmp.l   #1,d3
        blt     .fail
        cmp.l   #4,d3
        bgt     .fail
        move.l  V_BPR(a6),d4
        mulu.w  d2,d4
        cmp.l   #32767,d4               ; a plane is < 32 KB: row offsets fit a word
        bgt     .fail
        move.w  d1,d4
        subq.w  #1,d4
        lsl.w   #3,d4
        move.w  d4,V_W8(a6)
        lea     lmask,a2
        lea     rmask,a3
        move.l  a6,a1
        moveq   #0,d5                   ; x
.xl:    move.w  d5,d6
        and.w   #15,d6
        add.w   d6,d6
        move.w  d5,d7
        lsr.w   #4,d7
        add.w   d7,d7
        move.w  0(a2,d6.w),(a1)+
        move.w  d7,(a1)+
        move.w  0(a3,d6.w),(a1)+
        move.w  d7,(a1)+
        addq.w  #1,d5
        cmp.w   d1,d5
        blt     .xl
        moveq   #1,d0
.fail:  movem.l (sp)+,d2-d7/a2-a6
        rts

        section .data,data
lmask:  dc.w    $FFFF,$7FFF,$3FFF,$1FFF,$0FFF,$07FF,$03FF,$01FF
        dc.w    $00FF,$007F,$003F,$001F,$000F,$0007,$0003,$0001
rmask:  dc.w    $8000,$C000,$E000,$F000,$F800,$FC00,$FE00,$FF00
        dc.w    $FF80,$FFC0,$FFE0,$FFF0,$FFF8,$FFFC,$FFFE,$FFFF

        section .bss,bss
        ifd     FILLSTATS               ; test builds: quads by the fast / generic / one-row path
        xdef    _fill_stats
_fill_stats:
        ds.l    3
        endif
fqvars: ds.b    VARSIZE
xtab:   ds.w    4*MAXW
