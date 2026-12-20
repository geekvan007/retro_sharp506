/* Debounced key events, including settings shared with the HID controller. */
#pragma once
static bool second_down;
static uint32_t second_since,repeat_due,last_menu_action;
static calc_key_t repeat_key;

#ifdef CALC_STATE
static bool change_state(unsigned slot,unsigned action) {
    if (!has_rom || low_battery || sleep_requested || enter_loader || state_transfer_busy()) return false;
    if (!state_store(STATE_FLASH,slot,action,&cpu)) return false;
    if (action==STATE_LOAD) {
        if (!state_restore(STATE_FLASH,&cpu)) return false;
        on_since=off_pressed=0;
        state_resumed();
    }
    return true;
}

static void menu_state_status(void) {
    const calc_record_t *last=has_rom ? state_latest(STATE_FLASH) : NULL;
    menu.state_mask=last ? last->mask : 0;
    menu.state_active=last ? last->active : 0;
    menu.state_slot=menu.state_active ? menu.state_active : 1;
    menu.state_action=STATE_NONE;
}
#endif

static void leave_menu(bool save) {
    if (save) {
#ifdef FLASH_PREFS
#ifdef CALC_STATE
        if (menu.page==MENU_STATE && menu.state_action) {
            if (!change_state(menu.state_slot,menu.state_action)) {
                menu.save_error=true;
                return;
            }
            menu_state_status();
        }
#endif
        if (!save_values(menu.level,menu.zone,menu.timeout,menu.sound)) {
            menu.waiting=false;
            menu.save_error=true;
            return;
        }
        if (menu.pc_edited && clock_view && configured) clock_pc_handled=true;
        if (menu.edited && rtc_ok) rtc_set(shifted_time(menu.local,-zone_hours));
#else
        brightness=menu.level;
        zone_hours=menu.zone;
        if (menu.edited && rtc_ok) rtc_set(shifted_time(menu.local,-zone_hours));
#ifdef USER_AUTO_OFF
        auto_off=menu.timeout;
#endif
        store_preferences();
#endif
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
    if (menu.page==MENU_KEYPAD) {
        menu.keyboard=delta>0 && configured && !usb_suspended;
#ifdef FLASH_PREFS
        menu.pc_edited=true;
#ifdef CALC_STATE
    } else if (menu.page==MENU_STATE) {
        menu.state_action=delta>0 ? STATE_SAVE : STATE_CLEAR;
#endif
    } else if (menu.page==MENU_BEEP) {
        menu.sound=delta>0;
        beep(menu.sound ? KEY_TONE_MS : 0);
#endif
    }
#ifdef USER_AUTO_OFF
    else if (timeout_page(menu.page)) menu_adjust(&menu,delta,0);
#endif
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
#ifdef FLASH_PREFS
    menu.save_error=false;
#endif
    repeat_key=KEY_NONE;
    if (id==KEY_CE || id==KEY_ON || id==KEY_OFF) {
        leave_menu(false);
        if (id==KEY_OFF) sleep_requested=true;
        return;
    }
    if (menu.waiting) return;
#ifdef CALC_STATE
    if (menu.page==MENU_STATE) {
        if (id==KEY_1 || id==KEY_2) {
            menu.state_slot=id==KEY_1 ? 1 : 2;
            menu.state_action=STATE_NONE;
            return;
        }
        if (id==KEY_RM) {
            menu.state_action=STATE_LOAD;
            return;
        }
    }
#endif
    if (id==KEY_2NDF || id==KEY_MUL || id==KEY_DIV) {
        menu_next(&menu,id==KEY_DIV);
    } else if (id==KEY_ADD || id==KEY_SUB) {
        adjust_setting(id);
#ifdef FLASH_PREFS
        if (menu.page==MENU_BEEP) return;
#ifdef CALC_STATE
        if (menu.page==MENU_STATE) return;
#endif
#endif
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
#ifdef USER_AUTO_OFF
    } else if (timeout_page(menu.page)) {
        timeout_digit(&menu,id);
#endif
    }
}

static void tap_second(void) {
    second_down=false;
    if (has_rom && !clock_view && !keypad_on) calc_second_function(&cpu);
}

static void key_event(calc_key_t id,bool pressed) {
    idle_since=ticks;
#ifdef FLASH_PREFS
    /* Play once on a debounced down edge. The +/- preview is handled separately. */
    if (pressed && id!=KEY_OFF && (menu.page ? menu.sound : key_sound) &&
        !(menu.page==MENU_BEEP && (id==KEY_ADD || id==KEY_SUB))) beep(KEY_TONE_MS);
#endif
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

/* The matrix needs eight consecutive 1 ms samples to report a transition. */
enum { DEBOUNCE_SAMPLES=8 };
static inline void debounce_key(uint8_t down[40],uint8_t debounce[40],unsigned k,bool pressed) {
    if (pressed==down[k]) { debounce[k]=0; return; }
    if (++debounce[k]<DEBOUNCE_SAMPLES) return;
    debounce[k]=0;
    down[k]=pressed;
    key_event(LI3301A_KEYMAP[k].id,pressed);
}

#ifdef KEEP_WAKE_RESULT
/* Only the STM32 slept. Consume the entire waking contact before it can
   unpause the ROM, generate ON/C or start the mode-switch hold timer. */
enum { ON_SLOT=9 }; /* K37, row 1, column 10 */
static uint8_t wake_release;
static inline void resume_matrix(bool calc_timeout,bool on_wake) {
    wake_release=calc_timeout && on_wake ? DEBOUNCE_SAMPLES : 0;
}
static inline bool wake_contact(unsigned slot,bool pressed) {
    if (slot!=ON_SLOT || !wake_release) return false;
    if (pressed) wake_release=DEBOUNCE_SAMPLES;
    else --wake_release;
    return true;
}
#endif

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
#ifdef FLASH_PREFS
        menu.sound=key_sound;
#ifdef CALC_STATE
        menu_state_status();
#endif
#endif
#ifdef USER_AUTO_OFF
        menu.timeout=auto_off;
#endif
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
#ifdef FLASH_PREFS
            unsigned level=brightness==BRIGHT_MAX ? BRIGHT_MIN : next_level(brightness,1);
            save_values(level,zone_hours,auto_off,key_sound);
#else
            brightness=brightness==BRIGHT_MAX ? BRIGHT_MIN : next_level(brightness,1);
            store_preferences();
#endif
            set_brightness();
        }
    }
}
