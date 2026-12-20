/* Only the independent recovery loader can install an application. */
#pragma once
#include "image.h"
static bool enter_loader;
static uint32_t request_time;

static void firmware_reply(const uint8_t *p, uint8_t *reply) {
    request_t r;
    reply_t out;
    memcpy(&r,p,sizeof r);
    unsigned status=FW_MODE;
#ifdef RAM_EXEC
    if (r.op>=RAM_BEGIN && r.op<=RAM_CANCEL) {
        if (r.op==RAM_CANCEL && !r.offset && !r.n && !r.reserved) {
            ram_discard();
            status=FW_OK;
        } else if (!configured || usb_suspended || !attached || low_battery) status=FW_POWER;
        else if (menu.page || enter_loader || sleep_requested) status=FW_BUSY;
        else {
            status=ram_request(&ram_transfer,ram_area.image,&r,ticks);
            if (r.op==RAM_BEGIN && !status) {
                part=0;
                transaction=0;
                keypad_set(false);
            }
            if (status==FW_CHECK) ram_discard();
        }
        unsigned state=ram_transfer.stage==RAM_PENDING ? REBOOT :
                       ram_transfer.stage==RAM_RECEIVE ? WRITING : 0;
        fill_reply(&out,r.op,status,false,VALID|state|(has_rom?ROM_OK:0),ram_transfer.offset);
        memcpy(reply,&out,sizeof out);
        return;
    }
    if (ram_transfer.stage && r.op!=FW_INFO) status=FW_BUSY;
    else
#endif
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
    /* Let the host remove the composite device before the loader appears. */
    delay_us(450000);
    MAILBOX=ENTER_BOOT;
    __asm volatile("dsb" ::: "memory");
    REG(0xe000ed0cu)=0x05fa0004u;
    for (;;) {}
}
