#pragma once
#include <stdint.h>
#include <stdbool.h>

/* Optional diagnostic build. Keep metadata from the first three attach
   attempts, through physical replug. No USB payload or serial text is saved. */
enum { TRACE_STALL=1, TRACE_STATUS_OUT=2, TRACE_BAD_SETUP=4, TRACE_CONFIG=8,
       TRACE_ADDRESSED=16, TRACE_CONFIG_REQUEST=32 };
typedef struct {
    uint16_t request,value,wanted,acked,config_max;
    uint8_t resets,requests,flags;
} ep0_trace_t;
static ep0_trace_t traces[3];
static ep0_trace_t *trace;
static bool trace_addressed;
static void trace_start(unsigned attempt) {
    trace=attempt>=1 && attempt<=3 ? &traces[attempt-1] : 0;
    if (trace) *trace=(ep0_trace_t){0};
    trace_addressed=false;
}
static void trace_reset(void) {
    if (trace && trace->resets<255) ++trace->resets;
    /* Keep the previous addressed transaction until a new request arrives. */
    trace_addressed=false;
}
static void trace_addr(void) {
    trace_addressed=true;
    if (trace) trace->flags|=TRACE_ADDRESSED;
}
static void trace_flag(unsigned flag) {
    if (trace && trace_addressed) trace->flags|=flag;
}
static void trace_setup(unsigned req,unsigned value,unsigned wanted) {
    if (!trace || !trace_addressed) return;
    if (trace->requests<255) ++trace->requests;
    trace->flags&=~(TRACE_STATUS_OUT|TRACE_STALL);
    trace->request=req;
    trace->value=value;
    trace->wanted=wanted;
    trace->acked=0;
    if (req==0x8006 && value==0x0200) trace->flags|=TRACE_CONFIG_REQUEST;
    if (req==9 && value==1) {
        trace->flags|=TRACE_CONFIG;
        trace=0; /* freeze before CDC traffic */
    }
}
static void trace_ack(unsigned count) {
    if (!trace || !trace_addressed || !trace->requests) return;
    trace->acked+=count;
    if (trace->request==0x8006 && trace->value==0x0200 &&
        trace->acked>trace->config_max) trace->config_max=trace->acked;
}
