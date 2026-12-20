/* Only the two settings pages are writable from the running application.
   The HSI is normally off on both operating clocks. Restore it after saving. */
#pragma once
#include "preferences.h"
#define PREF_FLASH ((const pref_record_t *)(uintptr_t)PREF_BASE)
#define FPEC(x) REG(0x40022000u+(x))
static void scan_start(void);
static void scan_pause(void);
static bool pref_ready(void) {
    while (FPEC(12)&1u) {}
    return !(FPEC(12)&(BIT(4)|BIT(2)));
}
static bool pref_program(unsigned index,bool erase,const pref_record_t *record) {
    if (index>=PREF_SLOTS || (erase && index%PREF_PAGE) ||
        APP[7]>PREF_BASE-APP_BASE || enter_loader) return false;
    uint32_t addr=PREF_BASE+index*sizeof *record;
    bool hsi=RCC(0)&BIT(0);
    RCC(0)|=BIT(0);
    uint32_t start=ticks;
    while (!(RCC(0)&BIT(1))) {
        if (elapsed(ticks,start,10)) {
            if (!hsi) RCC(0)&=~BIT(0);
            return false;
        }
    }
    bool ok=false, scanning=TIM1(0)&1;
    /* Single-bank writes stall instruction fetch. Blank the display first
       so no digit remains selected for the duration of a page erase. */
    if (scanning) scan_pause();
    if (FPEC(16)&BIT(7)) {
        FPEC(4)=0x45670123u;
        FPEC(4)=0xcdef89abu;
    }
    if (FPEC(16)&BIT(7)) goto done;
    FPEC(12)=BIT(5)|BIT(4)|BIT(2);
    if (erase) {
        FPEC(16)=BIT(1);
        FPEC(20)=addr;
        FPEC(16)=BIT(1)|BIT(6);
        if (!pref_ready()) goto done;
        for (unsigned i=0;i<PAGE_BYTES/2;i++)
            if (((volatile uint16_t *)(uintptr_t)addr)[i]!=0xffff) goto done;
    }
    FPEC(16)=BIT(0);
    volatile uint16_t *dst=(volatile uint16_t *)(uintptr_t)addr;
    for (unsigned n=0;n<=PREF_WORDS;n++) {
        if (n==PREF_COMMIT) continue;
        unsigned i=n==PREF_WORDS ? PREF_COMMIT : n;
        if (dst[i]!=0xffff) goto done;
        if (record->w[i]!=0xffff) dst[i]=record->w[i];
        if (!pref_ready() || dst[i]!=record->w[i]) goto done;
    }
    ok=true;
done:
    FPEC(16)=BIT(7);
    if (!hsi) RCC(0)&=~BIT(0);
    if (scanning) scan_start();
    return ok;
}
#undef FPEC
