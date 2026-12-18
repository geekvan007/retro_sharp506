/* Exercise the same event handlers as the matrix scanner, using a fake RTC
   and keyboard endpoint. No test input paths are linked into the device. */
#include "settings.h"
static settings_menu_t menu;
static li3301a_machine_t cpu;
static unsigned brightness=75, writes;
static int zone_hours;
static uint32_t ticks,k1_since,off_pressed,on_since,idle_since,utc;
static bool has_rom,clock_view,sleep_requested,usb_suspended,enter_loader;
static bool configured=true,rtc_ok=true;
static uint32_t seconds(void) {return utc;}
static void rtc_set(uint32_t s) {utc=s;}
static void store_preferences(void) {writes++;}
static void set_brightness(void) {}
#include "keypad.h"
#include "controls.h"

static void press(calc_key_t k) {key_event(k,true);key_event(k,false);}
static void hold_second(void) {
    key_event(KEY_2NDF,true);
    ticks+=1199;key_timers();assert(!menu.page);
    ticks++;key_timers();key_event(KEY_2NDF,false);
    assert(menu.page==MENU_LIGHT);
}
static void test_settings(void) {
    int z;
    uint32_t t;
    assert(parse_sync("00:01:59 -12",&t,&z) && t==119 && z==-12);
    assert(parse_sync("23:59:59 +14",&t,&z) && t==86399 && z==14);
    assert(!parse_sync("25:00:00 +08",&t,&z) && !parse_sync("12:00:00 +08:30",&t,&z));
    assert(!parse_zone("+15",&z) && !parse_zone("-13",&z) && !parse_zone("8",&z));
    for (int zone=ZONE_MIN;zone<=ZONE_MAX;zone++) {
        for (unsigned hour=0;hour<24;hour++) {
            t=3600*hour+3599;
            assert(shifted_time(shifted_time(t,zone),-zone)==t);
        }
        for (unsigned level=0;level<=100;level++) {
            unsigned readback;
            uint16_t w=preference_word(level,zone);
            assert(decode_preferences(w,~w,&readback,&z) && readback==(level<5 ? 5 : level) && zone==z);
            assert(!decode_preferences(w,~w^4,&readback,&z));
        }
    }
    settings_menu_t model;
    menu_begin(&model,0,0);
    assert(model.level==5);
    for (unsigned n=5;n<=100;n+=5) {
        assert(model.level==n && compare(n)<PERIOD);
        menu_adjust(&model,1,0);
    }
    assert(model.level==100);
    for (unsigned n=100;n>=5;n-=5) {
        assert(model.level==n);
        menu_adjust(&model,-1,0);
    }
    assert(model.level==5 && next_level(73,-1)==70 && next_level(73,1)==75);
    model.page=MENU_HOUR;
    for (unsigned now=0;now<86400;now++) {
        uint8_t frame[13];
        menu_frame(frame,&model,now,0,true);
        unsigned values[]={now/3600,now/60%60,now%60};
        for (unsigned i=0;i<3;i++) {
            assert(frame[(8+3*i)%12]==LI3301A_GLYPHS[values[i]/10]);
            assert(frame[(9+3*i)%12]==LI3301A_GLYPHS[values[i]%10]);
        }
        assert(frame[10]==0x40 && frame[1]==0x40);
    }
    for (unsigned i=0;i<3;i++) {
        uint8_t frame[13],expected[13];
        model.page=MENU_HOUR+i;
        menu_frame(frame,&model,45296,600,true);
        time_frame(expected,45296,LI3301A_GLYPHS);
        expected[(8+3*i)%12]=expected[(9+3*i)%12]=0;
        assert(!memcmp(frame,expected,13));
    }
    puts("PASS: all 20 brightness stops, visible PWM floor, 86400 HH-MM-SS values and blinking pairs");
    ticks=UINT32_MAX-600;
    utc=18*3600+59*60+59;
    hold_second();
    press(KEY_SUB);assert(menu.level==70 && brightness==75);
    press(KEY_2NDF);press(KEY_ADD);assert(menu.zone==1 && zone_hours==0);
    press(KEY_EQ);assert(utc==18*3600+3599 && brightness==70 && zone_hours==1 && !menu.page);
    hold_second();press(KEY_MUL);press(KEY_MUL);
    press(KEY_ADD);press(KEY_2NDF);press(KEY_ADD);press(KEY_2NDF);press(KEY_ADD);
    assert(menu.page==MENU_SECOND && menu.local==20*3600);
    press(KEY_EQ);assert(utc==19*3600 && !menu.page && writes==2);
    hold_second();press(KEY_SUB);press(KEY_ON);
    assert(!menu.page && brightness==70 && writes==2);
    hold_second();key_event(KEY_ADD,true);
    ticks+=450;key_timers();key_event(KEY_ADD,false);assert(menu.level==80);
    ticks+=MENU_TIMEOUT;key_timers();assert(!menu.page && brightness==70);
    hold_second();press(KEY_DIV);assert(menu.page==MENU_KEYPAD);
    uint8_t indicator[13];
    const uint8_t off[13]={[9]=0x73,[10]=0x39,[0]=0x3f,[1]=0x71,[2]=0x71};
    const uint8_t on[13]={[9]=0x73,[10]=0x39,[0]=0x3f,[1]=0x54};
    menu_frame(indicator,&menu,utc,ticks,true);
    assert(!memcmp(indicator,off,sizeof off));
    press(KEY_ADD);
    menu_frame(indicator,&menu,utc,ticks,true);
    assert(!keypad_on && !memcmp(indicator,on,sizeof on));
    key_event(KEY_EQ,true);assert(keypad_on);
    uint8_t keys[40]={[38]=1}; /* = is still held when leaving the menu. */
    keypad_scan(keys);
    assert(wait_release && !keyboard_report[2]);
    keys[38]=0;key_event(KEY_EQ,false);keypad_scan(keys);
    assert(!wait_release && !keyboard_report[2]);
    keyboard_dirty=false;
    keyboard_leds=0;
    keys[20]=1;keypad_scan(keys);
    assert(keyboard_dirty && keyboard_report[2]==0x1e);
    keyboard_dirty=false;
    keyboard_leds=1;keypad_scan(keys);
    assert(!keyboard_dirty && keyboard_report[2]==0x1e);
    keys[20]=0;keypad_scan(keys);
    assert(keyboard_dirty && !keyboard_report[2]);
    keys[20]=1;keypad_scan(keys);
    assert(keyboard_report[2]==0x59);
    keys[20]=0;keypad_scan(keys);
    hold_second();press(KEY_DIV);press(KEY_SUB);
    menu_frame(indicator,&menu,utc,ticks,true);
    assert(!memcmp(indicator,off,sizeof off));
    press(KEY_EQ);assert(!keypad_on);
    /* ON/C while holding a digit must queue a release and keep the
       matrix silent until the user explicitly enables PC again. */
    keypad_set(true);
    keypad_scan(keys);
    keys[20]=1;keypad_scan(keys);
    assert(keyboard_report[2]==0x59);
    keyboard_dirty=false;
    press(KEY_ON);
    assert(!keypad_on && keyboard_dirty && !keyboard_report[2]);
    keyboard_dirty=false;
    keypad_scan(keys);
    assert(!keyboard_dirty && !keyboard_report[2]);
    puts("PASS: PC OFF / On, confirmation release, held digit across LED change, ON/C exit");
    hold_second();press(KEY_DIV);press(KEY_DIV);assert(menu.page==MENU_SYNC);
    press(KEY_EQ);assert(menu.waiting);ticks+=6000;key_timers();assert(menu.no_pc && !menu.waiting);
    press(KEY_CE);assert(!menu.page);
    clock_view=true;hold_second();press(KEY_CE);assert(clock_view);
    clock_view=false;
    puts("PASS: local settings, hold threshold and rollover, editing, cancel, timeout, sync, UTC and preferences");
}
static void test_second_rom(void) {
    has_rom=true;
    li3301a_reset_at(&cpu,0,127,15);
    for (int i=0;i<30000;i++) li3301a_step_autonomous(&cpu);
    li3301a_machine_t before=cpu;
    hold_second();press(KEY_2NDF);press(KEY_SUB);press(KEY_CE);
    assert(!memcmp(&before,&cpu,sizeof cpu));
    for (unsigned trial=0;trial<40;trial++) {
        cpu=before;
        for (unsigned i=0;i<trial*257;i++) li3301a_step_autonomous(&cpu);
        press(KEY_2NDF);
        for (unsigned i=0;i<2000;i++) li3301a_step_autonomous(&cpu);
        assert(cpu.lcd.pos_bytes[7]==0x5b && cpu.lcd.pos_bytes[8]==0x71);
        key_event(KEY_EXP,true);
        for (unsigned i=0;i<6000;i++) li3301a_step_autonomous(&cpu);
        key_event(KEY_EXP,false);
        for (unsigned i=0;i<30000;i++) li3301a_step_autonomous(&cpu);
        static const uint8_t pi[12]={0x6d,0x6f,0x5b,0x7d,0x6d,0x66,0,0,0xcf,0x06,0x66,0x06};
        assert(!memcmp(cpu.lcd.pos_bytes,pi,sizeof pi));
    }
    puts("PASS: long 2F leaves ROM intact, short 2F displays 2F, 2F EXP = 3.141592654 (40 trials)");
}
