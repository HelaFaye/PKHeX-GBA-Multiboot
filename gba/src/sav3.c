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
