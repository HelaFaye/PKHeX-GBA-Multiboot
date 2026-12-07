/* sav3.c -- see sav3.h. Offsets from PKHeX.Core: SaveBlock3SmallE.cs,
 * SaveBlock3LargeE.cs, SAV3E.cs and Items/Bags/PlayerBag3E.cs. */
#include "sav3.h"

static uint32_t rd32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static void wr16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }

int sav3_supported(const g3_save_t *s) { return s->game == G3_GAME_E; }

uint32_t sav3_key(g3_save_t *s) { return s->game == G3_GAME_E ? rd32(g3_sb2(s) + 0xAC) : 0; }

uint8_t *sav3_block(g3_save_t *s, const sfield_t *f) {
    return f->block == SB_SMALL ? g3_sb2(s) : f->block == SB_HOF ? s->hof : g3_sb1(s);
}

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
    /* the swarm (Swarm3, SaveBlock1 + 0x2B90) */
    T("Swarm species", SB_LARGE, 0x2B90, 2, FK_SPECIES, 0),
    T("Swarm map num", SB_LARGE, 0x2B92, 1, FK_NUM, 0),
    T("Swarm map group", SB_LARGE, 0x2B93, 1, FK_NUM, 0),
    T("Swarm level", SB_LARGE, 0x2B94, 1, FK_NUM, 0),
    T("Swarm move 1", SB_LARGE, 0x2B98, 2, FK_MOVE, 0),
    T("Swarm move 2", SB_LARGE, 0x2B9A, 2, FK_MOVE, 0),
    T("Swarm move 3", SB_LARGE, 0x2B9C, 2, FK_MOVE, 0),
    T("Swarm move 4", SB_LARGE, 0x2B9E, 2, FK_MOVE, 0),
    T("Swarm chance", SB_LARGE, 0x2BA1, 1, FK_NUM, 0),
    T("Swarm days left", SB_LARGE, 0x2BA2, 2, FK_NUM, 0),
    /* gift ribbons (IGiftRibbons, 11 bytes at SaveBlock1 + 0x31A8) */
    T("Gift ribbon 1", SB_LARGE, 0x31A8, 1, FK_NUM, 0),
    T("Gift ribbon 2", SB_LARGE, 0x31A9, 1, FK_NUM, 0),
    T("Gift ribbon 3", SB_LARGE, 0x31AA, 1, FK_NUM, 0),
    T("Gift ribbon 4", SB_LARGE, 0x31AB, 1, FK_NUM, 0),
    T("Gift ribbon 5", SB_LARGE, 0x31AC, 1, FK_NUM, 0),
    T("Gift ribbon 6", SB_LARGE, 0x31AD, 1, FK_NUM, 0),
    T("Gift ribbon 7", SB_LARGE, 0x31AE, 1, FK_NUM, 0),
    T("Gift ribbon 8", SB_LARGE, 0x31AF, 1, FK_NUM, 0),
    T("Gift ribbon 9", SB_LARGE, 0x31B0, 1, FK_NUM, 0),
    T("Gift ribbon 10", SB_LARGE, 0x31B1, 1, FK_NUM, 0),
    T("Gift ribbon 11", SB_LARGE, 0x31B2, 1, FK_NUM, 0),
};
const int sav3e_misc_count = sizeof sav3e_misc / sizeof sav3e_misc[0];

/* a mail's fields, from its own start (Mail3) */
const sfield_t sav3e_mail[] = {
    T("Word 1", SB_LARGE, 0x00, 2, FK_HEX, 0), T("Word 2", SB_LARGE, 0x02, 2, FK_HEX, 0),
    T("Word 3", SB_LARGE, 0x04, 2, FK_HEX, 0), T("Word 4", SB_LARGE, 0x06, 2, FK_HEX, 0),
    T("Word 5", SB_LARGE, 0x08, 2, FK_HEX, 0), T("Word 6", SB_LARGE, 0x0A, 2, FK_HEX, 0),
    T("Word 7", SB_LARGE, 0x0C, 2, FK_HEX, 0), T("Word 8", SB_LARGE, 0x0E, 2, FK_HEX, 0),
    T("Word 9", SB_LARGE, 0x10, 2, FK_HEX, 0),
    T("Author", SB_LARGE, 0x12, 7, FK_TEXT, 0),
    T("Author TID", SB_LARGE, 0x1A, 2, FK_NUM, 0),
    T("Author SID", SB_LARGE, 0x1C, 2, FK_NUM, 0),
    T("Pokemon", SB_LARGE, 0x1E, 2, FK_SPECIES, 0),
    T("Mail type", SB_LARGE, 0x20, 2, FK_ITEM, 0),
};
const int sav3e_mail_count = sizeof sav3e_mail / sizeof sav3e_mail[0];
uint32_t sav3_mail_base(int k) { return 0x2BE0 + 0x24u * (uint32_t)k; }

#define H(name, off, size, shift, bits, kind) { { name, off, size, shift, bits, kind }, SB_HOF, 0 }
const sfield_t sav3_hof_member[] = {
    H("Species", 8, 2, 0, 9, FK_SPECIES),
    H("Level", 8, 2, 9, 7, FK_NUM),
    H("Nickname", 10, 10, 0, 0, FK_TEXT),
    H("PID", 4, 4, 0, 0, FK_HEX),
    H("TID", 0, 2, 0, 0, FK_NUM),
    H("SID", 2, 2, 0, 0, FK_NUM),
};
const int sav3_hof_member_count = sizeof sav3_hof_member / sizeof sav3_hof_member[0];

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

sfield_t sav3_at(const sfield_t *f, uint32_t base) {
    sfield_t g = *f;
    g.f.off = (uint16_t)(g.f.off + base);
    return g;
}

/* ---- the Battle Frontier: PKHeX's BattleFrontier3.GetStatOffset ---- */
const char *const bf_facility_names[BF_FACILITIES] = {"Tower", "Dome", "Palace", "Arena", "Factory", "Pike", "Pyramid"};
const char *const bf_stat_names[6] = {"Champs", "Streak", "Swaps", "Cleared", "Best", "BestSwap"};

int bf_modes(int f) { return f == BF_TOWER ? 4 : (f == BF_DOME || f == BF_PALACE || f == BF_FACTORY) ? 2 : 1; }

int bf_stats(int f, uint8_t out[4]) {
    int n = 0;
    out[n++] = BF_CUR;
    out[n++] = BF_REC;
    if (f == BF_DOME) out[n++] = BF_CHAMPS;
    if (f == BF_FACTORY) { out[n++] = BF_CUR_SWAP; out[n++] = BF_REC_SWAP; }
    if (f == BF_PIKE) out[n++] = BF_REC_CLEARED;
    return n;
}

int bf_offset(int f, int mode, int rec, int stat) {
    if (mode >= bf_modes(f) || rec > 1) return -1;
    int base = -1;
    switch (f) {
    case BF_TOWER: base = stat == BF_CUR ? 0x004 : stat == BF_REC ? 0x014 : -1; break;
    case BF_DOME: base = stat == BF_CUR ? 0x030 : stat == BF_REC ? 0x038 : stat == BF_CHAMPS ? 0x040 : -1; break;
    case BF_PALACE: base = stat == BF_CUR ? 0x0EC : stat == BF_REC ? 0x0F4 : -1; break;
    case BF_ARENA: base = stat == BF_CUR ? 0x0FE : stat == BF_REC ? 0x102 : -1; break;
    case BF_FACTORY:
        base = stat == BF_CUR ? 0x106 : stat == BF_REC ? 0x10E : stat == BF_CUR_SWAP ? 0x116 : stat == BF_REC_SWAP ? 0x11E : -1;
        break;
    case BF_PIKE: base = stat == BF_CUR ? 0x128 : stat == BF_REC ? 0x12C : stat == BF_REC_CLEARED ? 0x130 : -1; break;
    case BF_PYRAMID: base = stat == BF_CUR ? 0x13E : stat == BF_REC ? 0x142 : -1; break;
    }
    if (base < 0) return -1;
    /* Arena, Pike and Pyramid have one mode: their records are 2 apart */
    return (f == BF_ARENA || f == BF_PIKE || f == BF_PYRAMID) ? base + 2 * rec : base + 4 * mode + 2 * rec;
}

uint16_t sav3_bf_get(g3_save_t *s, int o) { const uint8_t *p = g3_sb2(s) + 0xCDC + o; return (uint16_t)(p[0] | p[1] << 8); }
void sav3_bf_set(g3_save_t *s, int o, uint16_t v) { uint8_t *p = g3_sb2(s) + 0xCDC + o; p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
int bf_symbol_flag(int f, int gold) { return 0x860 + 0x64 + 2 * f + (gold ? 1 : 0); }
