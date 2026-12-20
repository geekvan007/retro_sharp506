/* Two 1 KiB pages below the ROM. One sealed record per changed setting group.
   Bytes 0..3 sequence, 4..9 values, 10..11 format and sound, 12..15 CRC.
   Program the format halfword last so a torn write cannot claim a slot. */
#pragma once
#include "settings.h"
#include "image.h"

enum { PREF_BASE=FLASH_END-4096-2*PAGE_BYTES, PREF_FORMAT=0x506a,
       PREF_COMMIT=5, PREF_WORDS=8, PREF_PAGE=PAGE_BYTES/(2*PREF_WORDS),
       PREF_SLOTS=2*PREF_PAGE };
typedef struct { uint16_t w[PREF_WORDS]; } pref_record_t;
_Static_assert(sizeof(pref_record_t)*PREF_PAGE==PAGE_BYTES,"preference slot size");
typedef struct { unsigned level; int zone; auto_off_t timers; bool sound; } pref_values_t;
static bool pref_program(unsigned index,bool erase,const pref_record_t *record);

static uint32_t pref_sequence(const pref_record_t *p) {
    return p->w[0] | ((uint32_t)p->w[1]<<16);
}
static pref_record_t pref_make(pref_values_t v,uint32_t seq) {
    pref_record_t p={{(uint16_t)seq,(uint16_t)(seq>>16),preference_word(v.level,v.zone),
        v.timers.calc,v.timers.clock,PREF_FORMAT|v.sound}};
    uint32_t crc=crc32_bytes(&p,12);
    p.w[6]=(uint16_t)crc;
    p.w[7]=(uint16_t)(crc>>16);
    return p;
}
static bool pref_decode(const pref_record_t *p,pref_values_t *v) {
    uint32_t crc=p->w[6] | ((uint32_t)p->w[7]<<16);
    if ((p->w[PREF_COMMIT]&0xfffe)!=PREF_FORMAT ||
        crc!=crc32_bytes(p,12) || p->w[3]>AUTO_OFF_MAX || p->w[4]>AUTO_OFF_MAX ||
        !decode_preferences(p->w[2],(uint16_t)~p->w[2],&v->level,&v->zone)) return false;
    v->timers=(auto_off_t){p->w[3],p->w[4]};
    v->sound=p->w[PREF_COMMIT]&1;
    return true;
}
static bool pref_empty(const pref_record_t *p) {
    for (unsigned i=0;i<PREF_WORDS;i++) if (p->w[i]!=0xffffu) return false;
    return true;
}
static unsigned pref_latest(const pref_record_t *bank,pref_values_t *out) {
    unsigned last=PREF_SLOTS;
    for (unsigned i=0;i<PREF_SLOTS;i++) {
        pref_values_t v;
        if (!pref_decode(&bank[i],&v)) continue;
        if (last==PREF_SLOTS || (int32_t)(pref_sequence(&bank[i])-pref_sequence(&bank[last]))>0) {
            *out=v;
            last=i;
        }
    }
    return last;
}
static bool pref_save(const pref_record_t *bank,pref_values_t v) {
    pref_values_t old;
    unsigned last=pref_latest(bank,&old), slot=0;
    uint32_t seq=1;
    if (last!=PREF_SLOTS) {
        if (old.level==v.level && old.zone==v.zone && old.timers.calc==v.timers.calc &&
            old.timers.clock==v.timers.clock && old.sound==v.sound) return true;
        seq=pref_sequence(&bank[last])+1;
        unsigned page=last/PREF_PAGE;
        for (slot=last+1;slot<(page+1)*PREF_PAGE;slot++)
            if (pref_empty(&bank[slot])) break;
        /* The most recent valid record remains on the other page during erase. */
        if (slot==(page+1)*PREF_PAGE) slot=(1u-page)*PREF_PAGE;
    }
    pref_record_t next=pref_make(v,seq);
    bool erase=false;
    if (slot%PREF_PAGE==0) {
        for (unsigned i=slot;i<slot+PREF_PAGE;i++)
            if (!pref_empty(&bank[i])) { erase=true; break; }
    }
    return pref_program(slot,erase,&next);
}
