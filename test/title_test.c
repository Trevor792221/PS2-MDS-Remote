/* SPDX-License-Identifier: GPL-3.0-or-later
   Copyright (C) 2026 Trevor792221
   PS2 linking exception: see LICENSE-EXCEPTION.md */
#include <stdio.h>
#include <string.h>
#include "../ee/title.h"
static int fails;
static void utf(const unsigned short *s, char *o) { for (; *s; s++) { if (*s < 128) *o++ = *s; else if (*s < 0x800) { *o++ = 0xC0 | *s >> 6; *o++ = 0x80 | (*s & 63); } else { *o++ = 0xE0 | *s >> 12; *o++ = 0x80 | (*s >> 6 & 63); *o++ = 0x80 | (*s & 63); } } *o = 0; }
static void T(const char *raw, const char *want) { unsigned short u[256]; char o[900]; title_decode(raw, u, 256); utf(u, o); if (strcmp(o, want)) { printf("  FAIL got %s want %s\n", o, want); fails++; } else printf("  pass %s\n", o); }
static void G(const char *raw, const char *want) { char o[256]; title_disc(raw, o, 256); if (strcmp(o, want)) { printf("  FAIL got %s want %s\n", o, want); fails++; } else printf("  pass %s -> \"%s\"\n", raw, o); }
int main(void) {
    T("Plain ASCII, (Live) [Remix] 100% & more! ~", "Plain ASCII, (Live) [Remix] 100% & more! ~");
    T("MDS-E12\xD0\xC6\xC3\xDE\xA8\xBD\xB8\xDA\xBA\x2D\xC0\xDE\x2D", "MDS-E12ミニディスクレコーダー");      /* Sony's example */
    T("\xCB\xDF\xB1\xC9 \xB3\xDE\xAB\xB0\xB8 \xA2\xB1\xA3", "ピアノ ヴォーク 「ア」");
    T("Beyonc\xE9 - D\xE9j\xE0 Vu", "Beyoncé - Déjà Vu"); T("\xD1" "and\xFA", "Ñandú"); T("Mot\xF6rhead", "Motörhead");
    T("A \xC4 B", "A ト B"); T("\x83\x5C\x83\x6A\x81\x5B", "□□□"); T("bad\x07" "byte", "bad□byte"); T("", "");
    G("0;Mix Tape//1-5;First//6-8;Second//", "Mix Tape"); G("1-5;First//", ""); G("AC//DC Live", "AC//DC Live"); G("0;//1;x//", ""); G("Just a title", "Just a title"); G(";Name//1-2;g//", "Name"); G("99 Songs//x", "99 Songs//x");
    printf("%s\n", fails ? "FAILED" : "ALL PASSED"); return fails; }
