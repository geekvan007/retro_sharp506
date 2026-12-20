#pragma once

/* USB HID keyboard. One eight-byte input report and one LED output byte,
   no report IDs. The boot and report protocol layouts are identical. */
enum { HID_INTERFACE=2, HID_EP=3, HID_PACKET=8,
       CONTROL_INTERFACE=3, CONTROL_EP=4, CONTROL_PACKET=64, SNAPSHOT_SIZE=32 };
static const uint8_t hid_report_desc[] = {
    0x05,0x01, 0x09,0x06, 0xa1,0x01,             /* Desktop / Keyboard */
    0x05,0x07, 0x19,0xe0, 0x29,0xe7,
    0x15,0x00, 0x25,0x01, 0x75,0x01, 0x95,0x08, 0x81,0x02,
    0x95,0x01, 0x75,0x08, 0x81,0x01,             /* reserved */
    0x05,0x08, 0x19,0x01, 0x29,0x05,
    0x95,0x05, 0x75,0x01, 0x91,0x02,             /* host LEDs */
    0x95,0x01, 0x75,0x03, 0x91,0x01,
    0x05,0x07, 0x19,0x00, 0x29,0x65,
    0x15,0x00, 0x25,0x65, 0x75,0x08, 0x95,0x06, 0x81,0x00,
    0xc0
};

#ifdef PC_MEDIA
/* A separate interrupt IN endpoint keeps the boot keyboard and WebHID
   report layouts unchanged. One bit per Consumer usage, no report IDs. */
enum { MEDIA_INTERFACE=4, MEDIA_EP=5, MEDIA_PACKET=1 };
static const uint8_t media_report_desc[] = {
    0x05,0x0c, 0x09,0x01, 0xa1,0x01,
    0x15,0x00, 0x25,0x01, 0x75,0x01, 0x95,0x08,
    0x09,0xb6, 0x09,0xcd, 0x09,0xb5, 0x09,0xb7, /* previous, play/pause, next, stop */
    0x09,0xe2, 0x09,0xe9, 0x09,0xea, 0x0a,0x92,0x01, /* mute, vol+, vol-, calculator */
    0x81,0x02, 0xc0
};
static inline uint8_t hid_media_report(const uint8_t down[40]) {
    static const uint8_t bits[KEY_COUNT]={
        [KEY_SIN]=1, [KEY_COS]=2, [KEY_TAN]=4, [KEY_YX]=8,
        [KEY_X_TO_M]=16, [KEY_COMP]=128,
#ifdef LEGACY_VOLUME_KEYS
        [KEY_MPLUS]=32, [KEY_RM]=64
#else
        [KEY_MPLUS]=64, [KEY_RM]=32
#endif
    };
    uint8_t report=0;
    for (unsigned i=0;i<40;i++) if (down[i]) report|=bits[LI3301A_KEYMAP[i].id];
    return report;
}
#endif

/* Separate top-level collection so applications can open it even when
   Windows has claimed the keyboard. All lengths exclude the host's ID 0. */
static const uint8_t control_report_desc[] = {
    0x06,0x00,0xff, 0x09,0x01, 0xa1,0x01, /* vendor page FF00, usage 1 */
    0x15,0x00, 0x26,0xff,0x00, 0x75,0x08,
    0x95,CONTROL_PACKET, 0x09,0x02, 0x81,0x02,
    0x95,CONTROL_PACKET, 0x09,0x03, 0x91,0x02,
    0x95,SNAPSHOT_SIZE, 0x09,0x04, 0xb1,0x02,
    0xc0
};

/* A write contains exactly one printable command. Only padding and line
   endings may follow it. Never execute the prefix of a malformed packet. */
static inline bool hid_parse_command(const uint8_t *data, unsigned size, char out[40]) {
    unsigned n=0;
    if (size!=CONTROL_PACKET) return false;
    while (n<size && data[n]>=32 && data[n]<=126) {
        if (n==39) return false;
        out[n]=(char)data[n];
        ++n;
    }
    out[n]=0;
    if (!n) return false;
    while (n<size) {
        uint8_t c=data[n++];
        if (c && c!='\r' && c!='\n') return false;
    }
    return true;
}

static inline void hid_keyboard_report(uint8_t out[HID_PACKET], const uint8_t down[40],
                                       bool num_lock) {
    static const uint8_t usage[KEY_COUNT]={
        [KEY_0]=0x62, [KEY_1]=0x59, [KEY_2]=0x5a, [KEY_3]=0x5b,
        [KEY_4]=0x5c, [KEY_5]=0x5d, [KEY_6]=0x5e, [KEY_7]=0x5f,
        [KEY_8]=0x60, [KEY_9]=0x61, [KEY_DOT]=0x63,
        [KEY_ADD]=0x57, [KEY_SUB]=0x56, [KEY_MUL]=0x55, [KEY_DIV]=0x54,
        [KEY_EQ]=0x58, [KEY_CE]=0x2a, [KEY_K2]=0x53,
#ifdef PC_MEDIA
        [KEY_K1]=0x39, [KEY_X2]=0x47, /* Caps Lock, Scroll Lock */
        [KEY_DRG]=0x29, [KEY_FE]=0x2b, [KEY_CHS]=0x2c, /* Esc, Tab, Space */
        /* The lower two rows of the six-key navigation block. */
        [KEY_LN]=0x4a, [KEY_EXP]=0x52, [KEY_SQRT]=0x4d, /* Home, Up, End */
        [KEY_LOG]=0x50, [KEY_LPAREN]=0x51, [KEY_RPAREN]=0x4f /* Left, Down, Right */
#endif
    };
    memset(out,0,HID_PACKET);
    unsigned count=0;
    for (unsigned k=0;k<40;k++) {
        if (!down[k]) continue;
        uint8_t code=usage[LI3301A_KEYMAP[k].id];
        if (!code) continue;
        /* Without a positive Num Lock LED report, keypad digits may
           navigate. Both digit ranges are ordered 1..9,0 in HID. */
        if (!num_lock) {
            if (code>=0x59 && code<=0x62) code=0x1e + (code-0x59);
            else if (code==0x63) code=0x37; /* period instead of Delete */
        }
        if (count==6) {
            memset(out+2,1,6); /* ErrorRollOver */
            return;
        }
        out[2+count++]=code;
    }
}
