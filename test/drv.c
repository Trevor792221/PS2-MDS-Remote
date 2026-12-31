/* SPDX-License-Identifier: GPL-3.0-or-later
   Copyright (C) 2026 Trevor792221
   PS2 linking exception: see LICENSE-EXCEPTION.md */
/* PC-side test: the real IOP driver source against fake USB adapters. 32-bit build. */
#include <stdio.h>
#include <stdlib.h>
#define _start irx_start
#include "../iop/usbserial.c"
static int fails, vid_, pid_, bcd_, usb_, mps_, chip_, pktsz; static u8 desc[18], conf[64];
#define OK(c) do { if (c) printf("  pass %s\n", #c); else { printf("  FAIL %s\n", #c); fails++; } } while (0)
static struct { int ty, rq, val, idx, len; u8 d[8]; } log_[64]; static int nlog; static u8 wrote[128]; static int nwrote;
typedef void (*cb_t)(int, int, void *); static cb_t rcb; static void *rarg; static u8 *rbuf; static int stall_req = -1, dead_;
static cb_t pcb; static void *parg; static int pres, pbytes;
int CreateThread(iop_thread_t *t) { (void)t; return 1; } int StartThread(int a, void *b) { (void)a; (void)b; return 0; } int GetThreadId(void) { return 1; }
int DelayThread(int us) { (void)us; if (pcb && !dead_) { cb_t c = pcb; pcb = 0; c(pres, pbytes, parg); } return 0; }
int sceUsbdRegisterLdd(sceUsbdLddOps *o) { (void)o; return 0; }
void *sceUsbdScanStaticDescriptor(int id, void *d, u8 type) { (void)id; (void)d; return type == USB_DT_DEVICE ? (void *)desc : (void *)conf; }
int sceUsbdOpenPipe(int id, UsbEndpointDescriptor *e) { (void)id; return e ? e->bEndpointAddress : 0; }
int sceUsbdControlTransfer(int ep, int ty, int rq, int val, int idx, int len, void *d, void *cb, void *arg) {
    if (ep) { fails++; puts("  FAIL control on wrong pipe"); }
    log_[nlog].ty = ty; log_[nlog].rq = rq; log_[nlog].val = val; log_[nlog].idx = idx; log_[nlog].len = len;
    if (len && !(ty & 0x80)) memcpy(log_[nlog].d, d, len); nlog++;
    if (len && (ty & 0x80)) { memset(d, 0, len); if (rq == 0x5F) *(u8 *)d = 0x31; }
    pcb = (cb_t)cb; parg = arg; pres = rq == stall_req ? USB_RC_STALL : 0; pbytes = len; return 0; }
int sceUsbdBulkTransfer(int ep, void *d, int len, void *cb, void *arg) {
    if (ep & 0x80) { if (len != pktsz) { fails++; puts("  FAIL rx size"); } rbuf = d; rcb = (cb_t)cb; rarg = arg; return 0; }
    memcpy(wrote, d, len); nwrote = len; pcb = (cb_t)cb; parg = arg; pres = 0; pbytes = len; return 0; }
static void in(const u8 *p, int n) { cb_t c = rcb; memcpy(rbuf, p, n); rcb = 0; c(0, n, rarg); }
static void plug(int v, int p, int bcd, int usb, int cls, int mps, int epsz) {
    UsbDeviceDescriptor *d = (void *)desc; memset(d, 0, 18); d->bLength = 18; d->idVendor = v; d->idProduct = p; d->bcdDevice = bcd; d->bcdUSB = usb; d->bDeviceClass = cls; d->bMaxPacketSize0 = mps; d->bNumConfigurations = 1;
    static const u8 c[] = { 9,2,39,0,1,1,0,0x80,50, 9,4,0,0,3,255,0,0,0, 7,5,0x83,3,10,0,1, 7,5,2,2,64,0,0, 7,5,0x81,2,64,0,0 };
    memcpy(conf, c, sizeof c); conf[36] = epsz; pktsz = epsz; nlog = 0; stall_req = -1; dead_ = 0; }
static int has(int ty, int rq, int val, int idx) { for (int i = 0; i < nlog; i++) if (log_[i].ty == ty && log_[i].rq == rq && log_[i].val == val && log_[i].idx == idx) return 1; return 0; }
static int line9600(int rq) { for (int i = 0; i < nlog; i++) if (log_[i].rq == rq && log_[i].len >= 4 && log_[i].d[0] == 0x80 && log_[i].d[1] == 0x25) return 1; return 0; }
static usbser_poll_t P; static usbser_write_t W;
static void traffic(int hdr) { u8 b[64] = { 1, 0x60 }; memcpy(b + hdr, "HELLO", 5); in(b, 5 + hdr); rpc(1, &P, 0); OK(P.state == USBSER_READY && P.len == 5 && !memcmp(P.data, "HELLO", 5));
    if (hdr) { in(b, 2); rpc(1, &P, 0); OK(P.len == 0); } W.len = 7; memcpy(W.data, "\x7E\7\5\x47\x10\3\xFF", 7); rpc(2, &W, 0); OK(W.len == 7 && nwrote == 7 && wrote[0] == 0x7E && wrote[6] == 0xFF); }
#define UP() do { OK(probe(5)); OK(connect(5) == 0); do_setup(); OK(state == USBSER_READY); } while (0)
#define DOWN() do { disconnect(5); OK(state == USBSER_NONE); } while (0)
int main(void) {
    puts("FTDI FT232R"); plug(0x403, 0x6001, 0x600, 0x200, 0, 8, 64); UP(); OK(has(0, 9, 1, 0)); OK(has(0x40, 3, 0x4138, 0)); OK(has(0x40, 4, 8, 0)); traffic(2); DOWN();
    puts("FTDI FT2232H"); plug(0x403, 0x6010, 0x700, 0x200, 0, 64, 64); UP(); OK(has(0x40, 3, 0x4138, 1)); DOWN();
    puts("PL2303HX"); plug(0x67B, 0x2303, 0x300, 0x110, 0, 64, 64); UP(); OK(has(0x40, 1, 2, 0x44)); OK(line9600(0x20)); traffic(0); DOWN();
    puts("PL2303 legacy"); plug(0x67B, 0x2303, 0x202, 0x110, 0, 8, 64); UP(); OK(has(0x40, 1, 2, 0x24)); DOWN();
    puts("PL2303 GC (HXN)"); plug(0x67B, 0x23A3, 0x100, 0x200, 0, 64, 64); UP(); OK(!has(0x40, 1, 0x404, 0)); OK(has(0x40, 0x80, 0x0A, 0x1C)); OK(line9600(0x20)); DOWN();
    puts("CP2102"); plug(0x10C4, 0xEA60, 0x100, 0x110, 0, 64, 64); UP(); OK(has(0x41, 0, 1, 0)); OK(line9600(0x1E)); OK(has(0x41, 3, 0x800, 0)); traffic(0); DOWN();
    puts("CH340"); plug(0x1A86, 0x7523, 0x264, 0x110, 255, 8, 32); UP(); OK(has(0x40, 0x9A, 0x1312, 0xB282)); OK(has(0x40, 0x9A, 0x2518, 0xC3)); traffic(0); DOWN();
    puts("ignores other devices"); plug(0x54C, 0x5C4, 0x100, 0x200, 0, 64, 64); OK(!probe(5));
    puts("setup failure, receive error, unplug"); plug(0x10C4, 0xEA60, 0x100, 0x110, 0, 64, 64); stall_req = 0x1E; probe(5); connect(5); do_setup(); OK(state == USBSER_FAILED); DOWN();
    plug(0x10C4, 0xEA60, 0x100, 0x110, 0, 64, 64); connect(5); do_setup(); rcb(USB_RC_CRC, 0, rarg); OK(rx_restart); rx_start(); traffic(0);
    dead_ = 1; W.len = 7; rpc(2, &W, 0); OK(W.len == -1); dead_ = 0; { cb_t old = rcb; void *oa = rarg; DOWN(); old(USB_RC_ABORTED, 0, oa); OK(state == USBSER_NONE); } W.len = 7; rpc(2, &W, 0); OK(W.len == -1);
    printf("%s (%d failures)\n", fails ? "FAILED" : "ALL PASSED", fails); return fails; }
