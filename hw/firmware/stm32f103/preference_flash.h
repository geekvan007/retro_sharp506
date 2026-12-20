/* Write only settings and reserved calculator pages from the application.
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
/* The callers restrict the destination and supply a seal to write last. */
static bool program_record(uint32_t addr,bool erase,const uint16_t *words,
                           unsigned count,unsigned commit) {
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
    for (unsigned n=0;n<=count;n++) {
        if (n==commit) continue;
        unsigned i=n==count ? commit : n;
        if (dst[i]!=0xffff) goto done;
        if (words[i]!=0xffff) dst[i]=words[i];
        if (!pref_ready() || dst[i]!=words[i]) goto done;
    }
    ok=true;
done:
    FPEC(16)=BIT(7);
    if (!hsi) RCC(0)&=~BIT(0);
    if (scanning) scan_start();
    return ok;
}
#undef FPEC

static bool pref_program(unsigned index,bool erase,const pref_record_t *record) {
    if (index>=PREF_SLOTS || (erase && index%PREF_PAGE) ||
        APP[7]>PREF_BASE-APP_BASE || enter_loader) return false;
    return program_record(PREF_BASE+index*sizeof *record,erase,record->w,PREF_WORDS,PREF_COMMIT);
}
#ifdef CALC_STATE
#include "calc_state.h"
#define STATE_FLASH ((const calc_page_t *)(uintptr_t)STATE_BASE)
static bool state_program(unsigned page,const calc_image_t *image) {
    if (page>=2 || APP[7]>STATE_BASE-APP_BASE || enter_loader) return false;
    return program_record(STATE_BASE+page*PAGE_BYTES,true,image->words,sizeof *image/2,0);
}
#endif
