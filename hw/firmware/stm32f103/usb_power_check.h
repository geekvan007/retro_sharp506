/* v1.2.22. Silence can trigger a measurement, never a battery decision.
   With PA6 released, a real supply keeps PB5 low. The existing USB_OFF
   transition handles a rising PB5, including during the measurement. */
#pragma once
#include "usb_attach.h"

enum { POWER_SUSPEND_MS=3000, POWER_SETTLE_MS=3000,
       POWER_LISTEN_MS=30000, POWER_SILENT_MS=3000 };
enum { CHECK_NONE, CHECK_HOST, CHECK_SUPPLY };
typedef struct {
    uint32_t quiet_since;
    uint16_t host, supply, removed, retained, delay_ms;
    uint8_t checking;
    bool quiet, listening, parked;
} usb_power_t;

static inline void power_count(uint16_t *n) {
    if (*n<UINT16_MAX) ++*n;
}
static inline void power_clear(usb_power_t *p) {
    p->quiet=p->listening=p->parked=false;
    p->checking=CHECK_NONE;
}

/* Call once per ms after servicing the USB peripheral. While USB_CHECK
   is active PA6 is high impedance. Leave the PHY and display powered
   during the first interval so the only change is removing R9's drive.
   Periodically advertise on a quiet supply so a sleeping computer can
   enumerate later even if it keeps the port powered. */
static inline bool power_check_due(usb_power_t *p,usb_attach_t *link,uint32_t now,
                                   bool configured,bool suspended,bool traffic,bool busy) {
    if (link->phase!=USB_PROBING && link->phase!=USB_READY) {
        p->quiet=false;
        return false;
    }
    if (traffic || configured) p->listening=false;
    bool host=link->phase==USB_READY && configured;
    if (busy || traffic || (configured && (!host || !suspended)) ||
        (link->phase==USB_PROBING && link->retries<USB_RETRY_LIMIT)) {
        p->quiet=false;
        return false;
    }
    if (!p->quiet) {
        p->quiet=true;
        p->quiet_since=now;
    }
    uint32_t limit=host ? POWER_SUSPEND_MS : p->listening ? POWER_SILENT_MS : USB_ENUM_MS;
    if (now-p->quiet_since<limit) return false;
    p->quiet=false;
    p->checking=host ? CHECK_HOST : CHECK_SUPPLY;
    power_count(host ? &p->host : &p->supply);
    link->phase=USB_CHECK;
    link->since=now;
    return true;
}

static inline usb_action_t power_usb_step(usb_power_t *p,usb_attach_t *link,
                                          uint32_t now,bool vbus,bool configured) {
    if (!vbus) {
        if (link->phase==USB_CHECK && !p->parked) {
            /* The ordinary detach happens only AFTER observing PB5 high. */
            p->delay_ms=(uint16_t)(now-link->since);
            power_count(&p->removed);
            link->phase=USB_READY;
        }
        power_clear(p);
    } else if (link->phase==USB_CHECK) {
        if (!p->parked) {
            if (now-link->since<POWER_SETTLE_MS) return USB_KEEP;
            power_count(&p->retained);
            p->parked=true;
            return USB_DETACH;
        }
        if (p->checking==CHECK_SUPPLY && now-link->since<POWER_LISTEN_MS)
            return USB_KEEP;
        p->parked=false;
        p->listening=p->checking==CHECK_SUPPLY;
        p->checking=CHECK_NONE;
        /* Re-arm the normal attach sequence without marking a cable loss. */
        link->phase=USB_PROBING;
        link->since=now;
        link->retries=p->listening ? USB_RETRY_LIMIT : 0;
        return USB_ATTACH;
    }
    return usb_step(link,now,vbus,configured);
}
