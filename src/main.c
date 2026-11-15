/* Rubik 1.0: a self-scrambling Rubik's Cube screensaver for AmigaOS 1.3 (V33) and later.
 * Port of rubik.py (after the xscreensaver "rubik" hack by Marcelo Vianna).
 * Written for Paul Seibert. (c) 2026 Desert Palms Software. Freeware.
 *   rubik          open a window on Workbench      F = full screen, Space = pause, Esc/Q = quit
 *   rubik REPORT   self-test: 2000 twists, state dump on stdout (diffed against rubik.py)  */
#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <devices/inputevent.h>
#include <graphics/gfx.h>
#include <graphics/gfxbase.h>
#include <graphics/view.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include "model.h"
#include "render.h"

struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;

static const char version[] __attribute__((used)) =
    "$VER: Rubik 1.0 (14.11.2026) (c) 2026 Desert Palms Software. Freeware.";

/* ---------------------------------------------------------------- random */
static ULONG seed = 12345;
static ULONG rnd(void)
{
    seed = (seed * 1103515245UL + 12345UL) & 0x7FFFFFFFUL;
    return seed >> 8;
}

/* ---------------------------------------------------------------- output helpers */
static BPTR out;
static void puts_out(const char *s)
{
    long n = 0;
    while (s[n]) n++;
    Write(out, (APTR)s, n);
}
static int fmt_int(char *d, int v)
{
    char t[12]; int n = 0, k = 0;
    if (v < 0) { d[k++] = '-'; v = -v; }
    if (v == 0) t[n++] = '0';
    while (v) { t[n++] = (char)('0' + v % 10); v /= 10; }
    while (n) d[k++] = t[--n];
    d[k] = 0;
    return k;
}

/* ---------------------------------------------------------------- REPORT (test hook) */
static int cubie_cmp(const Cubie *x, const Cubie *y)
{
    int i;
    for (i = 0; i < 3; i++)
        if (x->pos[i] != y->pos[i])
            return x->pos[i] - y->pos[i];
    return 0;
}

static int report(void)
{
    static Cube cu;
    int i, j, f, n;
    seed = 12345;
    cube_init(&cu);
    for (n = 0; n < 2000; n++) {
        int axis = (int)(rnd() % 3);
        int layer = (int)(rnd() % 3) * 2 - 2;
        int d = (int)(rnd() & 1) ? 1 : -1;
        cube_twist(&cu, axis, layer, d);
    }
    for (i = 1; i < NCUBIES; i++) {          /* insertion sort by position, like the reference */
        Cubie t = cu.c[i];
        for (j = i - 1; j >= 0 && cubie_cmp(&cu.c[j], &t) > 0; j--)
            cu.c[j + 1] = cu.c[j];
        cu.c[j + 1] = t;
    }
    for (i = 0; i < NCUBIES; i++) {
        char line[96]; int k = 0;
        for (j = 0; j < 3; j++) {
            k += fmt_int(line + k, cu.c[i].pos[j]);
            line[k++] = (j < 2) ? ' ' : ':';
        }
        for (f = 0; f < 6; f++)
            if (cu.c[i].st[f] >= 0) {
                line[k++] = ' '; line[k++] = (char)('0' + f);
                line[k++] = '='; line[k++] = (char)('0' + cu.c[i].st[f]);
            }
        line[k++] = '\n'; line[k] = 0;
        puts_out(line);
    }
    return 0;
}

/* ---------------------------------------------------------------- display */
static ULONG now_ticks(void);
static struct BitMap bm;
static struct RastPort crp;
static RCfg cfg;
static Cube cube;

/* ---- bench checksum: proves a renderer change is pixel-identical ---- */
static ULONG bm_sum(const struct BitMap *b, ULONG c)
{
    int p;
    for (p = 0; p < b->Depth; p++) {
        const UWORD *q = (const UWORD *)b->Planes[p];
        long n = (long)b->BytesPerRow * b->Rows / 2;
        while (n-- > 0) { c = ((c << 5) | (c >> 27)) ^ *q++; c += 0x9E37UL; }
    }
    return c;
}

static void put_hex(const char *label, ULONG v)
{
    char line[64]; int k = 0, i;
    while (*label) line[k++] = *label++;
    for (i = 28; i >= 0; i -= 4) line[k++] = "0123456789ABCDEF"[(v >> i) & 15];
    line[k++] = '\n'; line[k] = 0;
    puts_out(line);
}

/* 5 frames at rest, 5 mid-twist, 6 pushed against the edges / close to the camera (clipping,
 * vertices far outside the buffer); the bitmap is folded into the sum after every frame. */
static ULONG sum_frames(RCfg *cf)
{
    static const short wo[6][3] = {{700, 0, 0}, {-700, 0, 0}, {0, 500, 0}, {0, -500, 0},
                                   {600, -450, 900}, {-300, 200, 1200}};
    extern int render_dbg;
    ULONG c = 0x01234567UL;
    int i;
    render_dbg = 0;
    for (i = 0; i < 5; i++) {
        render_frame(cf, &cube, 100 + i * 37, 300 + i * 23, 50 + i * 11, 20, -10, 0, -1, 0, 1, 0);
        c = bm_sum(cf->bm, c);
    }
    for (i = 0; i < 5; i++) {
        render_frame(cf, &cube, 140 + i * 53, 210 + i * 31, 70 + i * 13, -15, 12, 30,
                     i % 3, (i % 3) * 2 - 2, (i & 1) ? 1 : -1, 20 + i * 45);
        c = bm_sum(cf->bm, c);
    }
    for (i = 0; i < 6; i++) {
        render_frame(cf, &cube, 333 + i * 71, 123 + i * 45, 600 + i * 29, wo[i][0], wo[i][1], wo[i][2],
                     (i & 1) ? i % 3 : -1, 0, 1, 64 + i * 20);
        c = bm_sum(cf->bm, c);
    }
    return c;
}

static int bench(void)                      /* headless speed test: 20 frames at rest, 20 mid-twist */
{
    int i, pass;
    char line[64]; int k;
    ULONG t0;
    {   /* what does this machine cost per operation? ticks for 20000 of each */
        volatile long a = 12345, b = 77, c = 0; int n;
        t0 = now_ticks();
        for (n = 0; n < 20000; n++) c += a + n;
        k = 0; { const char *p = "add x20000: "; while (*p) line[k++] = *p++; }
        k += fmt_int(line + k, (int)(now_ticks() - t0)); line[k++] = '\n'; line[k] = 0; puts_out(line);
        t0 = now_ticks();
        for (n = 0; n < 20000; n++) c += a * (b + n);
        k = 0; { const char *p = "mul32 x20000: "; while (*p) line[k++] = *p++; }
        k += fmt_int(line + k, (int)(now_ticks() - t0)); line[k++] = '\n'; line[k] = 0; puts_out(line);
        t0 = now_ticks();
        for (n = 0; n < 20000; n++) c += a / (b + n);
        k = 0; { const char *p = "div32 x20000: "; while (*p) line[k++] = *p++; }
        k += fmt_int(line + k, (int)(now_ticks() - t0)); line[k++] = '\n'; line[k] = 0; puts_out(line);
    }
    IntuitionBase = (struct IntuitionBase *)OpenLibrary((CONST_STRPTR)"intuition.library", 33);
    GfxBase = (struct GfxBase *)OpenLibrary((CONST_STRPTR)"graphics.library", 33);
    if (!GfxBase) return 20;
    InitBitMap(&bm, 2, 272, 136);                    /* same size as the Workbench window */
    for (i = 0; i < 2; i++)
        if (!(bm.Planes[i] = AllocRaster(272, 136))) return 20;
    InitRastPort(&crp); crp.BitMap = &bm;
    cfg.bm = &bm; cfg.rp = &crp; cfg.w = 272; cfg.h = 136; cfg.ax = 2; cfg.focal = 160;
    for (i = 0; i < NTARGETS; i++) { cfg.penA[i] = (UBYTE)(i & 3); cfg.penB[i] = (UBYTE)((i + 1) & 3); }
    cfg.penB[13] = cfg.penA[13];
    render_prepare(&cfg);
    cube_init(&cube);
    for (pass = 0; pass < 6; pass++) {
        extern int render_dbg;
        render_dbg = pass >> 1 ? (pass >> 1) : 0;        /* passes 0,1: normal; 2,3: no fills; 4,5: no clear */
        if ((pass >> 1) == 1) render_dbg = 1;
        if ((pass >> 1) == 2) render_dbg = 2;
        t0 = now_ticks();
        for (i = 0; i < 20; i++)
            render_frame(&cfg, &cube, 100 + i * 7, 300 + i * 5, 50, 20, -10, 0,
                         (pass & 1) ? 1 : -1, 2, 1, 100);
        k = 0;
        { const char *p = (pass & 1) ? "moving ticks/20 frames: " : "static ticks/20 frames: ";
          while (*p) line[k++] = *p++; }
        if (pass >> 1) { line[k++] = 'd'; line[k++] = (char)('0' + (pass >> 1)); line[k++] = ' '; }
        k += fmt_int(line + k, (int)(now_ticks() - t0));
        line[k++] = '\n'; line[k] = 0;
        puts_out(line);
    }
    put_hex("checksum 272x136x2: ", sum_frames(&cfg));
    {   /* the filler alone: fixed quads, 68000 filler then the C one (render_dbg 4) */
        static const short qx[4][4] = {{20, 250, 240, 30}, {100, 140, 138, 98},
                                       {100, 108, 106, 98}, {50, 54, 53, 49}};
        static const short qy[4][4] = {{5, 15, 130, 120}, {40, 43, 55, 52},
                                       {40, 41, 60, 59}, {60, 61, 63, 62}};
        static const short reps[4] = {100, 1000, 1000, 2000};
        static const char *names[4] = {"big", "sticker", "narrow", "tiny"};
        extern int render_dbg;
        int q, c, n;
        for (q = 0; q < 4; q++) {
            k = 0;
            { const char *p = "fill "; while (*p) line[k++] = *p++; }
            { const char *p = names[q]; while (*p) line[k++] = *p++; }
            line[k++] = ' ';
            k += fmt_int(line + k, reps[q]);
            { const char *p = "x asm/C ticks: "; while (*p) line[k++] = *p++; }
            for (c = 0; c < 2; c++) {
                render_dbg = c ? 4 : 0;
                t0 = now_ticks();
                for (n = 0; n < reps[q]; n++)
                    render_fill(&cfg, qx[q], qy[q], n & 7);
                k += fmt_int(line + k, (int)(now_ticks() - t0));
                line[k++] = c ? '\n' : ' ';
            }
            line[k] = 0;
            puts_out(line);
        }
        render_dbg = 0;
    }
    for (i = 0; i < 2; i++) FreeRaster(bm.Planes[i], 272, 136);

    /* the full-screen buffer: 256x160, 4 planes, no horizontal stretch, 2-pen checkers */
    InitBitMap(&bm, 4, 256, 160);
    for (i = 0; i < 4; i++)
        if (!(bm.Planes[i] = AllocRaster(256, 160))) return 20;
    InitRastPort(&crp); crp.BitMap = &bm;
    cfg.bm = &bm; cfg.rp = &crp; cfg.w = 256; cfg.h = 160; cfg.ax = 1; cfg.focal = 200;
    for (i = 0; i < NTARGETS; i++) {
        cfg.penA[i] = (UBYTE)((i + 1) & 15);
        cfg.penB[i] = (UBYTE)((i * 5 + 3) & 15);
    }
    cfg.penB[13] = cfg.penA[13];
    render_prepare(&cfg);
    for (pass = 0; pass < 2; pass++) {
        extern int render_dbg;
        render_dbg = 0;
        t0 = now_ticks();
        for (i = 0; i < 20; i++)
            render_frame(&cfg, &cube, 100 + i * 7, 300 + i * 5, 50, 20, -10, 0,
                         pass ? 1 : -1, 2, 1, 100);
        k = 0;
        { const char *p = pass ? "full moving ticks/20 frames: " : "full static ticks/20 frames: ";
          while (*p) line[k++] = *p++; }
        k += fmt_int(line + k, (int)(now_ticks() - t0));
        line[k++] = '\n'; line[k] = 0;
        puts_out(line);
    }
    put_hex("checksum 256x160x4: ", sum_frames(&cfg));
    for (i = 0; i < 4; i++) FreeRaster(bm.Planes[i], 256, 160);
    CloseLibrary((struct Library *)GfxBase);
    if (IntuitionBase) CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
static int fullscreen = 0;
static struct Screen *scr;
static struct Window *win;
static UWORD *chipmem;                 /* blank pointer data (chip RAM) */
static int depth, bmw, bmh;
static int offx, offy;
static char titlebuf[64];

static int nearest_pens(struct ViewPort *vp, int ncol, UWORD want, UBYTE *pa, UBYTE *pb)
{
    int i, j, best = 1 << 30;
    int wr = (want >> 8) & 15, wg = (want >> 4) & 15, wb = want & 15;
    for (i = 0; i < ncol; i++) {
        UWORD ci = GetRGB4(vp->ColorMap, i);
        for (j = i; j < ncol; j++) {
            UWORD cj = GetRGB4(vp->ColorMap, j);
            int r = (((ci >> 8) & 15) + ((cj >> 8) & 15)) - 2 * wr;
            int g = (((ci >> 4) & 15) + ((cj >> 4) & 15)) - 2 * wg;
            int b = ((ci & 15) + (cj & 15)) - 2 * wb;
            int e = r * r + g * g + b * b + (i != j);     /* prefer solid pens on a tie */
            if (e < best) { best = e; *pa = (UBYTE)i; *pb = (UBYTE)j; }
        }
    }
    return best;
}

static void close_display(void)
{
    int i;
    if (win) { CloseWindow(win); win = NULL; }
    if (scr) { CloseScreen(scr); scr = NULL; }
    if (bm.Planes[0])
        for (i = 0; i < depth; i++)
            if (bm.Planes[i]) { FreeRaster(bm.Planes[i], bmw, bmh); bm.Planes[i] = NULL; }
}

static int open_display(void)
{
    static struct NewWindow nw;
    static struct NewScreen ns;
    static UWORD pal[16];
    struct Screen *s;
    int i;

    bmw = bmh = 0; depth = 0;
    if (!fullscreen) {
        static struct Screen info;
        UWORD modes;
        if (!GetScreenData((APTR)&info, sizeof(info), WBENCHSCREEN, NULL))
            return 0;
        modes = info.ViewPort.Modes;
        cfg.ax = ((modes & HIRES) && !(modes & LACE)) ? 2 : 1;
        bmh = 136; bmw = 136 * cfg.ax + (cfg.ax == 1 ? 40 : 0);
        cfg.focal = 160;
        depth = info.BitMap.Depth;
        if (depth < 1) depth = 2;
        if (depth > 4) depth = 4;

        nw.LeftEdge = 20; nw.TopEdge = 14;
        nw.Width = bmw + 40; nw.Height = bmh + 30;
        nw.DetailPen = (UBYTE)-1; nw.BlockPen = (UBYTE)-1;
        nw.IDCMPFlags = CLOSEWINDOW | RAWKEY | MOUSEBUTTONS;
        nw.Flags = WINDOWDRAG | WINDOWDEPTH | WINDOWCLOSE | ACTIVATE | SMART_REFRESH | NOCAREREFRESH;
        nw.Title = (UBYTE *)"Rubik";
        nw.Type = WBENCHSCREEN;
        if (!(win = OpenWindow(&nw))) return 0;
        offx = win->BorderLeft; offy = win->BorderTop;
        SizeWindow(win, (offx + bmw + win->BorderRight) - win->Width,
                        (offy + bmh + win->BorderBottom) - win->Height);
        s = win->WScreen;
    } else {
        int wh;
        cfg.ax = 1; bmw = 256; bmh = 160; cfg.focal = 200; depth = 4;
        ns.LeftEdge = 0; ns.TopEdge = 0; ns.Width = 320; ns.Height = 200; ns.Depth = 4;
        ns.DetailPen = 3; ns.BlockPen = 13; ns.ViewModes = 0;   /* white text on the dark body pen */
        ns.Type = CUSTOMSCREEN; ns.DefaultTitle = (UBYTE *)"Rubik";
        if (!(scr = OpenScreen(&ns))) return 0;
        for (i = 0; i < 16; i++)                       /* pen 0 = background, so the margins match */
            pal[i] = 0x111;
        for (i = 0; i < NTARGETS; i++)
            pal[i == 13 ? 0 : i + 1] = target_rgb4[i];
        LoadRGB4(&scr->ViewPort, pal, 16);
        wh = 200 - (scr->BarHeight + 1);
        offx = (320 - bmw) / 2; offy = (wh - bmh) / 2;
        nw.LeftEdge = 0; nw.TopEdge = scr->BarHeight + 1; nw.Width = 320; nw.Height = wh;
        nw.DetailPen = 0; nw.BlockPen = 1;
        nw.IDCMPFlags = RAWKEY | MOUSEBUTTONS;
        nw.Flags = BACKDROP | BORDERLESS | ACTIVATE | SMART_REFRESH | NOCAREREFRESH;
        nw.Title = NULL; nw.Type = CUSTOMSCREEN; nw.Screen = scr;
        if (!(win = OpenWindow(&nw))) return 0;
        SetPointer(win, chipmem + 2, 1, 16, 0, 0);          /* blank pointer */
        s = scr;
    }

    /* off-screen bitmap, same depth as the target */
    InitBitMap(&bm, depth, bmw, bmh);
    for (i = 0; i < 8; i++) bm.Planes[i] = NULL;
    for (i = 0; i < depth; i++)
        if (!(bm.Planes[i] = AllocRaster(bmw, bmh))) return 0;
    InitRastPort(&crp);
    crp.BitMap = &bm;
    cfg.bm = &bm; cfg.rp = &crp; cfg.w = bmw; cfg.h = bmh;

    for (i = 0; i < NTARGETS; i++) {
        if (fullscreen) cfg.penA[i] = cfg.penB[i] = (UBYTE)(i == 13 ? 0 : i + 1);
        else nearest_pens(&s->ViewPort, 1 << depth, target_rgb4[i], &cfg.penA[i], &cfg.penB[i]);
    }
    cfg.penB[13] = cfg.penA[13];                  /* background is a solid pen (blitter clear) */
    render_prepare(&cfg);
    return 1;
}

/* ---------------------------------------------------------------- simulation (rubik.py: Rotator + Rubik) */
static LONG rot[3], drot[3], wt;       /* rot: 1/1024 circle * 65536 */
static int moving = 0, m_axis, m_layer, m_dir;
static LONG m_angle;                   /* 65536 = 90 degrees */
static int pause_ticks = 0;
static int paused = 0;

static void sim_init(void)
{
    int i;
    cube_init(&cube);
    for (i = 0; i < 3; i++) {
        rot[i] = (LONG)(rnd() % 1024) << 16;
        drot[i] = (LONG)(rnd() % 179000) - 89500;     /* +-0.4 deg per 60 Hz frame */
    }
    wt = (LONG)(rnd() % 1000) << 16;
}

static void sim_tick(void)                             /* one 1/50 s step */
{
    int i;
    for (i = 0; i < 3; i++) {
        rot[i] = (rot[i] + drot[i]) & 0x3FFFFFFL;
        if ((rnd() & 255) == 0) {
            drot[i] += (LONG)(rnd() % 35800) - 17900;
            if (drot[i] > 201000) drot[i] = 201000;
            if (drot[i] < -201000) drot[i] = -201000;
        }
    }
    wt += 27800;
    if (moving) {
        m_angle += 3200;                               /* 220 deg/s */
        if (m_angle >= 65536) {
            cube_twist(&cube, m_axis, m_layer, m_dir);
            moving = 0; m_angle = 0; pause_ticks = 6;
        }
    } else if (pause_ticks > 0) {
        pause_ticks--;
    } else {
        m_axis = (int)(rnd() % 3);
        m_layer = (int)(rnd() % 3) * 2 - 2;
        m_dir = (rnd() & 1) ? 1 : -1;
        m_angle = 0; moving = 1;
    }
}

static void draw_frame(void)
{
    int t1 = (int)(wt >> 16), wx, wy, wz;
    wx = (sintab[(t1 * 100 / 100) & 1023] * 90L) >> 14;
    wy = (sintab[((t1 * 71) / 100 + 212) & 1023] * 64L) >> 14;
    wz = (sintab[((t1 * 49) / 100 + 440) & 1023] * 77L) >> 14;
    render_frame(&cfg, &cube, (int)(rot[0] >> 16) & 1023, (int)(rot[1] >> 16) & 1023,
                 (int)(rot[2] >> 16) & 1023, wx, wy, wz,
                 moving ? m_axis : -1, m_layer, m_dir, (int)(m_angle >> 8));
    WaitTOF();
    BltBitMapRastPort(&bm, 0, 0, win->RPort, offx, offy, bmw, bmh, 0xC0);
}

static ULONG now_ticks(void)
{
    struct DateStamp ds;
    DateStamp(&ds);
    return (ULONG)ds.ds_Minute * 3000UL + (ULONG)ds.ds_Tick;
}

static void set_title(int fps)
{
    int k = 0;
    const char *p = "Rubik ";
    while (*p) titlebuf[k++] = *p++;
    k += fmt_int(titlebuf + k, fps);
    p = " fps  F=full screen";
    while (*p) titlebuf[k++] = *p++;
    titlebuf[k] = 0;
    if (fullscreen) SetWindowTitles(win, (UBYTE *)-1, (UBYTE *)titlebuf);
    else SetWindowTitles(win, (UBYTE *)titlebuf, (UBYTE *)-1);
}

static int run(void)
{
    int running = 1, frames = 0;
    ULONG last = now_ticks(), mark = last;

    sim_init();
    while (running) {
        struct IntuiMessage *msg;
        ULONG now;
        int dt, k;
        while ((msg = (struct IntuiMessage *)GetMsg(win->UserPort))) {
            ULONG cls = msg->Class; UWORD code = msg->Code;
            ReplyMsg((struct Message *)msg);
            if (cls == CLOSEWINDOW) running = 0;
            else if (cls == MOUSEBUTTONS && fullscreen && (code & IECODE_UP_PREFIX)) running = 0;
            else if (cls == RAWKEY && !(code & IECODE_UP_PREFIX)) {
                if (code == 0x45 || code == 0x10) running = 0;            /* Esc, Q */
                else if (code == 0x40) paused = !paused;                  /* Space */
                else if (code == 0x23) {                                  /* F */
                    close_display();
                    fullscreen = !fullscreen;
                    if (!open_display()) {
                        close_display();
                        fullscreen = 0;
                        if (!open_display()) return 0;
                    }
                    last = mark = now_ticks(); frames = 0;
                }
            }
        }
        now = now_ticks();
        dt = (int)(now - last);
        if (dt < 0 || dt > 25) dt = 1;
        last = now;
        if (!paused)
            for (k = 0; k < dt && k < 5; k++)
                sim_tick();
        draw_frame();
        frames++;
        if ((LONG)(now - mark) >= 100) {                  /* every 2 s */
            set_title(frames * 50 / (int)(now - mark));
            frames = 0; mark = now;
        }
    }
    return 1;
}

int main(int argc, char **argv)
{
    int rc = 20;
    out = Output();
    if (argc > 1) {
        const char *a = argv[1];
        if ((a[0] & ~0x20) == 'R' && (a[1] & ~0x20) == 'E' && (a[2] & ~0x20) == 'P')
            return report();
        if ((a[0] & ~0x20) == 'B' && (a[1] & ~0x20) == 'E')
            return bench();
        if ((a[0] & ~0x20) == 'F' && (a[1] & ~0x20) == 'U')
            fullscreen = 1;                                  /* start full screen */
        else {
            puts_out("Rubik 1.0 - (c) 2026 Desert Palms Software. Freeware.\nUsage: rubik [FULL]\n"
                     "Keys: F full screen, Space pause, Esc or Q quit\n");
            return 5;
        }
    }
    IntuitionBase = (struct IntuitionBase *)OpenLibrary((CONST_STRPTR)"intuition.library", 33);
    GfxBase = (struct GfxBase *)OpenLibrary((CONST_STRPTR)"graphics.library", 33);
    if (!IntuitionBase || !GfxBase) goto out;
    chipmem = (UWORD *)AllocMem(16, MEMF_CHIP | MEMF_CLEAR);
    if (!chipmem) goto out;
    chipmem[0] = 0xAAAA; chipmem[1] = 0x5555;            /* checker pattern; chipmem+2 = blank pointer */
    if (!open_display()) goto out;
    if (run()) rc = 0;
out:
    close_display();
    if (chipmem) FreeMem(chipmem, 16);
    if (GfxBase) CloseLibrary((struct Library *)GfxBase);
    if (IntuitionBase) CloseLibrary((struct Library *)IntuitionBase);
    return rc;
}
