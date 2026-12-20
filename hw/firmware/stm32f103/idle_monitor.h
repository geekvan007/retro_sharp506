/* v1.2.14. Keep the last battery interval available while USB is connected.
   Counters are RAM-only. No periodic write, extra timer or wake source. */
#pragma once
#include "auto_off.h"
#include "usb_attach.h"

#ifdef IDLE_GUARD
/* Always inhibit Stop on live VBUS. Only start a fresh battery interval
   after USB reached its first attach window (also true for a charger). */
enum { IDLE_USB_MS=USB_GAP_MS };
#else
enum { IDLE_USB_MS=25 };
#endif
typedef struct {
    uint32_t peak_ms;
#ifdef IDLE_GUARD
    uint32_t start_ms,age_ms,last_idle_ms,held_since,longest_ms;
    uint8_t last_key,held_key,longest_key;
#endif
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

#ifdef IDLE_GUARD
/* Debounced matrix index is row-major. Physical switch numbers K1..K40
   run down each column. Observe held keys without adding a matrix scan. */
static inline void idle_key_sample(idle_log_t *log,unsigned index,bool down,bool edge,uint32_t now) {
    unsigned ref=1+4*(index%10)+index/10;
    if (!down) {
        if (log->held_key==ref) log->held_key=0;
        return;
    }
    if (edge) log->last_key=ref;
    if (!log->held_key) {
        log->held_key=ref;
        log->held_since=now;
    }
    if (log->held_key==ref && now-log->held_since>log->longest_ms) {
        log->longest_ms=now-log->held_since;
        log->longest_key=ref;
    }
}
#endif

static inline bool idle_due(idle_log_t *log,auto_off_t settings,bool clock,bool vbus,
                            uint32_t now,uint32_t since,unsigned debounce_ms) {
    if (vbus) return false;
#ifdef IDLE_GUARD
    if (!log->valid) log->start_ms=since;
    log->age_ms=now-log->start_ms;
    log->last_idle_ms=now-since;
#endif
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
