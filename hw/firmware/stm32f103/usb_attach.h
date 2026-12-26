#pragma once
#include <stdbool.h>
#include <stdint.h>

/* The loader and app are different USB devices. Keep the host-visible disconnect long
   enough for host removal, including after a warm reset with VBUS present.
   Only retry an initial enumeration. Once configured, never deliberately
   pull down a working, suspended or host-reset connection here.
   The v1.2.22 diagnostic can separately release PA6 on sustained silence. */
enum { USB_GAP_MS=1500, USB_RETRY_GAP_MS=3000, USB_ENUM_MS=8000, USB_RETRY_LIMIT=2 };
static inline uint32_t usb_gap_ms(unsigned retries) {
#ifdef USB_LONG_FINAL_RETRY
    /* Only the final reconnect changes. Keep the first retry as a control. */
    if (retries==USB_RETRY_LIMIT) return 10000u;
#endif
    return retries ? USB_RETRY_GAP_MS : USB_GAP_MS;
}
enum { USB_OFF, USB_GAP, USB_PROBING, USB_READY, USB_CHECK };
typedef struct {
    uint32_t since;
    unsigned phase, retries;
} usb_attach_t;
typedef enum { USB_KEEP, USB_HOLD, USB_RELEASE, USB_ATTACH, USB_DETACH } usb_action_t;

static inline usb_action_t usb_step(usb_attach_t *link, uint32_t now,
                                    bool vbus, bool configured) {
    if (!vbus) {
        bool active=link->phase==USB_PROBING || link->phase==USB_READY;
        bool held=link->phase==USB_GAP;
        link->phase=USB_OFF;
        link->retries=0;
        return active ? USB_DETACH : held ? USB_RELEASE : USB_KEEP;
    }
    if (link->phase==USB_OFF) {
        link->phase=USB_GAP;
        link->since=now;
        return USB_HOLD;
    } else if (link->phase==USB_GAP &&
               now-link->since>=usb_gap_ms(link->retries)) {
        link->phase=USB_PROBING;
        link->since=now;
        return USB_ATTACH;
    } else if (link->phase==USB_PROBING) {
        if (configured) link->phase=USB_READY;
        else if (link->retries<USB_RETRY_LIMIT && now-link->since>=USB_ENUM_MS) {
            ++link->retries;
            link->phase=USB_GAP;
            link->since=now;
            return USB_DETACH;
        }
    }
    return USB_KEEP;
}
