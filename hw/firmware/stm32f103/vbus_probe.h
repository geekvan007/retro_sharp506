/* v1.2.21 diagnostic. Suspend alone is never permission to enter Stop.
   Test the weak pull-up against a live host before testing on suspend. */
#pragma once
enum { PIN_UNTESTED, PIN_LOW, PIN_HIGH, PROBE_WAIT_MS=500 };
typedef struct {
    uint32_t since, longest;
    uint16_t tests;
    uint8_t reference, result;
    bool waiting, sampled;
} vbus_probe_t;

static void vbus_observe(vbus_probe_t *p,uint32_t now,bool connected,bool suspended) {
    if (!connected || !suspended) {
        p->waiting=false;
        if (connected && !p->reference)
            p->reference=vbus_test_pin(false) ? PIN_HIGH : PIN_LOW;
        return;
    }
    if (!p->waiting) {
        p->waiting=true;
        p->sampled=false;
        p->since=now;
    }
    uint32_t gap=now-p->since;
    if (gap>p->longest) p->longest=gap;
    if (gap<PROBE_WAIT_MS || p->sampled || p->reference!=PIN_LOW || p->result==PIN_HIGH) return;
    p->sampled=true;
    if (p->tests<UINT16_MAX) p->tests++;
    p->result=vbus_test_pin(true) ? PIN_HIGH : PIN_LOW;
}
