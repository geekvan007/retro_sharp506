/* Version 1.2.11. Timers use active milliseconds, independent of RTC settings. */
#pragma once
#include "logic.h"
enum { AUTO_OFF_DEFAULT=2, AUTO_OFF_MAX=999 };
typedef struct { uint16_t calc, clock; } auto_off_t;

static inline bool idle_timeout(auto_off_t value, bool clock_view, bool vbus,
                                uint32_t now, uint32_t since) {
    unsigned minutes=clock_view ? value.clock : value.calc;
    return !vbus && minutes && elapsed(now,since,60000u*minutes);
}

/* Separate tagged words with complements. Empty or damaged backup
   registers fall back to 2 min, never to an unintentional 'Never'. */
static inline uint16_t timeout_word(unsigned minutes) {
    return 0xb400u | minutes;
}
static inline uint16_t timeout_read(uint16_t word,uint16_t check) {
    unsigned n=word&1023u;
    return ((word^check)==0xffffu && (word&0xfc00u)==0xb400u && n<=AUTO_OFF_MAX)
        ? n : AUTO_OFF_DEFAULT;
}

/* Exactly two decimal minute values, calculator first. Validate both
   fields before committing either. Zero disables only that timer. */
static inline bool parse_auto_off(const char *s,auto_off_t *out) {
    unsigned values[2]={0};
    for (unsigned i=0;i<2;i++) {
        unsigned digits=0;
        while (*s>='0' && *s<='9') {
            if (++digits>3) return false;
            values[i]=values[i]*10u+(*s++-'0');
        }
        if (!digits || values[i]>AUTO_OFF_MAX || *s!=(i?'\0':' ')) return false;
        if (!i) ++s;
    }
    *out=(auto_off_t){values[0],values[1]};
    return true;
}
