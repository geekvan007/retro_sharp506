/* Debounced key events, including settings shared with the HID controller. */
#pragma once
static bool second_down;
static uint32_t second_since,repeat_due,last_menu_action;
static calc_key_t repeat_key;

static void leave_menu(bool save) {
    if (save) {
        brightness=menu.level;
        zone_hours=menu.zone;
        if (menu.edited && rtc_ok) rtc_set(shifted_time(menu.local,-zone_hours));
        store_preferences();
    }
    bool keyboard=save ? menu.keyboard : keypad_on;
    menu=(settings_menu_t){0};
    repeat_key=KEY_NONE;
    second_down=false;
    keypad_set(keyboard && configured && !usb_suspended && !enter_loader);
    set_brightness();
    idle_since=ticks;
}

static void adjust_setting(calc_key_t id) {
    int delta=id==KEY_ADD ? 1 : -1;
    if (menu.page==MENU_KEYPAD) menu.keyboard=delta>0 && configured && !usb_suspended;
    else if (menu.page==MENU_LIGHT || rtc_ok) menu_adjust(&menu,delta,seconds());
    if (menu.page==MENU_LIGHT) set_brightness();
    last_menu_action=ticks;
}

static void menu_key(calc_key_t id,bool pressed) {
    if (!pressed) {
        if (id==repeat_key) repeat_key=KEY_NONE;
        return;
    }
    last_menu_action=ticks;
    repeat_key=KEY_NONE;
    if (id==KEY_CE || id==KEY_ON || id==KEY_OFF) {
        leave_menu(false);
        if (id==KEY_OFF) sleep_requested=true;
        return;
    }
    if (menu.waiting) return;
    if (id==KEY_2NDF || id==KEY_MUL || id==KEY_DIV) {
        menu_next(&menu,id==KEY_DIV);
    } else if (id==KEY_ADD || id==KEY_SUB) {
        adjust_setting(id);
        if (menu.page!=MENU_KEYPAD) {
            repeat_key=id;
            repeat_due=ticks+450;
        }
    } else if (id==KEY_EQ) {
        if (menu.page==MENU_SYNC) {
            menu.waiting=rtc_ok && configured && !usb_suspended;
            menu.no_pc=!menu.waiting;
            menu.sync_since=ticks;
        } else leave_menu(true);
    }
}

static void tap_second(void) {
    second_down=false;
    if (has_rom && !clock_view && !keypad_on) calc_second_function(&cpu);
}

static void key_event(calc_key_t id,bool pressed) {
    idle_since=ticks;
    if (menu.page) { menu_key(id,pressed); return; }
    if (id==KEY_2NDF) {
        if (pressed) { second_down=true; second_since=ticks; }
        else if (second_down) tap_second();
        return;
    }
    /* A second key before the threshold is a short 2F combination. */
    if (pressed && second_down) tap_second();
    if (id==KEY_K1) k1_since=pressed && clock_view && !keypad_on && configured ? ticks : 0;
    if (keypad_on) {
        if (!pressed) li3301a_set_key(&cpu,id,false);
        if (id==KEY_ON && pressed) { keypad_set(false); on_since=0; }
        if (id==KEY_OFF && pressed) sleep_requested=true;
        return;
    }
    if (id==KEY_OFF && pressed) {
        if (clock_view) sleep_requested=true;
        else off_pressed=ticks;
    }
    if (id==KEY_ON) on_since=pressed ? ticks : 0;
    if (!clock_view || !pressed || id==KEY_ON) li3301a_set_key(&cpu,id,pressed);
}

static void key_timers(void) {
    if (menu.page) {
        if (!configured || usb_suspended) menu.keyboard=false;
        if (menu.waiting && (elapsed(ticks,menu.sync_since,6000) || !configured || usb_suspended)) {
            menu.waiting=false;
            menu.no_pc=true;
        }
        if (repeat_key!=KEY_NONE && (int32_t)(ticks-repeat_due)>=0) {
            adjust_setting(repeat_key);
            repeat_due=ticks+(menu.page==MENU_ZONE ? 220u : 95u);
        }
        if (elapsed(ticks,last_menu_action,MENU_TIMEOUT)) leave_menu(false);
        return;
    }
    if (second_down && elapsed(ticks,second_since,HOLD_2F_MS) && !enter_loader) {
        second_down=false;
        menu_begin(&menu,brightness,zone_hours);
        menu.keyboard=keypad_on;
        keypad_set(keypad_on); /* Empty report. No host key events in the menu. */
        on_since=off_pressed=k1_since=0;
        last_menu_action=ticks;
        memset(cpu.key_held,0,sizeof cpu.key_held);
        set_brightness();
        return;
    }
    if (k1_since && elapsed(ticks,k1_since,1200)) {
        k1_since=0;
        if (configured && !usb_suspended && clock_view && !enter_loader && !on_since)
            keypad_set(true);
    }
    if (on_since && ticks-on_since>=1000) {
        on_since=0;
        if (has_rom) clock_view=!clock_view;
        else {
            brightness=brightness==BRIGHT_MAX ? BRIGHT_MIN : next_level(brightness,1);
            store_preferences();
            set_brightness();
        }
    }
}
