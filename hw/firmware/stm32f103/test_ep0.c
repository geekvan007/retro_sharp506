/* Offline test of the production control endpoint. Model register side
   effects and host tokens, not wire timing, a Windows driver or a USB hub. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define HOST_TEST 1
#include "settings.h"
#include "usb_desc.h"

static uint16_t regs[64], ram[256];
static uint32_t rcc[16],ticks,k1_since,fill[2];
static uint32_t serial_uid[]={0x01234567,0x89abcdef,0xdeadbeef};
#define RCC(off) rcc[(off)/4]
#define REG(addr) serial_uid[((addr)-0x1ffff7e8u)/4]
#define A 0
#define BIT(n) (1u<<(n))
static void gpio(unsigned p,unsigned n,unsigned m) {}
static void low(unsigned p,unsigned n) {}
static void high(unsigned p,unsigned n) {}
static void delay_us(unsigned us) {}
static void receive(unsigned source,char c) { assert(0); }

#define USB_FS_HOST_MODEL 1
#define USB_REG(off) (*reg_at(off))
#define PMA(a) (*pma_at(a))
#define USB_EP_WRITE(n,v) write_ep(n,v)
static uint16_t *pma_at(unsigned a) {
    assert(a<512 && !(a&1));
    return ram+a/2;
}
static uint16_t *reg_at(unsigned off) {
    assert(off<sizeof regs && !(off&1));
    /* The only asynchronous event we inject into ISTR is bus reset. */
    if (off==0x44 && regs[off/2]==(uint16_t)~0x0400u) regs[off/2]=0;
    return regs+off/2;
}
static void write_ep(unsigned n,unsigned v);
#include "usb.h"
static void hid_snapshot(uint8_t *out) { memset(out,0,SNAPSHOT_SIZE); }
static void hid_command(const uint8_t *req,unsigned size,uint8_t *reply) { assert(0); }

/* EPnR: STAT and DTOG toggle on 1. CTR clears on 0. SETUP belongs to
   the outstanding receive event. Only EP0 gets host transactions. */
static void write_ep(unsigned n,unsigned v) {
    unsigned old=EP(n);
    EP(n)=(v&0x070f)|((old^v)&0x7070)|(old&v&CTR)|
        ((v&CTR_RX) ? old&SETUP : 0);
    if (!n) ISTR=EP(0)&CTR ? 0x8000 : 0;
}
static void bus_reset(void) {
    memset(regs,0,sizeof regs);
    ISTR=0x0400;
    usb_poll();
    assert(DADDR==0x80 && !configured && !new_address);
    assert((EP(0)&0x3030)==(RX_VALID|TX_NAK));
}
static void setup_packet(unsigned req,unsigned value,unsigned index,unsigned length) {
    unsigned base=BT(0,4);
    PMA(base)=(req>>8)|(req<<8);
    PMA(base+2)=value;
    PMA(base+4)=index;
    PMA(base+6)=length;
    BT(0,6)=0x8408;
    EP(0)=CTRL|CTR_RX|SETUP|TX_NAK|RX_NAK;
    ISTR=0x8010;
    usb_poll();
    assert(!(EP(0)&CTR));
}
static void ack_in(bool status_together) {
    assert((EP(0)&0x30)==TX_VALID);
    EP(0)=(EP(0)&~0x30)|TX_NAK|CTR_TX;
    if (status_together) {
        BT(0,6)=0x8400;
        EP(0)=(EP(0)&~0x3000)|CTR_RX|RX_NAK;
    }
    ISTR=0x8000;
    usb_poll();
    assert(!(EP(0)&CTR));
}
static void status_out(void) {
    BT(0,6)=0x8400;
    EP(0)=(EP(0)&~0x3000)|CTR_RX|RX_NAK;
    ISTR=0x8010;
    usb_poll();
}
static void address(void) {
    setup_packet(5,29,0,0);
    assert(DADDR==0x80 && BT(0,2)==0);
    ack_in(false);
    assert(DADDR==0x9d && usb_hist.stage>=USB_SEEN_ADDRESS);
}
static void descriptor(unsigned type,unsigned idx,unsigned length,
                       const uint8_t *raw,unsigned total,bool together) {
    setup_packet(0x8006,type<<8|idx,type==3 && idx ? 0x409 : 0,length);
    unsigned end=length<total?length:total;
    for (unsigned p=0;p<end;) {
        unsigned count=BT(0,2), base=BT(0,0);
        assert(count==(end-p>64?64:end-p));
        for (unsigned i=0;i<count;i++) {
            uint8_t b=PMA(base+(i&~1u))>>(8*(i&1));
            assert(b==raw[p+i]);
        }
        p+=count;
        ack_in(together && p==end);
    }
    if (!together) status_out();
    assert(control_left==0 && (EP(0)&0x3030)==(RX_VALID|TX_NAK));
}
static void string_desc(unsigned idx,const char *name) {
    unsigned n=2+2*strlen(name);
    uint8_t raw[64]={n,3};
    for (unsigned i=0;name[i];++i) raw[2+i*2]=name[i];
    descriptor(3,idx,255,raw,n,false);
}
int main(void) {
    usb_hold_low();
    usb_connect(true);
    bus_reset();
    descriptor(1,0,8,device_desc,sizeof device_desc,false);
    bus_reset();
    address();
    descriptor(1,0,18,device_desc,sizeof device_desc,true);
    /* Device qualifier and unsupported MS OS string stall. A subsequent
       valid control transfer must still work on the same endpoint. */
    setup_packet(0x8006,0x0600,0,10);
    assert((EP(0)&0x30)==TX_STALL);
    setup_packet(0x8006,0x03ee,0,18);
    assert((EP(0)&0x30)==TX_STALL);
    const uint8_t lang[]={4,3,9,4};
    descriptor(3,0,255,lang,sizeof lang,true);
    string_desc(1,"Retro 506");
    string_desc(2,"Retro 506");
    string_desc(3,"0123456789ABCDEFDEADBEEF");
    for (unsigned n=1;n<=255;n++) {
        descriptor(2,0,n,config_desc,sizeof config_desc,false);
        descriptor(2,0,n,config_desc,sizeof config_desc,true);
    }
    descriptor(2,0,65535,config_desc,sizeof config_desc,false);
    puts("PASS: EP0 address, qualifier and MS OS stalls, UTF-16 serial, 511 configuration reads (64/64/4, short reads, paired ACKs)");
    /* A fresh SETUP or RESET cancels an incomplete descriptor. */
    setup_packet(0x8006,0x0200,0,132);
    assert(control_left==68);
    descriptor(1,0,18,device_desc,sizeof device_desc,false);
    setup_packet(0x8006,0x0200,0,132);
    ack_in(false);
    assert(control_left==4);
    bus_reset();
    assert(!control_left);
    address();
    descriptor(2,0,9,config_desc,sizeof config_desc,true);
    descriptor(2,0,132,config_desc,sizeof config_desc,false);
    assert(usb_hist.stage==USB_SEEN_ADDRESS && !configured);
    setup_packet(9,1,0,0);
    assert(BT(0,2)==0);
    ack_in(false);
    assert(configured && usb_hist.stage==USB_SEEN_CONFIG);
    puts("PASS: EP0 interrupted transfer, bus reset and SET_CONFIGURATION");
#ifdef USB_ENUM_TRACE
    assert(traces[0].config_max==132 && (traces[0].flags&TRACE_CONFIG));
    usb_connect(false);
    usb_hold_low();
    usb_connect(true);
    bus_reset();
    address();
    assert(traces[1].resets==1 && !traces[1].requests && traces[1].flags==TRACE_ADDRESSED);
    setup_packet(0x8006,0x0200,0,132);
    ack_in(false);
    assert(traces[1].acked==64 && traces[1].config_max==64 && traces[1].wanted==132);
    usb_connect(false);
    usb_hold_low();
    usb_connect(true);
    bus_reset();
    address();
    descriptor(2,0,132,config_desc,sizeof config_desc,true);
    assert(traces[2].acked==132 && traces[2].config_max==132 && traces[2].requests==1);
    assert(traces[2].flags==(TRACE_CONFIG_REQUEST|TRACE_ADDRESSED|TRACE_STATUS_OUT));
    setup_packet(0x8006,0x03ee,0,18);
    assert((traces[2].flags&TRACE_STALL) && traces[2].value==0x03ee);
    assert(traces[2].config_max==132 && traces[1].config_max==64);
    trace_start(4);
    trace_reset();
    assert(!trace && traces[0].config_max==132 && traces[2].resets==1);
    puts("PASS: three independent traces, 64-byte partial response, 132-byte ACK, STALL and retention");
    /* Two synthetic timelines give the same field summary seen in the
       first failed attach. CFG is a maximum across bus resets. It cannot
       establish what happened in the last bus-reset interval alone. */
    for (unsigned slot=0;slot<2;slot++) {
        usb_hist=(usb_history_t){0};
        trace_start(slot+1);
        for (unsigned i=0;i<9;i++) {
            bus_reset();
            address();
            if (i==(slot ? 8u : 0u))
                descriptor(2,0,132,config_desc,sizeof config_desc,false);
            descriptor(1,0,18,device_desc,sizeof device_desc,true);
        }
        const ep0_trace_t *t=&traces[slot];
        assert(t->resets==9 && t->requests==10 && t->request==0x8006 && t->value==0x0100);
        assert(t->wanted==18 && t->acked==18 && t->config_max==132 && t->flags==0x32);
        assert(!configured && usb_hist.stage==USB_SEEN_ADDRESS);
    }
    puts("PASS: reading the configuration before or after the final reset can yield the same trace");
#endif
#ifdef USB_SEGMENT_TRACE
    diag_end('D');
    memset(&diag,0,sizeof diag);
    usb_hist=(usb_history_t){0};
    ticks=0;
    diag_sample(false);
    usb_connect(true);
    ticks=45;
    bus_reset();
    address();
    setup_packet(0x8006,0x0200,0,132);
    ack_in(false);
    ticks=72;
    bus_reset();
    assert(diag.part[0].addr==29 && diag.part[0].count==2 && diag.part[0].reason=='R');
    assert(diag.req[0].flags==(Q_ADDR|Q_ZLP) && diag.req[1].tx==64);
    address();
    descriptor(2,0,132,config_desc,sizeof config_desc,true);
    assert(diag.part[1].first==2 && diag.req[3].tx==132);
    assert(diag.req[3].flags==(Q_IN_ACK|Q_STATUS_OUT));
    setup_packet(0x8006,0x03ee,0,18);
    assert(diag.req[4].flags==Q_STALL);
    ticks=8000;
    diag_sample(false);
    assert(!trace && !part && diag.part[1].reason=='T' && !diag.rise);
    ticks=27000;
    bus_reset();
    address();
    setup_packet(9,1,0,0);
    ack_in(false);
    assert(diag.ns==3 && !part && diag.part[2].reason=='C' && diag.part[2].flags==(S_RESET|S_LATE|S_CONFIG));
    assert(diag.part[1].count==3 && diag.part[1].end==8000 && traces[0].resets==2);
    assert(!diag.rise && !diag.fall && diag.nv==4);
    diag_sample(true);
    ticks+=10001;
    diag_sample(false);
    assert(diag.rise==1 && diag.fall==1 && diag.last_off==10001 && diag.max_off==10001);
    for (unsigned i=0;i<MAX_SEG;i++) bus_reset();
    assert(diag.ns==MAX_SEG && diag.lost==3 && diag.req[1].tx==64);
    puts("PASS: PB5 changes, separate EP0 resets, timeout, late recovery and log saturation");
#ifdef RAM_EXEC
    ram_transfer.stage=RAM_RECEIVE;
    memset(ram_area.image,0xa5,RAM_BYTES);
    SEG_LOG(diag_sample(false));
    assert(ram_area.image[0]==0xa5);
    bus_reset();
    assert(ram_transfer.stage==RAM_IDLE && !diag.nq && !diag.nv);
    ram_transfer.stage=RAM_HANDOFF;
    memset(ram_area.image,0x5a,RAM_BYTES);
    reset_interfaces();
    SEG_LOG(diag_detach());
    for (unsigned i=0;i<RAM_BYTES;i++) assert(ram_area.image[i]==0x5a);
    puts("PASS: interrupted SRAM transfer discarded on bus reset, verified image survives handoff");
#endif
#endif
    return 0;
}
