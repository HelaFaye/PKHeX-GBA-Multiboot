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

/* "Clock start day" is sav3e_misc[12]; the eight clock fields follow it */
const sfield_t *sav3_clock_field(int k) { return &sav3e_misc[12 + k]; }

void sav3_clock_reset(g3_save_t *s) {
    for (int k = 0; k < 8; k++) sav3_set(s, sav3_clock_field(k), 0);
}

void sav3_clock_berry_fix(g3_save_t *s) {
    const sfield_t *days = sav3_clock_field(4);
    if (sav3_get(s, days) < SAV3_BERRY_FIX_DAYS) sav3_set(s, days, SAV3_BERRY_FIX_DAYS);
}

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


/* Game stats (RecID3Emerald): 64 u32 at SaveBlock1 + 0x159C, each XORed with the
 * security key; the game uses the first 52, which PKHeX's Records editor names. */
const sfield_t sav3e_records[] = {
    T("Saved game", SB_LARGE, 0x159C + 0, 4, FK_NUM, 1),
    T("1st HoF time", SB_LARGE, 0x159C + 4, 4, FK_HEX, 1),
    T("Started trends", SB_LARGE, 0x159C + 8, 4, FK_NUM, 1),
    T("Planted berries", SB_LARGE, 0x159C + 12, 4, FK_NUM, 1),
    T("Traded bikes", SB_LARGE, 0x159C + 16, 4, FK_NUM, 1),
    T("Steps", SB_LARGE, 0x159C + 20, 4, FK_NUM, 1),
    T("Interviewed", SB_LARGE, 0x159C + 24, 4, FK_NUM, 1),
    T("Total battles", SB_LARGE, 0x159C + 28, 4, FK_NUM, 1),
    T("Wild battles", SB_LARGE, 0x159C + 32, 4, FK_NUM, 1),
    T("Trainer battles", SB_LARGE, 0x159C + 36, 4, FK_NUM, 1),
    T("Entered HoF", SB_LARGE, 0x159C + 40, 4, FK_NUM, 1),
    T("Captures", SB_LARGE, 0x159C + 44, 4, FK_NUM, 1),
    T("Fish captures", SB_LARGE, 0x159C + 48, 4, FK_NUM, 1),
    T("Hatched eggs", SB_LARGE, 0x159C + 52, 4, FK_NUM, 1),
    T("Evolved", SB_LARGE, 0x159C + 56, 4, FK_NUM, 1),
    T("Used PokeCenter", SB_LARGE, 0x159C + 60, 4, FK_NUM, 1),
    T("Rested at home", SB_LARGE, 0x159C + 64, 4, FK_NUM, 1),
    T("Safari Zone", SB_LARGE, 0x159C + 68, 4, FK_NUM, 1),
    T("Used Cut", SB_LARGE, 0x159C + 72, 4, FK_NUM, 1),
    T("Used Rock Smash", SB_LARGE, 0x159C + 76, 4, FK_NUM, 1),
    T("Moved sec. base", SB_LARGE, 0x159C + 80, 4, FK_NUM, 1),
    T("Trades", SB_LARGE, 0x159C + 84, 4, FK_NUM, 1),
    T("Unknown 22", SB_LARGE, 0x159C + 88, 4, FK_NUM, 1),
    T("Link wins", SB_LARGE, 0x159C + 92, 4, FK_NUM, 1),
    T("Link losses", SB_LARGE, 0x159C + 96, 4, FK_NUM, 1),
    T("Link draws", SB_LARGE, 0x159C + 100, 4, FK_NUM, 1),
    T("Used Splash", SB_LARGE, 0x159C + 104, 4, FK_NUM, 1),
    T("Used Struggle", SB_LARGE, 0x159C + 108, 4, FK_NUM, 1),
    T("Slot jackpots", SB_LARGE, 0x159C + 112, 4, FK_NUM, 1),
    T("Roulette streak", SB_LARGE, 0x159C + 116, 4, FK_NUM, 1),
    T("Battle Tower", SB_LARGE, 0x159C + 120, 4, FK_NUM, 1),
    T("Unknown 31", SB_LARGE, 0x159C + 124, 4, FK_NUM, 1),
    T("Tower best", SB_LARGE, 0x159C + 128, 4, FK_NUM, 1),
    T("Pokeblocks", SB_LARGE, 0x159C + 132, 4, FK_NUM, 1),
    T("Blocks, friends", SB_LARGE, 0x159C + 136, 4, FK_NUM, 1),
    T("Link contests", SB_LARGE, 0x159C + 140, 4, FK_NUM, 1),
    T("Contests", SB_LARGE, 0x159C + 144, 4, FK_NUM, 1),
    T("Contests won", SB_LARGE, 0x159C + 148, 4, FK_NUM, 1),
    T("Shopped", SB_LARGE, 0x159C + 152, 4, FK_NUM, 1),
    T("Used Itemfinder", SB_LARGE, 0x159C + 156, 4, FK_NUM, 1),
    T("Rained on", SB_LARGE, 0x159C + 160, 4, FK_NUM, 1),
    T("Checked dex", SB_LARGE, 0x159C + 164, 4, FK_NUM, 1),
    T("Got ribbons", SB_LARGE, 0x159C + 168, 4, FK_NUM, 1),
    T("Ledges jumped", SB_LARGE, 0x159C + 172, 4, FK_NUM, 1),
    T("Watched TV", SB_LARGE, 0x159C + 176, 4, FK_NUM, 1),
    T("Checked clock", SB_LARGE, 0x159C + 180, 4, FK_NUM, 1),
    T("Lottery wins", SB_LARGE, 0x159C + 184, 4, FK_NUM, 1),
    T("Used daycare", SB_LARGE, 0x159C + 188, 4, FK_NUM, 1),
    T("Cable car", SB_LARGE, 0x159C + 192, 4, FK_NUM, 1),
    T("Hot springs", SB_LARGE, 0x159C + 196, 4, FK_NUM, 1),
    T("Union Room", SB_LARGE, 0x159C + 200, 4, FK_NUM, 1),
    T("Berry Crush", SB_LARGE, 0x159C + 204, 4, FK_NUM, 1),
};
const int sav3e_records_count = sizeof sav3e_records / sizeof sav3e_records[0];

/* Trainer Hill best times (frames, by mode: SaveBlock1 + 0x3718), the Berry Blender's
 * best RPMs (+ 0x9BC), and the 33 trendy words unlocked (bits from + 0x2E20). */
#define B(name, bit) { { name, 0x2E20 + (bit) / 8, 1, (bit) % 8, 1, FK_NUM }, SB_LARGE, 0 }
const sfield_t sav3e_hill[] = {
    T("Hill Normal", SB_LARGE, 0x3718, 4, FK_NUM, 0),
    T("Hill Variety", SB_LARGE, 0x371C, 4, FK_NUM, 0),
    T("Hill Unique", SB_LARGE, 0x3720, 4, FK_NUM, 0),
    T("Hill Expert", SB_LARGE, 0x3724, 4, FK_NUM, 0),
    T("Blender RPM 1", SB_LARGE, 0x9BC, 2, FK_NUM, 0),
    T("Blender RPM 2", SB_LARGE, 0x9BE, 2, FK_NUM, 0),
    T("Blender RPM 3", SB_LARGE, 0x9C0, 2, FK_NUM, 0),
    B("KTHXBYE", 0),
    B("YESSIR", 1),
    B("AVANTGARDE", 2),
    B("COUPLE", 3),
    B("MUCHOBLIGED", 4),
    B("YEEHAW", 5),
    B("MEGA", 6),
    B("ONEHITKO", 7),
    B("DESTINY", 8),
    B("CANCEL", 9),
    B("NEW", 10),
    B("FLATTEN", 11),
    B("KIDDING", 12),
    B("LOSER", 13),
    B("LOSING", 14),
    B("HAPPENING", 15),
    B("HIPAND", 16),
    B("SHAKE", 17),
    B("SHADY", 18),
    B("UPBEAT", 19),
    B("MODERN", 20),
    B("SMELLYA", 21),
    B("BANG", 22),
    B("KNOCKOUT", 23),
    B("HASSLE", 24),
    B("WINNER", 25),
    B("FEVER", 26),
    B("WANNABE", 27),
    B("BABY", 28),
    B("HEART", 29),
    B("OLD", 30),
    B("YOUNG", 31),
    B("UGLY", 32),
};
const int sav3e_hill_count = sizeof sav3e_hill / sizeof sav3e_hill[0];

/* A painting (Paintings3), from its own start: sav3_painting_base(k), 5 of 0x20 at
 * SaveBlock1 + 0x2F90. The species is internal. */
const sfield_t sav3e_painting[] = {
    T("Species", SB_LARGE, 0x08, 2, FK_SPECIES, 0),
    T("Nickname", SB_LARGE, 0x0B, 10, FK_TEXT, 0),
    T("OT", SB_LARGE, 0x16, 7, FK_TEXT, 0),
    T("Caption", SB_LARGE, 0x0A, 1, FK_NUM, 0),
    T("PID", SB_LARGE, 0x00, 4, FK_HEX, 0),
    T("TID", SB_LARGE, 0x04, 2, FK_NUM, 0),
    T("SID", SB_LARGE, 0x06, 2, FK_NUM, 0),
};
const int sav3e_painting_count = sizeof sav3e_painting / sizeof sav3e_painting[0];
uint32_t sav3_painting_base(int k) { return 0x2F90 + 0x20u * (uint32_t)k; }

/* The decorations owned (DecorationInventory3): 150 bytes at SaveBlock1 + 0x2734, a
 * decoration's number each, by category. */
static const struct { const char *name; uint8_t n; } deco_cats[] = {
    {"Desk", 10}, {"Chair", 10}, {"Plant", 10}, {"Ornament", 30},
    {"Mat", 30}, {"Poster", 10}, {"Doll", 40}, {"Cushion", 10},
};
void sav3e_decor_table(sfield_t out[DECOR_SLOTS]) {
    static char names[DECOR_SLOTS][13];
    int i = 0;
    for (unsigned c = 0; c < sizeof deco_cats / sizeof deco_cats[0]; c++)
        for (int k = 0; k < deco_cats[c].n; k++, i++) {
            char *p = names[i];
            for (const char *q = deco_cats[c].name; *q; q++) *p++ = *q;
            *p++ = ' ';
            if (k + 1 >= 10) *p++ = (char)('0' + (k + 1) / 10);
            *p++ = (char)('0' + (k + 1) % 10);
            *p = 0;
            out[i] = (sfield_t){ { names[i], (uint16_t)(0x2734 + i), 1, 0, 0, FK_DECOR }, SB_LARGE, 0 };
        }
}


/* Mystery Gift (Gen3MysteryData) and the record-mixing gift, Western Emerald's
 * layout (SaveBlock3LargeE; Japanese saves keep shorter ones). The fields are
 * pret's (pokeemerald include/global.h: WonderNews, WonderCard,
 * WonderCardMetadata): PKHeX reads the card's subtitle at 0x20, the Japanese
 * place, and 16 bits of its 32-bit ID number. Each structure
 * starts with its u16 checksum; the fields are from its own start. */
const sav3_gift_t sav3e_gifts[GIFTS] = {
    {"Wonder News", 0x322C, 448, GIFT_CRC},
    {"Wonder Card", 0x33EC, 336, GIFT_CRC},
    {"Wonder Card stats", 0x353C, 40, GIFT_CRC},
    {"Record-mixing gift", 0x3B14, 8, GIFT_SUM},
};

/* Gen3MysteryData's CRC: CRC-16 (reflected 0x8408) from 0x1121, inverted;
 * worked out bit by bit rather than from PKHeX's table. */
static uint16_t gift_crc(const uint8_t *p, int n) {
    uint16_t c = 0x1121;
    for (int i = 0; i < n; i++) {
        uint16_t t = (uint8_t)(p[i] ^ c);
        for (int b = 0; b < 8; b++) t = (t & 1) ? (uint16_t)((t >> 1) ^ 0x8408) : (uint16_t)(t >> 1);
        c = (uint16_t)(t ^ (c >> 8));
    }
    return (uint16_t)~c;
}

static uint16_t gift_sum(const sav3_gift_t *g, const uint8_t *p) {
    if (g->kind == GIFT_CRC) return gift_crc(p + 4, g->size - 4);
    uint16_t c = 0;                             /* CheckSum16: the bytes added */
    for (int i = 4; i < g->size; i++) c = (uint16_t)(c + p[i]);
    return c;
}

int sav3_gift_ok(g3_save_t *s, const sav3_gift_t *g) {
    const uint8_t *p = g3_sb1(s) + g->off;
    return (p[0] | p[1] << 8) == gift_sum(g, p);
}

void sav3_gift_fix(g3_save_t *s, const sav3_gift_t *g) {
    uint8_t *p = g3_sb1(s) + g->off;
    const uint16_t c = gift_sum(g, p);
    p[0] = (uint8_t)c;
    p[1] = (uint8_t)(c >> 8);
}

/* The e-Reader berry: pret's struct EnigmaBerry (Berry2, then the item
 * effect, the hold effect and the checksum). */
#define E(name, off, size, kind) { { name, off, size, 0, 0, kind }, SB_LARGE, 0 }
#define EFX(n) E("Item effect " #n, 0x1B + n, 1, FK_NUM)
const sfield_t sav3e_eberry[] = {
    E("Name", 0x00, 7, FK_TEXT), E("Firmness", 0x07, 1, FK_NUM), E("Size (mm)", 0x08, 2, FK_NUM),
    E("Max yield", 0x0A, 1, FK_NUM), E("Min yield", 0x0B, 1, FK_NUM),
    E("Desc. 1 pointer", 0x0C, 4, FK_HEX), E("Desc. 2 pointer", 0x10, 4, FK_HEX),
    E("Stage hours", 0x14, 1, FK_NUM), E("Spicy", 0x15, 1, FK_NUM), E("Dry", 0x16, 1, FK_NUM),
    E("Sweet", 0x17, 1, FK_NUM), E("Bitter", 0x18, 1, FK_NUM), E("Sour", 0x19, 1, FK_NUM),
    E("Smoothness", 0x1A, 1, FK_NUM),
    EFX(1), EFX(2), EFX(3), EFX(4), EFX(5), EFX(6), EFX(7), EFX(8), EFX(9),
    EFX(10), EFX(11), EFX(12), EFX(13), EFX(14), EFX(15), EFX(16), EFX(17), EFX(18),
    E("Hold effect", 0x2E, 1, FK_NUM), E("Hold effect arg", 0x2F, 1, FK_NUM),
    E("Checksum", 0x30, 4, FK_HEX),
};
const int sav3e_eberry_count = sizeof sav3e_eberry / sizeof sav3e_eberry[0];

static uint32_t eberry_sum(const uint8_t *p) {
    uint32_t c = 0;
    for (int i = 0; i < EBERRY_SIZE - 4; i++) c += p[i];
    return c;
}

int sav3_eberry_ok(g3_save_t *s) {
    const uint8_t *p = g3_sb1(s) + EBERRY_OFF;
    return (uint32_t)(p[0x30] | p[0x31] << 8 | p[0x32] << 16 | (uint32_t)p[0x33] << 24) == eberry_sum(p);
}

void sav3_eberry_fix(g3_save_t *s) {
    uint8_t *p = g3_sb1(s) + EBERRY_OFF;
    const uint32_t c = eberry_sum(p);
    for (int i = 0; i < 4; i++) p[0x30 + i] = (uint8_t)(c >> (8 * i));
}

#define G(name, off, size, kind) { { name, off, size, 0, 0, kind }, SB_LARGE, 0 }
#define GB(name, off, shift, bits) { { name, off, 1, shift, bits, FK_NUM }, SB_LARGE, 0 }
static const sfield_t news_fields[] = {
    G("News ID", 4, 2, FK_NUM), G("Send type", 6, 1, FK_NUM), G("Background", 7, 1, FK_NUM), G("Title", 8, 40, FK_TEXT),
    G("Body 1", 48, 40, FK_TEXT), G("Body 2", 88, 40, FK_TEXT), G("Body 3", 128, 40, FK_TEXT), G("Body 4", 168, 40, FK_TEXT), G("Body 5", 208, 40, FK_TEXT), G("Body 6", 248, 40, FK_TEXT), G("Body 7", 288, 40, FK_TEXT), G("Body 8", 328, 40, FK_TEXT), G("Body 9", 368, 40, FK_TEXT), G("Body 10", 408, 40, FK_TEXT),
};
static const sfield_t card_fields[] = {
    G("Flag ID", 4, 2, FK_NUM), G("Icon", 6, 2, FK_SPECIES), G("ID number", 8, 4, FK_NUM),
    GB("Type", 0xC, 0, 2), GB("Background", 0xC, 2, 4), GB("Send type", 0xC, 6, 2), G("Max stamps", 0xD, 1, FK_NUM),
    G("Title", 0xE, 40, FK_TEXT), G("Subtitle", 0x36, 40, FK_TEXT),
    G("Body 1", 0x5E, 40, FK_TEXT), G("Body 2", 0x86, 40, FK_TEXT), G("Body 3", 0xAE, 40, FK_TEXT),
    G("Body 4", 0xD6, 40, FK_TEXT), G("Footer 1", 0xFE, 40, FK_TEXT), G("Footer 2", 0x126, 40, FK_TEXT),
};
static const sfield_t stats_fields[] = {
    G("Wins", 4, 2, FK_NUM), G("Losses", 6, 2, FK_NUM), G("Trades", 8, 2, FK_NUM), G("Icon", 0xA, 2, FK_SPECIES),
    G("Stamp species 1", 12, 2, FK_SPECIES), G("Stamp species 2", 14, 2, FK_SPECIES), G("Stamp species 3", 16, 2, FK_SPECIES), G("Stamp species 4", 18, 2, FK_SPECIES), G("Stamp species 5", 20, 2, FK_SPECIES), G("Stamp species 6", 22, 2, FK_SPECIES), G("Stamp species 7", 24, 2, FK_SPECIES),
    G("Stamp ID 1", 26, 2, FK_NUM), G("Stamp ID 2", 28, 2, FK_NUM), G("Stamp ID 3", 30, 2, FK_NUM), G("Stamp ID 4", 32, 2, FK_NUM), G("Stamp ID 5", 34, 2, FK_NUM), G("Stamp ID 6", 36, 2, FK_NUM), G("Stamp ID 7", 38, 2, FK_NUM),
};
static const sfield_t mixgift_fields[] = {
    G("Max", 4, 1, FK_NUM), G("Count", 5, 1, FK_NUM), G("Item", 6, 2, FK_ITEM),
};
const sfield_t *const sav3e_gift_fields[GIFTS] = {news_fields, card_fields, stats_fields, mixgift_fields};
const int sav3e_gift_field_count[GIFTS] = {
    sizeof news_fields / sizeof news_fields[0], sizeof card_fields / sizeof card_fields[0],
    sizeof stats_fields / sizeof stats_fields[0], sizeof mixgift_fields / sizeof mixgift_fields[0],
};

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
    /* the game stats, all 64 as the game re-keys them (ApplyNewEncryptionKeyToGameStats) */
    const uint32_t flip = sav3_key(s) ^ key;
    uint8_t *gs = g3_sb1(s) + 0x159C;
    for (int k = 0; k < 64 * 4; k++) gs[k] ^= (uint8_t)(flip >> (8 * (k & 3)));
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
