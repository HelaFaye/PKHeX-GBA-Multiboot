/* fields.c -- see fields.h. The PK3 table follows PKHeX.Core's PK3.cs:
 * offsets in the record with its substructures decrypted in G, A, E, M
 * order, which is mon_t's. */
#include "fields.h"

static uint32_t rd(const uint8_t *p, int n) {
    uint32_t v = 0;
    for (int k = n - 1; k >= 0; k--) v = v << 8 | p[k];
    return v;
}
static void wr(uint8_t *p, int n, uint32_t v) {
    for (int k = 0; k < n; k++) p[k] = (uint8_t)(v >> (8 * k));
}

uint32_t field_max(const field_t *f) {
    if (f->kind == FK_TEXT) return 0xFF;
    if (f->bits) return f->bits >= 32 ? 0xFFFFFFFFu : (1u << f->bits) - 1;
    return f->size >= 4 ? 0xFFFFFFFFu : (1u << (8 * f->size)) - 1;
}

uint32_t field_get(const field_t *f, const uint8_t *buf) {
    const uint32_t raw = rd(buf + f->off, f->size);
    return f->bits ? (raw >> f->shift) & field_max(f) : raw;
}

void field_set(const field_t *f, uint8_t *buf, uint32_t v) {
    const uint32_t max = field_max(f);
    if (v > max) v = max;
    if (!f->bits) { wr(buf + f->off, f->size, v); return; }
    uint32_t raw = rd(buf + f->off, f->size);
    raw = (raw & ~(max << f->shift)) | v << f->shift;
    wr(buf + f->off, f->size, raw);
}

void field_step(const field_t *f, uint8_t *buf, int32_t d) {
    const uint64_t n = (uint64_t)field_max(f) + 1;
    const int64_t v = ((int64_t)field_get(f, buf) + d) % (int64_t)n;
    field_set(f, buf, (uint32_t)(v < 0 ? v + (int64_t)n : v));
}

#define F(name, off, size, kind)                 { name, off, size, 0, 0, kind }
#define B(name, off, size, shift, bits, kind)    { name, off, size, shift, bits, kind }

const field_t pk3_fields[] = {
    /* Main */
    F("Species", 0x20, 2, FK_SPECIES),
    F("Nickname", 0x08, 10, FK_TEXT),
    F("EXP", 0x24, 4, FK_NUM),
    F("PID", 0x00, 4, FK_HEX),
    F("Nature", 0x00, 4, FK_NATURE),
    B("Ability", 0x48, 4, 31, 1, FK_NUM),
    F("Held item", 0x22, 2, FK_ITEM),
    F("Friendship", 0x29, 1, FK_NUM),
    B("Pokerus strain", 0x44, 1, 4, 4, FK_NUM),
    B("Pokerus days", 0x44, 1, 0, 4, FK_NUM),
    F("Language", 0x12, 1, FK_NUM),
    B("Is egg", 0x48, 4, 30, 1, FK_BOOL),
    B("Egg flag", 0x13, 1, 2, 1, FK_BOOL),
    B("Has species", 0x13, 1, 1, 1, FK_BOOL),
    B("Bad egg", 0x13, 1, 0, 1, FK_BOOL),
    /* Met */
    F("Met location", 0x45, 1, FK_NUM),
    B("Met level", 0x46, 2, 0, 7, FK_NUM),
    B("Origin game", 0x46, 2, 7, 4, FK_NUM),
    B("Ball", 0x46, 2, 11, 4, FK_NUM),
    B("Fateful", 0x4C, 4, 31, 1, FK_BOOL),
    /* Stats */
    B("IV HP", 0x48, 4, 0, 5, FK_NUM),
    B("IV Atk", 0x48, 4, 5, 5, FK_NUM),
    B("IV Def", 0x48, 4, 10, 5, FK_NUM),
    B("IV Spe", 0x48, 4, 15, 5, FK_NUM),
    B("IV SpA", 0x48, 4, 20, 5, FK_NUM),
    B("IV SpD", 0x48, 4, 25, 5, FK_NUM),
    F("EV HP", 0x38, 1, FK_NUM),
    F("EV Atk", 0x39, 1, FK_NUM),
    F("EV Def", 0x3A, 1, FK_NUM),
    F("EV Spe", 0x3B, 1, FK_NUM),
    F("EV SpA", 0x3C, 1, FK_NUM),
    F("EV SpD", 0x3D, 1, FK_NUM),
    F("Cool", 0x3E, 1, FK_NUM),
    F("Beauty", 0x3F, 1, FK_NUM),
    F("Cute", 0x40, 1, FK_NUM),
    F("Smart", 0x41, 1, FK_NUM),
    F("Tough", 0x42, 1, FK_NUM),
    F("Sheen", 0x43, 1, FK_NUM),
    /* Attacks */
    F("Move 1", 0x2C, 2, FK_MOVE),
    F("Move 2", 0x2E, 2, FK_MOVE),
    F("Move 3", 0x30, 2, FK_MOVE),
    F("Move 4", 0x32, 2, FK_MOVE),
    F("PP 1", 0x34, 1, FK_NUM),
    F("PP 2", 0x35, 1, FK_NUM),
    F("PP 3", 0x36, 1, FK_NUM),
    F("PP 4", 0x37, 1, FK_NUM),
    B("PP Ups 1", 0x28, 1, 0, 2, FK_NUM),
    B("PP Ups 2", 0x28, 1, 2, 2, FK_NUM),
    B("PP Ups 3", 0x28, 1, 4, 2, FK_NUM),
    B("PP Ups 4", 0x28, 1, 6, 2, FK_NUM),
    /* OT and misc */
    F("OT name", 0x14, 7, FK_TEXT),
    B("OT gender", 0x46, 2, 15, 1, FK_NUM),
    F("TID", 0x04, 2, FK_NUM),
    F("SID", 0x06, 2, FK_NUM),
    F("Markings", 0x1B, 1, FK_HEX),
    F("Unused 1E", 0x1E, 2, FK_HEX),
    /* ribbons (PK3.cs RIB0) */
    B("Cool ribbons", 0x4C, 4, 0, 3, FK_NUM),
    B("Beauty ribbons", 0x4C, 4, 3, 3, FK_NUM),
    B("Cute ribbons", 0x4C, 4, 6, 3, FK_NUM),
    B("Smart ribbons", 0x4C, 4, 9, 3, FK_NUM),
    B("Tough ribbons", 0x4C, 4, 12, 3, FK_NUM),
    B("Champion", 0x4C, 4, 15, 1, FK_BOOL),
    B("Winning", 0x4C, 4, 16, 1, FK_BOOL),
    B("Victory", 0x4C, 4, 17, 1, FK_BOOL),
    B("Artist", 0x4C, 4, 18, 1, FK_BOOL),
    B("Effort", 0x4C, 4, 19, 1, FK_BOOL),
    B("Battle Champ", 0x4C, 4, 20, 1, FK_BOOL),
    B("Regional Champ", 0x4C, 4, 21, 1, FK_BOOL),
    B("National Champ", 0x4C, 4, 22, 1, FK_BOOL),
    B("Country", 0x4C, 4, 23, 1, FK_BOOL),
    B("National", 0x4C, 4, 24, 1, FK_BOOL),
    B("Earth", 0x4C, 4, 25, 1, FK_BOOL),
    B("World", 0x4C, 4, 26, 1, FK_BOOL),
    B("Unused ribbon bits", 0x4C, 4, 27, 4, FK_HEX),
    /* party only */
    F("Status", 0x50, 4, FK_HEX),
    F("Level", 0x54, 1, FK_NUM),
    F("Mail ID", 0x55, 1, FK_NUM),
    F("HP", 0x56, 2, FK_NUM),
    F("Max HP", 0x58, 2, FK_NUM),
    F("Attack", 0x5A, 2, FK_NUM),
    F("Defense", 0x5C, 2, FK_NUM),
    F("Speed", 0x5E, 2, FK_NUM),
    F("Sp. Atk", 0x60, 2, FK_NUM),
    F("Sp. Def", 0x62, 2, FK_NUM),
};
const int pk3_fields_count = sizeof pk3_fields / sizeof pk3_fields[0];
const int pk3_fields_party_first = sizeof pk3_fields / sizeof pk3_fields[0] - 10;
