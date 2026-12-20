#pragma once
/* v1.2.9: metadata only, never record control payloads. Append-only so a
   late configuration cannot overwrite an earlier reset or a timed-out try.
   Time is awake milliseconds since reset. Interrupts never write these logs. */
enum { MAX_SEG=80, MAX_REQ=512, MAX_VEVENT=48 };
enum { S_RESET=1, S_LATE=2, S_SUSPEND=4, S_WAKE=8, S_BAD=16, S_CONFIG=32 };
enum { Q_IN_ACK=1, Q_STATUS_OUT=2, Q_STALL=4, Q_ZLP=8, Q_ADDR=16, Q_LATE=32 };
typedef struct {
    uint32_t start, end;
    uint16_t first, count;
    uint8_t attempt, addr, flags, reason;
} bus_part_t;
typedef struct {
    uint16_t delta, request, value, index, length, tx;
    uint8_t flags;
} setup_meta_t;
typedef struct {
    uint32_t time;
    uint8_t code, pb5, attempt, segment;
} power_mark_t;
typedef struct {
    bus_part_t part[MAX_SEG];
    setup_meta_t req[MAX_REQ];
    power_mark_t event[MAX_VEVENT];
    uint16_t ns,nq,nv,lost;
    uint32_t since,off_since,last_off,max_off;
    uint16_t rise,fall;
    bool sampled,pb5,first,watch,late;
    uint8_t attempt;
} usb_capture_t;
#ifdef RAM_EXEC
#include "ram_exec.h"
static ram_transfer_t ram_transfer;
static union {
    usb_capture_t capture;
    uint8_t image[RAM_BYTES];
} ram_area __attribute__((section(".ramstage"),aligned(512)));
#define diag (ram_area.capture)
#else
static usb_capture_t diag;
#endif
static bus_part_t *part;
static setup_meta_t *transaction;
#ifdef RAM_EXEC
static void ram_discard(void) {
    if (ram_transfer.stage==RAM_IDLE || ram_transfer.stage==RAM_HANDOFF) return;
    memset(&diag,0,sizeof diag);
    part=0;
    transaction=0;
    ram_transfer=(ram_transfer_t){0};
}
#endif

static void diag_lost(void) { if (diag.lost<65535) ++diag.lost; }
static void diag_mark(char why) {
    if (diag.nv>=MAX_VEVENT) { diag_lost(); return; }
    diag.event[diag.nv++]=(power_mark_t){ticks,why,diag.pb5,diag.attempt,diag.ns};
}
static void diag_end(char why) {
    if (part) {
        part->end=ticks;
        part->reason=why;
    }
    part=0;
    transaction=0;
}
static void diag_sample(bool pb5) {
    uint32_t now=ticks;
    if (!diag.sampled) {
        diag.sampled=true; diag.first=diag.pb5=pb5; diag.off_since=now;
        diag_mark('B');
    } else if (pb5!=diag.pb5) {
        diag.pb5=pb5;
        if (pb5) {
            diag.off_since=now;
            if (diag.rise<65535) ++diag.rise;
        } else {
            diag.last_off=now-diag.off_since;
            if (diag.last_off>diag.max_off) diag.max_off=diag.last_off;
            if (diag.fall<65535) ++diag.fall;
        }
        diag_mark(pb5?'H':'L');
    }
    /* Include the final 8 s observation window even though usb_step()
       deliberately leaves D+ connected at the end of that window. */
    if (diag.watch && now-diag.since>=8000u) {
        diag.watch=false; diag.late=true;
        trace=0;
        diag_end('T'); diag_mark('T');
    }
}
static void diag_attach(unsigned attempt) {
    diag.attempt=attempt>255?255:attempt;
    diag.since=ticks; diag.watch=true; diag.late=false;
    diag_mark('A');
}
static void diag_detach(void) {
    diag_end('D'); diag.watch=false; trace=0;
    diag_mark('D');
}
static void diag_begin(bool reset) {
    diag_end('R');
    if (diag.ns==MAX_SEG) { diag_lost(); return; }
    part=&diag.part[diag.ns++];
    part->start=ticks; part->first=diag.nq;
    part->attempt=diag.attempt;
    part->flags=(reset?S_RESET:0)|(diag.late?S_LATE:0);
}
static void diag_setup(unsigned req,unsigned val,unsigned idx,unsigned n) {
    /* Once configured, ignore ordinary class traffic until another reset. */
    if (!part && !diag.watch && !diag.late) return;
    if (!part) diag_begin(false);
    transaction=0;
    if (!part || diag.nq==MAX_REQ) { diag_lost(); return; }
    uint32_t dt=ticks-part->start;
    transaction=&diag.req[diag.nq++];
    *transaction=(setup_meta_t){dt>65535?65535:dt,req,val,idx,n,0,dt>65535?Q_LATE:0};
    ++part->count;
}
static void diag_ack(unsigned n) {
    if (!transaction) return;
    transaction->flags|=n?Q_IN_ACK:Q_ZLP;
    transaction->tx+=n;
    if (part && (part->flags&S_CONFIG) && !n && transaction->request==9 && transaction->value==1) {
        diag_end('C');
        diag_mark('C');
    }
}
static void diag_config(void) {
    if (part) part->flags|=S_CONFIG;
    diag.watch=false;
    diag.late=false;
}
static void diag_addr(unsigned address) {
    if (part) part->addr=address;
    if (transaction) transaction->flags|=Q_ADDR;
}
static void diag_flag(unsigned f) { if (transaction) transaction->flags|=f; }
static void diag_bus(unsigned f) { if (part) part->flags|=f; }
