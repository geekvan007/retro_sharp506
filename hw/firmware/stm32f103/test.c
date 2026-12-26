#include <stdio.h>
#include <string.h>
#include <assert.h>
#define HOST_TEST 1
#include "test_settings.h"
#include "usb_desc.h"
#include "image.h"
#include "usb_attach.h"
#include "usb_history.h"

static void test_attach(void) {
    usb_attach_t link={0};
    assert(USB_GAP_MS==1500 && USB_ENUM_MS==8000 && USB_RETRY_LIMIT==2);
#ifdef USB_LONG_FINAL_RETRY
    const uint32_t gaps[]={3000,10000};
#else
    const uint32_t gaps[]={3000,3000};
#endif
    uint32_t now=UINT32_MAX-180;
    assert(usb_step(&link,now,false,false)==USB_KEEP);
    assert(usb_step(&link,now,true,false)==USB_HOLD);
    assert(usb_step(&link,now+USB_GAP_MS-1,true,false)==USB_KEEP);
    now+=USB_GAP_MS;
    assert(usb_step(&link,now,true,false)==USB_ATTACH);
    for (unsigned i=0;i<USB_RETRY_LIMIT;i++) {
        assert(usb_step(&link,now+USB_ENUM_MS-1,true,false)==USB_KEEP);
        now+=USB_ENUM_MS;
        assert(usb_step(&link,now,true,false)==USB_DETACH);
        assert(link.retries==i+1);
        for (uint32_t ms=0;ms<gaps[i];++ms)
            assert(usb_step(&link,now+ms,true,false)==USB_KEEP);
        now+=gaps[i];
        assert(usb_step(&link,now,true,false)==USB_ATTACH);
    }
    usb_attach_t ready=link;
    assert(usb_step(&ready,now+500,true,true)==USB_KEEP && ready.phase==USB_READY);
    assert(usb_step(&ready,now+90000,true,false)==USB_KEEP);
    /* Cable removal during the final delay releases PA6, including across wrap. */
    usb_attach_t final_gap={.since=UINT32_MAX-900,.phase=USB_GAP,.retries=2};
    assert(usb_step(&final_gap,final_gap.since+gaps[1]-1,false,false)==USB_RELEASE);
    assert(final_gap.phase==USB_OFF && final_gap.retries==0);
    assert(usb_step(&final_gap,20000,true,false)==USB_HOLD);
    assert(usb_step(&final_gap,21500,true,false)==USB_ATTACH);
    printf("PASS: D+ disconnect gaps 1500/%u/%u ms, final retry and VBUS release\n",
           (unsigned)gaps[0],(unsigned)gaps[1]);
    assert(usb_step(&link,now+60000,true,false)==USB_KEEP);
    assert(usb_step(&link,now+61000,false,false)==USB_DETACH);
    assert(link.retries==0);
    /* A bouncing VBUS must restart the quiet interval. */
    assert(usb_step(&link,0,true,false)==USB_HOLD);
    assert(usb_step(&link,300,false,false)==USB_RELEASE);
    assert(usb_step(&link,400,true,false)==USB_HOLD);
    assert(usb_step(&link,500,true,false)==USB_KEEP);
    assert(usb_step(&link,400+USB_GAP_MS,true,false)==USB_ATTACH);
    assert(usb_step(&link,400+USB_GAP_MS+USB_ENUM_MS,true,true)==USB_KEEP);
    assert(link.phase==USB_READY && link.retries==0);
    assert(usb_step(&link,50000,true,false)==USB_KEEP);
    assert(usb_step(&link,60000,false,false)==USB_DETACH);
    usb_history_t h={0};
    usb_begin_attempt(&h);
    usb_mark(&h,USB_SEEN_RESET);
    usb_mark(&h,USB_SEEN_SETUP);
    usb_mark(&h,USB_SEEN_ADDRESS);
    usb_mark(&h,USB_SEEN_RESET);
    usb_failed_attempt(&h);
    usb_begin_attempt(&h);
    assert(h.stage==0 && h.last_failed==USB_SEEN_ADDRESS);
    usb_mark(&h,USB_SEEN_CONFIG);
    assert(h.attempts==2 && h.failures==1 && h.stage==USB_SEEN_CONFIG);
    puts("PASS: USB active detach, VBUS release and diagnostic history");
    puts("PASS: USB detach gap, tick rollover, bounded enumeration retries, configured session, cable bounce");
}

static void test_usb(void) {
    test_attach();
    unsigned sections=0, interfaces=0, endpoints=0, len;
    for (unsigned i=0;i<sizeof config_desc;i+=len) {
        len=config_desc[i];
        assert(len>=2 && i+len<=sizeof config_desc);
        if (config_desc[i+1]==4) assert(config_desc[i+2]==interfaces++);
        if (config_desc[i+1]==5) endpoints++;
        if (config_desc[i+1]==0x21) {
#ifdef PC_MEDIA
            if (sections==2) {
                assert(i==MEDIA_DESC && config_desc[i+7]==sizeof media_report_desc);
                sections++;
                continue;
            }
#endif
            assert(i==(sections ? CONTROL_DESC : KEYBOARD_DESC));
            assert(config_desc[i+7]==(sections ? sizeof control_report_desc : sizeof hid_report_desc));
            sections++;
        }
    }
    assert(config_desc[4]==interfaces && USB_INTERFACES==interfaces);
#ifdef PC_MEDIA
    assert(interfaces==5 && endpoints==7 && sections==3);
    static const uint8_t extra[40]={[5]=0x2b,[11]=0x29,[23]=0x4a,[25]=0x50,
        [27]=0x51,[29]=0x4f,[31]=0x52,[32]=0x2c,[33]=0x4d,[35]=0x47,[37]=0x39};
    static const uint8_t consumer[40]={[3]=128,[8]=16,[13]=1,[15]=2,[17]=4,
#ifdef LEGACY_VOLUME_KEYS
        [18]=64,[21]=8,[28]=32};
#else
        [18]=32,[21]=8,[28]=64}; /* RM increases volume, M+ decreases it */
#endif
#else
    assert(interfaces==4 && endpoints==6 && sections==2);
#endif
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
            unsigned code=lock ? expected[i] : unlocked[i];
#ifdef PC_MEDIA
            if (extra[i]) code=extra[i];
            assert(hid_media_report(keys)==consumer[i]);
            assert(!(code && consumer[i]));
            assert((!code && !consumer[i])==(i==1 || i==7 || i==9)); /* 2F, OFF, ON */
#endif
            assert(report[2]==code);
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

#ifdef CALC_DYNAMIC_CLOCK
#include "calc_power.h"

static void settle_calc(calc_power_t *p,li3301a_machine_t *m,uint32_t now) {
    for (int i=0;i<20000 && !calc_waiting(p);++i) {
        assert(calc_plan(p,now,false,false)==&full_speed);
        calc_batch(p,m,now);
    }
    assert(calc_waiting(p) && calc_key_poll(m) && m->run);
    assert(calc_plan(p,now,false,false)==&battery_clock);
    li3301a_machine_t snapshot=*m;
    for (unsigned i=0;i<100;++i) calc_batch(p,m,now+i);
    assert(!memcmp(&snapshot,m,sizeof snapshot));
}

static void calc_press(calc_power_t *p,li3301a_machine_t *m,calc_key_t key) {
    assert(calc_waiting(p));
    /* A raw contact starts the PLL before the eighth debounce sample. */
    calc_activity(p,0);
    assert(calc_plan(p,0,false,false)==&full_speed);
    li3301a_set_key(m,key,true);
    for (unsigned i=0;i<80 && m->run;i++) {
        calc_activity(p,i*4);
        calc_batch(p,m,i*4);
        assert(!calc_waiting(p));
    }
    li3301a_set_key(m,key,false);
    calc_activity(p,320);
}

#ifdef KEEP_WAKE_RESULT
/* Use the real ROM, the same 1 ms key filter and the debounced input handler.
   Only the MCU stops. The first ON must leave even the ROM cycle count intact. */
static void test_timer_resume(void) {
    assert(LI3301A_KEYMAP[ON_SLOT].id==KEY_ON);
    uint8_t down[40]={0}, debounce[40]={0};
    calc_power_t p={0};
    has_rom=true;
    clock_view=false;
    keypad_set(false);
    on_since=0;
    li3301a_reset_at(&cpu,0,127,15);
    settle_calc(&p,&cpu,500);
    const calc_key_t expr[]={KEY_1,KEY_2,KEY_ADD,KEY_3,KEY_EQ};
    for (unsigned i=0;i<sizeof expr/sizeof expr[0];i++) {
        calc_press(&p,&cpu,expr[i]);
        settle_calc(&p,&cpu,500);
    }
    assert(cpu.lcd.pos_bytes[4]==0x06 && cpu.lcd.pos_bytes[5]==0xed); /* 15 */
    li3301a_machine_t result=cpu;
    ticks=120000;
    assert(idle_timeout((auto_off_t){2,2},false,false,ticks,0));
    resume_matrix(true,true);
    /* A long hold with two short gaps must not switch mode or clear. */
    for (unsigned i=0;i<1508;i++) {
        bool held=i<1500 && !(i>=5 && i<12) && !(i>=1200 && i<1206);
        ++ticks;
        assert(wake_contact(ON_SLOT,held));
        assert(!wake_contact(0,true));
        key_timers();
        calc_batch(&p,&cpu,ticks);
    }
    assert(!clock_view && !on_since && !memcmp(&result,&cpu,sizeof cpu));
    assert(!wake_contact(ON_SLOT,true));
    /* Continue from the original result. A restored screenshot would fail. */
    const calc_key_t add[]={KEY_ADD,KEY_4,KEY_EQ};
    for (unsigned i=0;i<sizeof add/sizeof add[0];i++) {
        calc_press(&p,&cpu,add[i]);
        settle_calc(&p,&cpu,500);
    }
    assert(cpu.lcd.pos_bytes[4]==0x06 && cpu.lcd.pos_bytes[5]==0xef); /* 19 */
    puts("PASS: STM32 timeout, bouncing long ON, unchanged ROM, 12+3=15 then +4=19");
    for (unsigned i=0;i<100;i++) {
        ++ticks;
        bool held=i<50;
        assert(!wake_contact(ON_SLOT,held));
        calc_activity(&p,ticks);
        debounce_key(down,debounce,ON_SLOT,held);
        key_timers();
        for (unsigned j=0;j<25;j++) calc_batch(&p,&cpu,ticks);
    }
    settle_calc(&p,&cpu,ticks+500);
    assert(!cpu.lcd.pos_bytes[4] && cpu.lcd.pos_bytes[5]==0xbf);
    resume_matrix(false,true); /* manual OFF or clock */
    assert(!wake_contact(ON_SLOT,true));
    resume_matrix(true,false); /* S1 or VBUS */
    assert(!wake_contact(ON_SLOT,true));
    puts("PASS: next ON/C clears, non-timer and non-ON wakes keep normal keyboard behavior");
}
#endif

static void test_calc_power(void) {
    li3301a_machine_t m={0};
    calc_power_t p={0};
    li3301a_reset_at(&m,0,127,15);
    settle_calc(&p,&m,200);
    assert(m.lcd.pos_bytes[5]==0xbf);
    li3301a_machine_t start=m;
    calc_power_t asleep=p;
    uint32_t edge=UINT32_MAX-71;
    calc_activity(&p,edge);
    for (unsigned i=0;i<CALC_HOLD_MS;i++) {
        assert(calc_plan(&p,edge+i,false,false)==&full_speed);
        calc_batch(&p,&m,edge+i);
        assert(!p.scans);
    }
    settle_calc(&p,&m,edge+CALC_HOLD_MS);
#ifdef USER_AUTO_OFF
    assert(calc_plan(&p,200,false,true)==&full_speed && calc_waiting(&p));
    calc_activity(&p,200);
#else
    assert(calc_plan(&p,200,false,true)==&full_speed && !calc_waiting(&p));
#endif
    for(unsigned i=0;i<500;++i) {
        assert(calc_plan(&p,200+i,false,true)==&full_speed);
        calc_batch(&p,&m,200+i);
#ifndef USER_AUTO_OFF
        assert(!calc_waiting(&p));
#endif
    }
#ifdef USER_AUTO_OFF
    assert(calc_waiting(&p));
#endif
    settle_calc(&p,&m,1000);
    assert(calc_plan(&p,1000,true,false)==&battery_clock && !calc_waiting(&p));
    assert(calc_plan(&p,1001,false,false)==&full_speed);
    puts("PASS: calculator clock hold, rollover, ROM pause, USB override and mode exit");

    /* Compare all physical keys against uninterrupted execution, including
       OFF. The idle detector must never freeze a transient display. */
    for (int i=0;i<40;i++) {
        m=start; p=asleep;
        calc_key_t key=LI3301A_KEYMAP[i].id;
        calc_press(&p,&m,key);
        li3301a_machine_t ref=m;
        for (unsigned j=0;j<600000 && ref.run;j++) li3301a_step_autonomous(&ref);
        if (key==KEY_OFF) {
            for (unsigned j=0;j<1000 && m.run;j++) calc_batch(&p,&m,500);
            assert(!m.run && !ref.run && !calc_waiting(&p));
            calc_wake(&m);
            settle_calc(&p,&m,500);
            continue;
        }
        settle_calc(&p,&m,500);
        assert(ref.run && !memcmp(ref.lcd.pos_bytes,m.lcd.pos_bytes,13));
    }
    puts("PASS: wake from idle for all 40 matrix keys, display parity, OFF and ON/C");
    /* Short poll streaks can freeze the ROM in its release debounce.
       Vary the release phase and force the wall-clock guard to expire. */
    for (unsigned trial=0;trial<128;trial++) {
        m=start; p=asleep;
        calc_activity(&p,0);
        li3301a_set_key(&m,KEY_3,true);
        for (unsigned i=0;i<2600+trial*5;i++) li3301a_step_autonomous(&m);
        li3301a_set_key(&m,KEY_3,false);
        settle_calc(&p,&m,500);
        assert(m.lcd.pos_bytes[5]==0xcf);
        calc_press(&p,&m,KEY_0);
        settle_calc(&p,&m,500);
        assert(m.lcd.pos_bytes[4]==0x4f && m.lcd.pos_bytes[5]==0xbf);
    }
    puts("PASS: no lost second digit at 128 release phases with the hold timer expired");
    m=start; p=asleep;
    const calc_key_t keys[]={KEY_3,KEY_0,KEY_SIN};
    for(unsigned i=0;i<3;i++) {
        calc_press(&p,&m,keys[i]);
        /* Force eligibility immediately after release, even during sin. */
        if (keys[i]==KEY_SIN) {
            for (unsigned j=0;j<1000;j++) {
                calc_batch(&p,&m,500);
                assert(!calc_waiting(&p));
            }
        }
        settle_calc(&p,&m,500);
    }
    assert(m.lcd.pos_bytes[4]==0xbf && m.lcd.pos_bytes[5]==0x6d);
    puts("PASS: 30 sin = 0.5 with a slow-clock wait between each key");
    m=start; p=asleep;
    calc_activity(&p,0);
    calc_second_function(&m);
    settle_calc(&p,&m,500);
    assert(m.lcd.pos_bytes[7]==0x5b && m.lcd.pos_bytes[8]==0x71);
    calc_press(&p,&m,KEY_EXP);
    settle_calc(&p,&m,500);
    static const uint8_t pi[12]={0x6d,0x6f,0x5b,0x7d,0x6d,0x66,0,0,0xcf,0x06,0x66,0x06};
    assert(!memcmp(m.lcd.pos_bytes,pi,sizeof pi));
    puts("PASS: 2F, idle, EXP yields pi");
}
#endif

static void test_power(void) {
    assert(select_plan(false,false)==&full_speed);
    assert(select_plan(false,true)==&full_speed);
    assert(select_plan(true,true)==&full_speed);
    assert(select_plan(true,false)==&battery_clock);
    assert(uart_divisor(&full_speed)==625 && uart_divisor(&battery_clock)==104);
    const clock_plan_t *plans[]={&full_speed,&battery_clock};
    for (unsigned i=0;i<2;i++) {
        const clock_plan_t *p=plans[i];
        unsigned hz=p->mhz*1000000;
        unsigned spi=hz>>(p->spi_br+1);
        assert(hz/p->slot_ticks/13 >= 250);
        assert(spi >= 1500000 && spi <= 2250000);
        assert(hz/p->mhz/250==4000);
        assert(compare(p,0)==compare(p,5) && compare(p,5)<p->slot_ticks);
        assert(compare(p,100)==p->slot_ticks/10);
        for (unsigned n=6;n<=100;n++) assert(compare(p,n)<compare(p,n-1));
    }
    for (unsigned n=5;n<=100;n++) {
        unsigned fast=compare(&full_speed,n), slow=2*compare(&battery_clock,n);
        /* Menu levels are exact. Serial settings can round by one tick. */
        assert(slow==fast || (n%5 && slow==fast+1));
    }
    puts("PASS: battery clock, USB override, UART, SPI, display rate, PWM duty and tone");
}

#ifdef VERIFY_ON_WAKE
#include "test_wake_matrix.h"
#endif

#ifdef IDLE_MONITOR
#include "test_idle_monitor.h"
#endif

#ifdef RAM_EXEC
#include "test_features.h"
#ifdef CALC_STATE
#include "test_calc_state.h"
#endif
#endif
#ifdef VBUS_PROBE
#include "test_vbus_probe.h"
#endif
#ifdef USB_POWER_CHECK
#include "test_usb_power_check.h"
#endif
int main(int argc, char **argv) {
#ifdef USB_POWER_CHECK
    test_usb_power_check();
#endif
#ifdef VBUS_PROBE
    test_vbus_probe();
#endif
#ifdef IDLE_MONITOR
    test_idle_monitor();
#endif
#ifdef VERIFY_ON_WAKE
    test_wake_matrix();
#endif
    test_power();
    test_usb();
    test_settings();
#ifdef USER_AUTO_OFF
    test_auto_off_settings();
#ifdef RAM_EXEC
    test_preferences();
#ifdef CALC_STATE
    test_state_pages();
#endif
    test_sound_pc();
#ifdef PC_MEDIA
    test_pc_controls();
#endif
    test_ram();
#endif
#endif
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
    if (argc==2) {
        test_auto_off(argv[1]);
        test_second_rom();
#ifdef CALC_DYNAMIC_CLOCK
        test_calc_power();
#ifdef KEEP_WAKE_RESULT
        test_timer_resume();
#ifdef CALC_STATE
        test_state_rom();
#endif
#endif
#endif
    }
}
