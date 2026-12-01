/* hw.h -- the screen as a 30x20 grid of text over icons (sprites), and the keys. */
#ifndef HW_H
#define HW_H
#include <stdint.h>

/* Palette banks of the text grid, in PKHeX's dark mode: each colours a
 * cell's text (1) and its background (2). */
enum {
    PAL_TEXT,      /* light on the window's dark grey */
    PAL_SEL,       /* white on selection blue */
    PAL_WARN,      /* red */
    PAL_DIM,       /* mid grey: labels */
    PAL_GOOD,      /* green */
    PAL_HEAD,      /* white on the title bar's dark blue */
    PAL_FIELD,     /* light on near black: a value, as in a text box */
    PAL_TAB,       /* white on lighter grey: the tab that is open */
    PAL_TABOFF,    /* grey on darker grey: the other tabs */
    PAL_CELL,      /* a box cell */
};
enum { KEY_A = 1, KEY_B = 2, KEY_SELECT = 4, KEY_START = 8, KEY_RIGHT = 16, KEY_LEFT = 32,
       KEY_UP = 64, KEY_DOWN = 128, KEY_R = 256, KEY_L = 512 };

void hw_init(void);
void vsync(void);
void cls(void);                                        /* text and icons */
void put(int x, int y, int pal, const char *s);        /* clipped at the right edge */
void putn(int x, int y, int pal, const char *s, int w);/* padded or cut to w cells */
void fill(int x, int y, int w, int h, int pal);        /* blank cells in a colour */
void line_pal(int y, int pal);                        /* recolour a whole row */
void fmt_u(char *out, uint32_t v, int width);         /* right-aligned, space padded */
void fmt_hex(char *out, uint32_t v, int digits);
/* Keys newly pressed this frame, with auto-repeat for held d-pad and L/R. */
uint16_t keys_poll(void);
uint16_t keys_held(void);

/* Icons: 32x32 4bpp sprites over the text. A slot holds one icon's tiles
 * (512 bytes); a sprite shows a slot at a place, in an OBJ palette bank. */
#define ICON_SLOTS 40
void icon_tiles(int slot, const uint8_t *tiles512);
/* 24x24 tiles (3x3, as item icons are) into a slot, in its top left. */
void icon_tiles_24(int slot, const uint8_t *tiles288);
void icon_palette(int bank, const uint16_t *pal16);
void icon_show(int sprite, int x, int y, int slot, int bank);
void icon_hide_all(void);
#endif
