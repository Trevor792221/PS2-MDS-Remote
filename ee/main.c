/* SPDX-License-Identifier: GPL-3.0-or-later
   Copyright (C) 2026 Trevor792221
   PS2 linking exception: see LICENSE-EXCEPTION.md */
/* MDS Remote - control a Sony MDS-E12 MiniDisc deck from a PlayStation 2. */
#include <tamtypes.h>
#include <kernel.h>
#include <sifrpc.h>
#include <iopcontrol.h>
#include <loadfile.h>
#include <sbv_patches.h>
#include <libpad.h>
#include <timer.h>
#include <string.h>
#include <stdio.h>
#include "mds.h"
#include "ui.h"
#include "usbserial_rpc.h"

extern unsigned char usbd_irx[], usbserial_irx[];
extern unsigned int size_usbd_irx, size_usbserial_irx;

static SifRpcClientData_t client __attribute__((aligned(64)));
static u8 sendb[128] __attribute__((aligned(64)));
static u8 recvb[128] __attribute__((aligned(64)));
static char padbuf[256] __attribute__((aligned(64)));
static usbser_poll_t usb;
static unsigned now_ms;

/* ---- packet log for the service page; long packets take two rows ---- */
static char logl[LOGN][LOGW + 1];
static int logpos, diag;

static void logpkt(int tx, const unsigned char *p, int len)
{
    int i = 0;
    while (i < len) {
        char *s = logl[logpos];
        int k, n = sprintf(s, "%s", i ? "   " : tx ? "TX " : "RX ");
        for (k = 0; k < 16 && i < len; k++, i++) n += sprintf(s + n, "%02X ", p[i]);
        logpos = (logpos + 1) % LOGN;
    }
}

/* ---- adapter ---- */
static int ser_write(const unsigned char *p, int len)
{
    usbser_write_t *w = (usbser_write_t *)sendb;
    memset(w, 0, sizeof(*w));
    w->len = len;
    memcpy(w->data, p, len);
    if (SifCallRpc(&client, USBSER_FN_WRITE, 0, sendb, 128, recvb, 128, NULL, NULL) < 0) return -1;
    return ((usbser_write_t *)recvb)->len;
}

static void ser_poll(void)
{
    int i;
    if (SifCallRpc(&client, USBSER_FN_POLL, 0, sendb, 128, recvb, 128, NULL, NULL) < 0) return;
    memcpy(&usb, recvb, sizeof(usb));
    mds_link(usb.state == USBSER_READY);
    for (i = 0; i < usb.len && i < USBSER_MAXDATA; i++) mds_rx(usb.data[i], now_ms);
}

static void fatal(const char *what, int code)
{
    ui_fatal(what, code);
}

static void load(void *irx, unsigned int size, const char *name)
{
    int r = 0, id = SifExecModuleBuffer(irx, size, 0, NULL, &r);
    if (id < 0 || r == 1) fatal(name, id < 0 ? id : r);
}

#define BROWSE_MS 6000            /* the bar returns to the playing track after this long */
static int sel = 1, top = 1, timemode;

static void draw(int leaving)
{
    ui_t u;
    u.usb = &usb; u.time = timemode; u.sel = sel; u.top = top; u.diag = diag && !leaving; u.leaving = leaving;
    u.now = now_ms; u.log = (const char (*)[LOGW + 1])logl; u.logpos = logpos;
    ui_draw(&u);
}

static void pad_start(void)
{
    int r = SifLoadModule("rom0:SIO2MAN", 0, NULL);
    if (r < 0) fatal("SIO2MAN", r);
    r = SifLoadModule("rom0:PADMAN", 0, NULL);
    if (r < 0) fatal("PADMAN", r);
    padInit(0);
    padPortOpen(0, 0, padbuf);
}

static u32 pad_read(void)
{
    struct padButtonStatus b;
    int s = padGetState(0, 0);
    if (s != PAD_STATE_STABLE && s != PAD_STATE_FINDCTP1) return 0;
    if (!padRead(0, 0, &b)) return 0;
    return 0xFFFF ^ b.btns;
}

int main(void)
{
    u32 old = 0, held, hit;
    int seeking = 0, tries, frames = 0, lasttrack = 0;
    unsigned browse = 0, skip = 0;   /* when the user last moved the bar / skipped */

    SifInitRpc(0);
    while (!SifIopReset("", 0)) ;
    while (!SifIopSync()) ;
    SifInitRpc(0);
    SifLoadFileInit();
    sbv_patch_enable_lmb();
    sbv_patch_disable_prefix_check();

    ui_init();
    pad_start();
    load(usbd_irx, size_usbd_irx, "usbd.irx");
    load(usbserial_irx, size_usbserial_irx, "usbserial.irx");
    for (tries = 0; ; tries++) {
        if (SifBindRpc(&client, USBSER_RPC_ID, 0) >= 0 && client.server) break;
        if (tries > 200) fatal("usbserial bind", tries);
        draw(0);
    }
    mds_init(ser_write, logpkt);
    now_ms = (unsigned)(GetTimerSystemTime() / (kBUSCLK / 1000));
    browse = now_ms - BROWSE_MS;
    skip = now_ms - BROWSE_MS;

    for (;;) {                       /* draw() waits for vblank */
        now_ms = (unsigned)(GetTimerSystemTime() / (kBUSCLK / 1000));
        ser_poll();

        held = pad_read();
        hit = held & ~old;
        old = held;

        if (hit & PAD_SELECT) diag = !diag;
        if (hit & PAD_TRIANGLE) timemode = (timemode + 1) % 3;
        if (hit & PAD_START) break;
        if ((held & (PAD_L2 | PAD_R2)) == (PAD_L2 | PAD_R2)) {
            if (hit & (PAD_L2 | PAD_R2)) mds_cmd2(0x02, 0x40);
        } else {
            if (hit & PAD_CROSS) {   /* play what the bar is on; resume if that's the paused track */
                if (!mds.last || (mds.mode == MODE_PAUSE && sel == mds.track)) mds_cmd2(0x02, 0x01);
                else mds_play_track(sel);
                browse = now_ms;
            }
            if (hit & PAD_CIRCLE)   mds_cmd2(0x02, 0x02);
            if (hit & PAD_SQUARE)   mds_cmd2(0x02, 0x03);
            if (hit & (PAD_LEFT | PAD_RIGHT)) {
                mds_cmd2(0x02, hit & PAD_LEFT ? 0x15 : 0x16);
                skip = now_ms; browse = now_ms - BROWSE_MS;
            }
            if (hit & PAD_L1)       { mds_cmd2(0x02, 0x13); seeking = 1; }
            if (hit & PAD_R1)       { mds_cmd2(0x02, 0x14); seeking = 1; }
        }
        if (seeking && !(held & (PAD_L1 | PAD_R1))) { mds_ff_release(); seeking = 0; }
        frames = held & (PAD_UP | PAD_DOWN) ? frames + 1 : 0;
        if (frames == 1 || (frames > 24 && frames % 4 == 0)) { sel += held & PAD_DOWN ? 1 : -1; browse = now_ms; }
        /* The bar follows the deck: always while it plays, unless the user is browsing. When stopped it
           only moves for a skip or a new disc, so stopping doesn't throw it back to track 1. */
        if (now_ms - browse >= BROWSE_MS && mds.track && mds.last) {
            int playing = mds.mode == MODE_PLAY || mds.mode == MODE_PAUSE;
            if (playing || (mds.track != lasttrack && (!lasttrack || now_ms - skip < 2000))) sel = mds.track;
        }
        lasttrack = mds.last ? mds.track : 0;   /* 0 until the track list is in, so the bar starts in the right place */
        if (sel > mds.last) sel = mds.last;
        if (sel < 1) sel = 1;
        if (sel < top) top = sel;
        if (sel >= top + LISTROWS) top = sel - LISTROWS + 1;

        mds_tick(now_ms);
        draw(0);
    }

    /* give the front panel back before leaving */
    if (seeking) mds_ff_release();
    for (tries = 0; tries < 15; tries++) { draw(1); ser_poll(); }
    mds_remote_off();
    for (tries = 0; tries < 30; tries++) { draw(1); ser_poll(); }
    padPortClose(0, 0);
    padEnd();
    LoadExecPS2("rom0:OSDSYS", 0, NULL);
    return 0;
}
