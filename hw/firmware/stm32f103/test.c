#include <stdio.h>
#include <string.h>
#include <assert.h>
#define HOST_TEST 1
#include "test_settings.h"
#include "usb_desc.h"
#include "image.h"

static void test_usb(void) {
    unsigned sections=0, interfaces=0, endpoints=0, len;
    for (unsigned i=0;i<sizeof config_desc;i+=len) {
        len=config_desc[i];
        assert(len>=2 && i+len<=sizeof config_desc);
        if (config_desc[i+1]==4) assert(config_desc[i+2]==interfaces++);
        if (config_desc[i+1]==5) endpoints++;
        if (config_desc[i+1]==0x21) {
            assert(i==(sections ? CONTROL_DESC : KEYBOARD_DESC));
            assert(config_desc[i+7]==(sections ? sizeof control_report_desc : sizeof hid_report_desc));
            sections++;
        }
    }
    assert(interfaces==4 && endpoints==6 && sections==2);
    uint8_t keys[40]={0}, report[8], buf[64]={0};
    const uint8_t expected[40]={
        0x5f,0,0x60,0,0x61,0,0x54,0,0,0,
        0x5c,0,0x5d,0,0x5e,0,0x55,0,0,0x2a,
        0x59,0,0x5a,0,0x5b,0,0x56,0,0,0,
        0x62,0,0,0,0x63,0,0x57,0,0x58,0x53
    };
    const uint8_t unlocked[40]={
        0x24,0,0x25,0,0x26,0,0x54,0,0,0,
        0x21,0,0x22,0,0x23,0,0x55,0,0,0x2a,
        0x1e,0,0x1f,0,0x20,0,0x56,0,0,0,
        0x27,0,0,0,0x37,0,0x57,0,0x58,0x53
    };
    for (unsigned lock=0;lock<2;lock++) {
        memset(keys,0,sizeof keys);
        for (unsigned i=0;i<40;i++) {
            keys[i]=1;
            hid_keyboard_report(report,keys,lock);
            assert(!report[0] && !report[1]);
            assert(report[2]==(lock ? expected[i] : unlocked[i]));
            for (unsigned j=3;j<8;j++) assert(!report[j]);
            keys[i]=0;
            hid_keyboard_report(report,keys,lock);
            assert(!memcmp(report,buf,8));
        }
        memset(keys,1,sizeof keys);
        hid_keyboard_report(report,keys,lock);
        for (unsigned j=2;j<8;j++) assert(report[j]==1);
    }
    puts("PASS: 40 matrix positions, releases and rollover with Num Lock off and on");
    char cmd[40];
    memcpy(buf,"STATUS\r\n",8);
    assert(hid_parse_command(buf,64,cmd) && !strcmp(cmd,"STATUS"));
    assert(!hid_parse_command(buf,63,cmd));
    buf[10]='!';
    assert(!hid_parse_command(buf,64,cmd));
    memset(buf,'A',64);
    assert(!hid_parse_command(buf,64,cmd));
    assert(crc32_bytes("123456789",9)==0xcbf43926u);
    uint32_t image[17]={0x20005000, APP_BASE+65};
    assert(!vectors_ok(image,64) && vectors_ok(image,68));
    image[7]=sizeof image;
    image[9]=~crc_step(crc_step(~0u,(const uint8_t *)image,36),
                       (const uint8_t *)image+44,sizeof image-44);
    assert(body_ok(image));
    image[16]^=1;
    assert(!body_ok(image));
    assert(!image_size_ok(UINT32_MAX) && !image_size_ok(60));
    assert(image_size_ok(APP_LIMIT) && !image_size_ok(APP_LIMIT+4) && !image_size_ok(217));
    puts("PASS: composite USB descriptors, keypad, vendor HID framing, image format");
}

static void inject(li3301a_machine_t *m, uint8_t b) {
    /* Supply the same synthetic instruction at every possible fetch address. */
    memset(LI3301A_ROM, b, sizeof LI3301A_ROM);
    li3301a_step_autonomous(m);
}

static void test_auto_off(const char *path) {
    FILE *f=fopen(path,"rb");
    assert(f && fread(LI3301A_ROM,1,sizeof LI3301A_ROM,f)==sizeof LI3301A_ROM);
    fclose(f);
    li3301a_machine_t m={0};
    li3301a_reset_at(&m,0,127,15);
    for (int i=0;i<10000000 && m.run;i++) li3301a_step_autonomous(&m);
    assert(!m.run && !m.lcd.pos_bytes[5]);
    calc_wake(&m);
    for (int i=0;i<60000 && m.run;i++) li3301a_step_autonomous(&m);
    assert(m.run && !m.key_held[9][0] && m.lcd.pos_bytes[5]==0xbf);
    puts("PASS: LI3301A ROM auto-off and CALC wake");
}

int main(int argc, char **argv) {
    test_usb();
    test_settings();
    li3301a_machine_t m = {0};
    for (int k = 0; k < 40; k++) {
        const key_info_t *key = &LI3301A_KEYMAP[k];
        assert(key->row == 1 + k / 10 && key->col == 1 + k % 10);
        li3301a_reset_at(&m, 0, 127, 15);
        li3301a_set_key(&m, key->id, true);
        m.x28_cols = 1u << (10-key->col);
        inject(&m, 0x5c);
        assert(m.U == (15u ^ (1u << (4 - key->row))));
        li3301a_set_key(&m, key->id, false);
        inject(&m, 0x5c);
        assert(m.U == 15);
    }
    for (int c = 0; c < 4; c++) for (int s = 0; s < 24; s++) {
        lcd_clear(&m.lcd);
        lcd_latch_1c(&m.lcd, 1u << s, 15u ^ (1u << c), 1);
        int found = 0;
        for (int i = 0; i < 13; i++) for (int b = 0; b < 8; b++) {
            if (m.lcd.pos_bytes[i] & (1u << b)) {
                assert(LI3301A_BOARD_WIRING[i][b].com == c);
                assert(LI3301A_BOARD_WIRING[i][b].seg == s + 3);
                found++;
            }
        }
        assert(found == 1);
    }
    li3301a_reset_at(&m, 0, 127, 15);
    inject(&m, 0x94);
    m.ram[16][5] = 11;
    inject(&m, 0xfd);
    assert(!m.run);
    li3301a_set_key(&m, KEY_ON, true);
    assert(m.run && m.wake_latch);
    inject(&m, 0xfd);
    assert(m.run && m.ram[16][5] == 11);
    assert(compare(0)==compare(5) && compare(5)<PERIOD && compare(100)==GUARD);
    for (int i=6;i<=100;i++) assert(compare(i)<compare(i-1));
    for (int i = 0; i < 13; ++i)
        assert((led_word(i, 0xff) & 0xffff) == (0xffffu ^ (1u << i)));
    assert(led_word(12, 32) >> 16 == 64 && led_word(12, 64) >> 16 == 32);
    uint32_t t;
    uint8_t frame[13];
    assert(!parse_time("24:00:00", &t) && !parse_time("00:60:00", &t));
    assert(!parse_time("12:30:40X", &t) && !parse_time("10:10", &t));
    assert(parse_time("23:59:59", &t) && t == 86399);
    time_frame(frame, t, LI3301A_GLYPHS);
    const uint8_t last[13]={0x6f,0x40,0x6d,0x6f,0,0,0,0,0x5b,0x4f,0x40,0x6d};
    assert(!memcmp(frame,last,13));
    time_frame(frame,t+1,LI3301A_GLYPHS);
    const uint8_t midnight[13]={0x3f,0x40,0x3f,0x3f,0,0,0,0,0x3f,0x3f,0x40,0x3f};
    assert(!memcmp(frame,midnight,13));
    mode_input_t mode = {0};
    assert(select_clock(false,false) && select_clock(false,true));
    assert(!select_clock(true,false) && select_clock(true,true));
    for (int i=0;i<24;i++) assert(!mode_change(&mode,true));
    assert(!mode_change(&mode,false));
    for (int i=0;i<24;i++) assert(!mode_change(&mode,true));
    assert(mode_change(&mode,true) && mode.high);
    for (int i=0;i<24;i++) assert(!mode_change(&mode,false));
    assert(mode_change(&mode,false) && !mode.high);
    assert(!elapsed(11,UINT32_MAX-12,SENSE_SETTLE_MS));
    assert(elapsed(12,UINT32_MAX-12,SENSE_SETTLE_MS));
    assert(elapsed(0,0u-SENSE_INTERVAL_MS,SENSE_INTERVAL_MS));
    puts("PASS: mode switch, sense timing, 40 keys, 96 LCD bits, STOP/resume, PWM, scan, clock");
    if (argc==2) { test_auto_off(argv[1]); test_second_rom(); }
}
