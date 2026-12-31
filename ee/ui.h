/* SPDX-License-Identifier: GPL-3.0-or-later
   Copyright (C) 2026 Trevor792221
   PS2 linking exception: see LICENSE-EXCEPTION.md */
#ifndef UI_H
#define UI_H
#include "usbserial_rpc.h"
#define LISTROWS 7
#define LOGN 10
#define LOGW 56
typedef struct {
    const usbser_poll_t *usb;
    int sel, top, diag, leaving, time;      /* time: 0 played, 1 left of the track, 2 left of the disc */
    unsigned now;
    const char (*log)[LOGW + 1];
    int logpos;
} ui_t;
void ui_init(void);
void ui_draw(const ui_t *u);              /* draws a frame and waits for vblank */
void ui_fatal(const char *what, int code);
#endif
