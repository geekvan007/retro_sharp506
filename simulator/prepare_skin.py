"""Crop the Levis / Sharp LI3301A calculator skin (skin_el506.png), measure exact LCD and
41-button hitboxes, render a visual verification image (skin_debug_boxes.png), and emit
li3301a_skin.h (embedded 24-bit bottom-up BGR DIB + button/LCD rectangles)."""
from pathlib import Path
from PIL import Image, ImageDraw

SIM_DIR = Path(__file__).resolve().parent
SRC_PNG = SIM_DIR / 'skin_el506.png'
OUT_DBG = SIM_DIR / 'skin_debug_boxes.png'
OUT_H   = SIM_DIR / 'li3301a_skin.h'

# Exact cropped body in 718x718 source: (211, 85, 506, 627) -> 295x542, scaled to 356x652 (divisible by 4)
SKIN_W, SKIN_H = 356, 652
LCD_RECT = (36, 128, 320, 185)  # x0, y0, x1, y1 inside 356x652 skin

# Top 4 rows (6-column grid for scientific keys):
#   x columns for 6-key rows: measured on the 356x652 image
TOP6_X = [(26, 63), (78, 115), (131, 168), (184, 221), (237, 274), (290, 327)]
#   y rows for top 4 rows:
#   row 0: 2ndF (col 0), OFF (col 4), ON/C (col 5)
#   row 1: COMP, sin, cos, tan, F<->E, CE
#   row 2: DRG,  ln,  log, (,   ),     RV (up/down swap)
#   row 3: EXP,  y^x, root, x^2, K1,   K2
TOP_Y = [(256, 281), (297, 322), (338, 363), (380, 405)]

# Bottom 4 rows (5-column grid, auto-detected to exact pixel):
BOT5_X = [(26, 74), (89, 138), (153, 201), (216, 264), (279, 327)]
BOT_Y  = [(423, 458), (476, 511), (530, 565), (584, 619)]

def R(xr, yr): return (xr[0], yr[0], xr[1], yr[1])

# Complete 41-button mapping (KEY enum name, label, rect)
BUTTONS = [
    # Row 0 (top 3)
    ('KEY_2NDF',   '2ndF',  R(TOP6_X[0], TOP_Y[0])),
    ('KEY_OFF',    'OFF',   R(TOP6_X[4], TOP_Y[0])),
    ('KEY_ON',     'ON/C',  R(TOP6_X[5], TOP_Y[0])),
    # Row 1 (6)
    ('KEY_COMP',   'COMP',  R(TOP6_X[0], TOP_Y[1])),
    ('KEY_SIN',    'sin',   R(TOP6_X[1], TOP_Y[1])),
    ('KEY_COS',    'cos',   R(TOP6_X[2], TOP_Y[1])),
    ('KEY_TAN',    'tan',   R(TOP6_X[3], TOP_Y[1])),
    ('KEY_FE',     'F<->E', R(TOP6_X[4], TOP_Y[1])),
    ('KEY_CE',     'CE',    R(TOP6_X[5], TOP_Y[1])),
    # Row 2 (6)
    ('KEY_DRG',    'DRG',   R(TOP6_X[0], TOP_Y[2])),
    ('KEY_LN',     'ln',    R(TOP6_X[1], TOP_Y[2])),
    ('KEY_LOG',    'log',   R(TOP6_X[2], TOP_Y[2])),
    ('KEY_LPAREN', '(',     R(TOP6_X[3], TOP_Y[2])),
    ('KEY_RPAREN', ')',     R(TOP6_X[4], TOP_Y[2])),
    ('KEY_RV',     'RV',    R(TOP6_X[5], TOP_Y[2])),
    # Row 3 (6)
    ('KEY_EXP',    'EXP',   R(TOP6_X[0], TOP_Y[3])),
    ('KEY_YX',     'y^x',   R(TOP6_X[1], TOP_Y[3])),
    ('KEY_SQRT',   'sqrt',  R(TOP6_X[2], TOP_Y[3])),
    ('KEY_X2',     'x^2',   R(TOP6_X[3], TOP_Y[3])),
    ('KEY_K1',     'K1',    R(TOP6_X[4], TOP_Y[3])),
    ('KEY_K2',     'K2',    R(TOP6_X[5], TOP_Y[3])),
    # Row 4 (5)
    ('KEY_7',      '7',     R(BOT5_X[0], BOT_Y[0])),
    ('KEY_8',      '8',     R(BOT5_X[1], BOT_Y[0])),
    ('KEY_9',      '9',     R(BOT5_X[2], BOT_Y[0])),
    ('KEY_DIV',    '/',     R(BOT5_X[3], BOT_Y[0])),
    ('KEY_X_TO_M', 'x->M',  R(BOT5_X[4], BOT_Y[0])),
    # Row 5 (5)
    ('KEY_4',      '4',     R(BOT5_X[0], BOT_Y[1])),
    ('KEY_5',      '5',     R(BOT5_X[1], BOT_Y[1])),
    ('KEY_6',      '6',     R(BOT5_X[2], BOT_Y[1])),
    ('KEY_MUL',    'X',     R(BOT5_X[3], BOT_Y[1])),
    ('KEY_RM',     'RM',    R(BOT5_X[4], BOT_Y[1])),
    # Row 6 (5)
    ('KEY_1',      '1',     R(BOT5_X[0], BOT_Y[2])),
    ('KEY_2',      '2',     R(BOT5_X[1], BOT_Y[2])),
    ('KEY_3',      '3',     R(BOT5_X[2], BOT_Y[2])),
    ('KEY_SUB',    '-',     R(BOT5_X[3], BOT_Y[2])),
    ('KEY_MPLUS',  'M+',    R(BOT5_X[4], BOT_Y[2])),
    # Row 7 (5)
    ('KEY_0',      '0',     R(BOT5_X[0], BOT_Y[3])),
    ('KEY_CHS',    '+/-',   R(BOT5_X[1], BOT_Y[3])),
    ('KEY_DOT',    '.',     R(BOT5_X[2], BOT_Y[3])),
    ('KEY_ADD',    '+',     R(BOT5_X[3], BOT_Y[3])),
    ('KEY_EQ',     '=',     R(BOT5_X[4], BOT_Y[3])),
]


def main():
    im = Image.open(SRC_PNG).convert('RGB').resize((SKIN_W, SKIN_H), Image.LANCZOS)

    # Save visual debug overlay so we can verify alignment
    dbg = im.copy()
    dr = ImageDraw.Draw(dbg)
    dr.rectangle(LCD_RECT, outline=(0, 255, 0), width=2)
    for k, lbl, (x0, y0, x1, y1) in BUTTONS:
        dr.rectangle((x0, y0, x1, y1), outline=(255, 0, 0), width=1)
    dbg.save(OUT_DBG)

    # Emit 24-bit top-down BGR array (biHeight = -SKIN_H in BITMAPINFOHEADER)
    raw_rgb = im.tobytes()
    bgr = bytearray(len(raw_rgb))
    bgr[0::3] = raw_rgb[2::3]
    bgr[1::3] = raw_rgb[1::3]
    bgr[2::3] = raw_rgb[0::3]
    assert len(bgr) == SKIN_W * SKIN_H * 3

    lines = [
        '/* Auto-generated Levis / Sharp LI3301A 1985 photo skin (http://www.arithmomuseum.com/a/A1689-1.png) */',
        '#ifndef LI3301A_SKIN_H',
        '#define LI3301A_SKIN_H',
        '#include <stdint.h>',
        '',
        f'#define SKIN_W {SKIN_W}',
        f'#define SKIN_H {SKIN_H}',
        f'#define SKIN_LCD_X0 {LCD_RECT[0]}',
        f'#define SKIN_LCD_Y0 {LCD_RECT[1]}',
        f'#define SKIN_LCD_X1 {LCD_RECT[2]}',
        f'#define SKIN_LCD_Y1 {LCD_RECT[3]}',
        f'#define SKIN_BTN_COUNT {len(BUTTONS)}',
        '',
        'typedef struct { calc_key_t key; const char *label; int x0, y0, x1, y1; } skin_btn_t;',
        'static const skin_btn_t SKIN_BUTTONS[SKIN_BTN_COUNT] = {',
    ]
    for k, lbl, (x0, y0, x1, y1) in BUTTONS:
        lines.append(f'    {{{k}, "{lbl}", {x0}, {y0}, {x1}, {y1}}},')
    lines += [
        '};',
        '',
        f'static const uint8_t SKIN_BGR[{len(bgr)}] = {{',
    ]
    for i in range(0, len(bgr), 24):
        chunk = ','.join(str(int(b)) for b in bgr[i:i+24])
        lines.append(f'    {chunk},')
    lines += [
        '};',
        '',
        '#endif /* LI3301A_SKIN_H */',
        '',
    ]
    OUT_H.write_text('\n'.join(lines), encoding='utf8')
    print(f'Wrote {OUT_H} ({len(bgr)} bytes BGR, {len(BUTTONS)} buttons) and {OUT_DBG}')


if __name__ == '__main__':
    main()
