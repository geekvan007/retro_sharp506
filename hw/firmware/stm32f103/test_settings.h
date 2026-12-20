/* Exercise the same event handlers as the matrix scanner, using a fake RTC
   and keyboard endpoint. No test input paths are linked into the device. */
#include "settings.h"
static settings_menu_t menu;
#ifdef USER_AUTO_OFF
static auto_off_t auto_off={AUTO_OFF_DEFAULT,AUTO_OFF_DEFAULT};
#endif
static li3301a_machine_t cpu;
static unsigned brightness=75, writes;
static int zone_hours;
static uint32_t ticks,k1_since,off_pressed,on_since,idle_since,utc;
static bool has_rom,clock_view,sleep_requested,usb_suspended,enter_loader;
static bool configured=true,rtc_ok=true;
static uint32_t seconds(void) {return utc;}
static void rtc_set(uint32_t s) {utc=s;}
#ifdef FLASH_PREFS
static bool key_sound, fail_save;
static unsigned tones,last_tone;
static void beep(unsigned ms) {last_tone=ms; if (ms) tones++;}
static bool save_values(unsigned level,int zone,auto_off_t timers,bool sound) {
    if (fail_save) return false;
    brightness=level; zone_hours=zone; auto_off=timers; key_sound=sound;
    writes++;
    return true;
}
#else
static void store_preferences(void) {writes++;}
#endif
static void set_brightness(void) {}
#include "keypad.h"
#ifdef CALC_STATE
#include "calc_state.h"
static calc_page_t state_pages[2];
#define STATE_FLASH state_pages
static bool low_battery, transfer_busy;
static void state_resumed(void) {}
static bool state_transfer_busy(void) { return transfer_busy; }
#endif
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
        assert(model.level==n && compare(&full_speed,n)<full_speed.slot_ticks);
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
    hold_second();press(KEY_DIV);press(KEY_DIV);
#ifdef USER_AUTO_OFF
    press(KEY_DIV);press(KEY_DIV);
#endif
#ifdef FLASH_PREFS
    assert(menu.page==MENU_BEEP);
    press(KEY_DIV);
#endif
#ifdef CALC_STATE
    assert(menu.page==MENU_STATE);
    press(KEY_DIV);
#endif
    assert(menu.page==MENU_SYNC);
    press(KEY_EQ);assert(menu.waiting);ticks+=6000;key_timers();assert(menu.no_pc && !menu.waiting);
    press(KEY_CE);assert(!menu.page);
    clock_view=true;hold_second();press(KEY_CE);assert(clock_view);
    clock_view=false;
    puts("PASS: local settings, hold threshold and rollover, editing, cancel, timeout, sync, UTC and preferences");
}
#ifdef USER_AUTO_OFF
static void test_auto_off_settings(void) {
    auto_off_t v={2,2};
    assert(timeout_read(0,0)==2 && timeout_read(0xffff,0xffff)==2);
    for (unsigned n=0;n<=999;n++) {
        uint16_t word=timeout_word(n);
        assert(timeout_read(word,~word)==n);
        assert(timeout_read(word,~word^1)==2);
    }
    assert(timeout_read(timeout_word(1000),~timeout_word(1000))==2);
    assert(parse_auto_off("0 999",&v) && v.calc==0 && v.clock==999);
    const char *bad[]={"","1","1 "," 2","1  2","2 -1","2 1000","1000 0","1 2x","2 3 4","00 0 "};
    for (unsigned i=0;i<sizeof bad/sizeof bad[0];i++) {
        assert(!parse_auto_off(bad[i],&v));
        assert(!v.calc && v.clock==999);
    }
    uint32_t start=UINT32_MAX-1337u;
    assert(!idle_timeout(v,false,false,start-1,start));
    assert(!idle_timeout(v,true,false,start+999*60000u-1,start));
    assert(idle_timeout(v,true,false,start+999*60000u,start));
    assert(!idle_timeout(v,true,true,start+999*60000u,start));
    assert(parse_auto_off("1 0",&v) && v.calc==1 && !v.clock);
    assert(!idle_timeout(v,false,false,start+59999,start));
    assert(idle_timeout(v,false,false,start+60000,start));
    assert(!idle_timeout(v,true,false,start-1,start));
    assert(parse_auto_off("0 0",&v));
    assert(!idle_timeout(v,false,false,start-1,start) && !idle_timeout(v,true,false,start-1,start));
    puts("PASS: separate auto-off timers, Never, USB, wraparound, backup defaults and command validation");

    unsigned saved=writes;
    assert(auto_off.calc==2 && auto_off.clock==2);
    rtc_ok=false;
    hold_second();
    press(KEY_DIV);press(KEY_DIV);
    assert(menu.page==MENU_CLOCK_OFF);
    press(KEY_1);press(KEY_2);press(KEY_0);
    assert(menu.timeout.clock==120 && menu.timeout.calc==2);
    uint8_t frame[13];
    menu_frame(frame,&menu,utc,ticks,false);
    assert(frame[8]==0x38 && frame[9]==0x5c && frame[3]==0x06 && frame[4]==0x5b && frame[5]==0x3f);
    press(KEY_DIV);
    assert(menu.page==MENU_CALC_OFF);
    press(KEY_SUB);press(KEY_SUB);press(KEY_SUB);
    assert(!menu.timeout.calc && auto_off.calc==2 && auto_off.clock==2);
    menu_frame(frame,&menu,utc,ticks,false);
    assert(frame[8]==0x77 && frame[9]==0x38 && frame[3]==0x3f && frame[4]==0x71 && frame[5]==0x71);
    press(KEY_EQ);
    assert(!menu.page && !auto_off.calc && auto_off.clock==120 && writes==saved+1);
    hold_second();
    press(KEY_DIV);press(KEY_DIV);press(KEY_0);press(KEY_CE);
    assert(auto_off.clock==120 && writes==saved+1);
    hold_second();
    press(KEY_DIV);press(KEY_DIV);press(KEY_DIV);press(KEY_ADD);
    assert(menu.timeout.calc==1);
    ticks+=MENU_TIMEOUT;key_timers();
    assert(!menu.page && !auto_off.calc && auto_off.clock==120 && writes==saved+1);
    hold_second();press(KEY_DIV);press(KEY_DIV);
    press(KEY_9);press(KEY_9);press(KEY_9);press(KEY_ADD);
    assert(menu.timeout.clock==999);
    press(KEY_0);press(KEY_DIV);press(KEY_5);press(KEY_EQ);
    assert(auto_off.calc==5 && !auto_off.clock);
    rtc_ok=true;
    puts("PASS: CALC/CLoC menu, numeric entry, +/- limits, save/cancel, inactivity and RTC unavailable");
}
#endif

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
