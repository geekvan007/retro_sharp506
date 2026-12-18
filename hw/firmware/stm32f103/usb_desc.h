#pragma once
#include "hid.h"

/* Non-unique pid.codes 1209:0001 for private tests only. Replace before
   manufacturing or distributing devices. EF/02/01 enables IAD grouping. */
static const uint8_t device_desc[] = {
    18,1,0,2, 0xef,2,1,64, 0x09,0x12,0x01,0, 0x30,1, 1,2,3,1
};
enum { CONFIG_SIZE=132, KEYBOARD_DESC=84, CONTROL_DESC=109 };
static const uint8_t config_desc[] = {
    9,2,CONFIG_SIZE,0,4,1,0,0xc0,1,
    /* CDC ACM: interfaces 0 and 1 */
    8,11,0,2,2,2,1,0,
    9,4,0,0,1,2,2,1,0,
    5,0x24,0,0x10,1, 5,0x24,1,0,1, 4,0x24,2,2, 5,0x24,6,0,1,
    7,5,0x82,3,8,0,16,
    9,4,1,0,2,10,0,0,0,
    7,5,1,2,64,0,0, 7,5,0x81,2,64,0,0,
    /* Boot keyboard: interrupt IN, LED output on EP0 */
    9,4,HID_INTERFACE,0,1,3,1,1,0,
    9,0x21,0x11,1,0,1,0x22,sizeof hid_report_desc,0,
    7,5,0x80|HID_EP,3,HID_PACKET,0,4,
    /* Vendor-defined HID: interrupt OUT/IN and a read-only feature */
    9,4,CONTROL_INTERFACE,0,2,3,0,0,0,
    9,0x21,0x11,1,0,1,0x22,sizeof control_report_desc,0,
    7,5,CONTROL_EP,3,CONTROL_PACKET,0,1,
    7,5,0x80|CONTROL_EP,3,CONTROL_PACKET,0,1
};
_Static_assert(sizeof(config_desc)==CONFIG_SIZE, "USB configuration size");

/* Logical PMA byte addresses. The first five eight-byte entries belong
   to the endpoint buffer table. Sizes match the endpoint descriptors. */
enum { EP0_TX=8*(CONTROL_EP+1), EP0_RX=EP0_TX+64,
       CDC_TX=EP0_RX+64, CDC_RX=CDC_TX+64, CDC_NOTIFY=CDC_RX+64,
       KBD_TX=CDC_NOTIFY+8, CTL_TX=KBD_TX+HID_PACKET, CTL_RX=CTL_TX+CONTROL_PACKET };
_Static_assert(CTL_RX+CONTROL_PACKET<=512, "USB PMA overflow");
