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

static bool wait_for_wake(bool had_usb,bool mode_high) {
    bool stuck=false;
    sleep_matrix();
    for (;;) {
        uint32_t pending=stop_once(had_usb,mode_high,stuck);
        bool on=confirm_on(&stuck);
        /* Do not lose a real switch or USB edge during the keyboard check. */
        if (on || (pending&(BIT(4)|BIT(5))) || read_pin(B,4)!=mode_high ||
            (!had_usb && !read_pin(B,5))) return on;
        /* Ignore a ROW1 glitch. If ROW1 stayed low with COL10 released,
           wait for a fresh falling edge instead of spinning on a low pin. */
    }
}
