/* Physical matrix to keyboard input. Shared by the application and host tests. */
#pragma once
#include "hid.h"

static uint8_t keyboard_report[HID_PACKET], keyboard_leds;
static bool keypad_on, keyboard_dirty, wait_release;

static void keypad_set(bool enabled) {
    k1_since=0;
    keypad_on=enabled;
    wait_release=enabled;
    memset(keyboard_report,0,sizeof keyboard_report);
    keyboard_dirty=true; /* Release all keys, including on a mode change. */
}

static void keypad_scan(const uint8_t keys[40]) {
    if (!keypad_on) return;
    if (wait_release) {
        for (unsigned i=0;i<40;i++) if (keys[i]) return;
        wait_release=false;
    }
    uint8_t report[HID_PACKET];
    /* An LED update must not turn one held key into a second keypress. */
    static bool num_lock;
    if (!keyboard_report[2]) num_lock=(keyboard_leds&1)!=0;
    hid_keyboard_report(report,keys,num_lock);
    for (unsigned i=0;i<sizeof report;i++) {
        if (report[i]==keyboard_report[i]) continue;
        keyboard_report[i]=report[i];
        keyboard_dirty=true;
    }
}
