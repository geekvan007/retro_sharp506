/* STM32F103 USB FS device. PMA is 16-bit wide with holes on the APB. */
#pragma once
#include "usb_desc.h"
#include "usb_fs.h"
static bool attached, configured, usb_suspended;
#include "usb_history.h"
static usb_history_t usb_hist;
#ifdef USB_ENUM_TRACE
#include "usb_trace.h"
#define EP0_LOG(event) event
#else
#define EP0_LOG(event) ((void)0)
#endif
#ifdef USB_SEGMENT_TRACE
#include "usb_segments.h"
#ifdef RAM_EXEC
#define SEG_LOG(event) do { if (ram_transfer.stage==RAM_IDLE) { event; } } while (0)
#else
#define SEG_LOG(event) event
#endif
#else
#define SEG_LOG(event) ((void)0)
#endif
static enum { OUT_NONE, OUT_LINE, OUT_LEDS, OUT_COMMAND } control_out;
/* Back-pressure bulk OUT until there is room for the replies to a full packet. */
static uint8_t txbuf[1024];
static unsigned head, pending;
static bool rx_paused;
static unsigned new_address, control_left;
static const uint8_t *control_data;
static uint8_t line_code[7] = {0x00,0xc2,0x01,0,0,0,8};

#include "keypad.h"
static uint8_t keyboard_idle, keyboard_protocol;
#ifdef PC_MEDIA
static uint8_t media_idle;
static uint32_t media_sent;
#endif
static bool keyboard_data_pending;
static uint32_t keyboard_sent, keyboard_acks, keyboard_data_acks, keyboard_last_key;
static uint8_t hid_reply[CONTROL_PACKET], hid_request[CONTROL_PACKET], snapshot[SNAPSHOT_SIZE];
static bool reply_busy;
static void hid_snapshot(uint8_t *out);
static void hid_command(const uint8_t *request, unsigned n, uint8_t *reply);

static void reset_interfaces(void) {
#ifdef RAM_EXEC
    ram_discard();
#endif
#ifdef FLASH_PREFS
    clock_pc_handled=false;
#endif
    configured=false;
    control_out=OUT_NONE;
    head=pending=rx_paused=0;
    fill[1]=0;
    keypad_set(false);
    keyboard_idle=keyboard_leds=0;
#ifdef PC_MEDIA
    media_idle=0;
#endif
    keyboard_protocol=1;
    keyboard_acks=keyboard_data_acks=0;
    keyboard_data_pending=false;
    reply_busy=false;
    memset(hid_request,0,sizeof hid_request);
    memset(hid_reply,0,sizeof hid_reply);
}

static bool usb_string(unsigned index) {
    static uint8_t desc[64];
    const char *text;
    unsigned n=2;
    if (!index) {
        desc[n++]=9; desc[n++]=4; /* English (US) */
    } else if (index==3) {
        /* Stable serial across ports, from the STM32F103 unique device ID. */
        for (unsigned i=0;i<3;i++) {
            uint32_t word=REG(0x1ffff7e8u+4*i);
            for (int shift=28;shift>=0;shift-=4) {
                desc[n++]="0123456789ABCDEF"[(word>>shift)&15];
                desc[n++]=0;
            }
        }
    } else {
        if (index==1) text="Retro 506";
        else if (index==2) text="Retro 506";
        else return false;
        while (*text && n<sizeof desc) { desc[n++]=*text++; desc[n++]=0; }
    }
    desc[0]=n;
    desc[1]=3;
    control_data=desc;
    control_left=n;
    return true;
}

/* Keep OUT at NAK until the host has accepted the corresponding reply. */
static void vendor_output(const uint8_t *data, unsigned len) {
    reply_busy=true;
    ep_set(CONTROL_EP,0x3000,RX_NAK,0);
    memset(hid_request,0,sizeof hid_request);
    memcpy(hid_request,data,len);
    memset(hid_reply,0,sizeof hid_reply);
    hid_command(data,len,hid_reply);
    usb_tx(CONTROL_EP,hid_reply,sizeof hid_reply);
}

static void control_next(void) {
    unsigned size = control_left > 64 ? 64 : control_left;
    usb_tx(0, control_data, size);
    control_data += size;
    control_left -= size;
}

static void usb_setup(const uint8_t *s) {
    usb_mark(&usb_hist,USB_SEEN_SETUP);
    unsigned req = (s[0]<<8)|s[1], value = s[2]|(s[3]<<8), len = s[6]|(s[7]<<8);
    unsigned index = s[4]|(s[5]<<8);
    SEG_LOG(diag_setup(req,value,index,len));
    EP0_LOG(trace_setup(req,value,len));
    bool kbd=index==HID_INTERFACE, vendor=index==CONTROL_INTERFACE;
#ifdef PC_MEDIA
    bool media=index==MEDIA_INTERFACE;
#else
    const bool media=false;
#endif
    static uint8_t reply[2];
    control_left = new_address = 0;
    control_data = reply;
    reply[0] = reply[1] = 0;
    control_out=OUT_NONE;
    switch (req) {
    case 0x8006:
        if (value == 0x0100) {
            control_data = device_desc;
            control_left = sizeof(device_desc);
        } else if (value == 0x0200) {
            control_data = config_desc;
            control_left = sizeof(config_desc);
        } else if ((value>>8)==3 && usb_string(value&255)) {
            /* usb_string selected the response. */
        } else goto stall;
        break;
    case 0x8106: /* HID and report descriptors */
        if (!kbd && !vendor && !media) goto stall;
#ifdef PC_MEDIA
        if (media) {
            if (value==0x2100) {
                control_data=config_desc+MEDIA_DESC;
                control_left=9;
            } else if (value==0x2200) {
                control_data=media_report_desc;
                control_left=sizeof media_report_desc;
            } else goto stall;
            break;
        }
#endif
        if (value==0x2100) {
            control_data=config_desc+(kbd ? KEYBOARD_DESC : CONTROL_DESC);
            control_left=9;
        } else if (value==0x2200) {
            control_data=kbd ? hid_report_desc : control_report_desc;
            control_left=kbd ? sizeof hid_report_desc : sizeof control_report_desc;
        } else goto stall;
        break;
    case 0x0005:
        if (value > 127) goto stall;
        new_address = 0x80 | value;
        break;
    case 0x0009:
        if (value > 1) goto stall;
        reset_interfaces();
        configured=value;
        if (configured) {
            SEG_LOG(diag_config());
            usb_mark(&usb_hist,USB_SEEN_CONFIG);
            usb_ep(1, 0, CDC_TX, CDC_RX);
            usb_ep(2, INTR, CDC_NOTIFY, 0);
            usb_ep(HID_EP, INTR, KBD_TX, 0);
            usb_ep(CONTROL_EP, INTR, CTL_TX, CTL_RX);
#ifdef PC_MEDIA
            usb_ep(MEDIA_EP, INTR, MEDIA_TX, 0);
#endif
        } else {
            for (unsigned i=1;i<=LAST_EP;i++) ep_set(i,0x3030,0,CTR);
        }
        break;
    case 0x8008: reply[0] = configured; control_left = 1; break;
    case 0x8000: reply[0] = 1; control_left = 2; break;
    case 0x8100: if (index>=USB_INTERFACES) goto stall; control_left=2; break;
    case 0x8200:
    case 0x0201:
    case 0x0203: {
        unsigned n=index&15;
        bool in=index&0x80;
        if (value || (index & ~0x8fu) || n>LAST_EP ||
            (!in && (n==2 || n==HID_EP || n>CONTROL_EP))) goto stall;
        unsigned shift=in ? 4 : 12;
        if (req==0x8200) {
            reply[0]=((EP(n)>>shift)&3)==1;
            control_left=2;
        } else {
            if (!configured || !n) goto stall;
            if (req==0x0203) ep_set(n,3u<<shift,1u<<shift,0);
            else {
                ep_set(n,7u<<shift,(in ? 2u : 3u)<<shift,0);
                if (n==HID_EP) keyboard_dirty=true;
#ifdef PC_MEDIA
                if (n==MEDIA_EP) media_dirty=true;
#endif
                if (in && n==CONTROL_EP) {
                    reply_busy=false;
                    ep_set(n,0x3000,RX_VALID,0);
                }
            }
        }
        break;
    }
    case 0x810a: if (index>=USB_INTERFACES) goto stall; control_left=1; break;
    case 0x010b: if (index>=USB_INTERFACES || value) goto stall; break;
    case 0x2120:
        if (index || len!=7) goto stall;
        control_out=OUT_LINE;
        return;
    case 0xa121: if (index) goto stall; control_data=line_code; control_left=7; break;
    case 0x2122: case 0x2123: if (index) goto stall; break;
    case 0xa101: /* GET_REPORT */
        if (kbd && value==0x0100) {
            control_data=keyboard_report; control_left=HID_PACKET;
#ifdef PC_MEDIA
        } else if (media && value==0x0100) {
            reply[0]=media_report; control_left=MEDIA_PACKET;
#endif
        } else if (kbd && value==0x0200) {
            reply[0]=keyboard_leds; control_left=1;
        } else if (vendor && (value==0x0100 || value==0x0200)) {
            control_data=value==0x0100 ? hid_reply : hid_request;
            control_left=CONTROL_PACKET;
        } else if (vendor && value==0x0300) {
            hid_snapshot(snapshot);
            control_data=snapshot; control_left=SNAPSHOT_SIZE;
        } else goto stall;
        break;
    case 0x2109: /* SET_REPORT */
        if (!configured || value!=0x0200) goto stall;
        if (kbd && len==1) control_out=OUT_LEDS;
        else if (vendor && len==CONTROL_PACKET && !reply_busy) control_out=OUT_COMMAND;
        else goto stall;
        return;
    case 0xa102: /* GET_IDLE */
        if (value || (!kbd && !vendor && !media)) goto stall;
        reply[0]=kbd ? keyboard_idle : 0;
#ifdef PC_MEDIA
        if (media) reply[0]=media_idle;
#endif
        control_left=1; break;
    case 0x210a: /* SET_IDLE, in units of 4 ms */
        if ((value&255) || len || (!kbd && !vendor && !media)) goto stall;
        if (kbd) keyboard_idle=value>>8;
#ifdef PC_MEDIA
        else if (media) media_idle=value>>8;
#endif
        else if (value) goto stall;
        break;
    case 0xa103:
        if (!kbd || value) goto stall;
        reply[0]=keyboard_protocol; control_left=1; break;
    case 0x210b:
        if (!kbd || value>1 || len) goto stall;
        keyboard_protocol=value; keyboard_dirty=true; break;
    default:
    stall:
        SEG_LOG(diag_flag(Q_STALL));
        EP0_LOG(trace_flag(TRACE_STALL));
        ep_set(0,0x30,TX_STALL,0);
        return;
    }
    if (control_left > len) control_left = len;
    control_next();
}

/* PA6 connects to D+ through R9 (1.5 k). Sink only through R9 while
   VBUS is present, with the transceiver powered down. PA11/PA12 are
   never driven as GPIO outputs. Release PA6 on cable loss and Stop. */
static void usb_hold_low(void) {
    low(A,6);
    gpio(A,6,2);
}

static void usb_connect(bool on) {
    attached=usb_suspended=false;
    reset_interfaces();
    new_address=control_left=0;
    if (!on) {
        SEG_LOG(diag_detach());
        gpio(A,6,0);
        CNTR=3; /* FRES + PDWN */
        (void)CNTR;
        RCC(0x1c)&=~BIT(23);
        gpio(A,11,0); gpio(A,12,0);
        return;
    }
    /* The caller has already restored PLL / 1.5 and APB1 = 36 MHz. */
    RCC(0x1c)|=BIT(23);
    (void)RCC(0x1c);
    RCC(0x10)|=BIT(23); /* RCC_APB1RSTR.USBRST */
    (void)RCC(0x10);
    RCC(0x10)&=~BIT(23);
    (void)RCC(0x10);
    gpio(A,11,4); gpio(A,12,4);
    CNTR=3;
    delay_us(10);
    CNTR=1;
    delay_us(100);
    CNTR = 0;
    ISTR = 0;
    USB_REG(0x50) = 0;
    usb_begin_attempt(&usb_hist);
    EP0_LOG(trace_start(usb_hist.attempts));
    SEG_LOG(diag_attach(usb_hist.attempts));
    attached=true;
    high(A,6); /* PA6 is already an output. Advertise only when ready. */
}

static void usb_write(const char *p, unsigned size) {
    if (!configured || pending+size > sizeof(txbuf)) return;
    for (unsigned i=0; i<size; ++i) {
        txbuf[(head+pending)%sizeof(txbuf)]=(uint8_t)p[i];
        ++pending;
    }
}

static void drain(void) {
    if (!configured || usb_suspended) return;
    if ((keyboard_dirty || (keyboard_idle && elapsed(ticks,keyboard_sent,4u*keyboard_idle)))
        && (EP(HID_EP)&(0x30|CTR_TX))==TX_NAK) {
        /* Track the packet handed to USB, not a newer scan at ACK time.
           Exclude idle repeats, all-up reports and ErrorRollOver. */
        keyboard_data_pending=keyboard_dirty && keyboard_report[2]>1;
        usb_tx(HID_EP,keyboard_report,HID_PACKET);
        keyboard_dirty=false;
        keyboard_sent=ticks;
    }
#ifdef PC_MEDIA
    if ((media_dirty || (media_idle && elapsed(ticks,media_sent,4u*media_idle))) &&
        (EP(MEDIA_EP)&(0x30|CTR_TX))==TX_NAK) {
        usb_tx(MEDIA_EP,&media_report,MEDIA_PACKET);
        media_dirty=false;
        media_sent=ticks;
    }
#endif
    if (pending && (EP(1)&0x30)==TX_NAK && !(EP(1)&CTR_TX)) {
        unsigned n=sizeof(txbuf)-head;
        if (n>63) n=63;
        if (n>pending) n=pending;
        usb_tx(1,txbuf+head,n);
        pending-=n;
        head=(head+n)%sizeof(txbuf);
    }
    if (rx_paused && pending<=sizeof(txbuf)-512) {
        ep_set(1,0x3000,RX_VALID,0);
        rx_paused=false;
    }
}

static void usb_poll(void) {
    if (!attached) return;
    if (ISTR & 0x400) {
        ISTR = (uint16_t)~0x400;
        usb_mark(&usb_hist,USB_SEEN_RESET);
        EP0_LOG(trace_reset());
        SEG_LOG(diag_begin(true));
        reset_interfaces();
        usb_suspended=false;
        new_address = control_left = 0;
        usb_ep(0, CTRL, EP0_TX, EP0_RX);
        DADDR = 0x80;
    }
    if (ISTR & 0x800) {
        ISTR = (uint16_t)~0x800; usb_suspended=true; SEG_LOG(diag_bus(S_SUSPEND));
#ifdef FLASH_PREFS
        keypad_suspend();
#else
        keypad_set(false);
#endif
    }
    if (ISTR & 0x1000) { ISTR = (uint16_t)~0x1000; SEG_LOG(diag_bus(S_WAKE)); usb_suspended = false; }
    for (unsigned limit=0; limit<8 && (ISTR & 0x8000); ++limit) {
        unsigned n = ISTR & 15, e = EP(n);
#ifdef USB_ENUM_TRACE
        /* A SETUP drops the old TX event. For ordinary RX+TX the TX
           event remains pending and is counted on the next iteration. */
        if (!n && (e&CTR_TX) && (!(e&CTR_RX) || (e&SETUP))) {
            trace_ack(BT(0,2)&1023);
            SEG_LOG(diag_ack(BT(0,2)&1023));
        }
#endif
        usb_suspended = false;
        if (e & CTR_RX) {
            /* RM0008: acknowledge CTR_RX before reading COUNT_RX. Keep
               the endpoint at NAK until the packet has been copied. */
            ep_set(n,0,0,CTR_RX);
            uint8_t data[64];
            unsigned len=usb_rx(n,data);
            if (!n && (e & SETUP)) {
                ep_set(0,0x3030,RX_VALID|TX_NAK,CTR_TX);
                if (len==8) usb_setup(data);
                else { EP0_LOG(trace_flag(TRACE_BAD_SETUP)); SEG_LOG(diag_bus(S_BAD)); }
            } else {
                if (!n) {
                    if (!len && control_out==OUT_NONE) { EP0_LOG(trace_flag(TRACE_STATUS_OUT)); SEG_LOG(diag_flag(Q_STATUS_OUT)); }
                    ep_set(0,0x3000,RX_VALID,0);
                }
                if (!n && control_out!=OUT_NONE) {
                    unsigned dest=control_out;
                    control_out=OUT_NONE;
                    if (dest==OUT_LINE && len==7) memcpy(line_code,data,7);
                    else if (dest==OUT_LEDS && len==1) keyboard_leds=data[0]&31;
                    else if (dest==OUT_COMMAND && len==CONTROL_PACKET && !reply_busy)
                        vendor_output(data,len);
                    else { ep_set(0,0x30,TX_STALL,0); continue; }
                    usb_tx(0,0,0);
                } else if (n==CONTROL_EP && configured) {
                    vendor_output(data,len);
                } else if (n==1 && configured) {
                    rx_paused=true;
                    for (unsigned i=0; i<len; ++i) receive(1,data[i]);
                }
            }
        } else if (e & CTR_TX) {
            ep_set(n,0,0,CTR_TX);
            if (n==HID_EP) {
                keyboard_acks++;
                if (keyboard_data_pending) {
                    keyboard_data_acks++;
                    keyboard_last_key=ticks;
                    keyboard_data_pending=false;
                }
            }
            if (n==CONTROL_EP && configured) {
                reply_busy=false;
                ep_set(CONTROL_EP,0x3000,RX_VALID,0);
            }
            if (!n) {
                if (new_address) {
                    SEG_LOG(diag_addr(new_address&127));
                    DADDR=new_address;
                    new_address=0;
                    usb_mark(&usb_hist,USB_SEEN_ADDRESS);
                    EP0_LOG(trace_addr());
                }
                else if (control_left) control_next();
                ep_set(0,0x3000,RX_VALID,0);
            }
        }
    }
    drain();
}
