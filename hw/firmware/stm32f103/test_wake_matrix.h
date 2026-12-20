/* Simulate pin modes and physical switches during Stop. Each scripted
   candidate represents an EXTI or a low level observed before WFI. */
#pragma once
enum { A=1, B=2 };
#define BIT(n) (1u<<(n))
typedef struct {
    calc_key_t key;
    unsigned pending, low_us;
    bool stuck, usb, sw, wait_edge;
} wake_trial_t;
static struct {
    wake_trial_t events[4], current;
    unsigned pulls, analog, released, us, attempts;
} pins;
static void high(unsigned port,unsigned pin) {
    assert(port==B && pin>=6 && pin<=15);
    pins.released|=BIT(pin);
}
static void low(unsigned port,unsigned pin) {
    assert(port==B && pin==15);
    pins.released&=~BIT(pin);
}
static void gpio(unsigned port,unsigned pin,unsigned config) {
    if (port==A) {
        assert(config==0 && pin>0 && pin<4);
        pins.analog|=BIT(pin);
    } else {
        assert(port==B && config==8 && pin>=6 && pin<15);
        assert(pins.released&BIT(pin)); /* weak pull-up, never pull-down */
        pins.pulls|=BIT(pin);
    }
}
static bool read_pin(unsigned port,unsigned pin) {
    if (port==B) {
        assert(pin==4 || pin==5);
        return pin==4 ? pins.current.sw : !pins.current.usb;
    }
    assert(port==A && pin==0);
    if (pins.current.stuck || pins.us<pins.current.low_us) return false;
    const key_info_t *k=li3301a_find_key(pins.current.key);
    if (!k || k->row!=1) return true;
    return !!(pins.released&BIT(5+k->col));
}
static void delay_us(unsigned us) { pins.us+=us; }
static uint32_t stop_once(bool usb,bool sw,bool wait_edge) {
    (void)usb;(void)sw;
    assert(pins.pulls==0x7fc0 && pins.released==0x7fc0 && pins.analog==14);
    assert(pins.attempts<4);
    pins.current=pins.events[pins.attempts++];
    assert(wait_edge==pins.current.wait_edge);
    pins.us=0;
    return pins.current.pending;
}
#include "wake_matrix.h"
static void test_wake_matrix(void) {
    for (unsigned i=0;i<40;i++) {
        const key_info_t *k=&LI3301A_KEYMAP[i];
        memset(&pins,0,sizeof pins);
        /* Force a spurious edge even for switches outside ROW1.
           If rejected, S1 must still be able to finish the wake. */
        pins.events[0]=(wake_trial_t){.key=k->id,.pending=1,.low_us=10};
        pins.events[1]=(wake_trial_t){.pending=16,.sw=true};
        bool on=wait_for_wake(false,false);
        assert(on==(k->id==KEY_ON));
        assert(pins.attempts==(on ? 1u : 2u));
        if (on) assert(pins.us==4000);
    }
    puts("PASS: parked matrix, 40 single keys, only K37 follows COL10, S1 after rejection");
    const calc_key_t same_row[]={KEY_9,KEY_FE,KEY_DIV};
    for (unsigned i=0;i<3;i++) {
        for (unsigned us=0;us<=5000;us+=10) {
            memset(&pins,0,sizeof pins);
            pins.events[0]=(wake_trial_t){.key=same_row[i],.pending=1,.low_us=us};
            pins.events[1]=(wake_trial_t){.key=KEY_ON,.pending=1,.wait_edge=us>100};
            assert(wait_for_wake(false,false) && pins.attempts==2);
        }
    }
    puts("PASS: 9, F<>E, divide, 1503 low pulse trials followed by genuine ON/C");
    memset(&pins,0,sizeof pins);
    pins.events[0]=(wake_trial_t){.stuck=true,.pending=1,.sw=true};
    pins.events[1]=(wake_trial_t){.stuck=true,.pending=32,.wait_edge=true,.usb=true,.sw=true};
    assert(!wait_for_wake(false,true) && pins.attempts==2);
    memset(&pins,0,sizeof pins);
    pins.events[0]=(wake_trial_t){.key=KEY_ON,.pending=0};
    assert(wait_for_wake(true,false) && pins.attempts==1);
    memset(&pins,0,sizeof pins);
    pins.events[0]=(wake_trial_t){.pending=1,.sw=true};
    assert(!wait_for_wake(false,false) && pins.attempts==1);
    memset(&pins,0,sizeof pins);
    pins.events[0]=(wake_trial_t){.pending=1,.usb=true};
    assert(!wait_for_wake(false,false) && pins.attempts==1);
    puts("PASS: stuck ROW1, manual sleep with USB, pre-WFI ON, S1 and VBUS transitions");
}
#undef BIT
