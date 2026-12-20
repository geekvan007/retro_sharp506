/* Local settings are staged until '='. The RTC stores UTC seconds.
   All offsets are whole hours. The clock has no date or DST rules. */
#pragma once
#include "logic.h"

#ifdef FLASH_PREFS
enum { KEY_TONE_MS=18 };
#ifdef CALC_STATE
enum { STATE_NONE, STATE_SAVE, STATE_LOAD, STATE_CLEAR };
#endif
#endif
enum { ZONE_MIN=-12, ZONE_MAX=14, HOLD_2F_MS=1200, MENU_TIMEOUT=60000 };
enum { MENU_OFF, MENU_LIGHT, MENU_ZONE, MENU_HOUR, MENU_MINUTE, MENU_SECOND, MENU_SYNC,
#ifdef USER_AUTO_OFF
#ifdef FLASH_PREFS
#ifdef CALC_STATE
       MENU_STATE,
#endif
       MENU_BEEP,
#endif
       MENU_CALC_OFF, MENU_CLOCK_OFF,
#endif
       MENU_KEYPAD };
#ifdef USER_AUTO_OFF
#include "auto_off.h"
#endif
typedef struct {
    unsigned page, level;
    int zone;
    uint32_t local, sync_since;
    bool edited, waiting, no_pc, keyboard;
#ifdef FLASH_PREFS
    bool sound, pc_edited, save_error;
#ifdef CALC_STATE
    uint8_t state_slot, state_action, state_mask, state_active;
#endif
#endif
#ifdef USER_AUTO_OFF
    auto_off_t timeout;
    uint8_t entered;
#endif
} settings_menu_t;

static inline uint32_t shifted_time(uint32_t sec, int hours) {
    return ((int32_t)(sec%86400)+86400+hours*3600)%86400;
}
static inline bool parse_zone(const char *s, int *out) {
    if ((*s!='+' && *s!='-') || s[1]<'0' || s[1]>'9' ||
        s[2]<'0' || s[2]>'9' || s[3]) return false;
    int zone=((s[1]-'0')*10+s[2]-'0')*(*s=='-' ? -1 : 1);
    if (zone<ZONE_MIN || zone>ZONE_MAX) return false;
    *out=zone;
    return true;
}
static inline bool parse_sync(const char *s, uint32_t *local, int *zone) {
    char value[9];
    for (int i=0;i<8;i++) {
        if (!s[i]) return false;
        value[i]=s[i];
    }
    value[8]=0;
    return s[8]==' ' && parse_time(value,local) && parse_zone(s+9,zone);
}
static inline uint16_t preference_word(unsigned level, int zone) {
    return 0xa000u | ((unsigned)(zone-ZONE_MIN)<<7) | level;
}
static inline bool decode_preferences(uint16_t word,uint16_t check,unsigned *level,int *zone) {
    unsigned brightness=word&127;
    int offset=((word>>7)&31)+ZONE_MIN;
    if ((word^check)!=0xffffu || (word&0xf000u)!=0xa000u ||
        brightness>100 || offset>ZONE_MAX) return false;
    *level=visible_level(brightness); /* also migrate previously saved 0..4 */
    *zone=offset;
    return true;
}
static inline void menu_begin(settings_menu_t *m,unsigned level,int zone) {
    *m=(settings_menu_t){.page=MENU_LIGHT,.level=visible_level(level),.zone=zone};
}
static inline void menu_next(settings_menu_t *m, bool reverse) {
    if (reverse) m->page=m->page==MENU_LIGHT ? MENU_KEYPAD : m->page-1;
    else m->page=m->page==MENU_KEYPAD ? MENU_LIGHT : m->page+1;
    m->no_pc=false;
#ifdef CALC_STATE
    m->state_action=0;
#endif
#ifdef USER_AUTO_OFF
    m->entered=0;
#endif
}
#ifdef USER_AUTO_OFF
static inline bool timeout_page(unsigned page) {
    return page==MENU_CALC_OFF || page==MENU_CLOCK_OFF;
}
static inline uint16_t *menu_minutes(settings_menu_t *m) {
    return m->page==MENU_CLOCK_OFF ? &m->timeout.clock : &m->timeout.calc;
}
static inline void timeout_digit(settings_menu_t *m,calc_key_t key) {
    static const calc_key_t keys[]={KEY_0,KEY_1,KEY_2,KEY_3,KEY_4,KEY_5,KEY_6,KEY_7,KEY_8,KEY_9};
    for (unsigned digit=0;digit<10;digit++) if (keys[digit]==key) {
        uint16_t *v=menu_minutes(m);
        if (m->entered==3) m->entered=0;
        *v=(m->entered ? 10u * *v : 0u)+digit;
        ++m->entered;
        return;
    }
}
#endif
static inline uint32_t menu_time(const settings_menu_t *m,uint32_t utc) {
    return m->edited ? m->local : shifted_time(utc,m->zone);
}
static inline void menu_adjust(settings_menu_t *m,int delta,uint32_t utc) {
    if (m->page==MENU_LIGHT) {
        m->level=next_level(m->level,delta);
#ifdef USER_AUTO_OFF
    } else if (timeout_page(m->page)) {
        uint16_t *minutes=menu_minutes(m);
        if ((delta<0 && *minutes) || (delta>0 && *minutes<AUTO_OFF_MAX)) *minutes+=delta;
        m->entered=0;
#endif
    } else if (m->page==MENU_ZONE) {
        m->zone+=delta;
        if (m->zone>ZONE_MAX) m->zone=ZONE_MIN;
        if (m->zone<ZONE_MIN) m->zone=ZONE_MAX;
    } else if (m->page>=MENU_HOUR && m->page<=MENU_SECOND) {
        int unit=m->page==MENU_HOUR ? 3600 : m->page==MENU_MINUTE ? 60 : 1;
        int max=m->page==MENU_HOUR ? 24 : 60;
        int local=(int)menu_time(m,utc);
        int field=local/unit%max;
        m->local=local+(((field+delta+max)%max)-field)*unit;
        m->edited=true;
    }
}

static inline void menu_frame(uint8_t out[13],const settings_menu_t *m,
                              uint32_t utc,uint32_t now,bool rtc_ok) {
    memset(out,0,13);
    const uint8_t *digits=LI3301A_GLYPHS;
#ifdef FLASH_PREFS
    if (m->save_error) {
        out[10]=0x79; out[11]=out[0]=0x50; /* Err */
        return;
    }
#ifdef CALC_STATE
    if (m->page==MENU_STATE) {
        out[7]=0x6d; out[8]=out[10]=0x78; out[9]=0x77; /* StAt */
        out[0]=digits[m->state_slot];
        if (m->state_action==STATE_SAVE) {
            out[2]=0x6d; out[3]=0x77; out[4]=0x3e; out[5]=0x79; /* SAVE */
        } else if (m->state_action==STATE_LOAD) {
            out[2]=0x38; out[3]=0x5c; out[4]=0x77; out[5]=0x5e; /* LoAd */
        } else if (m->state_action==STATE_CLEAR) {
            out[3]=0x39; out[4]=0x38; out[5]=0x50; /* CLr */
        } else if (m->state_active==m->state_slot) {
            out[2]=0x77; out[3]=0x3e; out[4]=0x78; out[5]=0x5c; /* Auto */
        } else {
            out[3]=0x3f;
            if (m->state_mask & (1u<<(m->state_slot-1))) out[4]=0x54;
            else out[4]=out[5]=0x71;
        }
        return;
    }
#endif
    if (m->page==MENU_BEEP) {
        out[7]=0x7c; out[8]=out[9]=0x79; out[10]=0x73; /* bEEP */
        out[3]=0x3f;
        if (m->sound) out[4]=0x54;
        else out[4]=out[5]=0x71;
        return;
    }
#endif
    if (m->page==MENU_LIGHT) {
        out[7]=0x7c; out[8]=0x50; /* br */
        if (m->level==100) out[3]=digits[1];
        if (m->level>=10) out[4]=digits[m->level/10%10];
        out[5]=digits[m->level%10];
    } else if (m->page==MENU_KEYPAD) {
        /* Center PC On / PC OFF across the 11 -> 0 display wrap. */
        out[9]=0x73; out[10]=0x39; /* PC */
        out[0]=0x3f;
        if (m->keyboard) out[1]=0x54; /* lowercase n on seven segments */
        else out[1]=out[2]=0x71;
#ifdef USER_AUTO_OFF
    } else if (timeout_page(m->page)) {
        bool clock=m->page==MENU_CLOCK_OFF;
        unsigned n=clock ? m->timeout.clock : m->timeout.calc;
        /* CALC / CLoC on the first four available digits. */
        out[7]=out[10]=0x39;
        out[8]=clock ? 0x38 : 0x77;
        out[9]=clock ? 0x5c : 0x38;
        if (!n) {
            out[3]=0x3f; out[4]=out[5]=0x71;
        } else {
            if (n>=100) out[3]=digits[n/100];
            if (n>=10) out[4]=digits[n/10%10];
            out[5]=digits[n%10];
        }
#endif
    } else if (!rtc_ok) {
        out[7]=0x50; out[8]=0x78; out[9]=0x39; /* rtC -- */
        out[4]=out[5]=0x40;
    } else if (m->page==MENU_ZONE) {
        out[7]=0x3e; out[8]=0x78; out[9]=0x39; /* UtC */
        int n=m->zone;
        if (n<0) { n=-n; out[3]=0x40; }
        out[4]=digits[n/10]; out[5]=digits[n%10];
    } else if (m->page==MENU_SYNC) {
        if (m->no_pc) {
            out[7]=0x54; out[8]=0x5c; out[4]=0x73; out[5]=0x39; /* no PC */
        } else {
            out[10]=0x6d; out[11]=0x6e; out[0]=0x54; out[1]=0x39; /* SYnC */
            if (m->waiting) out[3+(now/250)%3]=0x80;
        }
    } else {
        time_frame(out,menu_time(m,utc),digits);
        /* The selected pair blinks. Hours, minutes and seconds wrap separately. */
        if (now%800>=560) {
            const uint8_t *pair=clock_digits[m->page-MENU_HOUR];
            out[pair[0]]=out[pair[1]]=0;
        }
    }
}

/* Delay delivery until release so a long press cannot arm a ROM function.
   A short pulse of 512 ROM cycles spans a full matrix scan. */
static inline void calc_second_function(li3301a_machine_t *m) {
    calc_wake(m);
    li3301a_set_key(m,KEY_2NDF,true);
    for (unsigned i=0;i<512 && m->run;i++) li3301a_step_autonomous(m);
    li3301a_set_key(m,KEY_2NDF,false);
}
