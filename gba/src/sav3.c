/* sav3.c -- see sav3.h. Offsets from PKHeX.Core: SaveBlock3SmallE.cs,
 * SaveBlock3LargeE.cs, SAV3E.cs and Items/Bags/PlayerBag3E.cs. */
#include "sav3.h"

static uint32_t rd32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static void wr16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }

int sav3_supported(const g3_save_t *s) { return s->game == G3_GAME_E; }

uint32_t sav3_key(g3_save_t *s) { return s->game == G3_GAME_E ? rd32(g3_sb2(s) + 0xAC) : 0; }

uint8_t *sav3_block(g3_save_t *s, const sfield_t *f) { return f->block == SB_SMALL ? g3_sb2(s) : g3_sb1(s); }

static uint32_t key_for(g3_save_t *s, const sfield_t *f) {
    if (!f->keyed) return 0;
    const uint32_t k = sav3_key(s);
    return f->f.size == 2 ? (k & 0xFFFF) : k;
}

uint32_t sav3_get(g3_save_t *s, const sfield_t *f) {
    return field_get(&f->f, sav3_block(s, f)) ^ key_for(s, f);
}

void sav3_set(g3_save_t *s, const sfield_t *f, uint32_t v) {
    const uint32_t max = field_max(&f->f);
    if (v > max) v = max;
    field_set(&f->f, sav3_block(s, f), v ^ key_for(s, f));
}

#define T(name, blk, off, size, kind, keyed) { { name, off, size, 0, 0, kind }, blk, keyed }
const sfield_t sav3e_trainer[] = {
    T("Name", SB_SMALL, 0x00, 7, FK_TEXT, 0),
    T("Gender", SB_SMALL, 0x08, 1, FK_NUM, 0),
    T("TID", SB_SMALL, 0x0A, 2, FK_NUM, 0),
    T("SID", SB_SMALL, 0x0C, 2, FK_NUM, 0),
    T("Money", SB_LARGE, 0x490, 4, FK_NUM, 1),
    T("Coins", SB_LARGE, 0x494, 2, FK_NUM, 1),
    T("Battle Points", SB_SMALL, 0xEB8, 2, FK_NUM, 0),
    T("BP earned", SB_SMALL, 0xEBA, 2, FK_NUM, 0),
    T("Berry Powder", SB_SMALL, 0x1F4, 4, FK_NUM, 1),
    T("Hours", SB_SMALL, 0x0E, 2, FK_NUM, 0),
    T("Minutes", SB_SMALL, 0x10, 1, FK_NUM, 0),
    T("Seconds", SB_SMALL, 0x11, 1, FK_NUM, 0),
    T("Frames", SB_SMALL, 0x12, 1, FK_NUM, 0),
    T("Registered item", SB_LARGE, 0x496, 2, FK_ITEM, 0),
    T("Button mode", SB_SMALL, 0x13, 1, FK_NUM, 0),
    T("Security key", SB_SMALL, 0xAC, 4, FK_HEX, 0),
};
const int sav3e_trainer_count = sizeof sav3e_trainer / sizeof sav3e_trainer[0];

const sfield_t sav3e_misc[] = {
    T("Roamer species", SB_LARGE, 0x31DC + 8, 2, FK_SPECIES, 0),
    T("Roamer active", SB_LARGE, 0x31DC + 0x13, 1, FK_NUM, 0),
    T("Roamer level", SB_LARGE, 0x31DC + 12, 1, FK_NUM, 0),
    T("Roamer HP", SB_LARGE, 0x31DC + 10, 2, FK_NUM, 0),
    T("Roamer status", SB_LARGE, 0x31DC + 0x0D, 1, FK_HEX, 0),
    T("Roamer PID", SB_LARGE, 0x31DC + 4, 4, FK_HEX, 0),
    T("Roamer IVs", SB_LARGE, 0x31DC + 0, 4, FK_HEX, 0),
    T("Roamer Cool", SB_LARGE, 0x31DC + 0x0E, 1, FK_NUM, 0),
    T("Roamer Beauty", SB_LARGE, 0x31DC + 0x0F, 1, FK_NUM, 0),
    T("Roamer Cute", SB_LARGE, 0x31DC + 0x10, 1, FK_NUM, 0),
    T("Roamer Smart", SB_LARGE, 0x31DC + 0x11, 1, FK_NUM, 0),
    T("Roamer Tough", SB_LARGE, 0x31DC + 0x12, 1, FK_NUM, 0),
    T("Clock start day", SB_SMALL, 0x98, 2, FK_NUM, 0),
    T("Clock start hour", SB_SMALL, 0x9A, 1, FK_NUM, 0),
    T("Clock start min", SB_SMALL, 0x9B, 1, FK_NUM, 0),
    T("Clock start sec", SB_SMALL, 0x9C, 1, FK_NUM, 0),
    T("Clock run days", SB_SMALL, 0xA0, 2, FK_NUM, 0),
    T("Clock run hours", SB_SMALL, 0xA2, 1, FK_NUM, 0),
    T("Clock run mins", SB_SMALL, 0xA3, 1, FK_NUM, 0),
    T("Clock run secs", SB_SMALL, 0xA4, 1, FK_NUM, 0),
    T("Daycare 1 EXP", SB_LARGE, 0x3030 + 0x8C - 4, 4, FK_NUM, 0),
    T("Daycare 2 EXP", SB_LARGE, 0x3030 + 2 * 0x8C - 4, 4, FK_NUM, 0),
    T("Daycare seed", SB_LARGE, 0x3148, 4, FK_HEX, 0),
};
const int sav3e_misc_count = sizeof sav3e_misc / sizeof sav3e_misc[0];

uint8_t *sav3_daycare_mon(g3_save_t *s, int slot) { return g3_sb1(s) + 0x3030 + 0x8C * slot; }
uint8_t *sav3_pokeblock(g3_save_t *s, int k) { return g3_sb1(s) + 0x848 + 8 * k; }

/* SaveBlock1 + 0x498 is the bag (PlayerBag3E's offsets are from there) */
const pouch_t sav3e_pouches[POUCHES] = {
    {"Items", 0x498 + 0x0C8, 30, 1, 99},
    {"Key Items", 0x498 + 0x140, 30, 1, 1},
    {"Poke Balls", 0x498 + 0x1B8, 16, 1, 99},
    {"TMs & HMs", 0x498 + 0x1F8, 64, 1, 99},
    {"Berries", 0x498 + 0x2F8, 46, 1, 999},
    {"PC Items", 0x498 + 0x000, 50, 0, 999},
};

void sav3_item_get(g3_save_t *s, const pouch_t *p, int slot, uint16_t *item, uint16_t *count) {
    const uint8_t *e = g3_sb1(s) + p->off + 4 * slot;
    *item = rd16(e);
    *count = (uint16_t)(rd16(e + 2) ^ (p->keyed ? sav3_key(s) & 0xFFFF : 0));
}

void sav3_item_set(g3_save_t *s, const pouch_t *p, int slot, uint16_t item, uint16_t count) {
    uint8_t *e = g3_sb1(s) + p->off + 4 * slot;
    wr16(e, item);
    wr16(e + 2, (uint16_t)(count ^ (p->keyed ? sav3_key(s) & 0xFFFF : 0)));
}

void sav3_set_key(g3_save_t *s, uint32_t key) {
    if (s->game != G3_GAME_E) return;
    uint32_t keyed[8];
    int n = 0;
    for (int k = 0; k < sav3e_trainer_count; k++)
        if (sav3e_trainer[k].keyed) keyed[n++] = sav3_get(s, &sav3e_trainer[k]);
    static uint16_t counts[POUCHES][64];
    for (int p = 0; p < POUCHES; p++)
        for (int i = 0; i < sav3e_pouches[p].slots; i++) {
            uint16_t it;
            sav3_item_get(s, &sav3e_pouches[p], i, &it, &counts[p][i]);
        }
    uint8_t *k2 = g3_sb2(s) + 0xAC;
    k2[0] = (uint8_t)key; k2[1] = (uint8_t)(key >> 8); k2[2] = (uint8_t)(key >> 16); k2[3] = (uint8_t)(key >> 24);
    n = 0;
    for (int k = 0; k < sav3e_trainer_count; k++)
        if (sav3e_trainer[k].keyed) sav3_set(s, &sav3e_trainer[k], keyed[n++]);
    for (int p = 0; p < POUCHES; p++)
        for (int i = 0; i < sav3e_pouches[p].slots; i++) {
            uint16_t it, ct;
            sav3_item_get(s, &sav3e_pouches[p], i, &it, &ct);
            (void)ct;
            sav3_item_set(s, &sav3e_pouches[p], i, it, counts[p][i]);
        }
}

static int bit_get(const uint8_t *b, int n) { return b[n >> 3] >> (n & 7) & 1; }
static void bit_set(uint8_t *b, int n, int on) {
    if (on) b[n >> 3] = (uint8_t)(b[n >> 3] | 1 << (n & 7));
    else b[n >> 3] = (uint8_t)(b[n >> 3] & ~(1 << (n & 7)));
}

int sav3_dex_caught(g3_save_t *s, int n) { return n >= 1 && n <= DEX_MAX && bit_get(g3_sb2(s) + 0x28, n - 1); }
int sav3_dex_seen(g3_save_t *s, int n) { return n >= 1 && n <= DEX_MAX && bit_get(g3_sb2(s) + 0x5C, n - 1); }
void sav3_dex_set_caught(g3_save_t *s, int n, int on) {
    if (n >= 1 && n <= DEX_MAX) bit_set(g3_sb2(s) + 0x28, n - 1, on);
}
void sav3_dex_set_seen(g3_save_t *s, int n, int on) {
    if (n < 1 || n > DEX_MAX) return;
    bit_set(g3_sb2(s) + 0x5C, n - 1, on);
    if (s->game == G3_GAME_E) {               /* the two copies in SaveBlock1 */
        bit_set(g3_sb1(s) + 0x988, n - 1, on);
        bit_set(g3_sb1(s) + 0x3B24, n - 1, on);
    }
}

uint8_t *sav3_box_wallpaper(g3_save_t *s, int box) {
    return g3_storage(s) + 4 + G3_BOXES * G3_BOX_SLOTS * G3_MON_BOX + G3_BOXES * 9 + box;
}

int sav3_flag(g3_save_t *s, int n) { return n >= 0 && n < FLAGS_E && bit_get(g3_sb1(s) + 0x1270, n); }
void sav3_set_flag(g3_save_t *s, int n, int on) { if (n >= 0 && n < FLAGS_E) bit_set(g3_sb1(s) + 0x1270, n, on); }
uint16_t sav3_var(g3_save_t *s, int n) {
    const uint8_t *p = g3_sb1(s) + 0x139C + 2 * n;
    return n >= 0 && n < VARS_E ? (uint16_t)(p[0] | p[1] << 8) : 0;
}
void sav3_set_var(g3_save_t *s, int n, uint16_t v) {
    if (n < 0 || n >= VARS_E) return;
    uint8_t *p = g3_sb1(s) + 0x139C + 2 * n;
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
}
