/* LI3301A Factory ATE Test-Mode Simulator
 * Exercises the silicon-extracted ATE pin architecture:
 *   - QFP48 Pin 8 COL1_NOE = 1 -> tri-states COL1 (X66.OE = !COL1_NOE = 0)
 *   - ATE Mode 1 (COL1_NOE=1, COL1=0, X20_Y=0): Internal ROM word w[7:0] driven out on COL3..COL10
 *   - ATE Mode 2 (COL1_NOE=1, COL1=1, X20_Y=1): Internal ROM tri-stated; ATE injects opcodes on COL3..COL10
 */
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "li3301a_core.h"

/* Helper: encode LAX #n (loads U = n) */
static uint8_t enc_lax(uint8_t n) {
    return (uint8_t)(((bitrev4((uint8_t)((~n) & 0xFu))) << 4) | 0x06u);
}

/* Helper: encode LBA (0x18; w2) for CA[4:0] (bit4: 0=East, 1=West) and row[2:0] */
static uint8_t enc_lba_w2(uint8_t ca5, uint8_t row3) {
    uint8_t hi = bitrev4((uint8_t)((~ca5) & 0xFu));
    uint8_t lo = (uint8_t)((bitrev3(row3 & 7u) << 1) | ((ca5 & 0x10u) ? 0x00u : 0x00u));
    /* Note: silicon rule in li3301a_core.h: East iff (w2 & 0x0F) == 0x02 (row=4, East) */
    (void)lo;
    return (uint8_t)((hi << 4) | (bitrev3(row3 & 7u) << 1));
}

/* Inject one 8-bit opcode onto COL3..COL10 in ATE Mode 2 (COL1_NOE=1, COL1=1) */
static void ate_exec(li3301a_machine_t *m, uint8_t op) {
    m->ate_col1_noe = 1;
    m->ate_col1_in  = 1;
    m->ate_ext_word = op;
    li3301a_step_autonomous(m);
}

int main(int argc, char **argv) {
    const char *rom_path = (argc > 1) ? argv[1] : "li3301a.rom";
    if (!li3301a_load_rom_file(rom_path)) {
        fprintf(stderr, "ERROR: Failed to load ROM '%s'\n", rom_path);
        return 1;
    }

    int failures = 0;
    li3301a_machine_t m;

    /* ========================================================================
     * ATE SUITE 1: ROM Readout Mode (COL1_NOE=1, COL1=0 -> X20_Y=0)
     * Verify COL3..COL10 drives internal ROM bytes along the 63-state LFSR page
     * ======================================================================== */
    {
        memset(&m, 0, sizeof(m));
        li3301a_reset_at(&m, 0, 127, 15);
        m.ate_col1_noe = 1;
        m.ate_col1_in  = 0; /* Mode 1: ROM Readout on COL3..COL10 */

        int matched = 0;
        const int N = 256;
        for (int i = 0; i < N; i++) {
            uint8_t exp_w = LI3301A_ROM[m.rom_row][m.rom_col];
            li3301a_step_autonomous(&m);
            if (m.ate_rom_out == exp_w) matched++;
        }
        bool ok = (matched == N);
        printf("[%s] ATE Suite 1 (NOE=1, COL1=0) ROM Readout on COL3..10 : %d/%d bytes matched\n",
               ok ? "PASS" : "FAIL", matched, N);
        if (!ok) failures++;
    }

    /* ========================================================================
     * ATE SUITE 2: External Instruction Injection (COL1_NOE=1, COL1=1 -> X20_Y=1)
     * 4-Bit Active-Low BCD ALU, Carry & RRC Verification (bypassing internal ROM!)
     * ======================================================================== */
    {
        memset(&m, 0, sizeof(m));
        li3301a_reset_at(&m, 0, 127, 15);
        /* Test 2a: LAX #0xA (active-low 5) -> CPL -> U should be 0x5 */
        ate_exec(&m, enc_lax(0xA));
        uint8_t u_lax = m.U;
        ate_exec(&m, 0xFF); /* CPL U */
        uint8_t u_cpl = m.U;

        /* Test 2b: Active-low ADD: (~0xA)=5 + (~0xC)=3 = 8 -> active-low 0x7 */
        ate_exec(&m, enc_lax(0xC)); /* U = 0xC (val 3) */
        ate_exec(&m, 0x32);         /* XCH U, M -> RAM[CA][row] = 0xC */
        ate_exec(&m, enc_lax(0xA)); /* U = 0xA (val 5) */
        ate_exec(&m, 0x48);         /* ADD U, M -> U = ~(5+3) = 0x7 */
        uint8_t u_add = m.U;

        /* Test 2c: ADC with carry set (0xE0): (~0x7)=8 + (~0xC)=3 + 1 = 12 -> active-low 0x3 */
        ate_exec(&m, 0xE0);         /* SC (carry = 1) */
        ate_exec(&m, 0xC8);         /* ADC U, M */
        uint8_t u_adc = m.U;

        /* Test 2d: RRC (0x00) div-by-2 with carry=0: U=0x3 (0011) -> {~0, 001} = 0x9, carry=~1=0 */
        ate_exec(&m, 0x60);         /* RC (carry = 0) */
        ate_exec(&m, 0x00);         /* RRC U */
        uint8_t u_rrc = m.U;
        uint8_t c_rrc = m.carry;

        bool ok = (u_lax == 0xA && u_cpl == 0x5 && u_add == 0x7 && u_adc == 0x3 && u_rrc == 0x9 && c_rrc == 0);
        printf("[%s] ATE Suite 2 (NOE=1, COL1=1) Ext Opcode ALU/Carry/RRC : LAX=%X CPL=%X ADD=%X ADC=%X RRC=%X(C=%u)\n",
               ok ? "PASS" : "FAIL", u_lax, u_cpl, u_add, u_adc, u_rrc, c_rrc);
        if (!ok) failures++;
    }

    /* ========================================================================
     * ATE SUITE 3: External Instruction Injection — Dual-Bank SRAM March Test
     * Write & read back checkerboard across West (CA4=1) and East (CA4=0) banks
     * ======================================================================== */
    {
        memset(&m, 0, sizeof(m));
        li3301a_reset_at(&m, 0, 127, 15);
        int errs = 0;
        for (int bank = 0; bank < 2; bank++) {
            for (int row = 0; row < 8; row++) {
                /* Load row & bank via 0x84: row = ~U[2:0], CA4 = U[3] */
                uint8_t u_rc = (uint8_t)((bank << 3) | ((~row) & 7u));
                ate_exec(&m, enc_lax(u_rc));
                ate_exec(&m, 0x84);
                for (int col = 0; col < 16; col++) {
                    uint8_t pat = (uint8_t)((bank * 5 + row * 3 + col) & 0xFu);
                    ate_exec(&m, enc_lax((uint8_t)col));
                    ate_exec(&m, 0x04);         /* CA[3:0] = U (preserves CA4) */
                    ate_exec(&m, enc_lax(pat)); /* U = pat */
                    ate_exec(&m, 0x32);         /* XCH U, M (writes pat) */
                }
            }
        }
        /* Read back all 256 nibbles via injected 0x12 (LD U, M) */
        for (int bank = 0; bank < 2; bank++) {
            for (int row = 0; row < 8; row++) {
                uint8_t u_rc = (uint8_t)((bank << 3) | ((~row) & 7u));
                ate_exec(&m, enc_lax(u_rc));
                ate_exec(&m, 0x84);
                for (int col = 0; col < 16; col++) {
                    uint8_t exp_pat = (uint8_t)((bank * 5 + row * 3 + col) & 0xFu);
                    ate_exec(&m, enc_lax((uint8_t)col));
                    ate_exec(&m, 0x04);
                    ate_exec(&m, 0x12); /* LD U, M */
                    if (m.U != exp_pat) errs++;
                }
            }
        }
        bool ok = (errs == 0);
        printf("[%s] ATE Suite 3 (NOE=1, COL1=1) 256x4 Dual-Bank SRAM March: %d/256 nibbles verified\n",
               ok ? "PASS" : "FAIL", 256 - errs);
        if (!ok) failures++;
    }

    /* ========================================================================
     * ATE SUITE 4: External Instruction Injection — 28-Pin LCD Pattern Test
     * Drive all 24 segments ON (0xFFFFFF) on COM0..COM3 via injected 0x88 + 0x1C
     * ======================================================================== */
    {
        memset(&m, 0, sizeof(m));
        li3301a_reset_at(&m, 0, 127, 15);
        /* Fill West row 2 cols 0x10..0x1F with 0x0 (active-low 0xF -> all LCD bits = 1!) */
        ate_exec(&m, enc_lax(0x8 | ((~2) & 7))); /* West, row 2 */
        ate_exec(&m, 0x84);
        for (int col = 0; col < 16; col++) {
            ate_exec(&m, enc_lax((uint8_t)col));
            ate_exec(&m, 0x04);
            ate_exec(&m, enc_lax(0x0)); /* ~0x0 = 0xF -> both LCD bits = 11 */
            ate_exec(&m, 0x32);
        }
        ate_exec(&m, 0x14); /* Toggle D: 0 -> 1 */

        static const uint8_t COMS[4] = {0xE, 0xD, 0xB, 0x7};
        for (int c = 0; c < 4; c++) {
            ate_exec(&m, enc_lax(0xF));
            ate_exec(&m, 0x04); /* CA = 0x1F */
            for (int s = 0; s < 12; s++) ate_exec(&m, 0x88); /* 12x 2-bit shift -> B = 0xFFFFFF */
            ate_exec(&m, enc_lax(COMS[c]));
            ate_exec(&m, 0x1C); /* LCD_LOAD Q<-B, latch COM[c] */
        }
        bool ok = (m.lcd.lit_mask[0] == 0xFFFFFFu && m.lcd.lit_mask[1] == 0xFFFFFFu &&
                   m.lcd.lit_mask[2] == 0xFFFFFFu && m.lcd.lit_mask[3] == 0xFFFFFFu);
        printf("[%s] ATE Suite 4 (NOE=1, COL1=1) 28-Pin LCD All-ON Test   : COM0..3=[%06X,%06X,%06X,%06X]\n",
               ok ? "PASS" : "FAIL",
               (unsigned)m.lcd.lit_mask[0], (unsigned)m.lcd.lit_mask[1],
               (unsigned)m.lcd.lit_mask[2], (unsigned)m.lcd.lit_mask[3]);
        if (!ok) failures++;
    }

    /* ========================================================================
     * ATE SUITE 5: External Instruction Injection — X28 KeyScan, KEYR & STOP/Wake
     * ======================================================================== */
    {
        memset(&m, 0, sizeof(m));
        li3301a_reset_at(&m, 0, 127, 15);
        /* Shift pattern 0b1000000000 (bit9 = COL1 only) into X28 via 1x 0xD0 + 9x 0x50 */
        ate_exec(&m, 0xD0);
        for (int i = 0; i < 9; i++) ate_exec(&m, 0x50);
        uint16_t x28_pat = m.x28_cols;
        /* Close KEY_7 (COL1, ROW1 -> Z[3]=0 -> key_z = 0x7) and inject 0x5C KEYR */
        li3301a_set_key(&m, KEY_7, true);
        ate_exec(&m, 0x5C);
        uint8_t u_key = m.U;
        li3301a_set_key(&m, KEY_7, false);

        /* Inject 0xFD STOP -> verify halt -> assert KEY_ON -> verify wake */
        ate_exec(&m, 0xFD);
        uint8_t halted_ok = (m.run == 0);
        li3301a_set_key(&m, KEY_ON, true);
        uint8_t woke_ok = (m.run == 1);

        bool ok = (x28_pat == 0x200u && u_key == 0x7u && halted_ok && woke_ok);
        printf("[%s] ATE Suite 5 (NOE=1, COL1=1) X28/KEYR/STOP/Wake Test  : X28=0x%03X KEYR=0x%X halt=%u wake=%u\n",
               ok ? "PASS" : "FAIL", x28_pat, u_key, halted_ok, woke_ok);
        if (!ok) failures++;
    }

    (void)enc_lba_w2;
    printf("\nLI3301A FACTORY ATE SIMULATION %s (%d failures)\n",
           failures == 0 ? "PASSED (5/5 SUITES)" : "FAILED", failures);
    return failures == 0 ? 0 : 1;
}
