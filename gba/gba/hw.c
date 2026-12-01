/* hw.c -- see hw.h. Mode 0, background 0: the font in character block 0,
 * the text map in screen block 31. Sprites (1D mapping) above it: icons. */
#include "hw.h"

#define REG_DISPCNT  (*(volatile uint16_t *)0x04000000)
#define REG_VCOUNT   (*(volatile uint16_t *)0x04000006)
#define REG_BG0CNT   (*(volatile uint16_t *)0x04000008)
#define REG_KEYINPUT (*(volatile uint16_t *)0x04000130)
#define PAL_BG       ((volatile uint16_t *)0x05000000)
#define PAL_OBJ      ((volatile uint16_t *)0x05000200)
#define VRAM_TILES   ((volatile uint32_t *)0x06000000)
#define MAP          ((volatile uint16_t *)0x0600F800)
#define OBJ_TILES    ((volatile uint32_t *)0x06010000)
#define OAM          ((volatile uint16_t *)0x07000000)

extern const uint32_t font_tiles[134 * 8];

static uint16_t rgb(int r, int g, int b) { return (uint16_t)(r | g << 5 | b << 10); }

void hw_init(void) {
    REG_DISPCNT = 0x0080;                       /* forced blank while loading */
    for (int k = 0; k < 134 * 8; k++) VRAM_TILES[k] = font_tiles[k];
    /* PKHeX's dark mode: dark grey window, light text, blue selection,
     * darker boxes for values */
    const uint16_t window = rgb(4, 4, 5), light = rgb(28, 28, 29), white = rgb(31, 31, 31);
    const uint16_t blue = rgb(0, 15, 27), title = rgb(2, 6, 14), box = rgb(2, 2, 3);
    const uint16_t cols[][2] = {
        {light, window},                        /* PAL_TEXT */
        {white, blue},                          /* PAL_SEL */
        {rgb(31, 12, 11), window},              /* PAL_WARN */
        {rgb(17, 17, 18), window},              /* PAL_DIM */
        {rgb(10, 26, 12), window},              /* PAL_GOOD */
        {white, title},                         /* PAL_HEAD */
        {light, box},                           /* PAL_FIELD */
        {white, rgb(8, 8, 9)},                  /* PAL_TAB: the open tab, lighter */
        {rgb(16, 16, 17), rgb(3, 3, 4)},        /* PAL_TABOFF */
        {rgb(12, 12, 13), rgb(6, 6, 7)},        /* PAL_CELL */
    };
    for (unsigned b = 0; b < sizeof cols / sizeof cols[0]; b++) {
        PAL_BG[b * 16 + 1] = cols[b][0];
        PAL_BG[b * 16 + 2] = cols[b][1];
    }
    PAL_BG[0] = window;
    REG_BG0CNT = 31 << 8 | 1;                   /* char block 0, screen block 31, 4bpp; priority 1 */
    cls();
    REG_DISPCNT = 0x1140;                       /* mode 0, BG0, OBJ, 1D OBJ tiles */
}

void vsync(void) {
    while (REG_VCOUNT >= 160) {}
    while (REG_VCOUNT < 160) {}
}

void icon_hide_all(void) {
    for (int k = 0; k < 128; k++) OAM[k * 4] = 0x0200;   /* attr0: disabled */
}

void cls(void) {
    for (int k = 0; k < 32 * 32; k++) MAP[k] = ' ';
    icon_hide_all();
}

void put(int x, int y, int pal, const char *s) {
    for (; *s && x < 30; x++, s++)
        if (x >= 0 && y >= 0 && y < 20) MAP[y * 32 + x] = (uint16_t)((uint8_t)*s | pal << 12);
}

void putn(int x, int y, int pal, const char *s, int w) {
    for (int k = 0; k < w; k++) {
        const char c = *s ? *s++ : ' ';
        if (x + k < 30 && y >= 0 && y < 20) MAP[y * 32 + x + k] = (uint16_t)((uint8_t)c | pal << 12);
    }
}

void fill(int x, int y, int w, int h, int pal) {
    for (int j = y; j < y + h; j++)
        for (int i = x; i < x + w; i++)
            if (i >= 0 && i < 30 && j >= 0 && j < 20) MAP[j * 32 + i] = (uint16_t)(' ' | pal << 12);
}

void line_pal(int y, int pal) {
    for (int x = 0; x < 30; x++) MAP[y * 32 + x] = (uint16_t)((MAP[y * 32 + x] & 0x0FFF) | pal << 12);
}

void fmt_u(char *out, uint32_t v, int width) {
    char tmp[12];
    int n = 0;
    do { tmp[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    int k = 0;
    for (; k < width - n; k++) out[k] = ' ';
    while (n) out[k++] = tmp[--n];
    out[k] = 0;
}

void fmt_hex(char *out, uint32_t v, int digits) {
    for (int k = 0; k < digits; k++) out[k] = "0123456789ABCDEF"[v >> (4 * (digits - 1 - k)) & 15];
    out[digits] = 0;
}

/* ---- icons ------------------------------------------------------------------ */

void icon_tiles(int slot, const uint8_t *t) {
    if (slot < 0 || slot >= ICON_SLOTS) return;
    volatile uint32_t *d = OBJ_TILES + slot * 128;       /* 16 tiles of 32 bytes */
    for (int k = 0; k < 128; k++)
        d[k] = (uint32_t)t[4 * k] | (uint32_t)t[4 * k + 1] << 8 | (uint32_t)t[4 * k + 2] << 16 | (uint32_t)t[4 * k + 3] << 24;
}

void icon_tiles_24(int slot, const uint8_t *t) {
    if (slot < 0 || slot >= ICON_SLOTS) return;
    volatile uint32_t *d = OBJ_TILES + slot * 128;
    for (int k = 0; k < 128; k++) d[k] = 0;
    for (int ty = 0; ty < 3; ty++)
        for (int tx = 0; tx < 3; tx++) {
            const uint8_t *s = t + (ty * 3 + tx) * 32;
            volatile uint32_t *o = d + (ty * 4 + tx) * 8;      /* a 32x32 sprite is 4 tiles a row */
            for (int k = 0; k < 8; k++)
                o[k] = (uint32_t)s[4 * k] | (uint32_t)s[4 * k + 1] << 8 | (uint32_t)s[4 * k + 2] << 16 | (uint32_t)s[4 * k + 3] << 24;
        }
}

void icon_palette(int bank, const uint16_t *pal) {
    if (bank < 0 || bank > 15 || !pal) return;
    for (int k = 0; k < 16; k++) PAL_OBJ[bank * 16 + k] = pal[k];
}

void icon_show(int sprite, int x, int y, int slot, int bank) {
    if (sprite < 0 || sprite >= 128) return;
    volatile uint16_t *o = OAM + sprite * 4;
    o[0] = (uint16_t)((y & 0xFF));                      /* square, 4bpp */
    o[1] = (uint16_t)((x & 0x1FF) | 2 << 14);          /* size 32x32 */
    o[2] = (uint16_t)((slot * 16) | (bank & 15) << 12); /* priority 0: above the text */
}

/* ---- keys ------------------------------------------------------------------- */

static uint16_t s_prev, s_count;

uint16_t keys_held(void) { return (uint16_t)(~REG_KEYINPUT & 0x3FF); }

uint16_t keys_poll(void) {
    const uint16_t now = keys_held();
    uint16_t pressed = now & (uint16_t)~s_prev;
    const uint16_t rep = KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT | KEY_L | KEY_R;
    if (now & rep & s_prev) {
        if (++s_count > 18 && (s_count & 3) == 0) pressed |= now & rep;   /* 0.3 s, then 15/s */
    } else {
        s_count = 0;
    }
    s_prev = now;
    return pressed;
}
