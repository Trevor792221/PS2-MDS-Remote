/* SPDX-License-Identifier: GPL-3.0-or-later
   Copyright (C) 2026 Trevor792221
   PS2 linking exception: see LICENSE-EXCEPTION.md */
/* MiniDisc titles are ASCII plus half-width katakana (JIS X 0201): Sony's manual never says so, but its
   example title is one. Discs named on a computer may instead hold accented Latin letters (ISO 8859-1),
   whose codes overlap. No PS2 dependencies, so it runs on a PC too. */
#include "title.h"

static const unsigned short kana[63] = {       /* A1 to DF */
    0x3002, 0x300C, 0x300D, 0x3001, 0x30FB, 0x30F2, 0x30A1, 0x30A3, 0x30A5, 0x30A7, 0x30A9, 0x30E3, 0x30E5, 0x30E7, 0x30C3,
    0x30FC, 0x30A2, 0x30A4, 0x30A6, 0x30A8, 0x30AA, 0x30AB, 0x30AD, 0x30AF, 0x30B1, 0x30B3, 0x30B5, 0x30B7, 0x30B9, 0x30BB, 0x30BD,
    0x30BF, 0x30C1, 0x30C4, 0x30C6, 0x30C8, 0x30CA, 0x30CB, 0x30CC, 0x30CD, 0x30CE, 0x30CF, 0x30D2, 0x30D5, 0x30D8, 0x30DB, 0x30DE,
    0x30DF, 0x30E0, 0x30E1, 0x30E2, 0x30E4, 0x30E6, 0x30E8, 0x30E9, 0x30EA, 0x30EB, 0x30EC, 0x30ED, 0x30EF, 0x30F3, 0x309B, 0x309C };

static int iskana(int c) { return c >= 0xA1 && c <= 0xDF; }
static int letter(int c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }

int title_decode(const char *raw, unsigned short *out, int max)
{
    const unsigned char *s = (const unsigned char *)raw;
    int n = 0, i;
    for (i = 0; s[i] && n < max - 1; i++) {
        int c = s[i], prev = i ? s[i - 1] : 0, next = s[i + 1], o = T_BOX;
        if (c >= 0x20 && c <= 0x7E) {
            o = c;
            /* Sony writes the long-vowel mark as a plain hyphen */
            if (c == '-' && n && out[n - 1] >= 0x30A1 && out[n - 1] <= 0x30F4) o = 0x30FC;
        } else if (iskana(c)) {
            if (!iskana(prev) && !iskana(next) && (letter(prev) || letter(next))) o = c;     /* one odd byte in a Western word */
            else {
                o = kana[c - 0xA1];
                if (next == 0xDE) {
                    if (c == 0xB3) { o = 0x30F4; i++; }
                    else if ((c >= 0xB6 && c <= 0xC4) || (c >= 0xCA && c <= 0xCE)) { o++; i++; }
                } else if (next == 0xDF && c >= 0xCA && c <= 0xCE) { o += 2; i++; }
            }
        } else if (c >= 0xE0) o = c;
        else if (c >= 0x81 && c <= 0x9F && next >= 0x40 && next != 0x7F && next <= 0xFC) i++;   /* a two-byte kanji: one box */
        out[n++] = o;
    }
    out[n] = 0;
    return n;
}

void title_disc(const char *raw, char *out, int max)
{
    const char *p = raw, *e;
    int n = 0, grouped = 0;
    for (e = raw; *e; e++) if (e[0] == '/' && e[1] == '/') grouped = 1;
    if (grouped && !(p[0] >= '0' && p[0] <= '9') && p[0] != ';') grouped = 0;
    if (grouped) {
        const char *q = p;
        while ((*q >= '0' && *q <= '9') || *q == '-') q++;
        if (*q != ';') grouped = 0;
        else if (q == p || (q == p + 1 && *p == '0')) p = q + 1;
        else { out[0] = 0; return; }               /* groups only: the disc itself has no title */
    }
    while (*p && n < max - 1 && !(grouped && p[0] == '/' && p[1] == '/')) out[n++] = *p++;
    out[n] = 0;
}
