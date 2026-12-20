/* Native tests for production journal, menu, keypad and SRAM protocol. */
#pragma once
#include "preferences.h"
#include "ram_exec.h"

static pref_record_t bank[PREF_SLOTS];
static int cut_after=-1;
static unsigned programmed, erased;
static bool pref_program(unsigned slot,bool erase,const pref_record_t *record) {
    assert(slot<PREF_SLOTS);
    if (erase) {
        assert(slot%PREF_PAGE==0);
        memset(bank+slot,0xff,PAGE_BYTES);
        erased++;
    }
    assert(pref_empty(bank+slot));
    programmed++;
    for (unsigned n=0;n<=PREF_WORDS;n++) {
        if (n==PREF_COMMIT) continue;
        if (!cut_after) return false;
        if (cut_after>0) cut_after--;
        unsigned i=n==PREF_WORDS ? PREF_COMMIT : n;
        bank[slot].w[i]=record->w[i];
    }
    return true;
}
static void test_preferences(void) {
    pref_values_t v={55,-12,{0,999},true}, got;
    memset(bank,0xff,sizeof bank);
    assert(pref_latest(bank,&got)==PREF_SLOTS);
    assert(pref_save(bank,v) && pref_save(bank,v) && programmed==1 && !erased);
    assert(pref_latest(bank,&got)==0 && got.level==55 && got.zone==-12 &&
           got.sound && !got.timers.calc && got.timers.clock==999);
    for (unsigned i=1;i<PREF_SLOTS;i++) {
        v.timers.calc=i;
        assert(pref_save(bank,v));
        assert(pref_latest(bank,&got)==i && got.timers.calc==i && !erased);
    }
    /* Failure at every programming point after erasing the inactive page. */
    v.sound=false;
    for (int n=0;n<PREF_WORDS;n++) {
        cut_after=n;
        assert(!pref_save(bank,v));
        assert(pref_latest(bank,&got)==PREF_SLOTS-1 && got.sound);
    }
    cut_after=-1;
    assert(pref_save(bank,v) && erased && pref_latest(bank,&got)==0 && !got.sound);
    for (unsigned i=0;i<PREF_WORDS;i++) {
        bank[0].w[i]^=1;
        assert(pref_latest(bank,&got)==PREF_SLOTS-1 && got.sound);
        bank[0].w[i]^=1;
    }
    memset(bank,0xff,sizeof bank);
    bank[0]=pref_make(v,UINT32_MAX);
    v.zone=14;
    assert(pref_save(bank,v) && pref_latest(bank,&got)==1 && got.zone==14);
    for (unsigned n=0;n<500;n++) {
        v.timers.clock=n;
        assert(pref_save(bank,v));
        assert(pref_latest(bank,&got)<PREF_SLOTS && got.timers.clock==n);
    }
    puts("PASS: Flash settings, duplicate saves, page rollover, 8 cut points, corruption, sequence wrap");
}
static void test_sound_pc(void) {
    assert(!key_sound);
    unsigned before=tones;
    press(KEY_2);
    assert(tones==before);
    hold_second();
    for(int i=0;i<4;i++) press(KEY_DIV);
    assert(menu.page==MENU_BEEP);
    press(KEY_ADD);
    assert(menu.sound && !key_sound && tones==before+1 && last_tone==KEY_TONE_MS);
    uint8_t f[13];
    menu_frame(f,&menu,0,ticks,false);
    assert(f[7]==0x7c && f[10]==0x73 && f[4]==0x54);
    press(KEY_CE);
    assert(!key_sound);
    hold_second();
    for(int i=0;i<4;i++) press(KEY_DIV);
    press(KEY_ADD);
    fail_save=true;
    press(KEY_EQ);
    assert(!key_sound && menu.save_error);
    fail_save=false;
    press(KEY_EQ);
    assert(key_sound && !menu.page);
    uint8_t d[40]={0},b[40]={0};
    before=tones;
    for (int i=0;i<6;i++) debounce_key(d,b,20,true);
    debounce_key(d,b,20,false);
    assert(tones==before);
    for (int i=0;i<80;i++) debounce_key(d,b,20,i<50);
    assert(tones==before+1);
    hold_second();
    for (int i=0;i<4;i++) press(KEY_DIV);
    press(KEY_SUB); press(KEY_EQ);
    assert(!key_sound && !last_tone);
    puts("PASS: key sound off, preview, cancellation, save failure and retry, debounce, held key and mute");

    keypad_set(false);
    clock_pc_step(false,true,false,false,false);
    assert(!keypad_on);
    clock_pc_step(true,false,false,false,false);
    clock_pc_step(true,true,false,true,false);
    clock_pc_step(true,true,true,false,false);
    clock_pc_step(true,true,false,false,true);
    assert(!keypad_on);
    clock_pc_step(true,true,false,false,false);
    assert(keypad_on && wait_release);
    d[20]=1;keypad_scan(d);assert(!keyboard_report[2]);
    d[20]=0;keypad_scan(d);
    d[20]=1;keypad_scan(d);assert(keyboard_report[2]);
    keypad_suspend();
    assert(!keypad_on && !keyboard_report[2]);
    clock_pc_step(true,true,false,false,false);
    assert(keypad_on);
    press(KEY_ON);
    keypad_suspend();
    clock_pc_step(true,true,false,false,false);
    assert(!keypad_on);
    clock_pc_step(true,false,false,false,false);
    clock_pc_step(true,true,false,false,false);
    assert(keypad_on);
    keypad_set(false);
    clock_pc_step(false,true,false,false,false);
    assert(!keypad_on);
    clock_pc_step(true,true,false,false,false);
    assert(keypad_on);
    keypad_set(false);
    puts("PASS: auto PC on USB configuration and clock entry, release guard, manual exit, suspend and reconnect");
#ifdef CLOCK_PC_DISPLAY
    clock_view=true;
    clock_pc_step(true,false,false,false,false);
    clock_pc_step(true,true,false,false,false);
    assert(keypad_on && !show_pc_indicator(clock_view));
    memset(d,0,sizeof d);
    keypad_scan(d);
    d[20]=1; keypad_scan(d);
    assert(keyboard_report[2] && !show_pc_indicator(clock_view));
    d[20]=0; keypad_scan(d);
    hold_second(); press(KEY_EQ);
    assert(!menu.page && keypad_on && !show_pc_indicator(clock_view));
    hold_second(); press(KEY_CE);
    assert(!menu.page && keypad_on && !show_pc_indicator(clock_view));
    keypad_suspend();
    clock_pc_step(true,true,false,false,false);
    assert(keypad_on && !show_pc_indicator(clock_view));
    press(KEY_ON);
    clock_pc_step(true,true,false,false,false);
    assert(!keypad_on && !show_pc_indicator(clock_view));
    keypad_set(true);
    assert(show_pc_indicator(true) && show_pc_indicator(false));
    keypad_set(false);
    clock_view=false;
    clock_pc_step(false,true,false,false,false);
    puts("PASS: clock stays visible with automatic USB keypad, input, menu save/cancel and resume, manual PC indicator");
#endif
}

#ifdef PC_MEDIA
static void test_pc_controls(void) {
    uint8_t keys[40]={0};
    keypad_set(true);
    keys[13]=keys[39]=1;
    keypad_scan(keys);
    assert(wait_release && !keyboard_report[2] && !media_report);
    memset(keys,0,sizeof keys);
    keypad_scan(keys);
    keyboard_leds=0;
    keys[20]=keys[15]=1; /* 1 and play/pause */
    keypad_scan(keys);
    assert(keyboard_report[2]==0x1e && media_report==2);
    keyboard_dirty=media_dirty=false;
    for (unsigned v=0;v<8;v++) {
        keyboard_leds=v;
        keypad_scan(keys);
        assert(!keyboard_dirty && !media_dirty && keyboard_report[2]==0x1e && media_report==2);
    }
    keys[20]=0;
    keypad_scan(keys);
    assert(!keyboard_report[2] && media_report==2);
    keys[20]=1;
    keypad_scan(keys);
    assert(keyboard_report[2]==0x59);
    hold_second();
    assert(!media_report && !keyboard_report[2] && media_dirty && keyboard_dirty);
    press(KEY_CE);
    keypad_scan(keys);
    assert(wait_release && !media_report && !keyboard_report[2]);
    memset(keys,0,sizeof keys);
    keypad_scan(keys);
    keys[8]=keys[37]=1;
    keypad_scan(keys);
    assert(media_report==16 && keyboard_report[2]==0x39);
    press(KEY_ON);
    assert(!keypad_on && !media_report && !keyboard_report[2] && !pc_lock_lights());
    keypad_set(true);
    memset(keys,0,sizeof keys);
    keypad_scan(keys);
    keys[28]=1; /* K35, M+ */
    keypad_scan(keys);
#ifdef LEGACY_VOLUME_KEYS
    assert(media_report==32);
#else
    assert(media_report==64);
#endif
    keypad_suspend();
    assert(!keypad_on && media_dirty && !media_report);
    keyboard_leds=0;
    puts("PASS: simultaneous keyboard and media, held keys, lock changes, release on menu, exit and suspend");
}
#endif

static void test_ram(void) {
    static uint8_t payload[RAM_BYTES],received[RAM_BYTES+1];
    uint32_t vector[]={RAM_STACK,RAM_BASE+65};
    for (unsigned i=0;i<RAM_BYTES;i++) payload[i]=(uint8_t)i;
    memcpy(payload,vector,sizeof vector);
    received[RAM_BYTES]=0x55;
    ram_transfer_t x={0};
    request_t begin={0xa5,RAM_BEGIN,20,0,0,{0x36303552,0x314d4152,RAM_BASE,RAM_BYTES,0}};
    begin.data[4]=crc32_bytes(payload,RAM_BYTES);
    request_t bad=begin;
    bad.data[3]++;
    assert(ram_request(&x,received,&bad,0)==FW_FORMAT);
    bad=begin;bad.data[2]=APP_BASE;
    assert(ram_request(&x,received,&bad,0)==FW_FORMAT);
    assert(ram_request(&x,received,&begin,0)==FW_OK);
    assert(ram_request(&x,received,&begin,0)==FW_BUSY);
    request_t r={0xa5,RAM_DATA,56,0,4,{0}};
    assert(ram_request(&x,received,&r,0)==FW_ORDER);
    r.offset=0;r.n=60;
    assert(ram_request(&x,received,&r,0)==FW_FORMAT);
    while(x.offset<RAM_BYTES) {
        r.offset=x.offset;
        r.n=RAM_BYTES-x.offset>56 ? 56 : RAM_BYTES-x.offset;
        memcpy(r.data,payload+r.offset,r.n);
        assert(ram_request(&x,received,&r,100)==FW_OK);
    }
    r.offset=RAM_BYTES;r.n=4;
    assert(ram_request(&x,received,&r,0)==FW_FORMAT && received[RAM_BYTES]==0x55);
    r.op=RAM_RUN;r.data[0]=begin.data[4];
    received[64]^=1;
    assert(ram_request(&x,received,&r,0)==FW_CHECK);
    received[64]^=1;
    received[4]^=1;
    assert(!ram_vectors(received,RAM_BYTES));
    received[4]^=1;
    received[0]^=8;
    assert(!ram_vectors(received,RAM_BYTES));
    received[0]^=8;
    assert(ram_request(&x,received,&r,200)==FW_OK && x.stage==RAM_PENDING && x.since==200);
    assert(!memcmp(payload,received,sizeof payload));
    puts("PASS: RAM 14 KiB transfer, offsets, bounds, CRC, stack, Thumb entry and launch acknowledgement");
}
