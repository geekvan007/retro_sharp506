/* Only the independent recovery loader can program Flash. */
#pragma once
#include "image.h"
static bool enter_loader;
static uint32_t request_time;

static void firmware_reply(const uint8_t *p, uint8_t *reply) {
    request_t r;
    reply_t out;
    memcpy(&r,p,sizeof r);
    unsigned status=FW_MODE;
    if (r.reserved || r.offset) status=FW_FORMAT;
    else if (r.op==FW_INFO && !r.n) status=FW_OK;
    else if (r.op==FW_ENTER) {
        if (r.n!=8 || !signature_ok(&r)) status=FW_FORMAT;
        else if (menu.page) status=FW_BUSY;
        else if (!attached || low_battery) status=FW_POWER;
        else {
            keypad_set(false);
            request_time=ticks;
            enter_loader=true;
            status=FW_OK;
        }
    }
    fill_reply(&out,r.op,status,false,VALID|(has_rom?ROM_OK:0)|(enter_loader?REBOOT:0),0);
    memcpy(reply,&out,sizeof out);
}

static void firmware_poll(void) {
    if (!enter_loader || !elapsed(ticks,request_time,250)) return;
    usb_connect(false);
    high(A,8); gpio(A,8,2);
    delay_us(30000);
    MAILBOX=ENTER_BOOT;
    __asm volatile("dsb" ::: "memory");
    REG(0xe000ed0cu)=0x05fa0004u;
    for (;;) {}
}
