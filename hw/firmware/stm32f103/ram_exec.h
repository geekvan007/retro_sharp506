/* Local development images. Fixed destination, ordered chunks, verified
   vectors and checksum. No Flash commands and no host-supplied write address. */
#pragma once
#include "image.h"
enum { RAM_BEGIN=16, RAM_DATA, RAM_RUN, RAM_CANCEL,
       RAM_BASE=0x20001000u, RAM_BYTES=14*1024, RAM_STACK=0x20005000u,
       RAM_IDLE=0, RAM_RECEIVE, RAM_PENDING, RAM_HANDOFF };
typedef struct {
    uint32_t size, crc, offset, since;
    unsigned stage;
} ram_transfer_t;

static bool ram_vectors(const uint8_t *image,unsigned size) {
    uint32_t v[2];
    memcpy(v,image,sizeof v);
    return v[0]==RAM_STACK && (v[1]&1u) &&
           v[1]>=RAM_BASE+64 && v[1]<RAM_BASE+size;
}

static unsigned ram_request(ram_transfer_t *t,uint8_t *image,const request_t *r,uint32_t now) {
    if (r->reserved || r->n>sizeof r->data) return FW_FORMAT;
    if (r->op==RAM_BEGIN) {
        if (t->stage!=RAM_IDLE) return FW_BUSY;
        if (r->n!=20 || r->offset || r->data[0]!=0x36303552u ||
            r->data[1]!=0x314d4152u || r->data[2]!=RAM_BASE ||
            r->data[3]<68 || r->data[3]>RAM_BYTES || r->data[3]%4) return FW_FORMAT;
        *t=(ram_transfer_t){r->data[3],r->data[4],0,now,RAM_RECEIVE};
        return FW_OK;
    }
    if (t->stage!=RAM_RECEIVE || r->offset!=t->offset) return FW_ORDER;
    if (r->op==RAM_DATA) {
        if (!r->n || r->n%4 || r->n>t->size-t->offset) return FW_FORMAT;
        memcpy(image+t->offset,r->data,r->n);
        t->offset+=r->n;
        t->since=now;
        return FW_OK;
    }
    if (r->op!=RAM_RUN || r->n!=4 || t->offset!=t->size) return FW_FORMAT;
    if (r->data[0]!=t->crc || crc32_bytes(image,t->size)!=t->crc ||
        !ram_vectors(image,t->size)) return FW_CHECK;
    t->stage=RAM_PENDING;
    t->since=now;
    return FW_OK;
}
