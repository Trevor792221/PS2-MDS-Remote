/* SPDX-License-Identifier: GPL-3.0-or-later
   Copyright (C) 2026 Trevor792221
   PS2 linking exception: see LICENSE-EXCEPTION.md */
/* PC-side test: real protocol code against a simulated MDS-E12. */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "../ee/mds.h"
static unsigned t; static int fails, dead, loop_;
#define OK(c) do { if (c) printf("  pass %s\n", #c); else { printf("  FAIL %s (line %d)\n", #c, __LINE__); fails++; } } while (0)
/* deck */
static struct { int remote, mode, trk, sec, etime, disc; unsigned last; } D;
static const char *names[] = { "Test Disc Number One", "Short", "Exactly 16 chars", "", "A rather long track title here!!X" };
#define NT 4
static struct { unsigned at; unsigned char b; } wire[8192]; static int wh, wt; static unsigned wfree;
static unsigned char last[16]; static int play_cmds, bad;
static void put(const unsigned char *p, int n) { for (int i = 0; i < n; i++) { if (wfree < t + 5) wfree = t + 5; wfree++; wire[wh].at = wfree; wire[wh].b = p[i]; wh = (wh + 1) % 8192; } }
static void rep(int n, const int *d) { unsigned char p[32] = { 0x6F, n + 5, 5, 0x47 }; for (int i = 0; i < n; i++) p[4 + i] = d[i]; p[4 + n] = 0xFF; put(p, n + 5); }
#define R(...) do { int d_[] = { __VA_ARGS__ }; rep(sizeof d_ / sizeof *d_, d_); } while (0)
static int tnreal = 1, tail_;
static void sendname(int first, int cont, int idx) {
    const char *s = names[idx]; int l = strlen(s);
    if (!l) { R(0x20, first == 0x48 ? 0x85 : 0x86); return; }
    for (int k = 0; k * 16 < l; k++) { int d[19] = { 0x20, k ? cont : first, k ? k + 1 : first == 0x4A && tnreal ? idx : 1 };
        if (tail_ && !k && idx == 2) { R(0x20, 0x4B, 2, 'J','U','N','K',0,0,0,0,0,0,0,0,0,0,0,0); R(0x20, 0x4A, 1, 'S','T','A','L','E',0,0,0,0,0,0,0,0,0,0,0); } for (int i = 0; i < 16; i++) d[3 + i] = k * 16 + i < l ? s[k * 16 + i] : 0; rep(19, d); }
}
static const int lens[] = { 0, 180, 200, 240, 134 }; static int len_, lenasked; /* 1 refused in play, 2 unknown command, 3 no reply */
static int blank_; /* 1 zero tracks, 2 NO TOC DATA, 3 no reply, 4 refused */
static int busy_, tpstop_; static unsigned busyend; /* after a forced stop: 1 silent, 2 refuses, 3 says no name, 4 no TOC either */
static int deck(const unsigned char *p, int n) {
    if (loop_) { put(p, n); return n; }
    if (dead) return n;
    if (n != p[1] || p[0] != 0x7E || p[2] != 5 || p[3] != 0x47 || p[n - 1] != 0xFF) { bad++; return n; }
    memcpy(last, p, n);
    int a = p[4], b = n > 6 ? p[5] : -1;
    if (a == 0x10) { if (b == 3) { if (D.mode) busyend = t + 3000; D.remote = 1; D.mode = 0; } else D.remote = 0; R(0x10, b); return n; }
    if (!D.remote) { R(0x40, 3); return n; }
    if (busy_ && (int)(busyend - t) > 0 && a == 0x20 && (b == 0x48 || b == 0x4A || (busy_ == 4 && b == 0x44))) {
        if (busy_ == 2) R(0x40, 3); if (busy_ == 3) R(0x20, b == 0x48 ? 0x85 : 0x86); return n; }
    if (tpstop_ && a == 3 && D.mode) { R(0x40, 3); return n; }
    if (blank_ && a == 0x20 && b == 0x20) { R(0x20, 0x20, 0x20, 0xA0, 1, 1, 0); return n; }
    if (blank_ && a == 0x20 && b == 0x44) { if (blank_ == 1) R(0x20, 0x60, 1, 1, 0, 0, 0, 0); if (blank_ == 2) R(0x20, 0x89); if (blank_ == 4) R(0x40, 3); return n; }
    if (blank_ && a == 0x20 && b == 0x48) { R(0x20, 0x85); return n; }
    if (blank_ && a == 0x20 && b == 0x54) { R(0x20, 0x54, 1, 74, 43); return n; }
    if (a == 2 && b == 1) { if (!D.disc) R(0x40, 3); else { D.mode = 1; D.sec = 0; D.last = t; play_cmds++; R(2, 1); } }
    else if (a == 2 && b == 2) { D.mode = 0; R(2, 2); }
    else if (a == 2 && b == 3) { D.mode = D.mode == 1 ? 2 : 1; R(2, 3); }
    else if (a == 2 && b == 0x16) { D.trk++; }
    else if (a == 2 && b >= 0x13 && b <= 0x15) {}
    else if (a == 2 && b == 0x40) { D.disc = 0; D.mode = 3; R(2, 0x40); }
    else if (a == 3 && b == 0x42) { D.trk = p[7]; D.mode = 1; D.sec = 0; D.last = t; R(2, 1); }
    else if (a == 7) { D.etime = b == 0x10; }
    else if (a == 0x20 && b == 0x20) R(0x20, 0x20, D.disc ? 0x20 | D.mode : 3, D.disc ? 0xA0 : 0, 1, 1, D.trk);
    else if (a == 0x20 && b == 0x44) { if (D.disc) R(0x20, 0x60, 1, 1, NT, 12, 34, 0); else R(0x20, 0x89); }
    else if (a == 0x20 && b == 0x45 && n == 9 && p[6] == 1) { lenasked++; if (len_ == 2) R(0x40, 1); else if (len_ == 1 && D.mode) R(0x40, 3); else if (len_ != 3 && p[7] >= 1 && p[7] <= NT) R(0x20, 0x62, 1, 0, lens[p[7]] / 60, lens[p[7]] % 60); }
    else if (a == 0x20 && b == 0x48) { if (D.mode) R(0x40, 3); else sendname(0x48, 0x49, 0); }
    else if (a == 0x20 && b == 0x4A) { if (D.mode) R(0x40, 3); else sendname(0x4A, 0x4B, p[6]); }
    else if (a == 0) {} else bad++;
    return n;
}
static void run(int ms) {
    while (ms--) { t++;
        if (D.mode == 1 && t - D.last >= 1000) { D.last = t; D.sec++; if (D.etime && D.remote) R(0x20, 0x51, D.trk, 1, D.sec / 60, D.sec % 60); }
        while (wt != wh && wire[wt].at <= t) { mds_rx(wire[wt].b, t); wt = (wt + 1) % 8192; }
        if (t % 16 == 0) mds_tick(t);
    }
}
int main(void) {
    D.disc = 1; D.trk = 1; mds_init(deck, NULL);
    puts("connect"); run(500); OK(!mds.remote); mds_link(1); run(8000);
    OK(mds.remote); OK(mds.tocread); OK(mds.last == 4); OK(mds.totmin == 12 && mds.totsec == 34);
    OK(!strcmp(mds.disc, names[0])); OK(!strcmp(mds.name[1], "Short")); OK(!strcmp(mds.name[2], names[2]));
    OK(mds.namestate[3] == NAME_NONE); OK(!strcmp(mds.name[4], names[4])); OK(D.etime);
    puts("transport"); mds_cmd2(2, 1); run(3500); OK(D.mode == 1); OK(mds.mode == MODE_PLAY); OK(mds.sec == 3); OK(play_cmds == 1);
    mds_cmd2(2, 3); run(400); OK(mds.mode == MODE_PAUSE); mds_play_track(4); run(1500); OK(D.trk == 4 && mds.track == 4 && mds.mode == MODE_PLAY);
    mds_cmd2(2, 0x14); run(200); OK(last[5] == 0x14 || D.mode == 1); mds_ff_release(); run(700); mds_cmd2(2, 2); run(300); OK(mds.mode == MODE_STOP);
    puts("eject and reload"); mds_cmd2(2, 0x40); run(1500); OK(mds.mode == MODE_EJECT); OK(mds.last == 0); mds_cmd2(2, 1); run(500); OK(mds.note && strstr(mds.note, "can't"));
    D.disc = 1; D.mode = 0; run(6000); OK(mds.last == 4); OK(!strcmp(mds.name[4], names[4]));
    puts("noise on the line"); srand(1); for (int i = 0; i < 20000; i++) { mds_rx(rand(), t); if (i % 50 == 0) t++; } run(3000); OK(1);
    mds_cmd2(2, 1); run(500); OK(D.mode == 1);
    puts("release"); mds_remote_off(); OK(!D.remote); OK(bad == 0);
    puts("blank disc, however the deck reports it");
    for (blank_ = 1; blank_ <= 4; blank_++) { mds_link(0); wh = wt = 0; D.remote = D.etime = D.mode = 0; mds_link(1); run(8000); OK(mds_blank() && mds.recordable); OK(mds.remmin == 74 && mds.remsec == 43); OK(bad == 0); }
    blank_ = 0; mds_link(0); wh = wt = 0; D.remote = 0; mds_link(1); run(8000); OK(!mds_blank() && mds.last == 4);
    puts("connecting while the deck was already playing track 3");
    for (busy_ = 1; busy_ <= 4; busy_++) {
        mds_link(0); wh = wt = 0; D.remote = D.etime = 0; D.mode = 1; D.trk = 3; mds_link(1); run(14000);
        OK(mds.last == 4 && mds.track == 3 && mds.mode == MODE_STOP); OK(!strcmp(mds.disc, names[0])); OK(!strcmp(mds.name[1], "Short") && !strcmp(mds.name[2], names[2]) && !strcmp(mds.name[4], names[4]));
        OK(mds.namestate[3] == NAME_NONE && !mds.namesleft); OK(bad == 0); }
    puts("play pressed before the names are in, then stop");
    busy_ = 1; mds_link(0); wh = wt = 0; D.remote = D.etime = 0; D.mode = 1; mds_link(1); run(1500); mds_play_track(2); run(6000);
    OK(D.mode == 1 && D.trk == 2 && mds.sec >= 4); OK(mds.namesleft > 0); mds_cmd2(2, 2); run(9000); OK(!mds.namesleft && !strcmp(mds.name[4], names[4]));
    busy_ = 0; puts("deck that refuses to jump tracks while playing"); tpstop_ = 1; mds_play_track(1); run(1000); mds_play_track(4); run(1500); OK(D.trk == 4 && D.mode == 1); tpstop_ = 0; mds_cmd2(2, 2); run(500);
    puts("late pieces of other titles"); mds_cmd2(2, 2); run(300);
    for (tnreal = 1; tnreal >= 0; tnreal--) { tail_ = tnreal; mds_link(0); wh = wt = 0; D.remote = D.etime = D.mode = 0; mds_link(1); run(9000);
        OK(!strcmp(mds.name[1], "Short") && !strcmp(mds.name[4], names[4])); OK(!strcmp(mds.name[2], names[2]) || (printf("   got %s\n", mds.name[2]), 0)); } tnreal = 1; tail_ = 0;
    puts("time left"); mds_link(0); wh = wt = 0; D.remote = D.etime = D.mode = 0; D.trk = 1; mds_link(1); run(8000);
    OK(mds.len[1] == 180 && mds.len[2] == 200 && mds.len[3] == 240 && mds.len[4] == 134); OK(mds_left(0) == 180 && mds_left(1) == 754);
    mds_play_track(2); run(5500); OK(mds.sec == 5 && mds_left(0) == 195 && mds_left(1) == 195 + 374); mds_play_track(4); run(3500); OK(mds_left(0) == 131 && mds_left(1) == 131);
    D.sec = 140; run(1500); OK(mds_left(0) == 0 && mds_left(1) == 0); lenasked = 0; run(5000); OK(lenasked == 0); mds_cmd2(2, 2); run(500);
    puts("  connected while playing, titles unread"); mds_link(0); wh = wt = 0; D.trk = 3; mds_link(1); run(400); mds_play_track(3); run(4000); OK(mds.mode == MODE_PLAY && mds_left(0) > 230 && mds_left(1) == mds_left(0) + 134); mds_cmd2(2, 2); run(500);
    puts("  refused during play, read at the next stop"); len_ = 1; mds_link(0); wh = wt = 0; D.trk = 1; D.remote = 0; mds_link(1); run(300); mds_play_track(2); run(3000); OK(mds.mode == MODE_PLAY); OK(mds_left(0) == -1); mds_cmd2(2, 2); run(8000); OK(mds_left(1) == 754 - 180);
    for (len_ = 2; len_ <= 3; len_++) { puts("  not supported at all"); mds_link(0); wh = wt = 0; D.remote = 0; mds_link(1); run(20000); lenasked = 0; run(60000); OK(lenasked <= 7); OK(mds_left(0) == -1 && !mds.namesleft && !strcmp(mds.name[4], names[4])); mds_cmd2(2, 1); run(2000); OK(D.mode == 1 && mds.sec == 1); mds_cmd2(2, 2); run(500); } len_ = 0; OK(bad == 0);
    puts("deck off / loopback plug"); mds_link(0); wh = wt = 0; dead = 1; mds_link(1); run(4000); OK(!mds.remote && !mds.heard && !mds.echo);
    dead = 0; loop_ = 1; run(4000); OK(mds.echo && !mds.remote);
    printf("%s (%d failures)\n", fails ? "FAILED" : "ALL PASSED", fails); return fails;
}
