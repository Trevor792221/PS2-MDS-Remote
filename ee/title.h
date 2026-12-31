/* SPDX-License-Identifier: GPL-3.0-or-later
   Copyright (C) 2026 Trevor792221
   PS2 linking exception: see LICENSE-EXCEPTION.md */
#ifndef TITLE_H
#define TITLE_H
#define T_BOX 0x25A1              /* drawn for anything that can't be shown */
/* Turns a title as stored on the disc into Unicode. Returns the length; out is zero-terminated. */
int title_decode(const char *raw, unsigned short *out, int max);
/* Disc titles can carry a group list, "0;Title//1-5;Group//". Copies just the disc's own title. */
void title_disc(const char *raw, char *out, int max);
#endif
