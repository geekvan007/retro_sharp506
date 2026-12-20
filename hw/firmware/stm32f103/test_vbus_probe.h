#pragma once
static bool probe_level;
static unsigned probe_calls;
static bool vbus_test_pin(bool assist) {
    assert(assist==(probe_calls!=0));
    ++probe_calls;
    return probe_level;
}
#include "vbus_probe.h"
static void test_vbus_probe(void) {
    vbus_probe_t p={0};
    vbus_observe(&p,0,false,true);
    vbus_observe(&p,5000,false,false);
    assert(!probe_calls && !p.longest);
    vbus_observe(&p,6000,true,false);
    assert(probe_calls==1 && p.reference==PIN_LOW);
    vbus_observe(&p,6001,true,true);
    vbus_observe(&p,6500,true,true);
    vbus_observe(&p,6501,true,false);
    assert(probe_calls==1 && p.longest==499 && !p.tests);
    vbus_observe(&p,UINT32_MAX-200,true,true);
    vbus_observe(&p,299,true,true);
    vbus_observe(&p,69999,true,true);
    assert(probe_calls==2 && p.longest==70200 && p.tests==1 && p.result==PIN_LOW);
    vbus_observe(&p,70000,true,false);
    probe_level=true;
    vbus_observe(&p,70100,true,true);
    vbus_observe(&p,70600,true,true);
    assert(probe_calls==3 && p.tests==2 && p.result==PIN_HIGH);
    vbus_observe(&p,70601,false,false);
    vbus_observe(&p,85000,true,false);
    vbus_observe(&p,85001,true,true);
    vbus_observe(&p,86001,true,true);
    assert(probe_calls==3 && p.result==PIN_HIGH);
    p=(vbus_probe_t){0};
    probe_calls=0;
    vbus_observe(&p,0,true,false);
    vbus_observe(&p,1,true,true);
    vbus_observe(&p,5001,true,true);
    assert(probe_calls==1 && p.reference==PIN_HIGH && !p.tests);
    puts("PASS: PB5 reference, unconfigured charger, suspend, rollover and pull-up qualification");
}
