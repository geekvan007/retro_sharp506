#pragma once
#include "logic.h"

/* Only the ROM validated by check_rom() is executed. At its idle loop
   two enabled KEY_READ instructions alternate 37 cycles apart with
   all columns selected. Arithmetic, key decoding and display updates
   must finish before we can suspend emulation. The ROM also samples
   these addresses during release debounce. Require 31 full intervals
   (1147 instructions) even if the wall-clock hold has already elapsed. */
enum { CALC_HOLD_MS=150, CALC_SCANS=32, CALC_SCAN_CYCLES=37 };
typedef struct {
    uint32_t last_key;
    uint8_t scans, last_row;
} calc_power_t;

static inline void calc_activity(calc_power_t *p, uint32_t now) {
    p->last_key=now;
    p->scans=0;
}
static inline bool calc_waiting(const calc_power_t *p) {
    return p->scans==CALC_SCANS;
}

static inline const clock_plan_t *calc_plan(calc_power_t *p, uint32_t now,
                                             bool clock_view, bool vbus) {
#ifdef USER_AUTO_OFF
    /* Freeze the ROM's instruction-based timer at the input loop even
       with USB connected. The MCU and USB polling remain at full speed. */
    if (clock_view) calc_activity(p,now);
#else
    if (clock_view || vbus) calc_activity(p,now);
#endif
    return select_plan(clock_view || calc_waiting(p),vbus);
}

static inline bool calc_key_poll(const li3301a_machine_t *m) {
    return m->rom_col==100 && (m->rom_row==9 || m->rom_row==19) &&
           !m->ctx_flag && !m->mode && m->x28_cols==0x3ff &&
           LI3301A_ROM[m->rom_row][100]==0x5c;
}

/* Sample at existing batch boundaries. Once aligned, advance by exactly
   one scan at a time. Leave the last KEY_READ pending for the next key.
   A missed match delays power saving, never the calculation. */
static inline void calc_batch(calc_power_t *p, li3301a_machine_t *m, uint32_t now) {
    unsigned steps=32;
    if (calc_waiting(p) || !m->run) return;
    if (elapsed(now,p->last_key,CALC_HOLD_MS) && calc_key_poll(m)) {
        if (p->last_row==m->rom_row) p->scans=0;
        p->last_row=m->rom_row;
        if (++p->scans==CALC_SCANS) return;
        steps=CALC_SCAN_CYCLES;
    } else p->scans=0;
    for (unsigned i=0;i<steps && m->run;i++) li3301a_step_autonomous(m);
}
