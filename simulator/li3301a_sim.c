/* LI3301A Pure Autonomous Cycle-by-Cycle ROM Simulator — Win32 API (GDI32 + User32)
 * Zero high-level math emulation: executes directly on the real 4,096-byte LI3301A ROM
 * using the extracted HistoryFetch address generator, 111-MOS 4-bit adder, borrow-skip
 * receiver, X28/Z[3:0] 40-key physical switch matrix, and 28-pin COM/SEG LCD decoder.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "li3301a_core.h"
#include "li3301a_skin.h"

#define WIN_W_COLLAPSED 372
#define WIN_W_EXPANDED  780
#define WIN_H           660
#define SKIN_X          8
#define SKIN_Y          4
#define INSP_X          374
#define INSP_W          396
#define TIMER_CPU     1
#define STATE_MAGIC   0x4C335354u /* "L3ST" */
#define STATE_VERSION 2u
#define LOGO_FILE_W   L"logo.png"

/* Minimal Win32 GDI+ Flat C API declarations (for alpha-blended external logo.png) */
typedef struct {
    UINT32 GdiplusVersion;
    void  *DebugEventCallback;
    BOOL   SuppressBackgroundThread;
    BOOL   SuppressExternalCodecs;
} GdiplusStartupInput;

typedef int GpStatus;
typedef void GpImage;
typedef void GpBitmap;
typedef void GpGraphics;

extern GpStatus WINAPI GdiplusStartup(ULONG_PTR *token, const GdiplusStartupInput *input, void *output);
extern void     WINAPI GdiplusShutdown(ULONG_PTR token);
extern GpStatus WINAPI GdipCreateBitmapFromFile(const WCHAR *filename, GpBitmap **bitmap);
extern GpStatus WINAPI GdipGetImageWidth(GpImage *image, UINT *width);
extern GpStatus WINAPI GdipGetImageHeight(GpImage *image, UINT *height);
extern GpStatus WINAPI GdipCreateFromHDC(HDC hdc, GpGraphics **graphics);
extern GpStatus WINAPI GdipSetInterpolationMode(GpGraphics *graphics, int mode);
extern GpStatus WINAPI GdipDrawImageRectI(GpGraphics *graphics, GpImage *image, int x, int y, int w, int h);
extern GpStatus WINAPI GdipDeleteGraphics(GpGraphics *graphics);
extern GpStatus WINAPI GdipDisposeImage(GpImage *image);

typedef struct {
    uint32_t magic;
    uint32_t version;
    uint32_t struct_size;
    uint32_t rom_crc32;
    li3301a_machine_t m;
} li3301a_savestate_t;

#define NUM_CTRL_BTNS 6
typedef struct {
    li3301a_machine_t m;
    RECT btn_rects[SKIN_BTN_COUNT];
    RECT ctrl_rects[NUM_CTRL_BTNS];
    RECT toggle_rect;    /* Top header/logo area above LCD to toggle right inspector panel */
    bool show_inspector; /* Default false (collapsed) */
    int pressed_btn;     /* -1, 0..SKIN_BTN_COUNT-1 keypad, 100..105 inspector controls */
    char rom_path[MAX_PATH];
    char state_path[MAX_PATH];
    ULONG_PTR gdip_token;
    GpBitmap *logo_bmp;
    UINT      logo_w, logo_h;
    HFONT font_title, font_btn, font_small, font_lcd_icon, font_lcd_m, font_mono;
} app_t;

static app_t g_app;

static void derive_state_path(const char *rom_path, char *out, size_t n) {
    /* Extract ROM filename stem and place "<stem>.state" in current directory */
    const char *base = rom_path;
    for (const char *p = rom_path; *p; p++) {
        if (*p == '\\' || *p == '/') base = p + 1;
    }
    char stem[MAX_PATH];
    strncpy(stem, base, sizeof(stem) - 1);
    stem[sizeof(stem) - 1] = '\0';
    char *dot = strrchr(stem, '.');
    if (dot && dot != stem) *dot = '\0';
    if (stem[0] == '\0') strcpy(stem, "li3301a");
    snprintf(out, n, "%s.state", stem);
}

static bool load_external_rom(const char *arg_path, char *loaded_path, size_t n) {
    if (arg_path && arg_path[0]) {
        if (li3301a_load_rom_file(arg_path)) {
            snprintf(loaded_path, n, "%s", arg_path);
            return true;
        }
        return false;
    }
    static const char *CANDIDATES[3] = {"li3301a.rom", "li3301a_rom.bin", "li3301a_rom.hex"};
    for (int i = 0; i < 3; i++) {
        if (li3301a_load_rom_file(CANDIDATES[i])) {
            snprintf(loaded_path, n, "%s", CANDIDATES[i]);
            return true;
        }
    }
    return false;
}

static bool save_machine_state(const li3301a_machine_t *m, uint32_t rom_crc32, const char *path) {
    li3301a_savestate_t st;
    memset(&st, 0, sizeof(st));
    st.magic       = STATE_MAGIC;
    st.version     = STATE_VERSION;
    st.struct_size = (uint32_t)sizeof(li3301a_machine_t);
    st.rom_crc32   = rom_crc32;
    st.m           = *m;
    /* Clear transient physical key-held matrix so no key stays stuck on next boot */
    memset(st.m.key_held, 0, sizeof(st.m.key_held));
    st.m.key_z = li3301a_sample_key_z(&st.m);

    FILE *f = fopen(path, "wb");
    if (!f) return false;
    bool ok = (fwrite(&st, sizeof(st), 1, f) == 1);
    fclose(f);
    return ok;
}

static bool load_machine_state(li3301a_machine_t *m, uint32_t expected_rom_crc32, const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    li3301a_savestate_t st;
    bool ok = (fread(&st, sizeof(st), 1, f) == 1);
    fclose(f);
    if (!ok || st.magic != STATE_MAGIC || st.version != STATE_VERSION ||
        st.struct_size != (uint32_t)sizeof(li3301a_machine_t) ||
        st.rom_crc32 != expected_rom_crc32) {
        return false;
    }
    *m = st.m;
    memset(m->key_held, 0, sizeof(m->key_held));
    m->key_z = li3301a_sample_key_z(m);
    lcd_decode_board(&m->lcd);
    return true;
}

static void draw_skin(HDC hdc) {
    BITMAPINFO bmi;
    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = SKIN_W;
    bmi.bmiHeader.biHeight = -SKIN_H; /* top-down 24-bit BGR DIB */
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 24;
    bmi.bmiHeader.biCompression = BI_RGB;
    SetDIBitsToDevice(hdc, SKIN_X, SKIN_Y, SKIN_W, SKIN_H, 0, 0, 0, SKIN_H, SKIN_BGR, &bmi, DIB_RGB_COLORS);

    /* Composite external logo.png (if present): native size (scaled down only if larger
     * than the top header), left-aligned and vertically centered in the top faceplate strip. */
    if (g_app.logo_bmp && g_app.logo_w > 0 && g_app.logo_h > 0) {
        const int hdr_top = 12, hdr_bot = 82;
        const int max_w = SKIN_W - 48;          /* 308 px */
        const int max_h = hdr_bot - hdr_top;    /* 70 px */
        int dw = (int)g_app.logo_w;
        int dh = (int)g_app.logo_h;
        if (dw > max_w) {
            dh = (dh * max_w + dw / 2) / dw;
            dw = max_w;
        }
        if (dh > max_h) {
            dw = (dw * max_h + dh / 2) / dh;
            dh = max_h;
        }
        int lx = SKIN_X + 24;
        int ly = SKIN_Y + hdr_top + (max_h - dh) / 2;
        GpGraphics *gfx = NULL;
        if (GdipCreateFromHDC(hdc, &gfx) == 0 && gfx) {
            GdipSetInterpolationMode(gfx, 7); /* InterpolationModeHighQualityBicubic */
            GdipDrawImageRectI(gfx, g_app.logo_bmp, lx, ly, dw, dh);
            GdipDeleteGraphics(gfx);
        }
    }
}

static POINT lcd_slant_pt(int x0, int y0, int h, int lx, int ly) {
    POINT p;
    /* Authentic ~8-degree rightward italic slant (4x supersampled coordinates) */
    p.x = x0 + lx + ((h - ly) * 16 + h / 2) / h;
    p.y = y0 + ly;
    return p;
}

static void draw_lcd_poly(HDC hdc, int x0, int y0, int h, const int (*pts)[2], int n,
                          HBRUSH br, HPEN pen) {
    POINT pp[8];
    for (int i = 0; i < n; i++) {
        pp[i] = lcd_slant_pt(x0, y0, h, pts[i][0], pts[i][1]);
    }
    HGDIOBJ ob = SelectObject(hdc, br);
    HGDIOBJ op = SelectObject(hdc, pen);
    Polygon(hdc, pp, n);
    SelectObject(hdc, ob);
    SelectObject(hdc, op);
}

static void draw_7seg_ss(HDC hdc, int x, int y, int w, int h, uint8_t mask,
                         HBRUSH br_on, HPEN pen_on) {
    if (mask == 0) return;
    /* 4x supersampled geometry: w=54 (13.5px), h=136 (34px), stroke t=12, miter gap g=3 */
    int t  = 12;
    int g  = 3;
    int hh = h / 2;
    int h2 = t / 2;

    int segA[4][2] = {{g, 0}, {w - g, 0}, {w - t - g, t}, {t + g, t}};
    int segB[5][2] = {{w, g}, {w, hh - g}, {w - h2, hh - 1}, {w - t, hh - h2 - 1}, {w - t, t + g}};
    int segC[5][2] = {{w - h2, hh + 1}, {w, hh + g}, {w, h - g}, {w - t, h - t - g}, {w - t, hh + h2 + 1}};
    int segD[4][2] = {{t + g, h - t}, {w - t - g, h - t}, {w - g, h}, {g, h}};
    int segE[5][2] = {{0, hh + g}, {h2, hh + 1}, {t, hh + h2 + 1}, {t, h - t - g}, {0, h - g}};
    int segF[5][2] = {{0, g}, {t, t + g}, {t, hh - h2 - 1}, {h2, hh - 1}, {0, hh - g}};
    int segG[6][2] = {{g + 2, hh}, {t + 1, hh - h2}, {w - t - 1, hh - h2}, {w - g - 2, hh}, {w - t - 1, hh + h2}, {t + 1, hh + h2}};

    const int (*polys[7])[2] = {segA, segB, segC, segD, segE, segF, segG};
    const int counts[7] = {4, 5, 5, 4, 5, 5, 6};

    for (int i = 0; i < 7; i++) {
        if ((mask >> i) & 1u) {
            draw_lcd_poly(hdc, x, y, h, polys[i], counts[i], br_on, pen_on);
        }
    }
    if ((mask >> 7) & 1u) {
        RECT dp = {x + w + 7, y + h - 13, x + w + 20, y + h};
        FillRect(hdc, &dp, br_on);
    }
}

/* Render the REAL 13-position Sharp EL-506 (LI3301A) LCD using 4x supersampled anti-aliasing!
 * Draws chamfered slanted 7-segment polygons and English annunciators at 4x resolution, then
 * 4x4 box-filters onto the restored LCD glass with crisp dark LCD ink and subtle polarizer shadow. */
static void draw_lcd(HDC hdc, const app_t *app) {
    if (!app->m.run) return; /* Restored skin already shows clean unpowered LCD glass */

    const int SS = 4;
    const int lw = SKIN_LCD_X1 - SKIN_LCD_X0;
    const int lh = SKIN_LCD_Y1 - SKIN_LCD_Y0;
    const int sw = lw * SS;
    const int sh = lh * SS;
    int gx0 = SKIN_X + SKIN_LCD_X0;
    int gy0 = SKIN_Y + SKIN_LCD_Y0;

    /* 1. Render crisp monochrome coverage mask at 4x resolution */
    HDC mask_dc = CreateCompatibleDC(hdc);
    BITMAPINFO mbmi;
    memset(&mbmi, 0, sizeof(mbmi));
    mbmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    mbmi.bmiHeader.biWidth       = sw;
    mbmi.bmiHeader.biHeight      = -sh;
    mbmi.bmiHeader.biPlanes      = 1;
    mbmi.bmiHeader.biBitCount    = 32;
    mbmi.bmiHeader.biCompression = BI_RGB;
    uint32_t *mbits = NULL;
    HBITMAP mbmp = CreateDIBSection(mask_dc, &mbmi, DIB_RGB_COLORS, (void **)&mbits, NULL, 0);
    HGDIOBJ old_mbmp = SelectObject(mask_dc, mbmp);
    memset(mbits, 0, (size_t)sw * (size_t)sh * 4);

    HBRUSH br_w  = CreateSolidBrush(RGB(255, 255, 255));
    HPEN   pen_w = CreatePen(PS_SOLID, 1, RGB(255, 255, 255));
    const uint8_t *pb = app->m.lcd.pos_bytes;

    /* All 7 physical icons from pos 12 rendered at 4x resolution for razor-sharp edges:
     * Left column (x=4): LRN, GRAD, RAD, DEG stacked vertically
     * Center-left column (x=48): STAT at top, M & E in matching bold font with minus bar centered between them */
    SetBkMode(mask_dc, TRANSPARENT);
    SetTextColor(mask_dc, RGB(255, 255, 255));
    struct { const char *txt; uint8_t mask; int dx, dy; bool large_me; } icons[7] = {
        {"LRN",  0x01,  4,  4, false},
        {"GRAD", 0x10,  4, 16, false},
        {"RAD",  0x20,  4, 28, false},
        {"DEG",  0x40,  4, 41, false},
        {"STAT", 0x02, 41,  2, false},
        {"M",    0x04, 48, 13, true},
        {"E",    0x08, 49, 36, true},
    };
    for (int i = 0; i < 7; i++) {
        if ((pb[12] & icons[i].mask) != 0) {
            SelectObject(mask_dc, icons[i].large_me ? app->font_lcd_m : app->font_lcd_icon);
            TextOutA(mask_dc, icons[i].dx * SS, icons[i].dy * SS, icons[i].txt, (int)strlen(icons[i].txt));
        }
    }

    /* 1 minus flag ahead: pos 6 bit 6 (COM2 x SEG4), centered directly between M and E */
    if ((pb[6] >> 6) & 1u) {
        POINT mp[6] = {
            {48 * SS,      28 * SS + 5},
            {48 * SS + 5,  28 * SS},
            {48 * SS + 35, 28 * SS},
            {48 * SS + 40, 28 * SS + 5},
            {48 * SS + 35, 28 * SS + 11},
            {48 * SS + 5,  28 * SS + 11},
        };
        HGDIOBJ ob = SelectObject(mask_dc, br_w);
        HGDIOBJ op = SelectObject(mask_dc, pen_w);
        Polygon(mask_dc, mp, 6);
        SelectObject(mask_dc, ob);
        SelectObject(mask_dc, op);
    }

    /* 11 slanted 7-segment-with-dot digits left-to-right: pos 7,8,9,10,11,0,1,2,3,4,5 */
    static const int PHYS_ORDER[11] = {7, 8, 9, 10, 11, 0, 1, 2, 3, 4, 5};
    for (int i = 0; i < 11; i++) {
        draw_7seg_ss(mask_dc, 67 * SS + i * 77, 11 * SS, 53, 134, pb[PHYS_ORDER[i]], br_w, pen_w);
    }
    GdiFlush();

    /* 2. 4x4 box-filter downsample to 0..255 alpha and composite onto restored LCD glass */
    uint8_t cov[64 * 300];
    for (int y = 0; y < lh; y++) {
        for (int x = 0; x < lw; x++) {
            uint32_t sum = 0;
            for (int sy = 0; sy < SS; sy++) {
                const uint32_t *row = mbits + (size_t)(y * SS + sy) * (size_t)sw + (size_t)(x * SS);
                sum += (row[0] & 0xFFu) + (row[1] & 0xFFu) + (row[2] & 0xFFu) + (row[3] & 0xFFu);
            }
            cov[y * lw + x] = (uint8_t)(sum / 16u);
        }
    }

    HDC out_dc = CreateCompatibleDC(hdc);
    BITMAPINFO obmi;
    memset(&obmi, 0, sizeof(obmi));
    obmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    obmi.bmiHeader.biWidth       = lw;
    obmi.bmiHeader.biHeight      = -lh;
    obmi.bmiHeader.biPlanes      = 1;
    obmi.bmiHeader.biBitCount    = 32;
    obmi.bmiHeader.biCompression = BI_RGB;
    uint32_t *obits = NULL;
    HBITMAP obmp = CreateDIBSection(out_dc, &obmi, DIB_RGB_COLORS, (void **)&obits, NULL, 0);
    HGDIOBJ old_obmp = SelectObject(out_dc, obmp);

    for (int y = 0; y < lh; y++) {
        for (int x = 0; x < lw; x++) {
            int sx = SKIN_LCD_X0 + x;
            int sy = SKIN_LCD_Y0 + y;
            const uint8_t *bg = &SKIN_BGR[(sy * SKIN_W + sx) * 3];
            int b = bg[0], g = bg[1], r = bg[2];

            /* Subtle LCD polarizer shadow (+1, +1) at ~22% opacity */
            if (x > 0 && y > 0) {
                int sh_a = (cov[(y - 1) * lw + (x - 1)] * 56) / 255;
                if (sh_a > 0) {
                    r = (r * (255 - sh_a) + 60 * sh_a) / 255;
                    g = (g * (255 - sh_a) + 64 * sh_a) / 255;
                    b = (b * (255 - sh_a) + 56 * sh_a) / 255;
                }
            }
            /* Crisp dark liquid-crystal ink (RGB 26, 30, 26) */
            int a = cov[y * lw + x];
            if (a > 0) {
                r = (r * (255 - a) + 26 * a) / 255;
                g = (g * (255 - a) + 30 * a) / 255;
                b = (b * (255 - a) + 26 * a) / 255;
            }
            obits[y * lw + x] = (uint32_t)((r << 16) | (g << 8) | b);
        }
    }
    GdiFlush();
    BitBlt(hdc, gx0, gy0, lw, lh, out_dc, 0, 0, SRCCOPY);

    SelectObject(out_dc, old_obmp); DeleteObject(obmp); DeleteDC(out_dc);
    SelectObject(mask_dc, old_mbmp); DeleteObject(mbmp); DeleteDC(mask_dc);
    DeleteObject(br_w); DeleteObject(pen_w);
}

static void draw_button(HDC hdc, RECT rc, const char *label, COLORREF bg, COLORREF fg,
                        bool pressed, HFONT f_btn) {
    COLORREF fill = pressed ? RGB((GetRValue(bg)*3)/4, (GetGValue(bg)*3)/4, (GetBValue(bg)*3)/4) : bg;
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, pressed ? RGB(255, 210, 90) : RGB(110, 120, 134));
    HGDIOBJ ob = SelectObject(hdc, br), op = SelectObject(hdc, pen);
    RoundRect(hdc, rc.left, rc.top, rc.right, rc.bottom, 6, 6);
    SelectObject(hdc, ob); SelectObject(hdc, op);
    DeleteObject(br); DeleteObject(pen);

    SetBkMode(hdc, TRANSPARENT);
    SelectObject(hdc, f_btn);
    SetTextColor(hdc, fg);
    RECT t_rc = rc;
    if (pressed) OffsetRect(&t_rc, 1, 1);
    DrawTextA(hdc, label, -1, &t_rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

static void draw_inspector(HDC hdc, const app_t *app) {
    RECT panel = {INSP_X, 10, INSP_X + INSP_W, WIN_H - 10};
    HBRUSH br_bg = CreateSolidBrush(RGB(18, 22, 29));
    HPEN pen_bd = CreatePen(PS_SOLID, 1, RGB(64, 74, 88));
    HGDIOBJ ob = SelectObject(hdc, br_bg), op = SelectObject(hdc, pen_bd);
    RoundRect(hdc, panel.left, panel.top, panel.right, panel.bottom, 8, 8);
    SelectObject(hdc, ob); SelectObject(hdc, op);
    DeleteObject(br_bg); DeleteObject(pen_bd);

    const li3301a_machine_t *m = &app->m;
    static const char *SP_NAMES[4] = {"1 Hz", "60 Hz", "64 kHz", "256 kHz"};

    SetBkMode(hdc, TRANSPARENT);
    SelectObject(hdc, app->font_title);
    SetTextColor(hdc, RGB(126, 206, 255));
    TextOutA(hdc, INSP_X + 12, 18, "LI3301A AUTONOMOUS ROM EXECUTION", 32);

    SelectObject(hdc, app->font_mono);
    char lines[12][72];
    int n = 0;
    snprintf(lines[n++], 72, "Mode  : REAL-TIME HW (%s)  Cyc=%llu",
             m->running ? SP_NAMES[m->speed_idx] : "PAUSED",
             (unsigned long long)m->cycles);
    snprintf(lines[n++], 72, "PC    : row=%02u col=%03u  flg=%u west=%d",
             m->rom_row, m->rom_col, m->ctx_flag, (int)m->ctx_west);
    snprintf(lines[n++], 72, "Acc U : %2u (0x%X)  CA=0x%02X Row=%u Cy=%u",
             m->U, m->U, m->ca, m->row, m->carry);
    snprintf(lines[n++], 72, "RAM0-3: [%2u, %2u, %2u, %2u]   RUN=%u",
             li3301a_ram_read(m, m->ca, 0), li3301a_ram_read(m, m->ca, 1),
             li3301a_ram_read(m, m->ca, 2), li3301a_ram_read(m, m->ca, 3), m->run);
    snprintf(lines[n++], 72, "LCD   : D=%u P=%u bus=%u COM=0x%X Slots=0x%02X",
             m->D, m->P, m->bus, m->com_mask, m->lcd.slot_valid);
    snprintf(lines[n++], 72, "B24   : 0x%06X   Q24: 0x%06X", (unsigned)m->B, (unsigned)m->Q);
    snprintf(lines[n++], 72, "Stack : [%03X,%03X,%03X,%03X] Z=0x%X",
             m->hist_stack[0], m->hist_stack[1], m->hist_stack[2], m->hist_stack[3], m->key_z);

    for (int i = 0; i < n; i++) {
        SetTextColor(hdc, (i == 0) ? RGB(110, 235, 145) : RGB(214, 226, 236));
        TextOutA(hdc, INSP_X + 12, 42 + i * 19, lines[i], (int)strlen(lines[i]));
    }

    /* Live X28 10-Column Keyboard Scan Register LED Bar */
    int ky = 180;
    SetTextColor(hdc, RGB(126, 206, 255));
    TextOutA(hdc, INSP_X + 12, ky, "X28 KEYBOARD SCAN (COL10..COL1):", 32);
    HBRUSH br_x1 = CreateSolidBrush(RGB(240, 185, 65));
    HBRUSH br_x0 = CreateSolidBrush(RGB(42, 48, 58));
    for (int bit = 9; bit >= 0; bit--) {
        bool on = ((m->x28_cols >> bit) & 1u) != 0;
        int x = INSP_X + 14 + (9 - bit) * 35;
        RECT rc = {x, ky + 18, x + 30, ky + 34};
        FillRect(hdc, &rc, on ? br_x1 : br_x0);
        char cl[8];
        snprintf(cl, sizeof(cl), "C%d", bit + 1);
        SetTextColor(hdc, on ? RGB(16, 20, 24) : RGB(140, 154, 170));
        DrawTextA(hdc, cl, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    DeleteObject(br_x1);
    DeleteObject(br_x0);

    /* Rolling 8-Line Real ROM Disassembly Trace */
    int dy = 224;
    SetTextColor(hdc, RGB(126, 206, 255));
    TextOutA(hdc, INSP_X + 12, dy, "LIVE ROM EXECUTION TRACE:", 25);
    for (int i = 0; i < m->hist_count; i++) {
        const rom_hist_t *h = &m->hist[i];
        char ln[72];
        snprintf(ln, sizeof(ln), "%s(%02u,%03u) %02X %s %-20s",
                 (i == m->hist_count - 1) ? ">" : " ",
                 h->row, h->col, h->word, h->en ? "EN" : "--", h->disasm);
        SetTextColor(hdc, (i == m->hist_count - 1) ? RGB(255, 224, 110) : RGB(176, 192, 208));
        TextOutA(hdc, INSP_X + 12, dy + 18 + i * 17, ln, (int)strlen(ln));
    }

    /* Live 28-Pin 4-COM x 24-SEG LCD Matrix */
    int my = 382;
    SetTextColor(hdc, RGB(126, 206, 255));
    TextOutA(hdc, INSP_X + 12, my, "28-PIN LCD MATRIX (4 COM x SEG3..26):", 37);
    HBRUSH br_lit = CreateSolidBrush(RGB(110, 235, 145));
    HBRUSH br_drk = CreateSolidBrush(RGB(42, 48, 58));
    for (int com = 0; com < 4; com++) {
        char cl[8];
        snprintf(cl, sizeof(cl), "COM%d", com);
        SetTextColor(hdc, RGB(180, 194, 210));
        TextOutA(hdc, INSP_X + 12, my + 20 + com * 18, cl, 4);
        for (int seg = 0; seg < 24; seg++) {
            int bit = 23 - seg;
            bool on = ((m->lcd.lit_mask[com] >> bit) & 1u) != 0;
            RECT cell = {INSP_X + 54 + seg * 13, my + 22 + com * 18,
                         INSP_X + 54 + seg * 13 + 10, my + 22 + com * 18 + 13};
            FillRect(hdc, &cell, on ? br_lit : br_drk);
        }
    }
    DeleteObject(br_lit);
    DeleteObject(br_drk);

    /* Control buttons (2 rows of 3) */
    const char *lbls[NUM_CTRL_BTNS] = {
        "Step", m->running ? "Pause" : "Run", SP_NAMES[m->speed_idx],
        "KeyScan", "LCDLoop", "ColdBoot"
    };
    COLORREF cols[NUM_CTRL_BTNS] = {
        RGB(46,118,168), RGB(56,132,92), RGB(92,82,138),
        RGB(64,104,122), RGB(64,104,122), RGB(148,62,54)
    };
    for (int i = 0; i < NUM_CTRL_BTNS; i++) {
        draw_button(hdc, app->ctrl_rects[i], lbls[i], cols[i], RGB(255,255,255),
                    app->pressed_btn == 100 + i, app->font_small);
    }
}

static void layout_rects(app_t *app) {
    app->toggle_rect.left   = SKIN_X;
    app->toggle_rect.top    = 0;
    app->toggle_rect.right  = SKIN_X + SKIN_W;
    app->toggle_rect.bottom = SKIN_Y + SKIN_LCD_Y0;

    for (int i = 0; i < SKIN_BTN_COUNT; i++) {
        app->btn_rects[i].left   = SKIN_X + SKIN_BUTTONS[i].x0;
        app->btn_rects[i].top    = SKIN_Y + SKIN_BUTTONS[i].y0;
        app->btn_rects[i].right  = SKIN_X + SKIN_BUTTONS[i].x1;
        app->btn_rects[i].bottom = SKIN_Y + SKIN_BUTTONS[i].y1;
    }
    int cw = 118, ch = 34, cgx = 10, cgy = 8;
    int cy0 = WIN_H - 96;
    for (int i = 0; i < NUM_CTRL_BTNS; i++) {
        int r = i / 3, c = i % 3;
        app->ctrl_rects[i].left   = INSP_X + 10 + c * (cw + cgx);
        app->ctrl_rects[i].top    = cy0 + r * (ch + cgy);
        app->ctrl_rects[i].right  = app->ctrl_rects[i].left + cw;
        app->ctrl_rects[i].bottom = app->ctrl_rects[i].top + ch;
    }
}

static void apply_window_size(HWND hwnd, bool expanded) {
    DWORD style = (DWORD)GetWindowLongA(hwnd, GWL_STYLE);
    RECT wr = {0, 0, expanded ? WIN_W_EXPANDED : WIN_W_COLLAPSED, WIN_H};
    AdjustWindowRect(&wr, style, FALSE);
    SetWindowPos(hwnd, NULL, 0, 0, wr.right - wr.left, wr.bottom - wr.top,
                 SWP_NOMOVE | SWP_NOZORDER);
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    static int tick_div = 0;
    switch (msg) {
        case WM_CREATE:
            layout_rects(&g_app);
            SetTimer(hwnd, TIMER_CPU, 16, NULL); /* ~60 Hz timer */
            return 0;

        case WM_TIMER:
            if (wp == TIMER_CPU && g_app.m.running && g_app.m.run) {
                int sp = g_app.m.speed_idx;
                int steps = 0;
                if (sp == 0) { if (++tick_div >= 60) { tick_div = 0; steps = 1; } }
                else if (sp == 1) steps = 1;
                else if (sp == 2) steps = 1000;
                else steps = 4000;
                for (int k = 0; k < steps; k++) li3301a_step_autonomous(&g_app.m);
                if (steps > 0) InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;

        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT) {
                POINT pt;
                GetCursorPos(&pt);
                ScreenToClient(hwnd, &pt);
                if (PtInRect(&g_app.toggle_rect, pt)) {
                    SetCursor(LoadCursor(NULL, IDC_HAND));
                    return TRUE;
                }
            }
            break;

        case WM_LBUTTONDOWN: {
            POINT pt = {(short)LOWORD(lp), (short)HIWORD(lp)};
            g_app.pressed_btn = -1;
            if (PtInRect(&g_app.toggle_rect, pt)) {
                g_app.show_inspector = !g_app.show_inspector;
                apply_window_size(hwnd, g_app.show_inspector);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            for (int i = 0; i < SKIN_BTN_COUNT; i++) {
                if (PtInRect(&g_app.btn_rects[i], pt)) {
                    g_app.pressed_btn = i;
                    li3301a_set_key(&g_app.m, SKIN_BUTTONS[i].key, true);
                    SetCapture(hwnd);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
            }
            if (g_app.show_inspector) {
                for (int i = 0; i < NUM_CTRL_BTNS; i++) {
                    if (PtInRect(&g_app.ctrl_rects[i], pt)) {
                        g_app.pressed_btn = 100 + i;
                        if (i == 0) { g_app.m.running = false; li3301a_step_autonomous(&g_app.m); }
                        else if (i == 1) g_app.m.running = !g_app.m.running;
                        else if (i == 2) g_app.m.speed_idx = (g_app.m.speed_idx + 1) % 4;
                        else if (i == 3) { li3301a_reset_at(&g_app.m, 0, 98, 15); g_app.m.running = true; }
                        else if (i == 4) { li3301a_reset_at(&g_app.m, 0, 116, 0); g_app.m.running = true; }
                        else if (i == 5) { li3301a_reset_at(&g_app.m, 0, 127, 15); g_app.m.running = true; }
                        SetCapture(hwnd);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                }
            }
            return 0;
        }

        case WM_LBUTTONUP:
            if (g_app.pressed_btn != -1) {
                if (g_app.pressed_btn >= 0 && g_app.pressed_btn < SKIN_BTN_COUNT) {
                    li3301a_set_key(&g_app.m, SKIN_BUTTONS[g_app.pressed_btn].key, false);
                }
                g_app.pressed_btn = -1;
                ReleaseCapture();
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;

        case WM_CHAR: {
            calc_key_t k = KEY_NONE;
            switch ((char)wp) {
                case '0': k = KEY_0; break; case '1': k = KEY_1; break;
                case '2': k = KEY_2; break; case '3': k = KEY_3; break;
                case '4': k = KEY_4; break; case '5': k = KEY_5; break;
                case '6': k = KEY_6; break; case '7': k = KEY_7; break;
                case '8': k = KEY_8; break; case '9': k = KEY_9; break;
                case '+': k = KEY_ADD; break; case '-': k = KEY_SUB; break;
                case '*': case 'x': case 'X': k = KEY_MUL; break;
                case '/': k = KEY_DIV; break;
                case '.': k = KEY_DOT; break;
                case '^': k = KEY_YX; break;
                case '(': k = KEY_LPAREN; break;
                case ')': k = KEY_RPAREN; break;
                case '=': case '\r': k = KEY_EQ; break;
                case '\b': case 27: k = KEY_CE; break;
                case 'c': case 'C': k = KEY_ON; break;
                default: break;
            }
            if (k != KEY_NONE) {
                li3301a_set_key(&g_app.m, k, true);
                for (int cy = 0; cy < 20000 && g_app.m.run; cy++) li3301a_step_autonomous(&g_app.m);
                li3301a_set_key(&g_app.m, k, false);
                for (int cy = 0; cy < 20000 && g_app.m.run; cy++) li3301a_step_autonomous(&g_app.m);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT cr; GetClientRect(hwnd, &cr);
            HDC mem = CreateCompatibleDC(hdc);
            HBITMAP bmp = CreateCompatibleBitmap(hdc, cr.right, cr.bottom);
            HGDIOBJ old_bmp = SelectObject(mem, bmp);

            HBRUSH br_ch = CreateSolidBrush(RGB(28, 32, 40));
            FillRect(mem, &cr, br_ch);
            DeleteObject(br_ch);

            /* Authentic Levis / Sharp LI3301A 1985 photo skin + live 28-pin LCD */
            draw_skin(mem);
            draw_lcd(mem, &g_app);
            if (g_app.pressed_btn >= 0 && g_app.pressed_btn < SKIN_BTN_COUNT) {
                RECT pr = g_app.btn_rects[g_app.pressed_btn];
                HPEN pen_p = CreatePen(PS_SOLID, 2, RGB(255, 210, 60));
                HGDIOBJ op = SelectObject(mem, pen_p);
                HGDIOBJ ob = SelectObject(mem, GetStockObject(NULL_BRUSH));
                Rectangle(mem, pr.left, pr.top, pr.right, pr.bottom);
                SelectObject(mem, ob); SelectObject(mem, op);
                DeleteObject(pen_p);
            }
            if (g_app.show_inspector) draw_inspector(mem, &g_app);

            BitBlt(hdc, 0, 0, cr.right, cr.bottom, mem, 0, 0, SRCCOPY);
            SelectObject(mem, old_bmp);
            DeleteObject(bmp);
            DeleteDC(mem);
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_ERASEBKGND:
            return 1;

        case WM_DESTROY:
            KillTimer(hwnd, TIMER_CPU);
            if (g_app.state_path[0]) {
                save_machine_state(&g_app.m, LI3301A_ROM_CRC32, g_app.state_path);
            }
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

/* --------------------------------------------------------------------------
 * Autonomous ROM Execution Self-Test (--self-test)
 * -------------------------------------------------------------------------- */
static void st_format_lcd(const li3301a_machine_t *m, char *out) {
    static const int ORD[11] = {7, 8, 9, 10, 11, 0, 1, 2, 3, 4, 5};
    static const uint8_t G[11] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F, 0x27};
    static const char    C[11] = {'0','1','2','3','4','5','6','7','8','9','7'};
    int p = 0;
    if (m->lcd.pos_bytes[6] & 0x40) out[p++] = '-';
    for (int i = 0; i < 11; i++) {
        uint8_t b = m->lcd.pos_bytes[ORD[i]];
        uint8_t seg = b & 0x7F;
        if (seg == 0x00) continue;
        char ch = '?';
        if (seg == 0x40) ch = '-';
        else if (seg == 0x79) ch = 'E';
        else {
            for (int d = 0; d < 11; d++) if (seg == G[d]) { ch = C[d]; break; }
        }
        out[p++] = ch;
        if (b & 0x80) out[p++] = '.';
    }
    out[p] = '\0';
}

static void st_press(li3301a_machine_t *m, calc_key_t k, int hold, int rel) {
    li3301a_set_key(m, k, true);
    for (int i = 0; i < hold && m->run; i++) li3301a_step_autonomous(m);
    li3301a_set_key(m, k, false);
    for (int i = 0; i < rel && m->run; i++) li3301a_step_autonomous(m);
}

static int st_check(const char *name, const calc_key_t *seq, int len,
                    const char *exp_txt, uint8_t exp_ann, uint8_t exp_run, int cycles) {
    li3301a_machine_t m;
    memset(&m, 0, sizeof(m));
    li3301a_reset_at(&m, 0, 127, 15);
    for (int i = 0; i < 15000 && m.run; i++) li3301a_step_autonomous(&m);
    for (int i = 0; i < len; i++) st_press(&m, seq[i], cycles, cycles);
    char got[32];
    st_format_lcd(&m, got);
    uint8_t ann = m.lcd.pos_bytes[12];
    if (strcmp(got, exp_txt) == 0 && ann == exp_ann && m.run == exp_run) {
        printf("PASS %-16s -> '%s' ann=0x%02X run=%u\n", name, got, ann, m.run);
        return 0;
    }
    printf("FAIL %-16s -> got '%s' ann=0x%02X run=%u (expected '%s' ann=0x%02X run=%u)\n",
           name, got, ann, m.run, exp_txt, exp_ann, exp_run);
    return 1;
}

static int run_self_test(void) {
    if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        freopen("CONOUT$", "w", stdout);
        freopen("CONOUT$", "w", stderr);
    }
    int failures = 0;
    const calc_key_t c_add[]  = {KEY_1, KEY_ADD, KEY_2, KEY_EQ};
    const calc_key_t c_mul[]  = {KEY_7, KEY_MUL, KEY_8, KEY_EQ};
    const calc_key_t c_sub[]  = {KEY_9, KEY_SUB, KEY_4, KEY_EQ};
    const calc_key_t c_div[]  = {KEY_8, KEY_DIV, KEY_2, KEY_EQ};
    const calc_key_t c_par[]  = {KEY_LPAREN, KEY_2, KEY_ADD, KEY_3, KEY_RPAREN, KEY_MUL, KEY_4, KEY_EQ};
    const calc_key_t c_sqrt[] = {KEY_2, KEY_SQRT};
    const calc_key_t c_sin[]  = {KEY_3, KEY_0, KEY_SIN};
    const calc_key_t c_cos[]  = {KEY_6, KEY_0, KEY_COS};
    const calc_key_t c_tan[]  = {KEY_4, KEY_5, KEY_TAN};
    const calc_key_t c_log[]  = {KEY_1, KEY_0, KEY_0, KEY_LOG};
    const calc_key_t c_pow[]  = {KEY_2, KEY_YX, KEY_1, KEY_0, KEY_EQ};
    const calc_key_t c_pi[]   = {KEY_2NDF, KEY_EXP};
    const calc_key_t c_mem[]  = {KEY_5, KEY_MPLUS, KEY_3, KEY_MPLUS, KEY_RM};
    const calc_key_t c_rad[]  = {KEY_DRG};
    const calc_key_t c_grad[] = {KEY_DRG, KEY_DRG};
    const calc_key_t c_off[]  = {KEY_OFF};

    failures += st_check("Cold Boot",     NULL,   0, "0.",          0x40, 1, 30000);
    failures += st_check("1 + 2 =",       c_add,  4, "3.",          0x40, 1, 30000);
    failures += st_check("7 * 8 =",       c_mul,  4, "56.",         0x40, 1, 30000);
    failures += st_check("9 - 4 =",       c_sub,  4, "5.",          0x40, 1, 30000);
    failures += st_check("8 / 2 =",       c_div,  4, "4.",          0x40, 1, 30000);
    failures += st_check("(2+3)*4 =",     c_par,  8, "20.",         0x40, 1, 30000);
    failures += st_check("sqrt(2)",       c_sqrt, 2, "1.414213562", 0x40, 1, 200000);
    failures += st_check("sin(30) DEG",   c_sin,  3, "0.5",         0x40, 1, 200000);
    failures += st_check("cos(60) DEG",   c_cos,  3, "0.5",         0x40, 1, 200000);
    failures += st_check("tan(45) DEG",   c_tan,  3, "1.",          0x40, 1, 200000);
    failures += st_check("log(100)",      c_log,  4, "2.",          0x40, 1, 200000);
    failures += st_check("2^10",          c_pow,  5, "1024.",       0x40, 1, 200000);
    failures += st_check("pi",            c_pi,   2, "3.141592654", 0x40, 1, 30000);
    failures += st_check("5 M+ 3 M+ RM",  c_mem,  5, "8.",          0x44, 1, 30000);
    failures += st_check("DRG -> RAD",    c_rad,  1, "0.",          0x20, 1, 30000);
    failures += st_check("DRG -> GRAD",   c_grad, 2, "0.",          0x10, 1, 30000);
    failures += st_check("OFF (STOP)",    c_off,  1, "",            0x00, 0, 30000);

    /* 2ndF+OFF -> ON must retain RAM (M=5, K1=7, display 12.) purely via ROM STOP/resume */
    {
        li3301a_machine_t m;
        memset(&m, 0, sizeof(m));
        li3301a_reset_at(&m, 0, 127, 15);
        for (int i = 0; i < 15000; i++) li3301a_step_autonomous(&m);
        const calc_key_t pre[] = {KEY_7, KEY_2NDF, KEY_K1, KEY_5, KEY_MPLUS, KEY_1, KEY_2, KEY_2NDF, KEY_OFF};
        for (int i = 0; i < 9; i++) st_press(&m, pre[i], 30000, 30000);
        bool off_ok = (m.run == 0);
        st_press(&m, KEY_ON, 30000, 30000);
        char d0[32]; st_format_lcd(&m, d0); uint8_t a0 = m.lcd.pos_bytes[12];
        st_press(&m, KEY_RM, 30000, 30000);
        char d1[32]; st_format_lcd(&m, d1);
        st_press(&m, KEY_3, 30000, 30000); st_press(&m, KEY_K1, 30000, 30000);
        char d2[32]; st_format_lcd(&m, d2);
        bool ok = off_ok && !strcmp(d0, "12.") && a0 == 0x44 && !strcmp(d1, "5.") && !strcmp(d2, "21.");
        printf("%s 2ndF OFF -> ON     -> '%s' ann=0x%02X, RM='%s', 3 K1='%s'\n", ok ? "PASS" : "FAIL", d0, a0, d1, d2);
        failures += ok ? 0 : 1;
    }
    /* LRN record, replay (COMP), and retention across 2ndF+OFF -> ON */
    {
        li3301a_machine_t m;
        memset(&m, 0, sizeof(m));
        li3301a_reset_at(&m, 0, 127, 15);
        for (int i = 0; i < 15000; i++) li3301a_step_autonomous(&m);
        st_press(&m, KEY_2NDF, 30000, 30000); st_press(&m, KEY_COMP, 30000, 30000);
        uint8_t a_in = m.lcd.pos_bytes[12];
        st_press(&m, KEY_2, 30000, 30000);
        st_press(&m, KEY_X2, 30000, 30000);
        char d_sq[32]; st_format_lcd(&m, d_sq);
        st_press(&m, KEY_ADD, 30000, 30000);
        st_press(&m, KEY_1, 30000, 30000);
        st_press(&m, KEY_EQ, 30000, 30000);
        char d_eq[32]; st_format_lcd(&m, d_eq);
        st_press(&m, KEY_2NDF, 30000, 30000); st_press(&m, KEY_COMP, 30000, 30000);
        uint8_t a_out = m.lcd.pos_bytes[12];
        st_press(&m, KEY_COMP, 30000, 250000);
        char d_run[32]; st_format_lcd(&m, d_run);
        /* Retain LRN program across 2ndF+OFF -> ON and replay again */
        st_press(&m, KEY_2NDF, 30000, 30000); st_press(&m, KEY_OFF, 30000, 30000);
        bool off_ok = (m.run == 0);
        st_press(&m, KEY_ON, 30000, 30000);
        st_press(&m, KEY_CE, 30000, 30000);
        st_press(&m, KEY_COMP, 30000, 250000);
        char d_ret[32]; st_format_lcd(&m, d_ret);
        bool ok = (a_in == 0x41 && a_out == 0x40 && !strcmp(d_sq, "4.") && !strcmp(d_eq, "5.")
                   && !strcmp(d_run, "5.") && off_ok && !strcmp(d_ret, "5."));
        printf("%s LRN rec/COMP/ret   -> x^2='%s' +1='%s' COMP='%s' after 2ndF+OFF='%s'\n",
               ok ? "PASS" : "FAIL", d_sq, d_eq, d_run, d_ret);
        failures += ok ? 0 : 1;
    }

    /* Test 20: ROM-bound state persistence (match accepted, CRC mismatch rejected) */
    {
        li3301a_machine_t m1, m2, m3;
        memset(&m1, 0, sizeof(m1));
        memset(&m2, 0, sizeof(m2));
        memset(&m3, 0, sizeof(m3));
        li3301a_reset_at(&m1, 0, 127, 15);
        for (int i = 0; i < 15000 && m1.run; i++) li3301a_step_autonomous(&m1);
        st_press(&m1, KEY_4, 25000, 25000);
        st_press(&m1, KEY_2, 25000, 25000);
        st_press(&m1, KEY_X_TO_M, 25000, 25000);
        const char *tmp_path = "li3301a_state_selftest.tmp";
        bool saved    = save_machine_state(&m1, LI3301A_ROM_CRC32, tmp_path);
        bool loaded   = saved && load_machine_state(&m2, LI3301A_ROM_CRC32, tmp_path);
        bool rejected = saved && !load_machine_state(&m3, LI3301A_ROM_CRC32 ^ 0x12345678u, tmp_path);
        remove(tmp_path);
        char d_before[32], d_after[32], d_rm[32];
        st_format_lcd(&m1, d_before);
        st_format_lcd(&m2, d_after);
        st_press(&m2, KEY_CE, 25000, 25000);
        st_press(&m2, KEY_RM, 25000, 25000);
        st_format_lcd(&m2, d_rm);
        bool ok = saved && loaded && rejected &&
                  !strcmp(d_before, "42.") && !strcmp(d_after, "42.") && !strcmp(d_rm, "42.");
        printf("%s State save/load    -> saved='%s' loaded='%s' RM='%s' crc_reject=%d\n",
               ok ? "PASS" : "FAIL", d_before, d_after, d_rm, rejected ? 1 : 0);
        failures += ok ? 0 : 1;
    }

    printf("\nAUTONOMOUS ROM SELF-TEST %s (%d failures)\n", failures == 0 ? "PASSED" : "FAILED", failures);
    fflush(stdout);
    return failures == 0 ? 0 : 1;
}

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE hPrev, LPSTR lpCmdLine, int nCmdShow) {
    (void)hPrev;
    bool self_test = (lpCmdLine && strstr(lpCmdLine, "--self-test") != NULL);

    /* Extract optional external ROM path argument (skip --self-test) */
    char arg_rom[MAX_PATH] = {0};
    if (lpCmdLine) {
        const char *p = lpCmdLine;
        while (*p) {
            while (*p == ' ' || *p == '\t') p++;
            if (!*p) break;
            char tok[MAX_PATH];
            int len = 0;
            if (*p == '"') {
                p++;
                while (*p && *p != '"' && len < MAX_PATH - 1) tok[len++] = *p++;
                if (*p == '"') p++;
            } else {
                while (*p && *p != ' ' && *p != '\t' && len < MAX_PATH - 1) tok[len++] = *p++;
            }
            tok[len] = '\0';
            if (tok[0] && strcmp(tok, "--self-test") != 0) {
                snprintf(arg_rom, sizeof(arg_rom), "%s", tok);
                break;
            }
        }
    }

    if (!load_external_rom(arg_rom[0] ? arg_rom : NULL, g_app.rom_path, sizeof(g_app.rom_path))) {
        if (!self_test) {
            MessageBoxA(NULL,
                "External 4,096-byte ROM file not found.\n\n"
                "Place 'li3301a.rom' (or 'li3301a_rom.bin' / 'li3301a_rom.hex') in the current directory,\n"
                "or pass a ROM file path on the command line.",
                "LI3301A Simulator - ROM Missing", MB_OK | MB_ICONERROR);
        }
        return 1;
    }

    if (self_test) return run_self_test();

    derive_state_path(g_app.rom_path, g_app.state_path, sizeof(g_app.state_path));

    /* Initialize GDI+ and load optional external logo.png from current directory */
    GdiplusStartupInput gsi = {1, NULL, FALSE, FALSE};
    if (GdiplusStartup(&g_app.gdip_token, &gsi, NULL) == 0) {
        if (GdipCreateBitmapFromFile(LOGO_FILE_W, &g_app.logo_bmp) == 0 && g_app.logo_bmp) {
            GdipGetImageWidth(g_app.logo_bmp, &g_app.logo_w);
            GdipGetImageHeight(g_app.logo_bmp, &g_app.logo_h);
        } else {
            g_app.logo_bmp = NULL;
        }
    }

    /* Auto-load saved state matching this ROM (path + CRC32); otherwise cold reset (0,127) */
    if (!load_machine_state(&g_app.m, LI3301A_ROM_CRC32, g_app.state_path)) {
        li3301a_reset_at(&g_app.m, 0, 127, 15);
        g_app.m.speed_idx = 3; /* 256 kHz real-time */
        g_app.m.running = true;
    }
    g_app.pressed_btn = -1;
    g_app.show_inspector = false;

    g_app.font_title    = CreateFontA(15, 0, 0, 0, FW_BOLD,     0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI");
    g_app.font_btn      = CreateFontA(15, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI");
    g_app.font_small    = CreateFontA(12, 0, 0, 0, FW_BOLD,     0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Consolas");
    g_app.font_lcd_icon = CreateFontA(42, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, "Arial");
    g_app.font_lcd_m    = CreateFontA(54, 0, 0, 0, FW_BOLD,     0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, "Arial");
    g_app.font_mono     = CreateFontA(13, 0, 0, 0, FW_NORMAL,   0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Consolas");

    WNDCLASSA wc = {0};
    wc.lpfnWndProc   = WndProc;
    wc.hInstance     = hInst;
    wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
    wc.lpszClassName = "LI3301A_Autonomous_Sim";
    RegisterClassA(&wc);

    RECT wr = {0, 0, g_app.show_inspector ? WIN_W_EXPANDED : WIN_W_COLLAPSED, WIN_H};
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    AdjustWindowRect(&wr, style, FALSE);

    HWND hwnd = CreateWindowExA(
        0, wc.lpszClassName, "LI3301A Pure Autonomous ROM Simulator",
        style, CW_USEDEFAULT, CW_USEDEFAULT,
        wr.right - wr.left, wr.bottom - wr.top,
        NULL, NULL, hInst, NULL
    );
    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);

    MSG msg;
    while (GetMessageA(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }

    DeleteObject(g_app.font_title);
    DeleteObject(g_app.font_btn);
    DeleteObject(g_app.font_small);
    DeleteObject(g_app.font_lcd_icon);
    DeleteObject(g_app.font_lcd_m);
    DeleteObject(g_app.font_mono);
    if (g_app.logo_bmp) GdipDisposeImage(g_app.logo_bmp);
    if (g_app.gdip_token) GdiplusShutdown(g_app.gdip_token);
    return (int)msg.wParam;
}
