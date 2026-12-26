#pragma once
#include "usb_power_check.h"

static void test_usb_power_check(void) {
    usb_power_t p={0};
    usb_attach_t link={.phase=USB_READY};
    uint32_t t=UINT32_MAX-100;
    /* No user traffic, but SOFs. A brief suspend, resume or update
       must not remove the pull-up. */
    for (unsigned ms=0;ms<10000;ms++)
        assert(!power_check_due(&p,&link,t+ms,true,false,true,false));
    assert(!power_check_due(&p,&link,10,true,true,false,false));
    assert(!power_check_due(&p,&link,3009,true,true,false,false));
    assert(!power_check_due(&p,&link,3010,true,true,true,false));
    assert(!power_check_due(&p,&link,3020,true,true,false,false));
    assert(!power_check_due(&p,&link,9000,true,true,false,true));
    assert(!power_check_due(&p,&link,9900,true,false,false,false));
    assert(link.phase==USB_READY && !p.host);

    /* On removal through a PC, release just PA6 before PB5 rises.
       At rollover the synthetic pin is held low for another 713 ms. */
    t=UINT32_MAX-3300;
    assert(!power_check_due(&p,&link,t,true,true,false,false));
    t+=POWER_SUSPEND_MS;
    assert(power_check_due(&p,&link,t,true,true,false,false));
    assert(p.host==1 && link.phase==USB_CHECK);
    for (unsigned ms=0;ms<713;ms++)
        assert(power_usb_step(&p,&link,t+ms,true,true)==USB_KEEP);
    assert(power_usb_step(&p,&link,t+713,false,true)==USB_DETACH);
    assert(p.removed==1 && p.delay_ms==713 && !p.retained && link.phase==USB_OFF);
    assert(select_plan(true,false)==&battery_clock);
    assert(power_usb_step(&p,&link,1000,true,false)==USB_HOLD);
    assert(power_usb_step(&p,&link,2500,true,false)==USB_ATTACH);
    assert(power_usb_step(&p,&link,2650,true,true)==USB_KEEP && link.phase==USB_READY);
    /* A suspended PC that still supplies power is never counted as removed. */
    assert(!power_check_due(&p,&link,3100,true,true,false,false));
    assert(power_check_due(&p,&link,6100,true,true,false,false));
    assert(power_usb_step(&p,&link,9099,true,true)==USB_KEEP);
    assert(power_usb_step(&p,&link,9100,true,true)==USB_DETACH && p.parked);
    assert(power_usb_step(&p,&link,9101,true,false)==USB_ATTACH);
    assert(link.phase==USB_PROBING && !link.retries && !p.parked);
    assert(p.retained==1 && p.removed==1);
    puts("PASS: active PC, short suspend, update guard, rollover, PA6-only probe, powered host");

    /* Charger without a data pair. Keep both original retries, then
       release R9 even when the USB peripheral never reported SUSP. */
    p=(usb_power_t){0};
    link=(usb_attach_t){0};
    t=0;
    assert(power_usb_step(&p,&link,t,true,false)==USB_HOLD);
    for (unsigned i=0;i<=USB_RETRY_LIMIT;i++) {
        t+=usb_gap_ms(i);
        assert(power_usb_step(&p,&link,t,true,false)==USB_ATTACH);
        assert(!power_check_due(&p,&link,t,false,false,false,false));
        t+=USB_ENUM_MS;
        if (i<USB_RETRY_LIMIT) {
            assert(power_usb_step(&p,&link,t,true,false)==USB_DETACH);
            assert(!power_check_due(&p,&link,t,false,false,false,false));
        }
    }
    assert(power_usb_step(&p,&link,t,true,false)==USB_KEEP);
    assert(power_check_due(&p,&link,t,false,false,false,false));
    assert(link.phase==USB_CHECK && !p.host && p.supply==1);
    usb_power_t q=p;
    usb_attach_t saved=link;
    assert(power_usb_step(&p,&link,t+1200,false,false)==USB_DETACH);
    assert(p.removed==1 && p.delay_ms==1200 && link.phase==USB_OFF);
    p=q; link=saved;
    assert(power_usb_step(&p,&link,t+POWER_SETTLE_MS,true,false)==USB_DETACH);
    assert(p.parked && p.retained==1 && !p.removed && link.phase==USB_CHECK);
    assert(power_usb_step(&p,&link,t+POWER_LISTEN_MS-1,true,false)==USB_KEEP);
    q=p; saved=link;
    assert(power_usb_step(&p,&link,t+POWER_LISTEN_MS,false,false)==USB_KEEP);
    assert(!p.parked && link.phase==USB_OFF && !p.removed);
    p=q; link=saved;
    t+=POWER_LISTEN_MS;
    assert(power_usb_step(&p,&link,t,true,false)==USB_ATTACH && p.listening);
    assert(!power_check_due(&p,&link,t,false,false,false,false));
    assert(power_check_due(&p,&link,t+POWER_SILENT_MS,false,false,false,false));
    assert(power_usb_step(&p,&link,t+POWER_SILENT_MS+600,false,false)==USB_DETACH);
    assert(p.supply==2 && !p.host && p.removed==1 && p.delay_ms==600);
    p=q; link=saved;
    assert(power_usb_step(&p,&link,t,true,false)==USB_ATTACH);
    assert(!power_check_due(&p,&link,t+1,false,false,true,false));
    assert(!p.listening);
    assert(power_usb_step(&p,&link,t+20,true,true)==USB_KEEP && link.phase==USB_READY);
    assert(!power_check_due(&p,&link,t+30000,true,false,false,false));
    power_clear(&p);
    assert(p.checking==CHECK_NONE && !p.parked && !p.quiet && p.retained==1);
    puts("PASS: charge-only supply with no SUSP, unplug while charging, late PC and replug");
}
