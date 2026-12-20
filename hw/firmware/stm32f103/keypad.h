/* Physical matrix to keyboard input. Shared by the application and host tests. */
#pragma once
#include "hid.h"

static uint8_t keyboard_report[HID_PACKET], keyboard_leds;
static bool keypad_on, keyboard_dirty, wait_release;
#ifdef PC_MEDIA
static uint8_t media_report;
static bool media_dirty;

/* USB OUT bits 0..2 are Num, Caps, Scroll. On the LED daughterboard
   the vertical stack is D3/GRAD, D1/RAD, D2/DEG (E, G, F on COM13).
   led_word() already swaps logical bits 5 and 6 for this position. */
static inline uint8_t pc_lock_lights(void) {
    if (!keypad_on) return 0;
    return (keyboard_leds&2 ? 0x10 : 0) | (keyboard_leds&1 ? 0x20 : 0) |
           (keyboard_leds&4 ? 0x40 : 0);
}
#endif
#ifdef CLOCK_PC_DISPLAY
/* Menu entry resends an empty report without changing the source of PC mode. */
static bool automatic_keypad;
#endif
static inline bool show_pc_indicator(bool clock) {
#ifdef CLOCK_PC_DISPLAY
    return keypad_on && !(clock && automatic_keypad);
#else
    (void)clock;
    return keypad_on;
#endif
}

static void keypad_set(bool enabled) {
    k1_since=0;
    keypad_on=enabled;
#ifdef CLOCK_PC_DISPLAY
    if (!enabled) automatic_keypad=false;
#endif
    wait_release=enabled;
    memset(keyboard_report,0,sizeof keyboard_report);
    keyboard_dirty=true; /* Release all keys, including on a mode change. */
#ifdef PC_MEDIA
    media_report=0;
    media_dirty=true;
#endif
}

#ifdef FLASH_PREFS
/* A user exit lasts until leaving clock mode or starting a new USB session. */
static bool clock_pc_handled;
static void clock_pc_step(bool clock,bool ready,bool suspended,bool menu_open,bool loader) {
    if (!clock || !ready || loader) {
        clock_pc_handled=false;
        return;
    }
    if (clock_pc_handled || suspended || menu_open) return;
    clock_pc_handled=true;
    keypad_set(true);
#ifdef CLOCK_PC_DISPLAY
    automatic_keypad=true;
#endif
}
static void keypad_suspend(void) {
    if (keypad_on) clock_pc_handled=false;
    keypad_set(false);
}
#endif

static void keypad_scan(const uint8_t keys[40]) {
    if (!keypad_on) return;
    if (wait_release) {
        for (unsigned i=0;i<40;i++) if (keys[i]) return;
        wait_release=false;
    }
#ifdef PC_MEDIA
    uint8_t media=hid_media_report(keys);
    if (media_report!=media) {
        media_report=media;
        media_dirty=true;
    }
#endif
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
