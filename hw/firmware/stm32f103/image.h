#pragma once
#include <stdint.h>
#include <stdbool.h>

/* All flash after the loader belongs to the application. Use the four
   reserved Cortex-M3 vector words at 0x1c..0x2b. No metadata page. */
#ifndef APP_BASE
#define APP_BASE 0x08000c00u
#endif
enum { PAGE_BYTES=1024, FLASH_END=0x08010000u, APP_LIMIT=FLASH_END-APP_BASE,
       IMAGE_SEAL=0x36303552u, HID2=0x32444948u, ENTER_BOOT=0xb0070506u };
#define MAILBOX (*(volatile uint32_t *)0x20000000u)
#define APP ((const uint32_t *)(uintptr_t)APP_BASE)
_Static_assert(APP_BASE%PAGE_BYTES==0 && APP_BASE>=0x08000400u, "app alignment");

static inline uint32_t crc_step(uint32_t crc, const uint8_t *p, unsigned n) {
    while (n--) {
        crc^=*p++;
        for (int b=0;b<8;b++) crc=(crc>>1)^((crc&1)?0xedb88320u:0u);
    }
    return crc;
}
static inline uint32_t crc32_bytes(const void *p, unsigned n) {
    return ~crc_step(~0u,p,n);
}
static inline bool image_size_ok(unsigned n) {
    return n>=64 && n<=APP_LIMIT && !(n&3);
}
static inline bool vectors_ok(const uint32_t *v, unsigned n) {
    return v[0]>0x20000000u && v[0]<=0x20005000u && !(v[0]&7) &&
           (v[1]&1) && v[1]>=APP_BASE+64 && v[1]<APP_BASE+n;
}
static inline bool body_ok(const uint32_t *v) {
    unsigned n=v[7];
    const uint8_t *p=(const uint8_t *)v;
    return image_size_ok(n) && vectors_ok(v,n) &&
           ~crc_step(crc_step(~0u,p,36),p+44,n-44)==v[9];
}

enum { FW_INFO=1, FW_BEGIN, FW_DATA, FW_COMMIT, FW_CANCEL, FW_ENTER, FW_RUN };
enum { FW_OK, FW_FORMAT, FW_MODE, FW_ORDER, FW_FLASH, FW_CHECK, FW_POWER, FW_BUSY };
enum { VALID=1, WRITING=2, REBOOT=4, ROM_OK=8 };
typedef struct {
    uint8_t tag,op,n,reserved;
    uint32_t offset,data[14];
} request_t;
typedef struct {
    uint8_t tag,op,status,loader;
    uint32_t offset,version,crc,size,flags,base,limit,magic[2],uid[3],padding[3];
} reply_t;
_Static_assert(sizeof(request_t)==64 && sizeof(reply_t)==64, "HID packet size");

static inline bool signature_ok(const request_t *r) {
    return r->data[0]==IMAGE_SEAL && r->data[1]==HID2;
}
static inline void fill_reply(reply_t *out, unsigned op, unsigned status,
                              bool loader, unsigned flags, unsigned offset) {
    out->tag=0x5a;
    out->op=op;
    out->status=status;
    out->loader=loader;
    out->offset=offset;
    out->version=APP[8];
    out->crc=APP[9];
    out->size=APP[7];
    out->flags=flags;
    out->base=APP_BASE;
    out->limit=APP_LIMIT;
    out->magic[0]=IMAGE_SEAL;
    out->magic[1]=HID2;
    for (unsigned i=0;i<3;i++) out->uid[i]=((volatile uint32_t *)0x1ffff7e8u)[i];
    for (unsigned i=0;i<3;i++) out->padding[i]=0;
}
