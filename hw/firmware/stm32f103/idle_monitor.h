/* v1.2.14. Keep the last battery interval available while USB is connected.
   Counters are RAM-only. No periodic write, extra timer or wake source. */
#pragma once
#include "auto_off.h"
#include "usb_attach.h"

enum { IDLE_USB_MS=25 };
typedef struct {
    uint32_t peak_ms;
    uint16_t minutes, short_keys, keys, short_usb, switches, timed, manual;
    bool valid, clock, pending_key;
} idle_log_t;

static inline void idle_count(uint16_t *n) {
    if (*n<UINT16_MAX) ++*n;
}

/* Inspect the link before usb_step() clears it. A short pulse may pause
   expiry while VBUS is physically high, but cannot restart the timer. */
static inline void idle_usb(idle_log_t *log,const usb_attach_t *link,bool vbus,
                            uint32_t now,uint32_t *since) {
    if (vbus || link->phase==USB_OFF) return;
    if (link->phase==USB_GAP && !link->retries && !elapsed(now,link->since,IDLE_USB_MS)) {
        idle_count(&log->short_usb);
        return;
    }
    *log=(idle_log_t){0};
    *since=now;
}

/* A raw press can boost the CPU immediately. Let only debounced activity
   restart idle time. Delay expiry briefly if a press is being qualified. */
static inline void idle_contact(idle_log_t *log,bool pressed,bool held,uint8_t samples,
                                unsigned threshold,bool vbus,uint32_t now,uint32_t *since) {
    if (held) *since=now;
    else if (pressed) {
        log->pending_key=true;
        if (!vbus && samples+1u==threshold) idle_count(&log->keys);
    } else if (!vbus && samples) idle_count(&log->short_keys);
}

static inline bool idle_due(idle_log_t *log,auto_off_t settings,bool clock,bool vbus,
                            uint32_t now,uint32_t since,unsigned debounce_ms) {
    if (vbus) return false;
    unsigned minutes=clock ? settings.clock : settings.calc;
    if (log->valid && log->clock!=clock) idle_count(&log->switches);
    if (!log->valid || log->clock!=clock || log->minutes!=minutes) log->peak_ms=0;
    log->valid=true;
    log->minutes=minutes;
    log->clock=clock;
    if (now-since>log->peak_ms) log->peak_ms=now-since;
    return idle_timeout(settings,clock,false,now,since) &&
           (!log->pending_key || elapsed(now,since,minutes*60000u+debounce_ms));
}
