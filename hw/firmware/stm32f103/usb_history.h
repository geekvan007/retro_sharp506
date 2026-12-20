#pragma once
#include <stdint.h>

/* RAM only. Keep diagnostic evidence through replug, even though the
   per-cable retry allowance starts over on loss of VBUS. */
enum { USB_SEEN_NONE, USB_SEEN_RESET, USB_SEEN_SETUP, USB_SEEN_ADDRESS, USB_SEEN_CONFIG };
typedef struct {
    uint16_t attempts, failures, unplugged;
    uint8_t stage, last_failed;
} usb_history_t;
static inline void usb_begin_attempt(usb_history_t *h) {
    h->stage=USB_SEEN_NONE;
    ++h->attempts;
}
static inline void usb_mark(usb_history_t *h, unsigned event) {
    if (event>h->stage) h->stage=event;
}
static inline void usb_failed_attempt(usb_history_t *h) {
    h->last_failed=h->stage;
    ++h->failures;
}
