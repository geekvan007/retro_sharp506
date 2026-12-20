#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "core.h"

/* A momentary ON edge clears the STOP latch, but the ROM checks the ON
   level again during resume. Keep it asserted through the first scan.
   This key belongs to the emulator only, never the USB keyboard. */
static inline void calc_wake(li3301a_machine_t *m) {
    if (m->run) return;
    li3301a_set_key(m,KEY_ON,true);
    for (unsigned i=0;i<512 && m->run;i++) li3301a_step_autonomous(m);
    li3301a_set_key(m,KEY_ON,false);
}

/* Shift the remote 595 (segments) first. COM1..13 are active low. */
static inline uint32_t led_word(uint8_t pos, uint8_t glyph) {
    if (pos == 12)
        glyph = (glyph & 31u) | ((glyph & 32u) << 1) | ((glyph & 64u) >> 1);
    return ((uint32_t)glyph << 16) | (0xffffu ^ (1u << pos));
}

/* Both timers and PCLK2 track SYSCLK. The 12 MHz plan is battery only.
   SPI1 baud rate is PCLK2 / 2^(BR+1). */
typedef struct {
    unsigned mhz, slot_ticks, spi_br;
} clock_plan_t;
static const clock_plan_t full_speed = {72, 72*100, 4};
static const clock_plan_t battery_clock = {12, 12*300, 2};
static inline const clock_plan_t *select_plan(bool allow_slow, bool vbus) {
    return allow_slow && !vbus ? &battery_clock : &full_speed;
}
static inline unsigned uart_divisor(const clock_plan_t *plan) {
    return (plan->mhz*1000000u + 57600u)/115200u;
}

enum { BRIGHT_MIN=5, BRIGHT_MAX=100, BRIGHT_STEP=5 };

static inline unsigned visible_level(unsigned n) {
    return n<BRIGHT_MIN ? BRIGHT_MIN : n>BRIGHT_MAX ? BRIGHT_MAX : n;
}

/* The web/serial controls can leave the level between two menu stops.
   Move to the next stop in the requested direction on the first key. */
static inline unsigned next_level(unsigned n,int direction) {
    n=visible_level(n);
    unsigned steps=direction>0 ? n/BRIGHT_STEP+1 : (n-1)/BRIGHT_STEP;
    return visible_level(steps*BRIGHT_STEP);
}

/* PWM1 on PA8. Reserve 10% for blanking at either scan rate. */
static inline unsigned compare(const clock_plan_t *plan, unsigned percent) {
    unsigned period=plan->slot_ticks;
    return period - ((period - period/10) * visible_level(percent) / 100);
}

static inline bool parse_time(const char *s, uint32_t *seconds) {
    unsigned v = 0;
    for (int i = 0; i < 3; ++i) {
        if (s[0] < '0' || s[0] > '9' || s[1] < '0' || s[1] > '9') return false;
        unsigned a = (s[0] - '0') * 10 + s[1] - '0';
        if (a >= (i ? 60u : 24u)) return false;
        v = v * 60 + a;
        s += 2;
        if (i < 2 && *s++ != ':') return false;
    }
    if (*s) return false;
    *seconds = v;
    return true;
}

/* Left to right: 6, 7, 8, 9, 10, 11, 0, 1, 2, 3, 4, 5.
   The middle eight positions display HH-MM-SS. Minutes straddle 11/0. */
static const uint8_t clock_digits[3][2]={{8,9},{11,0},{2,3}};
static inline void time_frame(uint8_t *frame, unsigned seconds, const uint8_t *glyphs) {
    unsigned v=seconds%86400;
    memset(frame,0,13);
    frame[10]=frame[1]=0x40; /* middle segment */
    for (int i=2;i>=0;i--) {
        unsigned pair=v%60;
        frame[clock_digits[i][0]]=glyphs[pair/10];
        frame[clock_digits[i][1]]=glyphs[pair%10];
        v/=60;
    }
}

/* S1 connects PB4 to ground (calculator) or 3V3 through R25 (clock).
   Sample once per millisecond and latch only a stable transition. */
typedef struct {
    bool high;
    unsigned count;
} mode_input_t;
static inline bool mode_change(mode_input_t *s, bool input) {
    if (input == s->high) s->count=0;
    else if (++s->count >= 25) {
        s->high=input;
        s->count=0;
        return true;
    }
    return false;
}
static inline bool select_clock(bool has_rom, bool high) {
    return !has_rom || high;
}

enum { SENSE_SETTLE_MS=25, SENSE_INTERVAL_MS=5000 };
static inline bool elapsed(uint32_t now, uint32_t start, uint32_t delay) {
    return (uint32_t)(now-start) >= delay;
}
