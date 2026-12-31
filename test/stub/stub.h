#ifndef STUB_H
#define STUB_H
#include <stdint.h>
#include <string.h>
#include <stddef.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef int32_t s32;
#define IRX_ID(a,b,c)
#define MODULE_RESIDENT_END 0
#define MODULE_NO_RESIDENT_END 1
#define TH_C 0
typedef struct { int attr, option, stacksize, priority; void (*thread)(void *); } iop_thread_t;
typedef struct { int x; } SifRpcDataQueue_t; typedef struct { int x; } SifRpcServerData_t;
int CreateThread(iop_thread_t *); int StartThread(int, void *); int DelayThread(int); int GetThreadId(void);
#define sceSifInitRpc(a)
#define sceSifSetRpcQueue(a,b)
#define sceSifRegisterRpc(a,...)
#define sceSifRpcLoop(a)
#include "real_usbd.h"
int sceUsbdControlTransfer(int ep, int ty, int rq, int val, int idx, int len, void *d, void *cb, void *arg);
int sceUsbdBulkTransfer(int ep, void *d, int len, void *cb, void *arg);
#define sceUsbdSetConfiguration(ep,c,cb,a) sceUsbdControlTransfer(ep,0,9,c,0,0,NULL,cb,a)
#endif
