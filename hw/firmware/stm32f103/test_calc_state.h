/* Native tests use the same record format, validation, menu and ROM as the board. */
#pragma once
static int state_cut=-1;
static unsigned state_writes;
static bool state_program(unsigned page,const calc_image_t *image) {
    assert(page<2);
    calc_image_t *dst=&state_pages[page].image;
    memset(&state_pages[page],0xff,PAGE_BYTES);
    state_writes++;
    const unsigned count=sizeof *image/2;
    for (unsigned i=1;i<=count;i++) {
        if (state_cut==0) return false;
        if (state_cut>0) --state_cut;
        dst->words[i%count]=image->words[i%count];
    }
    return true;
}

static bool state_saved(void) {
    const calc_record_t *r=state_latest(state_pages);
    return r && r->mask;
}
static void test_state_pages(void) {
    assert(STATE_BASE==0x0800e000u && PREF_BASE==0x0800e800u);
    memset(state_pages,0xff,sizeof state_pages);
    li3301a_machine_t a={0},b={0};
    li3301a_reset_at(&a,0,127,15);
    assert(!state_restore(state_pages,&a) && !state_store(state_pages,1,STATE_SAVE,&a));
    a.cycles=1024;
    a.ram[17][5]=3;
    assert(state_store(state_pages,1,STATE_SAVE,&a) && state_store(state_pages,1,STATE_SAVE,&a) && state_writes==1);
    b=a;
    b.ram[17][5]=8;
    for (int cut=0;cut<(int)sizeof(calc_image_t)/2;cut++) {
        state_cut=cut;
        assert(!state_store(state_pages,1,STATE_SAVE,&b));
        assert(state_restore(state_pages,&a) && a.ram[17][5]==3);
    }
    state_cut=-1;
    assert(state_store(state_pages,1,STATE_SAVE,&b));
    calc_record_t *r=&state_pages[1].image.record;
    for (unsigned i=0;i<sizeof *r;i++) {
        state_pages[1].bytes[i]^=1;
        assert(state_restore(state_pages,&a) && a.ram[17][5]==3);
        state_pages[1].bytes[i]^=1;
    }
    assert(state_restore(state_pages,&a) && a.ram[17][5]==8);
    r->rom^=1;
    r->crc=crc32_bytes(r,offsetof(calc_record_t,crc));
    assert(state_restore(state_pages,&a) && a.ram[17][5]==3);
    state_pages[0].image.record.seq=UINT32_MAX;
    r=&state_pages[0].image.record;
    r->crc=crc32_bytes(r,offsetof(calc_record_t,crc));
    assert(state_store(state_pages,1,STATE_SAVE,&b) && state_latest(state_pages)->seq==0);
    state_cut=19;
    assert(!state_store(state_pages,1,STATE_CLEAR,&a) && state_restore(state_pages,&a) && a.ram[17][5]==8);
    state_cut=-1;
    assert(state_store(state_pages,1,STATE_CLEAR,&a) && !state_saved());
    unsigned writes_before=state_writes;
    assert(!state_store(state_pages,1,STATE_CLEAR,&a) && state_writes==writes_before);
    b=a;
    assert(!state_restore(state_pages,&b) && !memcmp(&a,&b,sizeof a));
    puts("PASS: calculator state, 392 interrupted writes, 784 corrupt bytes, wrong ROM, duplicates, sequence wrap and clear");
}

static void state_menu(void) {
    hold_second();
    for (int i=0;i<5;i++) press(KEY_DIV);
    assert(menu.page==MENU_STATE && !menu.state_action);
}
static void state_restart(void) {
    memset(&cpu,0,sizeof cpu);
    li3301a_reset_at(&cpu,0,127,15);
    assert(state_restore(state_pages,&cpu));
    assert(cpu.key_z==15 && !cpu.ate_col1_noe && cpu.run);
}
static void state_input(calc_power_t *p,calc_key_t k) {
    calc_press(p,&cpu,k);
    settle_calc(p,&cpu,500);
}
static void test_state_rom(void) {
    assert(crc32_bytes(LI3301A_ROM,4096)==CALC_ROM_CRC);
    memset(state_pages,0xff,sizeof state_pages);
    has_rom=true;clock_view=false;sleep_requested=false;
    keypad_set(false);
    calc_power_t p={0};
    memset(&cpu,0,sizeof cpu);
    li3301a_reset_at(&cpu,0,127,15);
    settle_calc(&p,&cpu,500);
    state_input(&p,KEY_1);state_input(&p,KEY_2);state_input(&p,KEY_ADD);
    li3301a_machine_t pending=cpu;
    state_menu();press(KEY_ADD);press(KEY_CE);
    assert(!state_saved());
    state_menu();press(KEY_ADD);press(KEY_MUL);press(KEY_EQ);
    assert(!state_saved());
    state_menu();press(KEY_ADD);
    uint8_t display[13];
    menu_frame(display,&menu,utc,ticks,false);
    assert(display[7]==0x6d && display[2]==0x6d && display[5]==0x79);
    low_battery=true;press(KEY_EQ);
    assert(menu.save_error && !state_saved());
    low_battery=false;press(KEY_EQ);
    assert(!menu.page && state_saved());
    for (unsigned i=0;i<2;i++) {
        state_restart();
        assert(!memcmp(&cpu,&pending,STATE_CORE) && cpu.cycles==pending.cycles);
        p=(calc_power_t){0};
        settle_calc(&p,&cpu,500);
        state_input(&p,KEY_3);state_input(&p,KEY_EQ);
        assert(cpu.lcd.pos_bytes[4]==0x06 && cpu.lcd.pos_bytes[5]==0xed);
        state_input(&p,KEY_ADD);state_input(&p,KEY_4);state_input(&p,KEY_EQ);
        assert(cpu.lcd.pos_bytes[4]==0x06 && cpu.lcd.pos_bytes[5]==0xef);
    }
    puts("PASS: StAt menu, cancel, low battery retry, cold boot twice at 12 +, 3 = 15 then + 4 = 19");
    state_input(&p,KEY_X_TO_M);
    state_input(&p,KEY_DRG);
    state_input(&p,KEY_CE);
    uint8_t angle=cpu.angle_flag;
    assert(change_state(1,STATE_SAVE));
    state_restart();
    p=(calc_power_t){0};
    settle_calc(&p,&cpu,500);
    state_input(&p,KEY_RM);
    assert(cpu.lcd.pos_bytes[4]==0x06 && cpu.lcd.pos_bytes[5]==0xef && cpu.angle_flag==angle);
    state_input(&p,KEY_2NDF);
    assert(change_state(1,STATE_SAVE));
    state_restart();
    p=(calc_power_t){0};
    settle_calc(&p,&cpu,500);
    state_input(&p,KEY_EXP);
    assert(cpu.lcd.pos_bytes[8]==0xcf && cpu.lcd.pos_bytes[9]==0x06);
    li3301a_set_key(&cpu,KEY_4,true);
    assert(!change_state(1,STATE_SAVE));
    li3301a_set_key(&cpu,KEY_4,false);
    transfer_busy=true;assert(!change_state(1,STATE_SAVE));transfer_busy=false;
    enter_loader=true;assert(!change_state(1,STATE_SAVE));enter_loader=false;
    has_rom=false;assert(!change_state(1,STATE_SAVE));has_rom=true;
    /* Slot 1 still contains the 2ndF prefix. Explicitly replace it with pi. */
    state_menu();assert(menu.state_mask==1 && menu.state_active==1);
    press(KEY_1);press(KEY_ADD);press(KEY_EQ);
    assert(!menu.page);
    state_menu();
    press(KEY_2);press(KEY_RM);press(KEY_EQ);
    assert(menu.save_error && menu.page==MENU_STATE);
    press(KEY_CE);
    state_input(&p,KEY_ON);
    state_input(&p,KEY_7); /* The calculator ROM also lights the upper-left bar of 7. */
    assert(cpu.lcd.pos_bytes[5]==0xa7);
    state_menu();press(KEY_2);press(KEY_ADD);press(KEY_EQ);
    assert(!menu.page && state_latest(state_pages)->mask==3 && state_latest(state_pages)->active==2);
    state_restart();
    assert(cpu.lcd.pos_bytes[5]==0xa7);
    state_cut=250;
    assert(!change_state(1,STATE_SAVE));
    assert(state_latest(state_pages)->active==2 && state_latest(state_pages)->mask==3);
    state_cut=-1;
    state_menu();press(KEY_1);press(KEY_RM);press(KEY_EQ);
    assert(!menu.page && cpu.lcd.pos_bytes[8]==0xcf && cpu.lcd.pos_bytes[9]==0x06);
    state_restart();assert(cpu.lcd.pos_bytes[8]==0xcf && cpu.lcd.pos_bytes[9]==0x06);
    state_menu();press(KEY_2);press(KEY_RM);press(KEY_EQ);
    assert(cpu.lcd.pos_bytes[5]==0xa7);
    unsigned before=state_writes;
    assert(change_state(2,STATE_LOAD) && before==state_writes);
    assert(!change_state(0,STATE_SAVE) && !change_state(3,STATE_LOAD));
    state_menu();press(KEY_2);press(KEY_SUB);press(KEY_EQ);
    assert(cpu.lcd.pos_bytes[5]==0xa7 && state_latest(state_pages)->active==1);
    state_restart();assert(cpu.lcd.pos_bytes[8]==0xcf && cpu.lcd.pos_bytes[9]==0x06);
    puts("PASS: two slots, power cut during overwrite, RM load, boot selection, clear with fallback");
    state_menu();
    press(KEY_SUB);press(KEY_CE);assert(state_saved());
    state_menu();press(KEY_SUB);press(KEY_EQ);
    assert(!menu.page && !state_saved());
    puts("PASS: calculator memory recall, angle, 2ndF, held keys, concurrent transfers, clear without replacing live calculation");
}
