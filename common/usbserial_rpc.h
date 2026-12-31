/* SPDX-License-Identifier: GPL-3.0-or-later
   Copyright (C) 2026 Trevor792221
   PS2 linking exception: see LICENSE-EXCEPTION.md */
/* Shared between the IOP driver and the EE program. */
#ifndef USBSERIAL_RPC_H
#define USBSERIAL_RPC_H
#define USBSER_RPC_ID 0x4D445345
enum { USBSER_FN_POLL = 1, USBSER_FN_WRITE = 2 };
enum { USBSER_NONE = 0, USBSER_SETUP = 1, USBSER_READY = 2, USBSER_FAILED = 3 };
enum { CHIP_NONE = 0, CHIP_FTDI, CHIP_PL2303, CHIP_CP210X, CHIP_CH341 };
#define USBSER_MAXDATA 96
typedef struct {            /* 128 bytes, reply to POLL */
    int state, chip, vid, pid, lasterr, rxlost, len, pad;
    unsigned char data[USBSER_MAXDATA];
} usbser_poll_t;
typedef struct {            /* 128 bytes, WRITE; ret comes back in len */
    int len, pad[7];
    unsigned char data[USBSER_MAXDATA];
} usbser_write_t;
#endif
