/* LI3301A Pure Hardware Cycle-by-Cycle ROM Emulator Core
 * ZERO <math.h>, ZERO li3301a_cordic.h, ZERO floating-point/functional math emulation!
 * Every cycle fetches from the real 4,096-byte LI3301A_ROM[32][128], executes through the
 * extracted HistoryFetch address generator (coherent X16_before_X11 + 48-bit 4x12-bit call stack),
 * 111-MOS 4-bit adder, borrow-skip receiver, 4-bit RAM nibbles, X28/Z[3:0] 40-key physical matrix,
 * 24-bit B/Q segment shift register, 4-bit COM register, and 28-pin (4 COM x 24 SEG) physical LCD
 * decoder (LI3301A_BOARD_WIRING[13][8]).
 * Includes all 28 independently verified cycle-by-cycle physical MOS/ROM traces (7,439 captures).
 */
#ifndef LI3301A_CORE_H
#define LI3301A_CORE_H

#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "li3301a_hw_tables.h"
#include "li3301a_board.h"

/* External runtime-loaded 4,096-byte (32 rows x 128 cols) LI3301A ROM buffer */
static uint8_t  LI3301A_ROM[32][128];
static uint32_t LI3301A_ROM_CRC32 = 0u;
static bool     LI3301A_ROM_LOADED = false;

static inline uint32_t li3301a_crc32(const uint8_t *data, size_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; i++) {
        crc ^= (uint32_t)data[i];
        for (int b = 0; b < 8; b++) {
            crc = (crc >> 1) ^ (0xEDB88320u & (uint32_t)(-(int32_t)(crc & 1u)));
        }
    }
    return ~crc;
}

/* Load external 4,096-byte ROM from raw binary (.rom/.bin) or ASCII hex (.hex) */
static inline bool li3301a_load_rom_file(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0 || sz > 262144) { fclose(f); return false; }

    uint8_t flat[4096];
    bool ok = false;
    if (sz == 4096) {
        ok = (fread(flat, 1, 4096, f) == 4096);
    } else {
        /* Try ASCII hex format (4,096 hex byte tokens, e.g. li3301a_rom.hex) */
        char *buf = (char *)malloc((size_t)sz + 1);
        if (buf) {
            size_t nr = fread(buf, 1, (size_t)sz, f);
            buf[nr] = '\0';
            int cnt = 0;
            char *p = buf;
            while (*p && cnt < 4096) {
                while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n' || *p == ',') p++;
                if (!*p) break;
                char *end = NULL;
                unsigned long v = strtoul(p, &end, 16);
                if (end == p || v > 0xFFul) break;
                flat[cnt++] = (uint8_t)v;
                p = end;
            }
            free(buf);
            ok = (cnt == 4096);
        }
    }
    fclose(f);
    if (!ok) return false;

    memcpy(LI3301A_ROM, flat, 4096);
    LI3301A_ROM_CRC32  = li3301a_crc32(flat, 4096);
    LI3301A_ROM_LOADED = true;
    return true;
}

/* Exact LI3301A 7-Segment Glyph Table (matches verify.py / verify_digit_matrix.GLYPHS) */
static const uint8_t LI3301A_GLYPHS[10] = {
    0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F
};

/* --------------------------------------------------------------------------
 * 1. Real 28-Pin (4 COM x 24 SEG) Physical LCD Matrix (board.WIRING)
 * -------------------------------------------------------------------------- */
typedef struct {
    uint32_t lit_mask[4];     /* 24-bit lit pixels (bit 0=SEG3 .. bit 23=SEG26) per COM 0..3 */
    uint32_t raw_q[8];        /* last latched 24-bit Q per scan slot 0..7 */
    uint8_t  slot_valid;      /* bitmask of slots 0..7 latched */
    uint8_t  last_slot;
    uint8_t  last_bus;
    uint8_t  pos_bytes[13];   /* decoded 13-position Sharp EL-506 / Levis LCD bytes */
    uint32_t load_count;      /* total 0x1C LCD_LOAD strobes executed */
} lcd_matrix_t;

static inline void lcd_decode_board(lcd_matrix_t *lcd) {
    for (int pos = 0; pos < 13; pos++) {
        uint8_t b = 0;
        for (int bit = 0; bit < 8; bit++) {
            int8_t c = LI3301A_BOARD_WIRING[pos][bit].com;
            int8_t s = LI3301A_BOARD_WIRING[pos][bit].seg;
            if (c >= 0 && s >= 3 && s <= 26 && ((lcd->lit_mask[c] >> (s - 3)) & 1u)) {
                b |= (uint8_t)(1u << bit);
            }
        }
        lcd->pos_bytes[pos] = b;
    }
}

static inline void lcd_clear(lcd_matrix_t *lcd) {
    memset(lcd, 0, sizeof(*lcd));
}

static inline int lcd_latch_1c(lcd_matrix_t *lcd, uint32_t Q, uint8_t com_mask, uint8_t bus) {
    lcd->load_count++;
    int com_idx = -1;
    if (com_mask == 0xE) com_idx = 0;
    else if (com_mask == 0xD) com_idx = 1;
    else if (com_mask == 0xB) com_idx = 2;
    else if (com_mask == 0x7) com_idx = 3;
    if (com_idx < 0) return -1;

    uint32_t lit = bus ? (Q & 0xFFFFFFu) : ((~Q) & 0xFFFFFFu);
    int slot = com_idx + (bus ? 0 : 4);
    lcd->lit_mask[com_idx] = lit;
    lcd->raw_q[slot] = Q & 0xFFFFFFu;
    lcd->slot_valid |= (uint8_t)(1u << slot);
    lcd->last_slot = (uint8_t)slot;
    lcd->last_bus = bus;
    lcd_decode_board(lcd);
    return slot;
}

static inline void lcd_encode_from_positions(lcd_matrix_t *lcd, const uint8_t pos_bytes[13]) {
    uint32_t masks[4] = {0, 0, 0, 0};
    for (int pos = 0; pos < 13; pos++) {
        uint8_t g = pos_bytes[pos];
        for (int bit = 0; bit < 8; bit++) {
            int8_t c = LI3301A_BOARD_WIRING[pos][bit].com;
            int8_t s = LI3301A_BOARD_WIRING[pos][bit].seg;
            if (c >= 0 && s >= 3 && s <= 26 && ((g >> bit) & 1u)) {
                masks[c] |= (1u << (s - 3));
            }
        }
    }
    static const uint8_t COM_U[4] = {0xE, 0xD, 0xB, 0x7};
    for (int i = 0; i < 4; i++) lcd_latch_1c(lcd, masks[i], COM_U[i], 1);
    for (int i = 0; i < 4; i++) lcd_latch_1c(lcd, masks[i] ^ 0xFFFFFFu, COM_U[i], 0);
}

static inline void lcd_boot_zero_angle(lcd_matrix_t *lcd, uint8_t angle_mask) {
    /* Matches verify.py ZERO_WITH_ANGLE: pos 5 = '0.' (0xBF), pos 12 = angle icon */
    uint8_t pos_bytes[13] = {0};
    pos_bytes[5] = LI3301A_GLYPHS[0] | 0x80;
    pos_bytes[12] = angle_mask;
    lcd_clear(lcd);
    lcd_encode_from_positions(lcd, pos_bytes);
}

static inline void lcd_boot_zero_deg(lcd_matrix_t *lcd) {
    lcd_boot_zero_angle(lcd, 0x40); /* DEG */
}

/* --------------------------------------------------------------------------
 * 2. Complete 40-Key Sharp EL-506 / Levis Physical Matrix (COL1..COL10 x ROW1..ROW4)
 * -------------------------------------------------------------------------- */
typedef enum {
    KEY_NONE = 0,
    KEY_7, KEY_2NDF, KEY_8, KEY_COMP, KEY_9, KEY_FE, KEY_DIV, KEY_OFF, KEY_X_TO_M, KEY_ON,
    KEY_4, KEY_DRG, KEY_5, KEY_SIN, KEY_6, KEY_COS, KEY_MUL, KEY_TAN, KEY_RM, KEY_CE,
    KEY_1, KEY_YX, KEY_2, KEY_LN, KEY_3, KEY_LOG, KEY_SUB, KEY_LPAREN, KEY_MPLUS, KEY_RPAREN,
    KEY_0, KEY_EXP, KEY_CHS, KEY_SQRT, KEY_DOT, KEY_X2, KEY_ADD, KEY_K1, KEY_EQ, KEY_K2,
    KEY_RV,
    KEY_COUNT
} calc_key_t;

typedef struct {
    calc_key_t id;
    const char *refdes;
    int col;        /* 1..10 */
    int row;        /* 1..4 (rowPin) */
    const char *label;
    const char *shift_label;
} key_info_t;

static const key_info_t LI3301A_KEYMAP[40] = {
    {KEY_7,      "K1",   1, 1, "7",     ""},
    {KEY_2NDF,   "K5",   2, 1, "2ndF",  ""},
    {KEY_8,      "K9",   3, 1, "8",     ""},
    {KEY_COMP,   "K13",  4, 1, "COMP",  "LRN"},
    {KEY_9,      "K17",  5, 1, "9",     ""},
    {KEY_FE,     "K21",  6, 1, "F<->E", "TAB"},
    {KEY_DIV,    "K25",  7, 1, "/",     "->DMS"},
    {KEY_OFF,    "K29",  8, 1, "OFF",   "RAM-OFF"},
    {KEY_X_TO_M, "K33",  9, 1, "x->M",  "x-bar"},
    {KEY_ON,     "K37", 10, 1, "ON/C",  "STAT"},

    {KEY_4,      "K2",   1, 2, "4",     ""},
    {KEY_DRG,    "K6",   2, 2, "DRG",   "HYP"},
    {KEY_5,      "K10",  3, 2, "5",     ""},
    {KEY_SIN,    "K14",  4, 2, "sin",   "sin-1"},
    {KEY_6,      "K18",  5, 2, "6",     ""},
    {KEY_COS,    "K22",  6, 2, "cos",   "cos-1"},
    {KEY_MUL,    "K26",  7, 2, "X",     "->DEG"},
    {KEY_TAN,    "K30",  8, 2, "tan",   "tan-1"},
    {KEY_RM,     "K34",  9, 2, "RM",    "s/sig"},
    {KEY_CE,     "K38", 10, 2, "CE",    "n!"},

    {KEY_1,      "K3",   1, 3, "1",     ""},
    {KEY_YX,     "K7",   2, 3, "y^x",   "x-rt-y"},
    {KEY_2,      "K11",  3, 3, "2",     ""},
    {KEY_LN,     "K15",  4, 3, "ln",    "e^x"},
    {KEY_3,      "K19",  5, 3, "3",     ""},
    {KEY_LOG,    "K23",  6, 3, "log",   "10^x"},
    {KEY_SUB,    "K27",  7, 3, "-",     ""},
    {KEY_LPAREN, "K31",  8, 3, "(",     "(x)"},
    {KEY_MPLUS,  "K35",  9, 3, "M+",    "DATA"},
    {KEY_RPAREN, "K39", 10, 3, ")",     "HLT"},

    {KEY_0,      "K4",   1, 4, "0",     ""},
    {KEY_EXP,    "K8",   2, 4, "EXP",   "pi"},
    {KEY_CHS,    "K12",  3, 4, "+/-",   ""},
    {KEY_SQRT,   "K16",  4, 4, "sqrt",  "3-rt"},
    {KEY_DOT,    "K20",  5, 4, ".",     ""},
    {KEY_X2,     "K24",  6, 4, "x^2",   "1/x"},
    {KEY_ADD,    "K28",  7, 4, "+",     ""},
    {KEY_K1,     "K32",  8, 4, "K1",    "x->k1"},
    {KEY_EQ,     "K36",  9, 4, "=",     ""},
    {KEY_K2,     "K40", 10, 4, "K2",    "x->k2"},
};

static inline const key_info_t *li3301a_find_key(calc_key_t k) {
    for (int i = 0; i < 40; i++) {
        if (LI3301A_KEYMAP[i].id == k) return &LI3301A_KEYMAP[i];
    }
    return NULL;
}

static inline const char *li3301a_key_token(calc_key_t k) {
    switch (k) {
        case KEY_0: return "0"; case KEY_1: return "1"; case KEY_2: return "2";
        case KEY_3: return "3"; case KEY_4: return "4"; case KEY_5: return "5";
        case KEY_6: return "6"; case KEY_7: return "7"; case KEY_8: return "8";
        case KEY_9: return "9";
        case KEY_ADD: return "+"; case KEY_SUB: return "-";
        case KEY_MUL: return "X"; case KEY_DIV: return "/";
        case KEY_EQ:  return "=";
        case KEY_X2:  return "x2"; case KEY_SQRT: return "root";
        case KEY_YX:  return "^";
        case KEY_SIN: return "sin"; case KEY_COS: return "cos"; case KEY_TAN: return "tan";
        case KEY_LOG: return "log"; case KEY_LN:  return "ln";
        case KEY_CHS: return "+/-"; case KEY_X_TO_M: return "->M";
        case KEY_2NDF: return "2ndF";
        default: return NULL;
    }
}

/* --------------------------------------------------------------------------
 * 3. LI3301A Complete 256-Opcode Disassembler & Helpers
 * -------------------------------------------------------------------------- */
static inline uint8_t map_bb(uint8_t bb) {
    static const uint8_t M[4] = {0, 2, 1, 3};
    return M[bb & 3];
}

static inline uint8_t hw_shift_head(uint8_t nibble, uint8_t w) {
    /* Exact silicon check_calculation_result_rows.py / engine_1plus2.py:233 */
    uint8_t low = (uint8_t)((nibble >> ((w == 0x88u) ? 1u : 3u)) & 1u);
    return (uint8_t)(low | (((nibble & 5u) == 5u) ? 2u : 0u));
}

static inline uint8_t bitrev3(uint8_t v3) {
    return (uint8_t)(((v3 & 1u) << 2) | (v3 & 2u) | ((v3 & 4u) >> 2));
}

static inline uint8_t bitrev4(uint8_t n) {
    return (uint8_t)(((n & 1u) << 3) | ((n & 2u) << 1) | ((n & 4u) >> 1) | ((n & 8u) >> 3));
}

static inline uint8_t bitrev5(uint8_t v5) {
    return (uint8_t)(((v5 & 1u) << 4) | ((v5 & 2u) << 2) | (v5 & 4u) | ((v5 & 8u) >> 2) | ((v5 & 16u) >> 4));
}

static inline void li3301a_lfsr_next(uint8_t r, uint8_t c, uint8_t *nr, uint8_t *nc) {
    uint8_t eq = (((r & 1u) == ((r >> 1) & 1u)) ? 1u : 0u);
    *nr = (uint8_t)((r >> 1) | ((1u - (c & 1u)) << 4));
    *nc = (uint8_t)((c & 126u) | (1u - eq));
}

static inline void li3301a_disasm(uint8_t w, char *buf, size_t n) {
    if (w == 0xFF) { snprintf(buf, n, "CPL U (15-U)"); return; }
    if (w == 0xFD) { snprintf(buf, n, "STOP"); return; }
    if ((w & 0x0F) == 0x06) {
        snprintf(buf, n, "LD U,#%u", (unsigned)bitrev4((uint8_t)((~w >> 4) & 0xFu)));
        return;
    }
    if ((w & 0x0F) == 0x0E) {
        uint8_t imm = (uint8_t)((16u - bitrev4((uint8_t)((w >> 4) & 0xFu))) & 15u);
        if (w == 0x5E) snprintf(buf, n, "ADD U,#%u", (unsigned)imm);
        else snprintf(buf, n, "ADD U,#%u +SKP", (unsigned)imm);
        return;
    }
    if ((w & 0x0F) == 0x0A) {
        snprintf(buf, n, "AUX_A P%u", (unsigned)bitrev4((uint8_t)((~w >> 4) & 0xFu)));
        return;
    }
    if ((w & 0x03) == 0x01) {
        snprintf(buf, n, "%s R%u", ((w & 4u) ? "JMPC" : "JMP"), (unsigned)bitrev5((uint8_t)((w >> 3) & 31u)));
        return;
    }
    if ((w & 0x03) == 0x03) {
        snprintf(buf, n, "JMP_PG %u", (unsigned)(w >> 2));
        return;
    }
    if ((w & 0x03) == 0x02) {
        static const char *SUB[4] = {"XCHI U,M", "LD U,M", "XCHD U,M", "XCH U,M"};
        snprintf(buf, n, "%s R^%u", SUB[(w >> 4) & 3], (unsigned)map_bb(w >> 6));
        return;
    }
    if ((w & 0x33) == 0x30) { snprintf(buf, n, "SEL_ROW %u", (unsigned)map_bb(w >> 2)); return; }
    if ((w & 0x3F) == 0x0C) { snprintf(buf, n, "SET M.%u", (unsigned)map_bb(w >> 6)); return; }
    if ((w & 0x3F) == 0x2C) { snprintf(buf, n, "CLR M.%u", (unsigned)map_bb(w >> 6)); return; }
    switch (w) {
        case 0x00: snprintf(buf, n, "SHR U +SKP"); return;
        case 0x14: snprintf(buf, n, "LCD_D_CTRL"); return;
        case 0x18: snprintf(buf, n, "TOG_MODE"); return;
        case 0x1C: snprintf(buf, n, "LCD_LOAD (Q<-B)"); return;
        case 0x9C: snprintf(buf, n, "U_MSB (U&=8)"); return;
        case 0x50: snprintf(buf, n, "KCOL_SH0 (X28)"); return;
        case 0xD0: snprintf(buf, n, "KCOL_SH1 (X28)"); return;
        case 0x5C: snprintf(buf, n, "KEY_READ (U&=Z)"); return;
        case 0x88: snprintf(buf, n, "LCD_SH_B88"); return;
        case 0xA8: snprintf(buf, n, "LCD_SH_BA8"); return;
        case 0xC8: snprintf(buf, n, "ADD U,M +SKP"); return;
        case 0xE0: snprintf(buf, n, "TST_BRW"); return;
        case 0x58: snprintf(buf, n, "RET"); return;
        case 0xD8: snprintf(buf, n, "RETS (+SKP)"); return;
        case 0x68: snprintf(buf, n, "JMP_P10"); return;
        case 0xE8: snprintf(buf, n, "JMP_P10_ALT"); return;
        case 0xA0: snprintf(buf, n, "CLR U.1"); return;
        default:   snprintf(buf, n, "OP 0x%02X", (unsigned)w); return;
    }
}

/* --------------------------------------------------------------------------
 * 4. Pure Hardware Cycle-by-Cycle LI3301A Machine State (ZERO double/math!)
 * -------------------------------------------------------------------------- */
#define HIST_LEN 8

typedef struct {
    uint8_t row, col, word, en;
    char disasm[28];
} rom_hist_t;

typedef struct {
    /* ROM PC & pipeline context */
    uint8_t  rom_row;        /* 0..31 */
    uint8_t  rom_col;        /* 0..127 */
    uint8_t  ctx_flag;       /* CTX_NONE..CTX_SPEC_WRITE */
    int8_t   ctx_west;       /* -1 or 0..15 */
    bool     ctx_from_x0;    /* true if WEST_CALL (0x40/0x80/0xC0) pushes stack on cycle 2 */
    uint8_t  last_word, last_en;
    uint8_t  prev_word, prev_en;

    /* CPU / ALU / 24-column (8 East + 16 West) x 8-row x 4-bit Physical RAM state */
    uint8_t  U;              /* 4-bit accumulator (active-low) */
    uint8_t  ram[32][8];     /* 4-bit nibbles: 0x00..0x0F East, 0x10..0x1F West */
    uint8_t  ca;             /* 5-bit RAM column address CA[4:0] (bit4: 0=East, 1=West) */
    uint8_t  row;            /* 3-bit RAM row pointer (0..7) */
    uint8_t  mode;           /* 0..1 CPU mode (0x18 prefix) */
    uint8_t  carry;          /* 1-bit carry/flag latch (C / net17) */
    uint8_t  net17;          /* mirrored for inspector display */
    bool     row_zero_next;  /* 1-cycle 0xDC row=0 override (charge_common_x29118) */
    bool     wake_latch;     /* ON pressed while halted: next 0xFD STOP(s) pass through once */
    bool     lba_last;       /* previous enabled cycle was a 0x18 operand (row/CA load) */
    bool     lba_chain;      /* current 0x18 prefix follows a 0x18 operand -> operand ignored */
    uint8_t  run;            /* RUN latch */
    uint8_t  angle_flag;     /* 0x40=DEG, 0x20=RAD, 0x10=GRAD */
    bool     shift_2ndf;     /* hardware 2ndF state */
    bool     ram_retained;   /* 2ndF+OFF retains hardware RAM */

    /* 4-level x 12-bit hardware address-history call/return stack (48 bits) */
    uint16_t hist_stack[4];  /* each entry: (row<<7)|col (12 bits), 0xFFF on empty shift-in */

    /* LCD hardware latches */
    uint8_t  D, P, bus;
    uint8_t  com_mask;       /* bit0=COM0..bit3=COM3 */
    uint8_t  lcd_shift_cnt;  /* counts 0x88/0xA8 2-bit shifts since last 0x1C (12 = full 24-bit scan line) */
    uint32_t B, Q;           /* 24-bit segment shift register & latch */
    lcd_matrix_t lcd;

    /* Live 40-key physical matrix (COL1..10 x ROW1..4) */
    uint16_t x28_cols;       /* 10-bit shift register: bit9=COL10 .. bit0=COL1 */
    bool     key_held[10][4];/* [col-1][row-1] = physical switch closed */
    uint8_t  key_z;          /* sampled active-low 4-bit row pins Z[3:0] */
    calc_key_t last_key;

    /* Factory ATE Test Mode pins (QFP48 Pin 8 COL1_NOE, COL1 mode select, COL3..10 8-bit bus) */
    uint8_t  ate_col1_noe;   /* 0=Normal mode, 1=ATE test mode (X5_O=!COL1_NOE tri-states COL1) */
    uint8_t  ate_col1_in;    /* When COL1_NOE=1: 0=ROM Readout on COL3..10, 1=Ext Opcode Inject */
    uint8_t  ate_ext_word;   /* External 8-bit instruction driven onto COL3..10 when X20_Y=1 */
    uint8_t  ate_rom_out;    /* Internal ROM word driven onto COL3..10 when COL1_NOE=1, COL1=0 */

    /* Execution counters & rolling disassembly history */
    uint64_t cycles;
    uint16_t capture;
    bool     running;        /* continuous WM_TIMER real-time ROM execution */
    int      speed_idx;      /* 0=1Hz, 1=60Hz, 2=240Hz, 3=2400Hz */
    rom_hist_t hist[HIST_LEN];
    int      hist_count;
} li3301a_machine_t;

static inline uint8_t li3301a_sample_key_z(const li3301a_machine_t *m) {
    /* Exact silicon keyboard scanner: x28_cols bit (9-col) active-HIGH, row pins Z[3:0] active-LOW (bit 3-row) */
    uint8_t z = 0x0F; /* all 4 row pull-ups high = released */
    for (int col = 0; col < 10; col++) {
        if ((m->x28_cols >> (9 - col)) & 1u) {
            for (int row = 0; row < 4; row++) {
                if (m->key_held[col][row]) {
                    z &= (uint8_t)~(1u << (3 - row));
                }
            }
        }
    }
    return z;
}

static inline uint8_t li3301a_step_ca16(uint8_t ca, int dir, bool *wrapped) {
    uint8_t lo = ca & 15u;
    uint8_t hi = ca & 16u;
    if (dir > 0) {
        *wrapped = (lo == 15u);
        return (uint8_t)(hi | ((lo + 1u) & 15u));
    } else {
        *wrapped = (lo == 0u || lo == 3u);
        return (uint8_t)(hi | ((lo - 1u) & 15u));
    }
}

static inline void li3301a_push_hist(li3301a_machine_t *m, uint8_t r, uint8_t c, uint8_t w, uint8_t en) {
    if (m->hist_count < HIST_LEN) {
        int idx = m->hist_count++;
        m->hist[idx].row = r; m->hist[idx].col = c; m->hist[idx].word = w; m->hist[idx].en = en;
        li3301a_disasm(w, m->hist[idx].disasm, sizeof(m->hist[idx].disasm));
    } else {
        memmove(&m->hist[0], &m->hist[1], sizeof(rom_hist_t) * (HIST_LEN - 1));
        int idx = HIST_LEN - 1;
        m->hist[idx].row = r; m->hist[idx].col = c; m->hist[idx].word = w; m->hist[idx].en = en;
        li3301a_disasm(w, m->hist[idx].disasm, sizeof(m->hist[idx].disasm));
    }
}

static inline bool li3301a_ram_populated(uint8_t ca) {
    ca &= 31u;
    return (ca <= 7u) || (ca >= 16u);
}

static inline uint8_t li3301a_ram_read(const li3301a_machine_t *m, uint8_t ca, uint8_t row) {
    return (uint8_t)(m->ram[ca & 31u][row & 7u] & 15u);
}

static inline void li3301a_ram_write(li3301a_machine_t *m, uint8_t ca, uint8_t row, uint8_t val) {
    m->ram[ca & 31u][row & 7u] = (uint8_t)(val & 15u);
}

static inline void li3301a_reset_at(li3301a_machine_t *m, uint8_t start_row, uint8_t start_col, uint8_t start_u) {
    bool held_save[10][4];
    memcpy(held_save, m->key_held, sizeof(held_save));
    int sp = m->speed_idx;
    memset(m, 0, sizeof(*m));
    memcpy(m->key_held, held_save, sizeof(held_save));
    m->speed_idx = sp;
    m->rom_row = start_row & 31;
    m->rom_col = start_col & 127;
    m->ctx_flag = CTX_NONE;
    m->ctx_west = -1;
    m->U = start_u & 15;
    m->ca = 0x10; /* West RAM col 0 */
    m->row = 0;
    m->carry = 0;
    m->net17 = 0;
    m->row_zero_next = false;
    m->D = 0;
    m->bus = 1;
    m->com_mask = 0xEu;
    m->lcd_shift_cnt = 0;
    m->B = 0;
    m->Q = 0;
    m->x28_cols = 0x3FFu;
    for (int i = 0; i < 32; i++) {
        for (int j = 0; j < 8; j++) m->ram[i][j] = 0x0Fu;
    }
    m->key_z = li3301a_sample_key_z(m);
    m->run = 1;
    m->angle_flag = 0x40; /* DEG */
    for (int i = 0; i < 4; i++) m->hist_stack[i] = 0x0FFFu;
    m->last_word = LI3301A_ROM[m->rom_row][m->rom_col];
    m->last_en = 1;
    lcd_clear(&m->lcd);
}

/* Execute ONE real-time hardware cycle directly from LI3301A_ROM[rom_row][rom_col] */
static inline void li3301a_step_autonomous(li3301a_machine_t *m) {
    if (!m->run) return;

    uint8_t sr = m->rom_row & 31u;
    uint8_t sc = m->rom_col & 127u;
    uint8_t rom_w = LI3301A_ROM[sr][sc];
    /* Exact silicon ATE bus mux (OA X5, X7, X20, X21, X23, X24, M13..M16):
     *   X20_Y = COL1_NOE && COL1
     *   COL1_NOE=0        : Normal mode (internal ROM -> PLA)
     *   COL1_NOE=1,COL1=0 : ATE ROM Readout mode (internal ROM driven out onto COL3..COL10)
     *   COL1_NOE=1,COL1=1 : ATE External Instruction Injection (COL3..COL10 -> PLA, ROM tri-stated) */
    bool ate_inject = (m->ate_col1_noe != 0u) && (m->ate_col1_in != 0u);
    uint8_t w = ate_inject ? m->ate_ext_word : rom_w;
    if (m->ate_col1_noe != 0u && m->ate_col1_in == 0u) {
        m->ate_rom_out = rom_w;
    }
    uint8_t en = (m->ctx_flag == CTX_NONE) ? 1u : 0u;
    uint8_t ca5 = m->ca & 31u;
    uint8_t eff_ca = m->row_zero_next ? (uint8_t)(ca5 | 0x10u) : ca5;
    uint8_t eff_row = m->row_zero_next ? 0u : (m->row & 7u);
    uint8_t op = li3301a_ram_read(m, eff_ca, eff_row);
    uint8_t old_u = m->U & 15u;
    uint8_t nr = m->row & 7u;
    uint8_t nm = 0;
    uint8_t nu = old_u;
    uint8_t nca = ca5;
    uint8_t ncarry = m->carry;
    bool    next_rz = false;
    bool    next_lba = false;          /* this cycle executed a 0x18 operand */
    bool    next_chain = false;        /* this cycle is 0x18 directly after a 0x18 operand */
    bool    skip_next = false;

    m->key_z = li3301a_sample_key_z(m);

    /* 1. Execute enabled opcode on CPU / ALU / 24x8x4 RAM / X28 / LCD latches */
    if (en) {
        if (m->mode == 1u) {
            /* 0x18 prefix: direct load of 3-bit row and 5-bit CA (East CA4=0 when (w&0xF)==2).
             * Like LB/LAX, a back-to-back pair 18;xx;18;yy only honours the FIRST load
             * (multi-entry address tables at (11,126)/(26,127) and (26,21)/(6,21)). */
            if (!m->lba_chain) {
                nr = bitrev3((uint8_t)((w >> 1) & 7u));
                nca = (uint8_t)((((w & 0x0Fu) == 0x02u) ? 0x00u : 0x10u) | bitrev4((uint8_t)((~w >> 4) & 0xFu)));
            }
            next_lba = true;
        } else {
            if (w == 0xFD) {
                /* STOP: halts the clock (RAM retained) unless the ON line is asserted.
                 * The ROM's OFF routine executes FD;FD at (10,91)/(5,91). Pressing ON
                 * releases the halt and execution resumes after the FD pair; the ROM itself
                 * then decides (via the 2ndF flag in RAM) whether to clear or restore state. */
                if (!(m->wake_latch || m->key_held[9][0])) {
                    m->run = 0;
                    m->running = false;
                    lcd_clear(&m->lcd);
                    m->prev_word = w; m->prev_en = en;
                    m->last_word = w; m->last_en = en;
                    return; /* PC stays on FD until ON wakes the chip */
                }
            } else if (w == 0xFF) {
                nu = (uint8_t)(15u - old_u);
            } else if ((w & 0x0F) == 0x06) {
                /* Exact silicon LAX (0x06..0xF6): skips consecutive LAX */
                if (!(m->prev_en && (m->prev_word & 0x0Fu) == 0x06u)) {
                    nu = bitrev4((uint8_t)((~w >> 4) & 0xFu));
                }
            } else if ((w & 0x0F) == 0x0E) {
                /* Exact active-low ADDI: (~U) + bitrev4(w>>4); skips on carry except 0x5E */
                uint8_t Bval = bitrev4((uint8_t)((w >> 4) & 0xFu));
                uint8_t s = (uint8_t)(((~old_u) & 15u) + Bval);
                nu = (uint8_t)((~s) & 15u);
                if (w != 0x5E && s >= 16u) skip_next = true;
            } else if ((w & 0x0F) == 0x02) {
                uint8_t sub = (w >> 4) & 3u;
                if (sub == 1u) {
                    nu = op; /* LD U, M */
                } else {
                    li3301a_ram_write(m, eff_ca, eff_row, old_u);
                    nu = op; /* XCH U, M */
                    if (sub == 0u) {
                        bool wr = false;
                        nca = li3301a_step_ca16(ca5, -1, &wr);
                        if (wr) skip_next = true;
                    } else if (sub == 2u) {
                        bool wr = false;
                        nca = li3301a_step_ca16(ca5, +1, &wr);
                        if (wr) skip_next = true;
                    }
                }
                nr = (uint8_t)((m->row ^ map_bb(w >> 6)) & 7u);
            } else if ((w & 0x33) == 0x30) {
                /* Exact silicon LB: skips consecutive LB; col = [0x13, 0x11, 0x12, 0x10] */
                if (!(m->prev_en && (m->prev_word & 0x33u) == 0x30u)) {
                    static const uint8_t LB_COL[4] = {0x13u, 0x11u, 0x12u, 0x10u};
                    nr = map_bb(w >> 2);
                    nca = LB_COL[(w >> 6) & 3u];
                }
            } else if ((w & 0x3F) == 0x0C) {
                li3301a_ram_write(m, eff_ca, eff_row, (uint8_t)(op | (1u << map_bb(w >> 6))));
            } else if ((w & 0x3F) == 0x2C) {
                li3301a_ram_write(m, eff_ca, eff_row, (uint8_t)(op & ~(1u << map_bb(w >> 6))));
            } else if ((w & 0x3F) == 0x24) {
                if ((op & (1u << map_bb(w >> 6))) == 0u) skip_next = true;
            } else if (w == 0x04) {
                nca = (uint8_t)((ca5 & 0x10u) | (old_u & 15u));
            } else if (w == 0x84) {
                /* row = ~U[2:0]; CA4 = U[3] (proven by cold boot (7,94) U=6 -> East and 1+2= U=B -> West) */
                nr = (uint8_t)((~old_u) & 7u);
                nca = (uint8_t)(((old_u & 8u) << 1) | (ca5 & 15u));
            } else if (w == 0xDC) {
                next_rz = true; /* 1-cycle row=0 override */
            } else if (w == 0x44) {
                if (old_u == 0x0Fu) skip_next = true;
            } else if (w == 0xC4) {
                if (old_u == op) skip_next = true;
            } else {
                switch (w) {
                    case 0x00:
                        nu = (uint8_t)((old_u >> 1) | (((~m->carry) & 1u) << 3));
                        ncarry = (uint8_t)((~old_u) & 1u);
                        break;
                    case 0x10:
                        if (m->carry) skip_next = true;
                        break;
                    case 0x14:
                        m->D ^= 1u;
                        m->bus = (uint8_t)(1u - m->D);
                        break;
                    case 0x18:
                        nm = 1u;
                        next_chain = m->lba_last;
                        break;
                    case 0x98:
                        nm = 0u;
                        break;
                    case 0x1C:
                        m->Q = m->B & 0xFFFFFFu;
                        m->P ^= 1u;
                        /* Only update visible LCD glass when a full 24-bit scan line (12 shifts)
                         * was shifted into B; ROM also reuses 0x1C (XCH U, COM) as a 4-bit scratch
                         * register during math routines with lcd_shift_cnt == 0. */
                        if (m->D == 1u && m->lcd_shift_cnt >= 12u &&
                            (old_u == 0xEu || old_u == 0xDu || old_u == 0xBu || old_u == 0x7u)) {
                            lcd_latch_1c(&m->lcd, m->Q, old_u, 1u);
                        }
                        m->lcd_shift_cnt = 0u;
                        nu = m->com_mask & 15u;
                        m->com_mask = old_u & 15u;
                        break;
                    case 0x9C:
                        nu = m->com_mask & 15u;
                        break;
                    case 0x20:
                        nu = ca5 & 15u;
                        break;
                    case 0x50:
                        m->x28_cols = (uint16_t)((m->x28_cols << 1) & 0x3FFu);
                        break;
                    case 0xD0:
                        m->x28_cols = (uint16_t)(((m->x28_cols << 1) | 1u) & 0x3FFu);
                        break;
                    case 0x54:
                    case 0x90:
                    case 0x60:
                        ncarry = 0u;
                        break;
                    case 0xD4:
                    case 0xE0:
                        ncarry = 1u;
                        break;
                    case 0x5C:
                        m->key_z = li3301a_sample_key_z(m);
                        nu = m->key_z;
                        break;
                    case 0x08: {
                        bool wr = false;
                        nca = li3301a_step_ca16(ca5, -1, &wr);
                        if (wr) skip_next = true;
                        break;
                    }
                    case 0x28: {
                        bool wr = false;
                        nca = li3301a_step_ca16(ca5, +1, &wr);
                        if (wr) skip_next = true;
                        break;
                    }
                    case 0x48:
                    case 0xC8: {
                        uint8_t s = (uint8_t)(((~old_u) & 15u) + ((~op) & 15u) + ((w == 0xC8u) ? m->carry : 0u));
                        nu = (uint8_t)((~s) & 15u);
                        if (w == 0xC8u) {
                            ncarry = (s >= 16u) ? 1u : 0u;
                            if (ncarry) skip_next = true;
                        }
                        break;
                    }
                    case 0x88:
                    case 0xA8: {
                        uint8_t v = (uint8_t)((~op) & 0xFu);
                        uint8_t b0 = (w == 0x88u) ? (v & 1u) : ((v >> 2) & 1u);
                        uint8_t b1 = (w == 0x88u) ? ((v >> 1) & 1u) : ((v >> 3) & 1u);
                        uint8_t h = m->D ? (uint8_t)((b0 << 1) | b1) : 0u;
                        bool wr = false;
                        m->B = ((m->B >> 2) | ((uint32_t)h << 22)) & 0xFFFFFFu;
                        if (m->lcd_shift_cnt < 15u) m->lcd_shift_cnt++;
                        nca = li3301a_step_ca16(ca5, -1, &wr);
                        break;
                    }
                    case 0xA0:
                        nu = (uint8_t)(((ca5 >> 1) & 8u) | ((~eff_row) & 7u));
                        break;
                    case 0x94: /* NOP (never executed as opcode in 4 KB ROM) */
                    default:
                        break;
                }
            }
        }
    } else if (m->ctx_flag == CTX_SPEC_WRITE) {
        /* Exact silicon 0xE8 Cycle 2: RAM = bitrev4(~w[7:4]), U = bitrev4(~w[3:0]) */
        li3301a_ram_write(m, ca5, eff_row, bitrev4((uint8_t)((~w >> 4) & 0xFu)));
        nu = bitrev4((uint8_t)((~w) & 15u));
    }

    /* 2. Exact Silicon HistoryFetch / AddressModel (63-state 6-bit LFSR + 4x12-bit stack) */
    uint8_t eq = (((sr & 1u) == ((sr >> 1) & 1u)) ? 1u : 0u);
    uint8_t next_row = sr, next_col = sc;
    uint8_t next_flag = CTX_NONE;
    int8_t  next_west = -1;
    bool    next_from_x0 = false;

    if (en && m->mode == 0u && (w == 0x58 || w == 0xD8)) {
        /* Exact silicon RET / RETS: pop H0, advance via lfsr_next(H0) */
        uint16_t popped = m->hist_stack[0];
        m->hist_stack[0] = m->hist_stack[1];
        m->hist_stack[1] = m->hist_stack[2];
        m->hist_stack[2] = m->hist_stack[3];
        m->hist_stack[3] = 0x0FFFu;
        if (popped != 0x0FFFu) {
            li3301a_lfsr_next((uint8_t)((popped >> 7) & 31u), (uint8_t)(popped & 127u), &next_row, &next_col);
        } else {
            next_row = 0;
            next_col = 126;
        }
        if (w == 0xD8) next_flag = CTX_FAR_GATE;
    } else if (!en && m->ctx_flag == CTX_SPEC_ENABLE && m->ctx_west >= 0) {
        if (m->ctx_from_x0) {
            uint16_t s_old = (uint16_t)(((uint16_t)sr << 7) | sc);
            m->hist_stack[3] = m->hist_stack[2];
            m->hist_stack[2] = m->hist_stack[1];
            m->hist_stack[1] = m->hist_stack[0];
            m->hist_stack[0] = s_old;
        }
        uint8_t r4 = (uint8_t)((~w) & 1u);
        uint8_t r3 = (uint8_t)(((~w) >> 1) & 1u);
        uint8_t c0 = (uint8_t)(((~w) >> 2) & 1u);
        next_row = bitrev5((uint8_t)((w >> 3) & 31u));
        next_col = (uint8_t)(((uint8_t)(m->ctx_west & 15) << 3) | (r4 << 2) | (r3 << 1) | c0);
    } else if (!en && m->ctx_flag == CTX_THIRD_GATE) {
        uint8_t bank = (uint8_t)(m->ctx_west & 15);
        uint8_t r4 = (uint8_t)((~w) & 1u);
        uint8_t r3 = (uint8_t)(((~w) >> 1) & 1u);
        uint8_t c0 = (uint8_t)(((~w) >> 2) & 1u);
        next_row = bitrev5((uint8_t)((w >> 3) & 31u));
        next_col = (uint8_t)((bank << 3) | (r4 << 2) | (r3 << 1) | c0);
    } else if (!en && m->ctx_flag == CTX_SPEC_WRITE) {
        uint16_t popped = m->hist_stack[0];
        m->hist_stack[0] = m->hist_stack[1];
        m->hist_stack[1] = m->hist_stack[2];
        m->hist_stack[2] = m->hist_stack[3];
        m->hist_stack[3] = 0x0FFFu;
        if (popped != 0x0FFFu) {
            li3301a_lfsr_next((uint8_t)((popped >> 7) & 31u), (uint8_t)(popped & 127u), &next_row, &next_col);
        } else {
            next_row = 0; next_col = 126;
        }
    } else if (en && m->mode == 0u && (w & 0x03) == 0x01 && w != 0xFD) {
        next_row = bitrev5((uint8_t)((w >> 3) & 31u));
        next_col = (uint8_t)((sc & 126u) | (((~w) >> 2) & 1u));
    } else if (en && m->mode == 0u && (w & 0x0F) == 0x0A) {
        li3301a_lfsr_next(sr, sc, &next_row, &next_col);
        next_flag = CTX_SPEC_ENABLE;
        next_west = (int8_t)bitrev4((uint8_t)((~w >> 4) & 0xFu));
        next_from_x0 = false;
    } else if (en && m->mode == 0u && (w == 0x40 || w == 0x80 || w == 0xC0)) {
        li3301a_lfsr_next(sr, sc, &next_row, &next_col);
        next_flag = CTX_SPEC_ENABLE;
        next_west = (int8_t)bitrev4((uint8_t)((~w >> 4) & 0xFu));
        next_from_x0 = true;
    } else if (en && m->mode == 0u && (w & 0x03) == 0x03 && w != 0xFF) {
        uint16_t s_old = (uint16_t)(((uint16_t)sr << 7) | sc);
        m->hist_stack[3] = m->hist_stack[2];
        m->hist_stack[2] = m->hist_stack[1];
        m->hist_stack[1] = m->hist_stack[0];
        m->hist_stack[0] = s_old;
        next_row = bitrev5((uint8_t)((w >> 3) & 31u));
        next_col = ((w & 7u) == 3u) ? 121u : 120u;
        next_flag = CTX_THIRD_GATE;
        next_west = (w & 0x20u) ? 11 : 15;
    } else if (en && m->mode == 0u && w == 0x68) {
        if (sr == 25u && sc == 120u) {
            uint8_t u_inv = (uint8_t)((~old_u) & 0xFu);
            next_row = 0;
            next_col = (uint8_t)((sc & 0x78u) | (((u_inv >> 3) & 1u) << 2) | (((u_inv >> 2) & 1u) << 1) | (1u - eq));
        } else {
            next_row = (uint8_t)((((~old_u) & 1u) << 4) | ((~ca5) & 15u));
            next_col = (uint8_t)((sc & 0x78u) | ((old_u >> 1) & 7u));
        }
    } else if (en && m->mode == 0u && w == 0xE8) {
        uint16_t s_old = (uint16_t)(((uint16_t)sr << 7) | sc);
        m->hist_stack[3] = m->hist_stack[2];
        m->hist_stack[2] = m->hist_stack[1];
        m->hist_stack[1] = m->hist_stack[0];
        m->hist_stack[0] = s_old;
        next_row = (uint8_t)((((~old_u) & 1u) << 4) | ((~ca5) & 15u));
        next_col = (uint8_t)((sc & 0x78u) | ((old_u >> 1) & 7u));
        next_flag = CTX_SPEC_WRITE;
    } else {
        li3301a_lfsr_next(sr, sc, &next_row, &next_col);
        if (en && skip_next) next_flag = CTX_FAR_GATE;
    }

    m->prev_word = w; m->prev_en = en;
    m->last_word = w; m->last_en = en;
    if (en && w != 0xFD) m->wake_latch = false;
    m->U = nu; m->ca = nca; m->row = nr; m->mode = nm; m->carry = ncarry; m->net17 = ncarry;
    m->row_zero_next = next_rz;
    if (en) { m->lba_last = next_lba; m->lba_chain = next_chain; }
    m->rom_row = next_row; m->rom_col = next_col;
    m->ctx_flag = next_flag; m->ctx_west = next_west; m->ctx_from_x0 = next_from_x0;

    li3301a_push_hist(m, sr, sc, w, en);
    m->cycles++;
    m->capture++;
}

static inline void li3301a_set_key(li3301a_machine_t *m, calc_key_t k, bool down) {
    const key_info_t *ki = li3301a_find_key(k);
    if (ki) m->key_held[ki->col - 1][ki->row - 1] = down;
    m->key_z = li3301a_sample_key_z(m);
    if (!down) return;

    m->last_key = k;
    /* ON line: when the CPU is halted by 0xFD STOP, ON/C restarts the clock and execution
     * resumes at the halted FD (RAM retained; the ROM restores or clears it).
     * Only a never-powered machine (battery insertion) takes the ACL cold reset at (0,127).
     * While running, ALL 40 keys including ON/C, OFF, DRG, 2ndF are handled purely by ROM. */
    if (!m->run && k == KEY_ON) {
        if (m->cycles == 0) {
            li3301a_reset_at(m, 0, 127, 15);
        } else {
            m->run = 1;
            m->wake_latch = true;
        }
        m->running = true;
    }
}

#endif /* LI3301A_CORE_H */
