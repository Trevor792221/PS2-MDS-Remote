/* SPDX-License-Identifier: GPL-3.0-or-later
   Copyright (C) 2026 Trevor792221
   PS2 linking exception: see LICENSE-EXCEPTION.md */
#ifndef FONT_H
#define FONT_H
enum { F_LIST, F_LABEL, F_MONO, F_TITLE };
typedef struct { short x, y; signed char w, ox, adv; } glyph_t;
typedef struct { int h, asc; glyph_t g[95 + 96 + 93]; } font_t;   /* ASCII, Latin-1, katakana */
extern const unsigned char kana_index[256];
extern const font_t fonts[];
extern unsigned char font_atlas[];
#define ATLAS_W 512
#define ATLAS_H 1024
#endif
