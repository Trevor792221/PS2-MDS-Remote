/* SPDX-License-Identifier: GPL-3.0-or-later
   Copyright (C) 2026 Trevor792221
   PS2 linking exception: see LICENSE-EXCEPTION.md */
/* Screen drawing. 640x448 interlaced, so nothing horizontal is thinner than 2 lines. */
#include <gsKit.h>
#include <dmaKit.h>
#include <kernel.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "art.h"
#include "font.h"
#include "mds.h"
#include "title.h"
#include "ui.h"

#define RGBA(r, g, b, a) GS_SETREG_RGBAQ(r, g, b, a, 0)
#define HEX(h, a) RGBA(((h) >> 16) & 255, ((h) >> 8) & 255, (h) & 255, a)
#define OPAQUE 0x80

#define C_TEXT   0xD8E2F4
#define C_DIM    0xA9B8D6
#define C_WHITE  0xFFFFFF
#define C_VFD    0x86F5E4     /* fluorescent display */
#define C_VFDOFF 0x3F7A74
#define C_VFDLOW 0x12302F     /* unlit segments */
#define C_AMBER  0xFFB848
#define C_RED    0xFF6A5C

extern unsigned char art_bin[];
static GSGLOBAL *gs;
static GSTEXTURE tex;
static u32 clut[256] __attribute__((aligned(128)));
static unsigned frame;
static float spin;

/* ---- primitives ---- */
static void box(float x, float y, float w, float h, u64 c) { gsKit_prim_sprite(gs, x, y, x + w, y + h, 1, c); }
static void grad(float x, float y, float w, float h, u64 a, u64 b, u64 c, u64 d)
{
    gsKit_prim_quad_gouraud(gs, x, y, x + w, y, x, y + h, x + w, y + h, 1, a, b, c, d);
}
static void tri(float x1, float y1, float x2, float y2, float x3, float y3, u64 c)
{
    gsKit_prim_triangle(gs, x1, y1, x2, y2, x3, y3, 1, c);
}
static void stroke(float x1, float y1, float x2, float y2, float t, u64 c)
{
    float dx = x2 - x1, dy = y2 - y1, l = sqrtf(dx * dx + dy * dy), nx = -dy / l * t / 2, ny = dx / l * t / 2;
    gsKit_prim_quad(gs, x1 + nx, y1 + ny, x2 + nx, y2 + ny, x1 - nx, y1 - ny, x2 - nx, y2 - ny, 1, c);
}

static const glyph_t *glyph(int f, int c)
{
    const glyph_t *g = fonts[f].g;
    if (c >= 32 && c <= 126) return g + c - 32;
    if (c >= 160 && c <= 255) return g + 95 + c - 160;
    return g + 95 + 96 + kana_index[(c >> 8) == 0x30 ? c & 255 : 0];          /* 0 gives the box */
}
static int width16(int f, const u16 *s) { int w = 0; while (*s) w += glyph(f, *s++)->adv; return w; }

/* y is the top of the line; maxw > 0 shortens with dots */
static int text16(int f, int x, int y, int col, int maxw, const u16 *s)
{
    static const u16 dots[] = { '.', '.', '.', 0 };
    /* the GS treats 0x80 as full brightness when it tints a texture */
    u64 c = RGBA(((col >> 16) & 255) >> 1, ((col >> 8) & 255) >> 1, (col & 255) >> 1, OPAQUE);
    int cut = maxw > 0 && width16(f, s) > maxw, limit = x + maxw - (cut ? width16(f, dots) : 0), h = fonts[f].h;
    while (*s) {
        const glyph_t *g = glyph(f, *s);
        if (cut && x + g->adv > limit) { s = dots; cut = 0; continue; }
        if (*s != ' ')
            gsKit_prim_sprite_texture(gs, &tex, x + g->ox, y, g->x, g->y, x + g->ox + g->w, y + h, g->x + g->w, g->y + h, 1, c);
        x += g->adv;
        s++;
    }
    return x;
}

/* plain text of our own */
static const u16 *widen(const char *s)
{
    static u16 b[160];
    int i;
    for (i = 0; s[i] && i < 159; i++) b[i] = (unsigned char)s[i];
    b[i] = 0;
    return b;
}
static int width(int f, const char *s) { return width16(f, widen(s)); }
static int text(int f, int x, int y, int col, int maxw, const char *s) { return text16(f, x, y, col, maxw, widen(s)); }
static int textf(int f, int x, int y, int col, const char *fmt, ...)
{
    char b[128];
    va_list a;
    va_start(a, fmt); vsnprintf(b, sizeof(b), fmt, a); va_end(a);
    return text(f, x, y, col, 0, b);
}
static void rtext(int f, int x, int y, int col, const char *s) { text(f, x - width(f, s), y, col, 0, s); }

static void quad(float x1, float y1, float x2, float y2, float x3, float y3, float x4, float y4, u64 c)
{
    gsKit_prim_quad(gs, x1, y1, x2, y2, x3, y3, x4, y4, 1, c);
}

/* ---- background photo, and a MiniDisc that slides in when a disc is loaded ---- */
#define MD_X (604 - SHELL_W)
#define MD_Y (184 + (187 - SHELL_H) / 2)
static GSTEXTURE bgtex, disctex, shelltex, shuttex;
static float shutopen;      /* 0 closed, 1 slid down to uncover the disc */
static float mdin;          /* 0 out of sight, 1 in place */

static void minidisc(int x, int y)
{
    const u64 full = RGBA(0x80, 0x80, 0x80, OPAQUE);
    const float cx = x + DISC_CX, cy = y + DISC_CY, hw = DISC_W / 2.f, hh = DISC_H / 2.f, k = hw / hh;
    const float c = cosf(spin), s = sinf(spin);
    /* corner (a, b) of the disc picture, turned; k allows for pixels being taller than wide */
#define X(a, b) cx + (a) * hw * c - (b) * hh * k * s
#define Y(a, b) cy + (a) * hw / k * s + (b) * hh * c
    gsKit_prim_quad_texture_3d(gs, &disctex, X(-1, -1), Y(-1, -1), 1, 0, 0, X(1, -1), Y(1, -1), 1, DISC_W, 0,
                               X(-1, 1), Y(-1, 1), 1, 0, DISC_H, X(1, 1), Y(1, 1), 1, DISC_W, DISC_H, full);
#undef X
#undef Y
    gsKit_prim_sprite_texture(gs, &shelltex, x, y, 0, 0, x + SHELL_W, y + SHELL_H, SHELL_W, SHELL_H, 1, full);
    x += SHUT_X;
    y += SHUT_Y + (int)(shutopen * SHUT_SLIDE + .5f);
    gsKit_prim_sprite_texture(gs, &shuttex, x, y, 0, 0, x + SHUT_W, y + SHUT_H, SHUT_W, SHUT_H, 1, full);
}

static void background(int disc)
{
    gsKit_prim_sprite_texture(gs, &bgtex, 0, 0, 0, 0, 640, 448, 640, 448, 1, RGBA(0x80, 0x80, 0x80, OPAQUE));
    grad(0, 0, 640, 56, HEX(0, 0x40), HEX(0, 0x40), HEX(0, 0), HEX(0, 0));
    mdin += ((disc ? 1 : 0) - mdin) * .09f;
    {
        /* open while the disc is in use, shut when it stops or leaves; at a steady speed, as a deck does it */
        int open = disc && mdin > .97f && mds.mode != MODE_STOP && mds.mode != MODE_NOPLAY;
        shutopen += open ? .05f : -.05f;
        if (shutopen > 1) shutopen = 1;
        if (shutopen < 0) shutopen = 0;
    }
    if (mdin > .01f) minidisc(MD_X, MD_Y + (int)((1 - mdin) * 275 + .5f));       /* goes in the way its arrow points */
}

/* ---- seven-segment digits, slanted like a deck's display ---- */
#define PX(px, py) x + (px) + (h - (py)) * 0.12f, y + (py)
static void digit(float x, float y, float w, float h, float t, int n)
{
    static const u8 seg[] = { 0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F, 0x40 };
    /* ends of each segment, in half-heights and widths */
    static const u8 e[7][4] = { {0,0,1,0}, {1,0,1,1}, {1,1,1,2}, {0,2,1,2}, {0,1,0,2}, {0,0,0,1}, {0,1,1,1} };
    int i, pass, m = n < 0 ? 0 : seg[n];
    for (pass = 0; pass < 2; pass++) for (i = 0; i < 7; i++) {
        int on = m >> i & 1;
        float ax = e[i][0] * w, ay = e[i][1] * h / 2, bx = e[i][2] * w, by = e[i][3] * h / 2, gap = 0.6f + t * .3f;
        u64 c = HEX(on ? C_VFD : C_VFDLOW, OPAQUE);
        if (on != pass) continue;
        if (ay == by) {
            ax += gap; bx -= gap;
            quad(PX(ax, ay - t / 2), PX(bx, by - t / 2), PX(ax, ay + t / 2), PX(bx, by + t / 2), c);
        } else {
            ay += gap; by -= gap;
            quad(PX(ax - t / 2, ay), PX(ax + t / 2, ay), PX(bx - t / 2, by), PX(bx + t / 2, by), c);
        }
    }
}
static float number(float x, float y, int v, int digits, int zeros)
{
    int i, p = 1;
    for (i = 1; i < digits; i++) p *= 10;
    for (i = 0; i < digits; i++, p /= 10) {
        digit(x, y, 23, 44, 7, v < 0 ? 10 : !zeros && v < p && p > 1 ? -1 : v / p % 10);
        x += 36;
    }
    return x;
}

static void modeicon(float x, float y, int c)
{
    u64 k = HEX(c, OPAQUE);
    switch (mds.mode) {
        case MODE_PLAY: tri(x, y, x + 18, y + 10, x, y + 20, k); break;
        case MODE_PAUSE: case MODE_RECPAUSE: box(x, y, 6, 20, k); box(x + 11, y, 6, 20, k); break;
        case MODE_EJECT: tri(x, y + 12, x + 9, y, x + 18, y + 12, k); box(x, y + 15, 18, 5, k); break;
        case MODE_STOP: box(x, y + 1, 18, 18, k); break;
        default: break;
    }
}

static void disctitle(int x, int y, int maxw, const char *otherwise)
{
    char own[MDS_NAMELEN];
    u16 t[MDS_NAMELEN];
    own[0] = 0;
    if (mds.discstate == NAME_HAVE) { title_disc(mds.disc, own, sizeof(own)); if (!own[0]) otherwise = "NO DISC NAME"; }
    if (own[0]) { title_decode(own, t, MDS_NAMELEN); text16(F_LABEL, x, y, C_VFD, maxw, t); }
    else text(F_LABEL, x, y, C_VFD, maxw, otherwise);
}

/* ---- the display window ---- */
static void display(int timemode)
{
    const int x = 36, y = 58, w = 568, h = 116, blank = mds_blank(), live = mds.remote && mds.last, on = live || blank, lab = on ? C_VFD : C_VFDOFF;
    int i, first, min = on ? mds.min : -1, sec = on ? mds.sec : -1, trkx = x + 104, minx = x + 220, minus = 0;
    float e;
    if (!live) timemode = 0;
    if (timemode) {
        int left = mds_left(timemode == 2);
        min = left < 0 ? -1 : left / 60; sec = left < 0 ? -1 : left % 60;
        if (min > 99) minx -= 36;                    /* long-play discs: make room for a third digit */
        else minus = 1;                              /* the deck puts a minus before time left */
        if (mds.last > 99) trkx -= min > 99 ? 28 : 16;
    }
    box(x - 2, y - 2, w + 4, h + 4, HEX(0x5C74A4, 0x60));
    grad(x, y, w, h, HEX(0x010406, OPAQUE), HEX(0x010406, OPAQUE), HEX(0x04100F, OPAQUE), HEX(0x04100F, OPAQUE));
    grad(x, y, w, 26, HEX(0xFFFFFF, 14), HEX(0xFFFFFF, 14), HEX(0xFFFFFF, 0), HEX(0xFFFFFF, 0));

    if (mds.remote) modeicon(x + 16, y + 36, C_VFD);
    text(F_LABEL, x + 14, y + 62, mds.remote ? C_VFD : C_VFDOFF, 0, mds.remote ? mds_modename() : "NO LINK");

    text(F_LABEL, trkx, y + 8, lab, 0, "TRACK");
    text(F_LABEL, minx, y + 8, lab, 0, "MIN");
    text(F_LABEL, x + 312, y + 8, lab, 0, "SEC");
    number(trkx, y + 34, on ? mds.track : -1, mds.last > 99 ? 3 : 2, 0);
    e = number(minx, y + 34, min, min > 99 ? 3 : 2, 0);
    if (minus) box(x + 202, y + 53, 12, 6, HEX(C_VFD, OPAQUE));
    if (on) { box(e + 1, y + 46, 6, 6, HEX(C_VFD, OPAQUE)); box(e - 1, y + 64, 6, 6, HEX(C_VFD, OPAQUE)); }
    number(x + 312, y + 34, sec, 2, 1);

    /* track calendar: 15 numbers at a time, the current one lit solid */
    first = live && mds.track > 0 ? (mds.track - 1) / 15 * 15 + 1 : 1;
    for (i = 0; i < 15; i++) {
        char b[16];
        int n = first + i, cx = x + 404 + i % 5 * 31, cy = y + 12 + i / 5 * 23, has = live && n <= mds.last;
        int cur = has && n == mds.track && (mds.mode != MODE_PAUSE || frame % 60 < 36);
        if (cur) box(cx, cy, 29, 20, HEX(C_VFD, OPAQUE));
        sprintf(b, "%d", n);
        text(F_LABEL, cx + 14 - width(F_LABEL, b) / 2, cy + 1, cur ? 0x02100F : has ? C_VFD : C_VFDLOW, 0, b);
    }

    if (live) {
        char b[24];
        if (mds.namesleft && mds.mode == MODE_STOP) sprintf(b, "NAMES %d/%d", mds.last - mds.namesleft, mds.last);
        else if (timemode) strcpy(b, timemode == 1 ? "TRACK REMAIN" : "DISC REMAIN");
        else sprintf(b, "TOTAL %d:%02d", mds.totmin, mds.totsec);
        rtext(F_LABEL, x + w - 14, y + h - 24, C_VFD, b);
        disctitle(x + 14, y + h - 24, w - 50 - width(F_LABEL, b), mds.discstate == NAME_NONE ? "NO DISC NAME" : "READING");
    } else if (blank) {
        char b[24];
        disctitle(x + 14, y + h - 24, 340, "BLANK DISC");
        if (mds.remmin >= 0) {
            sprintf(b, "REMAIN %d:%02d", mds.remmin, mds.remsec);
            rtext(F_LABEL, x + w - 14, y + h - 24, C_VFD, b);
        }
    } else if (mds.remote && mds.mode != MODE_EJECT) {
        text(F_LABEL, x + 14, y + h - 24, C_VFD, 0, frame % 60 < 40 ? "TOC READING" : " ");
    }
}

/* ---- track list ---- */
static void list(const ui_t *u)
{
    const int scroll = mds.last > LISTROWS, x = scroll ? 50 : 36, w = MD_X - x - 8;    /* titles stop short of the MiniDisc */
    int i;
    for (i = 0; i < LISTROWS && u->top + i <= mds.last; i++) {
        int t = u->top + i, y = 184 + i * 27, on = t == u->sel, st = mds.namestate[t];
        int col = on ? C_WHITE : st == NAME_HAVE ? C_TEXT : C_DIM;
        u16 full[MDS_NAMELEN], *s = full;
        char b[16];
        if (st == NAME_HAVE) title_decode(mds.name[t], full, MDS_NAMELEN);
        else title_decode(st == NAME_NONE ? "No name" : mds.mode == MODE_STOP ? "Reading" : "Name not read yet", full, MDS_NAMELEN);
        if (on) {
            int g = 0x58 + (int)(sinf(frame * .06f) * 14);
            grad(x, y, w, 26, HEX(0x2F7BFF, g + 24), HEX(0x2F7BFF, 6), HEX(0x1550C8, g + 24), HEX(0x1550C8, 6));
            box(x, y, 5, 26, HEX(0xBFE0FF, OPAQUE));
        }
        if (t == mds.track && (mds.mode == MODE_PLAY || mds.mode == MODE_PAUSE))
            tri(x + 14, y + 6, x + 26, y + 13, x + 14, y + 20, HEX(C_VFD, OPAQUE));
        sprintf(b, "%d", t);
        if (!on) rtext(F_LIST, x + 65, y + 3, 0x02040C, b);
        rtext(F_LIST, x + 64, y + 1, col, b);
        /* a selected title that doesn't fit steps along like the deck's own display */
        if (on && width16(F_LIST, s) > w - 90) {
            int over = 0, p;
            while (s[over] && width16(F_LIST, s + over) > w - 90) over++;
            p = (int)(u->now / 220 % (unsigned)(over + 14)) - 5;
            s += p < 0 ? 0 : p > over ? over : p;
        }
        if (!on) text16(F_LIST, x + 81, y + 3, 0x02040C, w - 88, s);
        text16(F_LIST, x + 80, y + 1, col, w - 88, s);
    }
    if (scroll) {
        float H = LISTROWS * 27 - 2, b = H * LISTROWS / mds.last;
        if (b < 12) b = 12;
        box(36, 184, 8, H, HEX(0x000000, 0x40));
        box(36, 184 + (H - b) * (u->top - 1) / (mds.last - LISTROWS), 8, b, HEX(0x9CC4FF, OPAQUE));
    }
}

/* ---- message window ---- */
static void window(const char *title, int col, const char *a, const char *b, const char *c)
{
    const int x = 76, y = 204, w = 488;
    box(x + 5, y + 6, w, 148, HEX(0x000000, 0x38));
    box(x - 2, y - 2, w + 4, 152, HEX(0x7C98CC, 0x70));
    grad(x, y, w, 148, HEX(0x16284F, OPAQUE), HEX(0x16284F, OPAQUE), HEX(0x070D1E, OPAQUE), HEX(0x070D1E, OPAQUE));
    grad(x, y, w, 32, HEX(0x3567C8, OPAQUE), HEX(0x14306C, OPAQUE), HEX(0x23499A, OPAQUE), HEX(0x0E2352, OPAQUE));
    text(F_LIST, x + 16, y + 4, col, w - 30, title);
    if (a) text(F_LIST, x + 16, y + 44, C_TEXT, w - 30, a);
    if (b) text(F_LIST, x + 16, y + 74, C_TEXT, w - 30, b);
    if (c) text(F_LIST, x + 16, y + 104, C_TEXT, w - 30, c);
}

static void body(const ui_t *u)
{
    char b[64];
    if (u->leaving) { window("Disconnecting", C_WHITE, "Returning control to the deck.", "Please wait.", NULL); return; }
    switch (u->usb->state) {
        case USBSER_NONE:
            window("No serial adapter", C_AMBER, "Connect a USB to RS-232C adapter", "to either USB connector on the", "front of the console."); return;
        case USBSER_SETUP: window("Serial adapter", C_WHITE, "Preparing the adapter.", "Please wait.", NULL); return;
        case USBSER_FAILED:
            sprintf(b, "Error code %03X", u->usb->lasterr);
            window("The adapter did not respond", C_RED, "Disconnect the adapter, then", "connect it again.", b); return;
    }
    if (mds.echo) window("Loopback test passed", C_VFD, "The adapter is sending and receiving.", "Remove the jumper and connect", "the deck.");
    else if (!mds.remote) window("Waiting for the deck", C_AMBER, "Turn on the MiniDisc deck and check", "the crossover cable on its", "RS-232C connector.");
    else if (mds.mode == MODE_EJECT) window("No disc", C_WHITE, "Insert a MiniDisc.", NULL, NULL);
    else if (mds_blank()) {
        if (mds.remmin >= 0) sprintf(b, "Recording time: %d min %02d sec", mds.remmin, mds.remsec);
        else strcpy(b, mds.recordable ? "It can be recorded on." : "It can't be recorded on.");
        window("Blank disc", C_WHITE, "There are no tracks on this disc.", b, NULL);
    } else if (mds.last) list(u);
}

/* ---- button guide ---- */
static int button(int x, int y, char k, const char *label)
{
    const float cx = x + 9, cy = y + 10;
    u64 c;
    int i;
    switch (k) {
        case 'x':
            c = HEX(0x7FB2FF, OPAQUE);
            stroke(cx - 7, cy - 7, cx + 7, cy + 7, 3.4f, c); stroke(cx + 7, cy - 7, cx - 7, cy + 7, 3.4f, c); break;
        case 'o':
            c = HEX(0xFF7A74, OPAQUE);
            for (i = 0; i < 20; i++) {
                float a = i * .314159f, b = a + .33f;
                gsKit_prim_quad(gs, cx + cosf(a) * 5.4f, cy + sinf(a) * 5.4f, cx + cosf(b) * 5.4f, cy + sinf(b) * 5.4f,
                                cx + cosf(a) * 8.6f, cy + sinf(a) * 8.6f, cx + cosf(b) * 8.6f, cy + sinf(b) * 8.6f, 1, c);
            }
            break;
        case 's':
            c = HEX(0xF29AD8, OPAQUE);
            box(cx - 8, cy - 8, 16, 3, c); box(cx - 8, cy + 5, 16, 3, c); box(cx - 8, cy - 5, 3, 10, c); box(cx + 5, cy - 5, 3, 10, c); break;
        case 't':
            c = HEX(0x62E0A8, OPAQUE);
            stroke(cx, cy - 8, cx + 8, cy + 6, 3.2f, c); stroke(cx, cy - 8, cx - 8, cy + 6, 3.2f, c); box(cx - 9, cy + 5, 18, 3, c); break;
    }
    return text(F_LABEL, x + 25, y + 1, C_TEXT, 0, label) + 22;
}
static int key(int x, int y, const char *k, const char *label)
{
    int w = width(F_LABEL, k) + 12;
    box(x, y, w, 20, HEX(0xA9BCDF, 0x70));
    text(F_LABEL, x + 6, y + 1, 0x071024, 0, k);
    return text(F_LABEL, x + w + 7, y + 1, C_TEXT, 0, label) + 18;
}

static int arrows(int x, int y, int vertical, const char *label)
{
    const u64 c = HEX(0x071024, OPAQUE);
    box(x, y, 40, 20, HEX(0xA9BCDF, 0x70));
    if (vertical) { tri(x + 13, y + 5, x + 7, y + 15, x + 19, y + 15, c); tri(x + 27, y + 15, x + 21, y + 5, x + 33, y + 5, c); }
    else { tri(x + 7, y + 10, x + 16, y + 4, x + 16, y + 16, c); tri(x + 33, y + 10, x + 24, y + 4, x + 24, y + 16, c); }
    return text(F_LABEL, x + 47, y + 1, C_TEXT, 0, label) + 20;
}

static void guide(const ui_t *u)
{
    int x = 36;
    grad(0, 378, 640, 70, HEX(0x000000, 0x38), HEX(0x000000, 0x38), HEX(0x000000, 0x68), HEX(0x000000, 0x68));
    box(36, 378, 568, 2, HEX(0x6D8CC6, 0x50));
    if (u->leaving) return;
    if (u->diag) { x = key(x, 388, "SELECT", "Back"); key(x, 388, "START", "Exit"); return; }
    if (mds.remote && !mds.last) x = key(36, 412, "L2+R2", "Eject");
    else if (mds.remote) {
        x = button(x, 386, 'x', "Play"); x = button(x, 386, 'o', "Stop"); x = button(x, 386, 's', "Pause");
        x = arrows(x, 386, 1, "Select"); x = arrows(x, 386, 0, "Skip"); button(x, 386, 't', "Time");
        x = key(36, 412, "L1 R1", "Search"); x = key(x, 412, "L2+R2", "Eject");
    }
    x = key(x, 412, "SELECT", "Service");
    key(x, 412, "START", "Exit");
}

static void header(const ui_t *u)
{
    int ok = u->usb->state == USBSER_READY && mds.remote;
    const char *s = u->diag ? "SERVICE" : ok ? "CONNECTED" : u->usb->state == USBSER_READY ? "WAITING" : "OFFLINE";
    int c = ok ? 0x62F09A : C_AMBER, w = width(F_LABEL, s);
    int x = text(F_TITLE, 36, 21, C_WHITE, 0, "MDS REMOTE");
    text(F_LABEL, x + 14, 31, C_DIM, 0, "MiniDisc Deck Control");
    text(F_LABEL, 604 - w, 31, c, 0, s);
    box(604 - w - 18, 36, 10, 10, HEX(c, ok || frame % 50 < 30 ? OPAQUE : 0x28));
}

static void service(const ui_t *u)
{
    static const char *const chip[] = { "None", "FTDI", "PL2303", "CP210x", "CH340" };
    int i, n = u->usb->chip;
    box(34, 56, 572, 316, HEX(0x5C74A4, 0x60));
    box(36, 58, 568, 312, HEX(0x03060E, OPAQUE));
    textf(F_LABEL, 50, 66, C_VFD, "Adapter %s %04X:%04X", chip[n < 0 || n > 4 ? 0 : n], u->usb->vid, u->usb->pid);
    textf(F_LABEL, 320, 66, C_VFD, "USB error %03X   Bytes lost %d", u->usb->lasterr, u->usb->rxlost);
    box(50, 90, 540, 2, HEX(0x5C74A4, 0x60));
    for (i = 0; i < LOGN; i++) {
        const char *l = u->log[(u->logpos + i) % LOGN];
        text(F_MONO, 50, 98 + i * 22, l[0] == 'T' ? C_AMBER : C_TEXT, 0, l);
    }
    /* the title under the bar exactly as it came, for working out odd characters */
    box(50, 322, 540, 2, HEX(0x5C74A4, 0x60));
    if (mds.last && mds.namestate[u->sel] == NAME_HAVE) {
        const unsigned char *r = (const unsigned char *)mds.name[u->sel];
        for (n = 0; n < 2; n++) {
            char b[64];
            int k = n ? sprintf(b, "        ") : sprintf(b, "NAME%3d ", u->sel);
            for (i = 0; i < 15 && *r; i++) k += sprintf(b + k, "%02X ", *r++);
            text(F_MONO, 50, 327 + n * 21, C_VFD, 0, b);
        }
    }
}

static void flip(void)
{
    gsKit_queue_exec(gs);
    gsKit_sync_flip(gs);
}

void ui_draw(const ui_t *u)
{
    frame++;
    if (mds.mode == MODE_PLAY && mds.remote) spin += .035f;
    if (spin > 6.2831853f) spin -= 6.2831853f;
    background(mds.remote && mds.last && !u->leaving && u->usb->state == USBSER_READY);
    header(u);
    if (u->diag) service(u);
    else {
        display(u->time);
        body(u);
        if (mds.note && u->now - mds.notetime < 2500 && mds.remote && !u->leaving) {
            int w = width(F_LABEL, mds.note) + 28;
            box(320 - w / 2 - 2, 340, w + 4, 30, HEX(C_AMBER, OPAQUE));
            box(320 - w / 2, 342, w, 26, HEX(0x1A1206, OPAQUE));
            text(F_LABEL, 320 - w / 2 + 14, 346, C_AMBER, 0, mds.note);
        }
    }
    guide(u);
    if (frame < 48) box(0, 0, 640, 448, HEX(0, OPAQUE - frame * OPAQUE / 48));
    flip();
}

void ui_fatal(const char *what, int code)
{
    char b[64];
    sprintf(b, "%s (%d)", what, code);
    for (;;) {
        frame++;
        background(0);
        window("The program could not start", C_RED, b, "Turn the console off and on,", "then try again.");
        flip();
    }
}

void ui_init(void)
{
    int i;
    gs = gsKit_init_global();
    gs->PSM = GS_PSM_CT32;
    gs->ZBuffering = GS_SETTING_OFF;
    gs->DoubleBuffering = GS_SETTING_ON;
    gs->PrimAlphaEnable = GS_SETTING_ON;
    gs->PrimAAEnable = GS_SETTING_OFF;
    dmaKit_init(D_CTRL_RELE_OFF, D_CTRL_MFD_OFF, D_CTRL_STS_UNSPEC, D_CTRL_STD_OFF, D_CTRL_RCYC_8, 1 << DMA_CHANNEL_GIF);
    dmaKit_chan_init(DMA_CHANNEL_GIF);
    gsKit_init_screen(gs);
    gsKit_mode_switch(gs, GS_ONESHOT);
    gsKit_set_primalpha(gs, GS_SETREG_ALPHA(0, 1, 0, 1, 0), 0);
    gsKit_set_test(gs, GS_ATEST_OFF);

    for (i = 0; i < 256; i++) {                 /* white, alpha ramp, in the GS's shuffled CLUT order */
        int j = (i & 0x18) == 8 ? i + 8 : (i & 0x18) == 16 ? i - 8 : i;
        clut[j] = 0xFFFFFF | (u32)((i * 128 + 127) / 255) << 24;
    }
    tex.Width = ATLAS_W; tex.Height = ATLAS_H;
    tex.PSM = GS_PSM_T8; tex.ClutPSM = GS_PSM_CT32;
    tex.Mem = (u32 *)font_atlas; tex.Clut = clut;
    tex.Filter = GS_FILTER_NEAREST;
    gsKit_setup_tbw(&tex);
    tex.Vram = gsKit_vram_alloc(gs, gsKit_texture_size(ATLAS_W, ATLAS_H, GS_PSM_T8), GSKIT_ALLOC_USERBUFFER);
    tex.VramClut = gsKit_vram_alloc(gs, gsKit_texture_size(16, 16, GS_PSM_CT32), GSKIT_ALLOC_USERBUFFER);
    SyncDCache(font_atlas, font_atlas + ATLAS_W * ATLAS_H);
    SyncDCache(clut, clut + 256);
    gsKit_texture_upload(gs, &tex);

    bgtex.Width = 640; bgtex.Height = 448; bgtex.PSM = GS_PSM_T8; bgtex.ClutPSM = GS_PSM_CT32; bgtex.Filter = GS_FILTER_NEAREST;
    gsKit_setup_tbw(&bgtex);
    bgtex.Vram = gsKit_vram_alloc(gs, gsKit_texture_size(640, 448, GS_PSM_T8), GSKIT_ALLOC_USERBUFFER);
    bgtex.VramClut = gsKit_vram_alloc(gs, gsKit_texture_size(16, 16, GS_PSM_CT32), GSKIT_ALLOC_USERBUFFER);
    disctex.Width = DISC_W; disctex.Height = DISC_H; disctex.PSM = GS_PSM_CT32; disctex.Filter = GS_FILTER_LINEAR;
    disctex.Mem = (u32 *)(art_bin + BG_BYTES);
    shelltex.Width = SHELL_W; shelltex.Height = SHELL_H; shelltex.PSM = GS_PSM_CT32; shelltex.Filter = GS_FILTER_NEAREST;
    shelltex.Mem = (u32 *)(art_bin + BG_BYTES + ((DISC_W * DISC_H * 4 + 63) & ~63));
    shuttex.Width = SHUT_W; shuttex.Height = SHUT_H; shuttex.PSM = GS_PSM_CT32; shuttex.Filter = GS_FILTER_NEAREST;
    shuttex.Mem = (u32 *)((unsigned char *)shelltex.Mem + ((SHELL_W * SHELL_H * 4 + 63) & ~63));
    gsKit_setup_tbw(&disctex); gsKit_setup_tbw(&shelltex); gsKit_setup_tbw(&shuttex);
    shuttex.Vram = gsKit_vram_alloc(gs, gsKit_texture_size(SHUT_W, SHUT_H, GS_PSM_CT32), GSKIT_ALLOC_USERBUFFER);
    disctex.Vram = gsKit_vram_alloc(gs, gsKit_texture_size(DISC_W, DISC_H, GS_PSM_CT32), GSKIT_ALLOC_USERBUFFER);
    shelltex.Vram = gsKit_vram_alloc(gs, gsKit_texture_size(SHELL_W, SHELL_H, GS_PSM_CT32), GSKIT_ALLOC_USERBUFFER);
    if (shelltex.Vram == GSKIT_ALLOC_ERROR) printf("out of video memory\n");
    gsKit_texture_upload(gs, &disctex);
    gsKit_texture_upload(gs, &shelltex);
    gsKit_texture_upload(gs, &shuttex);
    bgtex.Clut = (u32 *)art_bin; bgtex.Mem = (u32 *)(art_bin + 1024);
    gsKit_texture_upload(gs, &bgtex);
}
