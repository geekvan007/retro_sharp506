/* Standalone polled HID recovery for STM32F103C8, HSE 12 MHz.
   No application code, ROM, interrupts, RTC, heap or persistent settings. */
#include "image.h"
#include "usb_fs.h"
#define REG(a) (*(volatile uint32_t *)(a))
#define BIT(n) (1u<<(n))
#define RCC(x) REG(0x40021000u+(x))
#define FLASH(x) REG(0x40022000u+(x))
#define PA(x) REG(0x40010800u+(x))
#define PB(x) REG(0x40010c00u+(x))
#define VBUS (!(PB(8)&BIT(5)))

static uint32_t offset, size, version, crc;
static bool writing, valid, reboot;
static reply_t reply;

/* Address is derived from a checked application-relative offset. All
   write operations end inside the current 1 KiB application page. */
static bool program(unsigned pos, const uint32_t *data, unsigned n) {
    if (!n || (pos|n)&3 || pos>=APP_LIMIT || n>APP_LIMIT-pos ||
        n>PAGE_BYTES-pos%PAGE_BYTES || !VBUS) return false;
    uint32_t addr=APP_BASE+pos;
    FLASH(4)=0x45670123u;
    FLASH(4)=0xcdef89abu;
    if (FLASH(16)&BIT(7)) return false;
    FLASH(12)=BIT(5)|BIT(4)|BIT(2);
    if (pos%PAGE_BYTES==0) {
        FLASH(16)=BIT(1);
        FLASH(20)=addr;
        FLASH(16)=BIT(1)|BIT(6);
        while (FLASH(12)&1) {}
    }
    FLASH(16)=BIT(0);
    const uint8_t *src=(const uint8_t *)data;
    for (unsigned i=0;i<n;i+=2) {
        volatile uint16_t *dst=(volatile uint16_t *)(uintptr_t)(addr+i);
        uint16_t value=src[i]|(src[i+1]<<8);
        if (value!=0xffff) *dst=value;
        while (FLASH(12)&1) {}
        if (*dst!=value || (FLASH(12)&(BIT(4)|BIT(2)))) {
            FLASH(16)=BIT(7);
            return false;
        }
    }
    FLASH(16)=BIT(7);
    return true;
}

static unsigned process(request_t *r) {
    unsigned op=r->op, n=r->n;
    uint32_t *d=r->data;
    if (r->tag!=0xa5 || r->reserved) return FW_FORMAT;
    if (op==FW_INFO) return FW_OK;
    if (reboot) return FW_BUSY;
    if (op==FW_CANCEL) { writing=false; offset=0; return FW_OK; }
    if (op==FW_RUN && valid && !writing && !n) { reboot=true; return FW_OK; }
    if (op==FW_BEGIN) {
        if (n!=28 || r->offset || !signature_ok(r) || d[2]!=APP_BASE ||
            !image_size_ok(d[3]) || d[4]>0xffffff || crc32_bytes(d,24)!=d[6])
            return FW_FORMAT;
        size=d[3]; version=d[4]; crc=d[5];
        offset=0;
        writing=true;
        return FW_OK;
    }
    if (!writing || r->offset!=offset) return FW_ORDER;
    if (op==FW_DATA) {
        if (!n || n>56 || (n&3) || n>size-offset || n>PAGE_BYTES-offset%PAGE_BYTES)
            return FW_FORMAT;
        if (!offset) {
            if (n<44 || !vectors_ok(d,size) || d[7]!=size || d[8]!=version ||
                d[9]!=crc || d[10]!=IMAGE_SEAL) return FW_FORMAT;
            /* Erase the first page first and leave the seal erased until
               the entire image passes a CRC over the actual Flash bytes. */
            d[10]=0xffffffff;
            valid=false;
        }
        if (!program(offset,d,n)) { writing=false; return FW_FLASH; }
        offset+=n;
        return FW_OK;
    }
    if (op!=FW_COMMIT || n || offset!=size) return FW_ORDER;
    writing=false;
    if (APP[7]!=size || APP[8]!=version || APP[9]!=crc || !body_ok(APP)) return FW_CHECK;
    const uint32_t seal=IMAGE_SEAL;
    if (!program(40,&seal,4)) return FW_FLASH;
    valid=reboot=true;
    return FW_OK;
}

/* 1209:0002 is a shared private test PID. Replace before distribution. */
static const uint8_t device[]={18,1,0,2,0,0,0,64,9,0x12,2,0,0,1,0,1,0,1};
static const uint8_t report[]={
    6,0,0xff,9,1,0xa1,1,0x15,0,0x26,255,0,0x75,8,0x95,64,
    9,2,0x81,2,9,3,0x91,2,0xc0
};
static const uint8_t config[]={
    9,2,41,0,1,1,0,0xc0,1, 9,4,0,0,2,3,0,0,0,
    9,0x21,0x11,1,0,1,0x22,sizeof report,0,
    7,5,1,3,64,0,1, 7,5,0x81,3,64,0,1
};
static const uint8_t lang[]={4,3,9,4};
static const uint8_t product[]={34,3,'R',0,'e',0,'t',0,'r',0,'o',0,' ',0,
    '5',0,'0',0,'6',0,' ',0,'L',0,'o',0,'a',0,'d',0,'e',0,'r',0};
static uint8_t addr,configured;
static bool control_out, busy;

static void setup(const uint8_t *s) {
    uint8_t data[]={0,0};
    unsigned req=(s[0]<<8)|s[1], val=s[2]|s[3]<<8, len=s[6]|s[7]<<8;
    const uint8_t *p=data;
    unsigned count=0;
    addr=0;
    control_out=false;
    switch (req) {
    case 0x8006:
        if (val==0x100) p=device;
        else if (val==0x200) p=config;
        else if (val==0x300) p=lang;
        else if (val==0x301) p=product;
        else goto stall;
        count=p==config ? sizeof config : p[0];
        break;
    case 0x8106:
        if (val==0x2200) { p=report; count=sizeof report; }
        else if (val==0x2100) { p=config+18; count=9; }
        else goto stall;
        break;
    case 5: if (val>127) goto stall; addr=0x80|val; break;
    case 9:
        if (val>1) goto stall;
        configured=val;
        busy=writing=false;
        if (val) usb_ep(1,INTR,144,208);
        else ep_set(1,0x3030,0,CTR);
        break;
    case 0x8008: data[0]=configured; count=1; break;
    case 0x8000: case 0x8100: case 0x8200: data[0]=req==0x8000; count=2; break;
    case 0x810a: case 0xa102: count=1; break;
    case 0x010b: case 0x210a: if (val) goto stall; break;
    case 0x2109:
        if (!configured || busy || val!=0x200 || len!=64) goto stall;
        control_out=true;
        return;
    case 0xa101:
        if (val!=0x100) goto stall;
        p=(const uint8_t *)&reply;
        count=sizeof reply;
        break;
    case 0x0201:
        if ((s[4]&127)!=1 || val) goto stall;
        if (s[4]&128) { ep_set(1,0x70,TX_NAK,CTR_TX); busy=false; }
        ep_set(1,0x7000,RX_VALID,CTR_RX);
        break;
    default:
    stall: ep_set(0,0x30,TX_STALL,0); return;
    }
    usb_tx(0,p,len<count ? len : count);
}

static void pause_loop(unsigned n) {
    while (n--) __asm volatile("nop");
}
__attribute__((noreturn)) static void reset_board(void) {
    PA(0)=0x44444444; /* release D+ */
    pause_loop(1600000);
    REG(0xe000ed0c)=0x05fa0004;
    for (;;) {}
}
static void poll(void) {
    if (ISTR&0x400) {
        ISTR=(uint16_t)~0x400;
        addr=configured=busy=writing=control_out=0;
        usb_ep(0,CTRL,16,80);
        DADDR=0x80;
    }
    if (!(ISTR&0x8000)) return;
    unsigned ep=ISTR&15, e=EP(ep);
    if (e&CTR_RX) {
        ep_set(ep,0,0,CTR_RX);
        request_t r;
        uint8_t *p=(uint8_t *)&r;
        unsigned n=usb_rx(ep,p);
        if (!ep && (e&SETUP)) {
            ep_set(0,0x3030,RX_VALID|TX_NAK,CTR_TX);
            if (n==8) setup(p);
            return;
        }
        if (!ep) ep_set(0,0x3000,RX_VALID,0);
        if (configured && !busy && (ep==1 || control_out)) {
            control_out=false;
            busy=true;
            ep_set(1,0x3000,RX_NAK,0);
            if (!ep) usb_tx(0,0,0);
            unsigned status=n==64 ? process(&r) : FW_FORMAT;
            fill_reply(&reply,n>=2?r.op:0,status,true,
                       (valid?VALID:0)|(writing?WRITING:0)|(reboot?REBOOT:0),offset);
            usb_tx(1,(const uint8_t *)&reply,64);
        }
    } else if (e&CTR_TX) {
        ep_set(ep,0,0,CTR_TX);
        if (ep==1) {
            if (reboot) { pause_loop(2400000); reset_board(); }
            busy=false;
        } else if (addr) { DADDR=addr; addr=0; }
        ep_set(ep,0x3000,RX_VALID,0);
    }
}

extern uint32_t _bss,_ebss;
__attribute__((noreturn)) void boot(void) {
    for (uint32_t *p=&_bss;p<&_ebss;) *p++=0;
    bool requested=MAILBOX==ENTER_BOOT;
    MAILBOX=0;
    RCC(0x18)=BIT(2)|BIT(3);
    /* CE is PA1 / PB15. Sample it before any application code runs. */
    PA(16)=2;
    PA(0)=0x44444484;
    PB(4)=0x64444444;
    pause_loop(500);
    bool ce=!(PA(8)&2);
    PB(4)=PA(0)=0x44444444;
    valid=APP[10]==IMAGE_SEAL && body_ok(APP);
    if (valid && !requested && !ce) {
        RCC(0x18)=0;
        REG(0xe000ed08)=APP_BASE;
        __asm volatile("dsb; isb; msr msp,%0; bx %1" :: "r"(APP[0]),"r"(APP[1]) : "memory");
        __builtin_unreachable();
    }
    /* Display supply off, SWD enabled. Wait for VBUS, then use 48 MHz USB. */
    PB(0)=0x44444442;
    while (!VBUS) {}
    RCC(0)|=BIT(16);
    while (!(RCC(0)&BIT(17))) {}
    FLASH(0)=BIT(4)|2;
    RCC(4)=(4u<<18)|BIT(16)|(4u<<8);
    RCC(0)|=BIT(24);
    while (!(RCC(0)&BIT(25))) {}
    RCC(4)|=2;
    while ((RCC(4)&12)!=8) {}
    RCC(0x1c)=BIT(23);
    CNTR=1;
    pause_loop(1000);
    CNTR=ISTR=USB_REG(0x50)=0;
    PA(16)=BIT(6);
    PA(0)=0x42444444;
    while (VBUS) poll();
    reset_board();
}
__attribute__((section(".vectors"),used))
void (*const vectors[])(void)={(void (*)(void))0x20005000u, boot};
