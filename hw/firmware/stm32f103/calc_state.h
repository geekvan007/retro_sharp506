/* Both slots fit in a single 1 KiB page. Alternate pages when changing
   either slot or the boot selection, keeping the prior page until commit. */
#pragma once
#include <stddef.h>
#include "preferences.h"

#define CALC_ROM_CRC 0xb88af670u
enum { STATE_BASE=PREF_BASE-2*PAGE_BYTES, STATE_SEAL=0x5302,
       STATE_CORE=offsetof(li3301a_machine_t,key_held) };
/* Format 2 is the little-endian, pointer-free hardware prefix through x28_cols.
   Bump STATE_SEAL on any change in layout or instruction semantics. Don't save
   physical contacts, factory test pins, USB state or simulator controls. */
_Static_assert(STATE_CORE==374 && offsetof(li3301a_machine_t,ram)==10 &&
               offsetof(li3301a_machine_t,hist_stack)==280 &&
               offsetof(li3301a_machine_t,lcd)==304,"Review calculator state format");
typedef struct {
    uint8_t core[STATE_CORE];
    uint16_t capture;
    uint8_t cycles[8];
} calc_slot_t;
typedef struct {
    uint16_t seal;
    uint8_t mask,active; /* bit 0/1 occupied, boot slot 1/2 or zero when empty */
    uint32_t seq,rom;
    calc_slot_t slots[2];
    uint32_t crc;
} calc_record_t;
typedef union {
    calc_record_t record;
    uint16_t words[sizeof(calc_record_t)/2];
} calc_image_t;
typedef union { calc_image_t image; uint8_t bytes[PAGE_BYTES]; } calc_page_t;
_Static_assert(sizeof(calc_record_t)==784 && sizeof(calc_page_t)==PAGE_BYTES,"state page layout");

static bool state_program(unsigned page,const calc_image_t *image);
static bool state_valid(const calc_record_t *r) {
    if (r->seal!=STATE_SEAL || r->rom!=CALC_ROM_CRC || r->mask>3 ||
        r->crc!=crc32_bytes(r,offsetof(calc_record_t,crc))) return false;
    if (!r->mask) return r->active==0;
    if (!r->active || r->active>2 || !(r->mask & (1u<<(r->active-1)))) return false;
    for (unsigned i=0;i<2;i++) {
        if (!(r->mask & (1u<<i))) continue;
        const uint8_t *p=r->slots[i].core;
        if (p[offsetof(li3301a_machine_t,run)]!=1 ||
            p[offsetof(li3301a_machine_t,rom_row)]>=32 ||
            p[offsetof(li3301a_machine_t,rom_col)]>=128 ||
            p[offsetof(li3301a_machine_t,ctx_flag)]>CTX_SPEC_WRITE) return false;
    }
    return true;
}
static const calc_record_t *state_latest(const calc_page_t pages[2]) {
    const calc_record_t *a=&pages[0].image.record,*b=&pages[1].image.record;
    if (!state_valid(a)) return state_valid(b) ? b : NULL;
    return state_valid(b) && (int32_t)(b->seq-a->seq)>0 ? b : a;
}
/* Called on cold boot or explicit load. Stop wake retains the live machine. */
static bool state_restore(const calc_page_t pages[2],li3301a_machine_t *m) {
    const calc_record_t *last=state_latest(pages);
    if (!last || !last->active) return false;
    const calc_slot_t *s=&last->slots[last->active-1];
    memset(m,0,sizeof *m);
    memcpy(m,s->core,STATE_CORE);
    m->capture=s->capture;
    memcpy(&m->cycles,s->cycles,sizeof m->cycles);
    m->key_z=li3301a_sample_key_z(m);
    return true;
}
static bool state_store(const calc_page_t pages[2],unsigned slot,unsigned action,
                        const li3301a_machine_t *m) {
    if (slot<1 || slot>2) return false;
    const calc_record_t *last=state_latest(pages);
    unsigned bit=1u<<(slot-1);
    if (action!=STATE_SAVE && (!last || !(last->mask & bit))) return false;
    /* Only the foreground calls this. Keep the copy off the 2 KiB stack. */
    static calc_image_t next;
    calc_record_t *r=&next.record;
    if (last) memcpy(r,last,sizeof *r);
    else memset(r,0,sizeof *r);
    calc_slot_t *s=&r->slots[slot-1];
    if (action==STATE_CLEAR) {
        memset(s,0,sizeof *s);
        r->mask&=~bit;
        r->active=r->mask ? 3-slot : 0;
    } else if (action==STATE_LOAD) {
        if (r->active==slot) return true;
        r->active=slot;
    } else if (action==STATE_SAVE) {
        if (!m->run || !m->cycles || m->ate_col1_noe) return false;
        for (unsigned c=0;c<10;c++) for (unsigned k=0;k<4;k++)
            if (m->key_held[c][k]) return false;
        if (r->active==slot) {
            unsigned i=0;
            while (i<STATE_CORE && s->core[i]==((const uint8_t *)m)[i]) i++;
            if (i==STATE_CORE) return true;
        }
        r->mask|=bit;
        r->active=slot;
        memcpy(s->core,m,STATE_CORE);
        s->capture=m->capture;
        memcpy(s->cycles,&m->cycles,sizeof m->cycles);
    } else return false;
    r->seal=STATE_SEAL;
    r->rom=CALC_ROM_CRC;
    r->seq=last ? last->seq+1 : 1;
    r->crc=crc32_bytes(r,offsetof(calc_record_t,crc));
    unsigned target=last==&pages[0].image.record ? 1 : 0;
    if (!state_program(target,&next)) return false;
    const calc_record_t *stored=&pages[target].image.record;
    return state_valid(stored) && stored->crc==r->crc;
}
