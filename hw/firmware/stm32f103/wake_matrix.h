/* STM32 Stop keyboard check. Shared with the host's electrical matrix model.
   The display stays off and normal key scanning is suspended until accepted. */
#pragma once

static void sleep_matrix(void) {
    for (unsigned i=1;i<4;i++) gpio(A,i,0);
    /* Release the parked open drains *before* selecting input pull-up.
       An ODR bit left at zero would select a pull-down on STM32F1. */
    for (unsigned i=6;i<15;i++) {
        high(B,i);
        gpio(B,i,8);
    }
    low(B,15); /* PB15 remains open drain. Only ON/C bridges it to PA0. */
    delay_us(100);
}

static bool confirm_on(bool *stuck) {
    *stuck=false;
    if (read_pin(A,0)) return false;
    /* Check that ROW1 follows COL10. A falling edge alone cannot identify
       the key. Never drive a matrix line push-pull against a closed key. */
    for (unsigned sample=0;sample<4;sample++) {
        high(B,15);
        delay_us(100);
        bool released=read_pin(A,0);
        low(B,15);
        delay_us(900);
        if (!released) {
            *stuck=true;
            return false;
        }
        if (read_pin(A,0)) return false;
    }
    return true;
}

#ifdef STRICT_WAKE
#include "wake_report.h"
/* Run only after leaving Stop, while interrupts and LED power are off.
   With COL10 released, scan COL1..9 individually for other ROW1 keys.
   A closed switch must never connect two opposing push-pull drivers. */
static uint16_t wake_row1(void) {
    uint16_t cols=0;
    high(B,15);
    delay_us(100);
    if (!read_pin(A,0)) cols=BIT(10); /* Low even with all columns released. */
    else for (unsigned i=6;i<15;i++) {
        gpio(B,i,6); /* ODR high, open drain */
        low(B,i);
        delay_us(20);
        if (!read_pin(A,0)) cols|=BIT(i-6);
        high(B,i);
        gpio(B,i,8); /* Restore the Stop pull-up before the next column. */
        delay_us(40);
    }
    low(B,15);
    delay_us(100);
    if (!read_pin(A,0)) cols|=BIT(9);
    return cols;
}
#endif

#ifdef IDLE_GUARD
/* EXTI is an edge detector. A pulse may be over by the time clocks restart.
   Recheck both levels with the display off. IRQs and SysTick are masked. */
static bool stable_external_wake(bool had_usb,bool mode_high,uint32_t pending) {
    bool sw=read_pin(B,4)!=mode_high;
    bool usb=(!had_usb || (pending&BIT(5))) && !read_pin(B,5);
    for (unsigned ms=1;sw || usb;ms++) {
        delay_us(1000);
        sw=sw && read_pin(B,4)!=mode_high;
        usb=usb && !read_pin(B,5);
        if ((sw && ms>=25) || (usb && ms>=50)) {
#ifdef STRICT_WAKE
            wake_report.source=sw ? WAKE_SWITCH : WAKE_USB;
#endif
            return true;
        }
    }
    return false;
}
#endif

static bool wait_for_wake(bool had_usb,bool mode_high) {
    bool stuck=false;
    sleep_matrix();
    for (;;) {
        uint32_t pending=stop_once(had_usb,mode_high,stuck);
        bool on=confirm_on(&stuck);
#ifdef STRICT_WAKE
        if (on || stuck || (pending&BIT(0))) {
            uint16_t mask=wake_row1();
            /* The initial four cycles and two isolated scans must agree. */
            if (on && mask==BIT(9)) mask=wake_row1();
            on=on && mask==BIT(9);
            if (on) wake_report.source=WAKE_ON;
            else {
                if (wake_report.rejected<UINT16_MAX) ++wake_report.rejected;
                wake_report.last_reject=mask;
                if (mask&BIT(9)) stuck=true;
            }
        }
        wake_report.pending=pending;
#endif
        /* Do not lose a real switch or USB edge during the keyboard check. */
#ifdef IDLE_GUARD
        if (on || stable_external_wake(had_usb,mode_high,pending)) return on;
#else
        if (on || (pending&(BIT(4)|BIT(5))) || read_pin(B,4)!=mode_high ||
            (!had_usb && !read_pin(B,5))) return on;
#endif
        /* Ignore a ROW1 glitch. If ROW1 stayed low with COL10 released,
           wait for a fresh falling edge instead of spinning on a low pin. */
    }
}
