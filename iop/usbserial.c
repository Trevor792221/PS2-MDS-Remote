/* SPDX-License-Identifier: GPL-3.0-or-later
   Copyright (C) 2026 Trevor792221
   PS2 linking exception: see LICENSE-EXCEPTION.md */
/*
 * usbserial.irx - USB to RS-232 adapter driver for the PS2 IOP.
 * Fixed at 9600 8N1, no flow control (what the Sony MDS-E12/E11/E52 want).
 * Chips: FTDI FT232/FT2232, Prolific PL2303, SiLabs CP210x, WCH CH340/CH341.
 */
#include "irx_imports.h"
#include "usbserial_rpc.h"

#define MODNAME "usbserial"
IRX_ID(MODNAME, 1, 0);

#define RING 1024
#define VND_OUT 0x40
#define VND_IN 0xC0

typedef struct {
    int devId, chip, vid, pid, cfg, ifnum;
    int bcdDevice, bcdUSB, devClass, mps0;
    int ctrl, in, out, inSize;
} dev_t_;

static dev_t_ dev;
static volatile int state = USBSER_NONE, present, generation;
static volatile int lasterr, rxlost, rx_restart;
static u8 rxbuf[64] __attribute__((aligned(64)));
static u8 txbuf[128] __attribute__((aligned(64)));
static u8 cbuf[64] __attribute__((aligned(64)));
static u8 ring[RING];
static volatile unsigned int rhead, rtail;

/* ---- blocking transfers: the callback stamps the sequence it finished ---- */
static volatile int seq_done, seq_result, seq_bytes;
static int seq_next;

static void xfer_cb(int result, int bytes, void *arg)
{
    seq_result = result;
    seq_bytes = bytes;
    seq_done = (int)arg;
}

static int xfer_wait(int seq, int rc, int ms)
{
    if (rc != USB_RC_OK) { lasterr = rc; return -1; }
    while (seq_done != seq) {
        if (!present || ms-- <= 0) { lasterr = 0x1000; return -1; }
        DelayThread(1000);
    }
    if (seq_result != USB_RC_OK) { lasterr = seq_result; return -1; }
    return seq_bytes;
}

static int control(int type, int req, int value, int index, int len)
{
    int seq = ++seq_next;
    int rc = sceUsbdControlTransfer(dev.ctrl, type, req, value, index, len,
                                    len ? cbuf : NULL, xfer_cb, (void *)seq);
    return xfer_wait(seq, rc, 500);
}

/* ---- per-chip setup ---- */
static int setup_ftdi(void)
{
    /* multi-port parts number their ports from 1 */
    int b = dev.bcdDevice & 0xFF00;
    int port = (b == 0x0500 || b == 0x0700 || b == 0x0800) ? 1 : 0;
    if (control(VND_OUT, 0, 0, port, 0) < 0) return -1;        /* reset */
    if (control(VND_OUT, 3, 0x4138, port, 0) < 0) return -1;   /* 3 MHz / 312.5 = 9600 */
    if (control(VND_OUT, 4, 0x0008, port, 0) < 0) return -1;   /* 8N1 */
    if (control(VND_OUT, 2, 0, port, 0) < 0) return -1;        /* no flow control */
    if (control(VND_OUT, 1, 0x0303, port, 0) < 0) return -1;   /* DTR + RTS on */
    control(VND_OUT, 9, 16, port, 0);                          /* latency; old chips lack it */
    return 0;
}

static int pl_is_hxn(void)
{
    if (dev.devClass == 2 || dev.mps0 != 64 || dev.bcdUSB != 0x200) return 0;
    if (dev.bcdDevice == 0x300 || dev.bcdDevice == 0x500)
        return control(VND_IN, 1, 0x8080, 0, 1) < 0;   /* TA/TB answer this, HXN stalls */
    return 1;
}

static int setup_pl2303(void)
{
    int hxn = pl_is_hxn();
    int legacy = dev.devClass == 2 || dev.mps0 != 64;
    if (!hxn) {
        control(VND_IN, 1, 0x8484, 0, 1);
        control(VND_OUT, 1, 0x0404, 0, 0);
        control(VND_IN, 1, 0x8484, 0, 1);
        control(VND_IN, 1, 0x8383, 0, 1);
        control(VND_IN, 1, 0x8484, 0, 1);
        control(VND_OUT, 1, 0x0404, 1, 0);
        control(VND_IN, 1, 0x8484, 0, 1);
        control(VND_IN, 1, 0x8383, 0, 1);
        control(VND_OUT, 1, 0, 1, 0);
        control(VND_OUT, 1, 1, 0, 0);
        control(VND_OUT, 1, 2, legacy ? 0x24 : 0x44, 0);
    }
    cbuf[0] = 0x80; cbuf[1] = 0x25; cbuf[2] = 0; cbuf[3] = 0;  /* 9600 */
    cbuf[4] = 0; cbuf[5] = 0; cbuf[6] = 8;                     /* 1 stop, none, 8 */
    if (control(0x21, 0x20, 0, 0, 7) < 0) return -1;
    if (control(0x21, 0x22, 3, 0, 0) < 0) return -1;           /* DTR + RTS */
    if (hxn) {
        if (control(VND_IN, 0x81, 0x0A, 0, 1) >= 0)            /* flow control off */
            control(VND_OUT, 0x80, 0x0A, cbuf[0] | 0x1C, 0);
    } else {
        control(VND_OUT, 1, 0, 0, 0);
    }
    return 0;
}

static int setup_cp210x(void)
{
    if (control(0x41, 0x00, 1, dev.ifnum, 0) < 0) return -1;       /* enable UART */
    cbuf[0] = 0x80; cbuf[1] = 0x25; cbuf[2] = 0; cbuf[3] = 0;
    if (control(0x41, 0x1E, 0, dev.ifnum, 4) < 0) return -1;       /* 9600 */
    if (control(0x41, 0x03, 0x0800, dev.ifnum, 0) < 0) return -1;  /* 8N1 */
    control(0x41, 0x07, 0x0303, dev.ifnum, 0);                     /* DTR + RTS */
    return 0;
}

static int setup_ch341(void)
{
    int ver;
    if (control(VND_IN, 0x5F, 0, 0, 2) < 0) return -1;
    ver = cbuf[0];
    if (control(VND_OUT, 0xA1, 0, 0, 0) < 0) return -1;
    if (control(VND_OUT, 0x9A, 0x1312, ver > 0x27 ? 0xB282 : 0xB202, 0) < 0) return -1;
    if (ver >= 0x30 && control(VND_OUT, 0x9A, 0x2518, 0x00C3, 0) < 0) return -1;
    if (control(VND_OUT, 0xA4, 0xFF9F, 0, 0) < 0) return -1;       /* ~(DTR|RTS) */
    return 0;
}

/* ---- receive ---- */
static void rx_cb(int result, int bytes, void *arg)
{
    int i;
    if ((int)arg != generation || !present) return;
    if (result != USB_RC_OK && result != USB_RC_DATAUNDER) {
        lasterr = result;
        rx_restart = 1;
        return;
    }
    /* every FTDI packet starts with two modem status bytes */
    for (i = dev.chip == CHIP_FTDI ? 2 : 0; i < bytes; i++) {
        unsigned int n = (rhead + 1) % RING;
        if (n == rtail) { rxlost++; break; }
        ring[rhead] = rxbuf[i];
        rhead = n;
    }
    if (sceUsbdBulkTransfer(dev.in, rxbuf, dev.inSize, rx_cb, arg) != USB_RC_OK)
        rx_restart = 1;
}

static void rx_start(void)
{
    rx_restart = 0;
    if (sceUsbdBulkTransfer(dev.in, rxbuf, dev.inSize, rx_cb, (void *)generation) != USB_RC_OK)
        rx_restart = 1;
}

/* ---- usbd callbacks: must not block ---- */
static int identify(int vid, int pid)
{
    static const u16 cp[] = { 0xEA60, 0xEA61, 0xEA63, 0xEA70, 0xEA71, 0 };
    static const u16 pl[] = { 0x2303, 0x2304, 0x04BB, 0x1234, 0xAAA0, 0xAAA2, 0x0611, 0x0612,
                              0x23A3, 0x23B3, 0x23C3, 0x23D3, 0x23E3, 0x23F3, 0 };
    static const u16 ft[] = { 0x6001, 0x6006, 0x6010, 0x6011, 0x6014, 0x6015, 0 };
    static const u16 ch[] = { 0x7523, 0x7522, 0x5523, 0 };
    const u16 *l;
    int chip;
    switch (vid) {
        case 0x0403: l = ft; chip = CHIP_FTDI; break;
        case 0x067B: l = pl; chip = CHIP_PL2303; break;
        case 0x10C4: l = cp; chip = CHIP_CP210X; break;
        case 0x1A86: case 0x4348: l = ch; chip = CHIP_CH341; break;
        case 0x0557: return pid == 0x2008 ? CHIP_PL2303 : CHIP_NONE;   /* ATEN UC-232A */
        default: return CHIP_NONE;
    }
    for (; *l; l++) if (*l == pid) return chip;
    return CHIP_NONE;
}

static int probe(int devId)
{
    UsbDeviceDescriptor *d = sceUsbdScanStaticDescriptor(devId, NULL, USB_DT_DEVICE);
    if (!d || present) return 0;
    return identify(d->idVendor, d->idProduct) != CHIP_NONE;
}

static int connect(int devId)
{
    UsbDeviceDescriptor *d = sceUsbdScanStaticDescriptor(devId, NULL, USB_DT_DEVICE);
    UsbConfigDescriptor *c = d ? sceUsbdScanStaticDescriptor(devId, d, USB_DT_CONFIG) : NULL;
    UsbEndpointDescriptor *in = NULL, *out = NULL;
    u8 *p, *end;
    int ifn = 0;

    if (!c || present) return -1;
    p = (u8 *)c;
    end = p + c->wTotalLength;
    for (p += p[0]; p + 2 <= end && p[0] >= 2 && !(in && out); p += p[0]) {
        if (p[1] == USB_DT_INTERFACE) {
            in = out = NULL;
            ifn = p[2];
        } else if (p[1] == USB_DT_ENDPOINT && (p[3] & 3) == USB_ENDPOINT_XFER_BULK) {
            if (p[2] & USB_DIR_IN) { if (!in) in = (UsbEndpointDescriptor *)p; }
            else if (!out) out = (UsbEndpointDescriptor *)p;
        }
    }
    if (!in || !out) return -1;

    memset(&dev, 0, sizeof(dev));
    dev.devId = devId;
    dev.vid = d->idVendor;   dev.pid = d->idProduct;
    dev.bcdDevice = d->bcdDevice; dev.bcdUSB = d->bcdUSB;
    dev.devClass = d->bDeviceClass; dev.mps0 = d->bMaxPacketSize0;
    dev.cfg = c->bConfigurationValue;
    dev.ifnum = ifn;
    dev.chip = identify(dev.vid, dev.pid);
    dev.inSize = in->wMaxPacketSizeLB | (in->wMaxPacketSizeHB << 8);
    if (dev.inSize > (int)sizeof(rxbuf)) dev.inSize = sizeof(rxbuf);
    dev.ctrl = sceUsbdOpenPipe(devId, NULL);
    dev.in = sceUsbdOpenPipe(devId, in);
    dev.out = sceUsbdOpenPipe(devId, out);
    if (dev.ctrl < 0 || dev.in < 0 || dev.out < 0) return -1;
    rhead = rtail = 0;
    generation++;
    present = 1;
    state = USBSER_SETUP;          /* the worker thread takes it from here */
    return 0;
}

static int disconnect(int devId)
{
    if (present && dev.devId == devId) {
        present = 0;
        generation++;
        state = USBSER_NONE;
    }
    return 0;
}

static sceUsbdLddOps ops = { NULL, NULL, "usbserial", probe, connect, disconnect, 0, 0, 0, 0, 0, NULL };

/* ---- worker: configures the adapter and restarts reception ---- */
static void do_setup(void)
{
    int gen = generation, seq = ++seq_next, rc, ok = -1;
    rc = sceUsbdSetConfiguration(dev.ctrl, dev.cfg, xfer_cb, (void *)seq);
    if (xfer_wait(seq, rc, 1000) >= 0) {
        DelayThread(20000);
        switch (dev.chip) {
            case CHIP_FTDI:   ok = setup_ftdi(); break;
            case CHIP_PL2303: ok = setup_pl2303(); break;
            case CHIP_CP210X: ok = setup_cp210x(); break;
            case CHIP_CH341:  ok = setup_ch341(); break;
        }
    }
    if (gen != generation) return;             /* unplugged or swapped meanwhile */
    if (ok >= 0) { lasterr = 0; rx_start(); }
    state = ok < 0 ? USBSER_FAILED : USBSER_READY;
    /* pulled out between the check above and here: put back what disconnect() or connect() had set */
    if (gen != generation) state = present ? USBSER_SETUP : USBSER_NONE;
}

static void worker(void *arg)
{
    (void)arg;
    for (;;) {
        if (state == USBSER_SETUP) do_setup();
        else if (state == USBSER_READY && rx_restart) { DelayThread(50000); if (present) rx_start(); }
        DelayThread(10000);
    }
}

/* ---- EE interface ---- */
static u8 rpcbuf[128] __attribute__((aligned(64)));
static SifRpcDataQueue_t queue __attribute__((aligned(16)));
static SifRpcServerData_t server __attribute__((aligned(16)));

static void *rpc(int fn, void *buf, int size)
{
    (void)size;
    if (fn == USBSER_FN_POLL) {
        usbser_poll_t *p = buf;
        p->state = state; p->chip = dev.chip; p->vid = dev.vid; p->pid = dev.pid;
        p->lasterr = lasterr; p->rxlost = rxlost; p->pad = 0;
        p->len = 0;
        while (rtail != rhead && p->len < USBSER_MAXDATA) {
            p->data[p->len++] = ring[rtail];
            rtail = (rtail + 1) % RING;
        }
    } else if (fn == USBSER_FN_WRITE) {
        usbser_write_t *w = buf;
        int seq, rc;
        if (state != USBSER_READY || w->len < 1 || w->len > USBSER_MAXDATA) { w->len = -1; return buf; }
        memcpy(txbuf, w->data, w->len);
        seq = ++seq_next;
        rc = sceUsbdBulkTransfer(dev.out, txbuf, w->len, xfer_cb, (void *)seq);
        if (xfer_wait(seq, rc, 500) < 0) w->len = -1;
    }
    return buf;
}

static void rpc_thread(void *arg)
{
    (void)arg;
    sceSifInitRpc(0);
    sceSifSetRpcQueue(&queue, GetThreadId());
    sceSifRegisterRpc(&server, USBSER_RPC_ID, (void *)rpc, rpcbuf, NULL, NULL, &queue);
    sceSifRpcLoop(&queue);
}

static int spawn(void (*fn)(void *), int prio)
{
    iop_thread_t t;
    int id;
    t.attr = TH_C; t.option = 0; t.thread = fn; t.stacksize = 0x1000; t.priority = prio;
    id = CreateThread(&t);
    if (id > 0) StartThread(id, NULL);
    return id;
}

int _start(int argc, char *argv[])
{
    (void)argc; (void)argv;
    if (spawn(worker, 42) <= 0 || spawn(rpc_thread, 41) <= 0) return MODULE_NO_RESIDENT_END;
    if (sceUsbdRegisterLdd(&ops) != USB_RC_OK) return MODULE_NO_RESIDENT_END;
    return MODULE_RESIDENT_END;
}
