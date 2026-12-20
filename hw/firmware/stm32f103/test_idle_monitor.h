/* Battery idle timing, version 1.2.14. Exercise the same decisions as main.c. */
#pragma once
#include "idle_monitor.h"

static uint32_t trial_random(uint32_t *state) {
    *state=*state*1664525u+1013904223u;
    return *state;
}

static void test_idle_monitor(void) {
    auto_off_t timers={1,2};
    uint32_t seed=0x506141u;
    for (unsigned trial=0;trial<4096;trial++) {
        idle_log_t log={0};
        uint32_t start=trial&1 ? trial_random(&seed) : UINT32_MAX-(trial_random(&seed)%60000);
        uint32_t since=start;
        bool clock=trial&2;
        uint32_t due=start+(clock?120000u:60000u);
        for (unsigned i=0;i<6;i++) {
            uint32_t t=start+5000u*(i+1)+(trial_random(&seed)%1000);
            unsigned noise=1+trial_random(&seed)%(DEBOUNCE_SAMPLES-1);
            for (unsigned j=0;j<noise;j++)
                idle_contact(&log,true,false,j,DEBOUNCE_SAMPLES,false,t+j,&since);
            idle_contact(&log,false,false,noise,DEBOUNCE_SAMPLES,false,t+noise,&since);
            usb_attach_t link={.phase=USB_GAP,.since=t+1000};
            idle_usb(&log,&link,false,link.since+trial_random(&seed)%IDLE_USB_MS,&since);
            assert(since==start);
        }
        assert(log.short_keys==6 && log.short_usb==6 && !log.keys);
        log.pending_key=false;
        assert(!idle_due(&log,timers,clock,false,due-1,since,DEBOUNCE_SAMPLES));
        assert(!idle_due(&log,timers,clock,true,due,since,DEBOUNCE_SAMPLES));
        assert(idle_due(&log,timers,clock,false,due,since,DEBOUNCE_SAMPLES));
        /* Pending at the deadline, then rejected or accepted after eight samples. */
        for (unsigned ms=0;ms<DEBOUNCE_SAMPLES;ms++) {
            log.pending_key=false;
            idle_contact(&log,true,false,ms,DEBOUNCE_SAMPLES,false,due+ms,&since);
            assert(!idle_due(&log,timers,clock,false,due+ms,since,DEBOUNCE_SAMPLES));
        }
        assert(log.keys==1);
        assert(idle_due(&log,timers,clock,false,due+DEBOUNCE_SAMPLES,since,DEBOUNCE_SAMPLES));
        idle_contact(&log,true,true,0,DEBOUNCE_SAMPLES,false,due+DEBOUNCE_SAMPLES,&since);
        assert(since==due+DEBOUNCE_SAMPLES);
        assert(!idle_due(&log,timers,clock,false,since+50,since,DEBOUNCE_SAMPLES));
    }
    puts("PASS: 4096 randomized battery idle trials, short matrix and VBUS pulses, deadlines and rollover");
    for(unsigned i=0;i<4;i++){
        idle_log_t log={.valid=true,.keys=9,.short_keys=3};
        usb_attach_t link={.phase=i<2?USB_GAP:i==2?USB_PROBING:USB_READY,.since=500,.retries=i==1};
        uint32_t since=100,now=500+(i?1:IDLE_USB_MS);
        idle_usb(&log,&link,true,now,&since);
        assert(log.valid && since==100);
        idle_usb(&log,&link,false,now,&since);
        assert(since==now && !log.valid && !log.keys && !log.short_keys);
        assert(!idle_due(&log,timers,false,false,now+59999,since,DEBOUNCE_SAMPLES));
        assert(idle_due(&log,timers,false,false,now+60000,since,DEBOUNCE_SAMPLES));
        assert(log.peak_ms==60000 && log.minutes==1);
        assert(!idle_due(&log,(auto_off_t){1,0},true,false,now+60010,now+60000,DEBOUNCE_SAMPLES));
        assert(log.peak_ms==10 && log.switches==1 && !log.minutes);
        log.short_usb=UINT16_MAX;
        idle_count(&log.short_usb);
        assert(log.short_usb==UINT16_MAX);
    }
    puts("PASS: real USB detach, retained idle report, Never and independent modes");
#ifdef IDLE_GUARD
    for (unsigned pulse=1;pulse<=USB_GAP_MS;pulse++) {
        idle_log_t log={0};
        uint32_t start=UINT32_MAX-40000, since=start;
        usb_attach_t usb={0};
        for (unsigned i=1;i<=3;i++) {
            uint32_t at=start+i*15000u;
            assert(usb_step(&usb,at,true,false)==USB_HOLD);
            assert(!idle_due(&log,timers,false,true,at,since,8));
            idle_usb(&log,&usb,false,at+pulse,&since);
            assert(usb_step(&usb,at+pulse,false,false)==USB_RELEASE);
        }
        assert(!idle_due(&log,timers,false,true,start+60000u,since,8));
        assert(idle_due(&log,timers,false,false,start+60000u,since,8)==(pulse<USB_GAP_MS));
        if (pulse<USB_GAP_MS) assert(log.short_usb==3 && since==start);
        else assert(since==start+45000u+pulse && !log.short_usb);
    }
    idle_log_t log={0};
    for (unsigned k=0;k<40;k++) {
        unsigned ref=1+4*(k%10)+k/10;
        idle_key_sample(&log,k,true,true,UINT32_MAX-30);
        assert(log.last_key==ref);
        idle_key_sample(&log,k,true,false,k+5000);
        assert(log.longest_key==ref && log.longest_ms==k+5031);
        idle_key_sample(&log,k,false,false,k+5001);
        assert(!log.held_key);
    }
    puts("PASS: 1..1500 ms VBUS pulses, genuine detach, live VBUS inhibit, 40 physical key references and held durations");
#endif
}
