#pragma once
#ifndef USB_FS_HOST_MODEL
#define USB_REG(off) (*(volatile uint16_t *)(0x40005c00u + (off)))
#define PMA(a) (*(volatile uint16_t *)(0x40006000u + 2u * (a)))
#define USB_EP_WRITE(n, value) (EP(n)=(value))
#endif
#define EP(n) USB_REG((n) * 4)
#define BT(n,off) PMA(8*(n)+(off))
#define CNTR USB_REG(0x40)
#define ISTR USB_REG(0x44)
#define DADDR USB_REG(0x4c)

enum { CTR_RX=0x8000, CTR_TX=0x80, SETUP=0x800, CTR=CTR_RX|CTR_TX,
       CTRL=0x200, INTR=0x600, RX_VALID=0x3000, RX_NAK=0x2000,
       TX_VALID=0x30, TX_NAK=0x20, TX_STALL=0x10 };
/* STAT and DTOG bits toggle on write-one. CTR bits clear on write-zero. */
static void ep_set(unsigned n, unsigned mask, unsigned value, unsigned clear) {
    unsigned old = EP(n);
    USB_EP_WRITE(n, (old & 0x070f) | (CTR & ~clear) | ((old ^ value) & mask));
}

static void usb_ep(unsigned n, unsigned type, unsigned tx, unsigned rx) {
    USB_EP_WRITE(n,type | n);
    BT(n,0) = tx;
    BT(n,2) = 0;
    BT(n,4) = rx;
    BT(n,6) = rx ? 0x8400 : 0; /* Two 32-byte blocks */
    ep_set(n, 0x7070, TX_NAK | (rx ? RX_VALID : 0), CTR);
}

static void usb_tx(unsigned n, const uint8_t *p, unsigned length) {
    unsigned base = BT(n,0);
    for (unsigned i=0; i<length; i+=2)
        PMA(base+i) = p[i] | (i+1<length ? p[i+1] << 8 : 0);
    BT(n,2) = length;
    ep_set(n, 0x30, TX_VALID, CTR_TX);
}

/* The first COUNT_RX sample can still reflect the previous OUT packet.
   While RX is NAK, confirm the count after copying and retry a changed
   packet before handing any bytes to the command parser. */
static unsigned usb_rx(unsigned n, uint8_t data[64]) {
    unsigned base=BT(n,4);
    for (unsigned attempt=0; attempt<3; ++attempt) {
        unsigned len=BT(n,6) & 1023;
        if (len>64) continue;
        for (unsigned i=0; i<len; i+=2) {
            uint16_t pair=PMA(base+i);
            data[i]=(uint8_t)pair;
            data[i+1]=(uint8_t)(pair>>8);
        }
        if ((BT(n,6) & 1023)==len) return len;
    }
    return 0;
}
