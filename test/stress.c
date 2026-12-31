/* SPDX-License-Identifier: GPL-3.0-or-later
   Copyright (C) 2026 Trevor792221
   PS2 linking exception: see LICENSE-EXCEPTION.md */
/* Stress test: the real protocol code against a simulated deck on a bad day.
   usage: stress [first seed] [seeds]. Needs no PS2. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../ee/mds.h"
#include "../ee/title.h"
static unsigned t; static unsigned long long rs; static int fails, verbose;
static unsigned rnd(unsigned n) { rs = rs * 6364136223846793005ull + 1442695040888963407ull; return n ? (unsigned)(rs >> 33) % n : 0; }
#define P(pct10) (rnd(1000) < (unsigned)(pct10))              /* chance in tenths of a percent */
/* what goes wrong, per run */
static int hadflip, drop, flip, dup, slow, deaf, refuse, chatter;
static struct { int power, remote, mode, trk, disc, last, etime, rec, tot, ln[256]; unsigned tick, busy, tocat; char dt[300]; char nm[256][300]; } D;
#define WN 65536
static struct { unsigned at; unsigned char b; } wire[WN]; static int wh, wt; static unsigned wfree;
static unsigned char in[64]; static int inn; static int badtx, sent; static unsigned lastsent, mingap = 9999;
static void newdisc(int n) {
    static const char *w[] = { "Love", "Night", "\xD0\xC6\xC3\xDE\xA8\xBD\xB8", "Caf\xE9", "oooo", "Live (1999)", "~", "o\x7F", "Track", "\x83\x5C" }; int i;
    D.last = n; D.disc = 1; D.trk = n ? 1 : 0; D.mode = 0; D.tocat = t + 1000 + rnd(3000);
    for (i = 0; i <= n; i++) { char *s = D.nm[i]; int len = P(150) ? 0 : P(100) ? 16 * (1 + rnd(4)) : P(50) ? 200 + rnd(90) : 1 + rnd(40); s[0] = 0;
        while ((int)strlen(s) < len) { strcat(s, w[rnd(10)]); if (P(300)) strcat(s, " "); } s[len] = 0; }
    strcpy(D.dt, D.nm[0]); D.tot = 0; for (i = 1; i <= n; i++) D.tot += D.ln[i] = 4 + rnd(50); D.tot += n ? rnd(n / 2 + 1) : 0; }
static void put(const unsigned char *p, int n) { int i; if (P(dup)) { dup = -dup; put(p, n); dup = -dup; }
    for (i = 0; i < n; i++) { unsigned char b = p[i]; if (P(drop)) continue; if (P(flip)) b ^= 1 << rnd(8); if ((int)(wfree - t) < 4) wfree = t + 4 + (P(slow) ? rnd(900) : rnd(20)); wfree++; wire[wh].at = wfree; wire[wh].b = b; wh = (wh + 1) % WN; } }
static void rep(const int *d, int n) { unsigned char p[40] = { 0x6F, n + 5, 5, 0x47 }; int i; for (i = 0; i < n; i++) p[4 + i] = d[i]; p[4 + n] = 0xFF; put(p, n + 5); }
#define R(...) do { int d_[] = { __VA_ARGS__ }; rep(d_, sizeof d_ / sizeof *d_); } while (0)
static void nam(int a, int b, int id, const char *s, int none) { int l = strlen(s), k; if (!l) { R(0x20, none); return; }
    for (k = 0; k * 16 < l; k++) { int d[19] = { 0x20, k ? b : a, k ? k + 1 : id }, i; for (i = 0; i < 16; i++) d[3 + i] = k * 16 + i < l ? (unsigned char)s[k * 16 + i] : 0; rep(d, 19); } }
static void cmd(const unsigned char *p, int n) { int a = p[4], b = n > 6 ? p[5] : -1, toc = D.disc && (int)(t - D.tocat) >= 0;
    if (!D.power || P(deaf)) return;
    if (a == 0x10) { if (b == 3) { if (D.mode == 1 || D.mode == 2) { D.mode = 0; D.busy = t + rnd(3000); } if (!D.remote) D.etime = 0; } D.remote = b == 3; R(0x10, b); return; }
    if (!D.remote || P(refuse)) { R(0x40, 3); return; }
    if (a == 0) return;
    if (a == 7) { D.etime = b == 0x10; return; }
    if (a == 2 && b == 0x40) { D.disc = 0; D.mode = 3; R(2, 0x40); return; }
    if (a == 2 || a == 3) { if (!toc || !D.last) { R(0x40, 3); return; }
        if (a == 3) { if (n != 9 || p[7] < 1 || p[7] > D.last) { if (n != 9) badtx++; R(0x40, 3); return; } D.trk = p[7]; D.mode = 1; D.tick = t; D.rec = 0; R(2, 1); return; }
        if (b == 1) { if (D.mode != 1) { D.mode = 1; D.tick = t; } R(2, 1); } else if (b == 2) { if (D.mode) D.busy = t + rnd(1500); D.mode = 0; D.rec = 0; R(2, 2); }
        else if (b == 3) { if (D.mode) { D.mode = D.mode == 1 ? 2 : 1; D.tick = t; } R(2, 3); } else if (b == 0x15) { if (D.trk > 1) D.trk--; D.rec = 0; } else if (b == 0x16) { if (D.trk < D.last) D.trk++; D.rec = 0; } else if (b != 0x13 && b != 0x14) badtx++; return; }
    if (a != 0x20) { badtx++; return; }
    if (b == 0x20) { R(0x20, 0x20, (D.disc ? 0x20 : 0) | (D.disc ? D.mode : 3), toc ? 0xA0 : 0, 1, 1, D.trk); return; }
    if (b == 0x44) { if (toc) R(0x20, 0x60, 1, D.last ? 1 : 0, D.last, D.tot / 60, D.tot % 60, 0); else R(0x20, 0x89); return; }
    if (b == 0x45) { if (n != 9 || p[6] != 1) badtx++; if (!toc || p[7] < 1 || p[7] > D.last) R(0x40, 3); else R(0x20, 0x62, 1, 0, D.ln[p[7]] / 60, D.ln[p[7]] % 60); return; }
    if (b == 0x54) { R(0x20, 0x54, 1, 74, 0); return; }
    if (b == 0x48 || b == 0x4A) { if (D.mode || !toc) { R(0x40, 3); return; } if ((int)(D.busy - t) > 0) { if (P(500)) R(0x40, 3); return; }
        if (b == 0x48) nam(0x48, 0x49, 1, D.dt, 0x85); else if (p[6] >= 1 && p[6] <= D.last) nam(0x4A, 0x4B, p[6], D.nm[p[6]], 0x86); else R(0x40, 3); return; }
    badtx++; }
static int deck(const unsigned char *p, int n) { sent++; if (t - lastsent < mingap) mingap = t - lastsent; lastsent = t;
    if (n != p[1] || n < 6 || n > 12 || p[0] != 0x7E || p[2] != 5 || p[3] != 0x47 || p[n - 1] != 0xFF) { badtx++; return n; }
    if (P(20)) return -1; cmd(p, n); return n; }
static void checks(const char *when, int seed) { int i;
#define CK(c) do { if (!(c)) { printf("seed %d %s t=%u: broken: %s\n", seed, when, t, #c); fails++; return; } } while (0)
    CK(mds.last >= 0 && mds.last <= 255); CK(mds.track >= 0 && mds.track <= 255); CK(mds.namesleft >= 0 && mds.namesleft <= 255); CK(badtx == 0);
    for (i = 0; i <= 255; i++) CK(memchr(mds.name[i], 0, MDS_NAMELEN)); CK(memchr(mds.disc, 0, MDS_NAMELEN)); }
static void step(int seed) { t++;
    if (D.power && D.mode == 1 && D.disc && t - D.tick >= 1000) { D.tick += 1000; D.rec++; if (D.rec > 40) { D.rec = 0; if (D.trk < D.last) D.trk++; else { D.mode = 0; } } if (D.etime && D.remote) R(0x20, 0x51, D.trk, 1, D.rec / 60, D.rec % 60); }
    while (wt != wh && (int)(t - wire[wt].at) >= 0) { mds_rx(wire[wt].b, t); wt = (wt + 1) % WN; }
    if (P(chatter)) mds_rx(rnd(256), t);
    if (t % 17 == 0) mds_tick(t); if (t % 5000 == 0) checks("during", seed); }
static void user(void) { switch (rnd(12)) { case 0: case 1: mds_play_track(1 + rnd(mds.last ? mds.last : 1)); break; case 2: mds_cmd2(2, 2); break; case 3: mds_cmd2(2, 3); break; case 4: mds_cmd2(2, 0x15); break; case 5: mds_cmd2(2, 0x16); break;
    case 6: mds_cmd2(2, 0x13); break; case 7: mds_cmd2(2, 0x14); break; case 8: mds_ff_release(); break; case 9: mds_cmd2(2, 1); break; case 10: if (P(150)) mds_cmd2(2, 0x40); break; case 11: { unsigned short u[MDS_NAMELEN]; int i = rnd(256); char o[MDS_NAMELEN]; title_decode(mds.name[i], u, MDS_NAMELEN); title_disc(mds.disc, o, sizeof o); } } }
int main(int c, char **v) { int s0 = c > 1 ? atoi(v[1]) : 1, n = c > 2 ? atoi(v[2]) : 200, s, slowest = 0; unsigned long long total = 0; verbose = c > 3;
    for (s = s0; s < s0 + n; s++) { int i, hard = s % 4, k, was = fails; unsigned a; rs = s * 7919ull + 13; t = 1000000u + s * 700001u; for (i = 0; i < 9; i++) rnd(1);
        memset(&D, 0, sizeof D); wh = wt = inn = 0; wfree = D.busy = D.tick = t; badtx = 0; lastsent = t;
        drop = hard ? rnd(hard * 4) : 0; flip = hard ? rnd(hard * 4) : 0; dup = hard ? rnd(20) : 0; slow = rnd(60); deaf = hard ? rnd(80) : 0; refuse = hard ? rnd(60) : 0; chatter = hard == 3 ? rnd(4) : 0;
        D.power = 1; newdisc(P(80) ? 0 : P(120) ? 255 : 1 + rnd(30)); if (P(500)) D.mode = D.last ? 1 : 0; D.trk = D.last ? 1 + rnd(D.last) : 0;
        mds_init(deck, NULL); mds_link(1);
        for (k = 0; k < 600000; k++) { step(s); if (P(k % 60000 < 5000 ? 30 : 1)) user();
            if (rnd(120000) == 0) mds_link(0); if (rnd(4000) == 0) mds_link(1);                       /* adapter pulled out and put back */
            if (rnd(150000) == 0) { D.power = 0; D.remote = 0; D.mode = 0; } if (!D.power && rnd(8000) == 0) { D.power = 1; D.tocat = t + 3000; }   /* deck switched off and on */
            if (!D.disc && rnd(6000) == 0) newdisc(P(80) ? 0 : 1 + rnd(40)); }
        /* everything settles: a healthy deck, and nobody touching it. The app must sort itself out. */
        hadflip = flip || chatter;
        drop = flip = dup = slow = deaf = refuse = chatter = 0; D.power = 1; if (!D.disc) newdisc(12); mds_link(1); if (D.mode) { D.mode = 0; }
        for (a = 0; a < 400000; a++) { step(s); if (a % 3000 == 0 && D.mode < 3) D.mode = 0; if (a % 500 == 0) { int ok = mds.remote && D.remote && mds.last == D.last && !mds.namesleft && mds.mode == MODE_STOP; char w[MDS_NAMELEN]; if (hadflip) { if (ok) break; continue; }      /* the protocol has no checksum, so a changed letter can't be noticed */
                for (i = 1; ok && i <= D.last; i++) { snprintf(w, sizeof w, "%s", D.nm[i]); if (w[0] ? mds.namestate[i] != NAME_HAVE || strcmp(w, mds.name[i]) : mds.namestate[i] != NAME_NONE) ok = 0; }
                snprintf(w, sizeof w, "%s", D.dt); if (ok && D.last && (w[0] ? strcmp(w, mds.disc) != 0 : mds.discstate != NAME_NONE)) ok = 0; if (ok && !D.last && !mds_blank()) ok = 0; { int s = 0; for (i = 1; ok && i <= D.last; i++) { if (mds.len[i] < 0) ok = 0; s += mds.len[i]; } if (ok && D.last && (D.tot - s > D.last + 2 || s - D.tot > D.last + 2)) ok = 0; if (ok && D.last && mds_left(1) < 0) ok = 0; } if (ok) break; } }
        if (a >= 400000) { int w = 0; if (verbose) printf("   disc want [%s] got [%s] power %d link-dead %d\n", D.dt, mds.disc, D.power, (int)(wfree - t)); for (i = 1; i <= D.last; i++) { char x[MDS_NAMELEN]; snprintf(x, sizeof x, "%s", D.nm[i]); if (x[0] ? strcmp(x, mds.name[i]) : mds.namestate[i] != NAME_NONE) { w++; if (verbose) printf("   track %d want [%s] got [%s] state %d\n", i, x, mds.name[i], mds.namestate[i]); } }
            printf("seed %d (level %d): never recovered: remote %d/%d tracks %d/%d wrong names %d left %d mode %d/%d toc %d blank %d disc %d\n", s, hard, mds.remote, D.remote, mds.last, D.last, w, mds.namesleft, mds.mode, D.mode, mds.toc, mds_blank(), mds.discstate); fails++; }
        else if ((int)a > slowest) slowest = a;
        else if (D.last) {            /* and it still works: play, watch the clock, stop */
            int n0; mds_play_track(D.last); for (i = 0; i < 9000; i++) step(s);
            if (D.mode != 1 || mds.mode != MODE_PLAY || mds.track != D.trk || mds.sec < 3) { printf("seed %d: play after recovery: deck mode %d app mode %d track %d/%d sec %d\n", s, D.mode, mds.mode, mds.track, D.trk, mds.sec); fails++; }
            n0 = D.mode; mds_cmd2(2, 2); for (i = 0; i < 1500; i++) step(s); if (D.mode || mds.mode) { printf("seed %d: stop failed\n", s); fails++; } }
        checks("after", s); (void)was; total += 600000 + a; }
    printf("%d runs, %llu simulated hours, %d packets sent, shortest gap %u ms, slowest recovery %.1f s: %d problems\n", n, total / 3600000, sent, mingap, slowest / 1000., fails); return fails != 0; }
