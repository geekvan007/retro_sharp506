/* Local settings are staged until '='. The RTC stores UTC seconds.
   All offsets are whole hours. The clock has no date or DST rules. */
#pragma once
#include "logic.h"

enum { ZONE_MIN=-12, ZONE_MAX=14, HOLD_2F_MS=1200, MENU_TIMEOUT=60000 };
enum { MENU_OFF, MENU_LIGHT, MENU_ZONE, MENU_HOUR, MENU_MINUTE, MENU_SECOND, MENU_SYNC, MENU_KEYPAD };
typedef struct {
    unsigned page, level;
    int zone;
    uint32_t local, sync_since;
    bool edited, waiting, no_pc, keyboard;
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
}
static inline uint32_t menu_time(const settings_menu_t *m,uint32_t utc) {
    return m->edited ? m->local : shifted_time(utc,m->zone);
}
static inline void menu_adjust(settings_menu_t *m,int delta,uint32_t utc) {
    if (m->page==MENU_LIGHT) {
        m->level=next_level(m->level,delta);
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
