/* romdata.c -- see romdata.h. */
#include "romdata.h"
#include "g3text.h"

/* romdata_find reads the whole ROM: on the GBA it runs as ARM code in IWRAM
   (a 32-bit bus, no wait states), copied there by crt0. */
#if defined(__arm__)
#define SCAN __attribute__((section(".iwram_code"), target("arm"), noinline))
#else
#define SCAN
#endif

/* "BULBASAUR" etc. in the game's characters, EOS-terminated */
static const uint8_t q10[] = {0xAC, 0xAC, 0xAC, 0xAC, 0xAC, 0xAC, 0xAC, 0xAC, 0xAC, 0xAC, 0xFF};
static const uint8_t bulbasaur[] = {0xBC, 0xCF, 0xC6, 0xBC, 0xBB, 0xCD, 0xBB, 0xCF, 0xCC, 0xFF};
static const uint8_t pound[] = {0xCA, 0xC9, 0xCF, 0xC8, 0xBE, 0xFF};
static const uint8_t q8[] = {0xAC, 0xAC, 0xAC, 0xAC, 0xAC, 0xAC, 0xAC, 0xAC, 0xFF};
static const uint8_t master_ball[] = {0xC7, 0xBB, 0xCD, 0xCE, 0xBF, 0xCC, 0x00, 0xBC, 0xBB, 0xC6, 0xC6, 0xFF};
static const uint8_t small_desk[] = {0xCD, 0xC7, 0xBB, 0xC6, 0xC6, 0x00, 0xBE, 0xBF, 0xCD, 0xC5, 0xFF};   /* SMALL DESK */
static const uint8_t bulba_stats[] = {45, 49, 49, 45, 65, 65, 12, 3};   /* types: Grass, Poison */
/* Pound and Karate Chop: effect, power, type, accuracy, PP, effect chance */
static const uint8_t pound_move[] = {0, 40, 0, 100, 35, 0};
static const uint8_t chop_move[] = {43, 50, 1, 100, 25, 0};

static int at(const uint8_t *p, const uint8_t *s, unsigned n) {
    for (unsigned k = 0; k < n; k++) if (p[k] != s[k]) return 0;
    return 1;
}

static int zero(const uint8_t *p, unsigned n) {
    for (unsigned k = 0; k < n; k++) if (p[k]) return 0;
    return 1;
}

#define ICON_SPECIES 440
static uint32_t rd32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

/* a pointer into this ROM, at least n bytes from its end */
static uint32_t rom_off(uint32_t ptr, uint32_t size, uint32_t n) {
    if (ptr < 0x08000000u || ptr - 0x08000000u + n > size) return 0;
    return ptr - 0x08000000u;
}

/* an LZ77 header saying this many bytes */
SCAN static int lz_of(const uint8_t *rom, uint32_t size, uint32_t ptr, uint32_t want) {
    const uint32_t o = rom_off(ptr, size, 4);
    return o && rom[o] == 0x10 && (rd32(rom + o) >> 8) == want;
}

/* signatures of the learnset tables: data, not artwork (see test/no_assets.py) */
static const uint8_t bulba_learn[] = {0x21, 0x02, 0x2D, 0x08, 0x49, 0x0E, 0x16, 0x14};   /* Tackle 1, Growl 4... */
static const uint8_t bulba_tmhm[] = {0x20, 0x07, 0x35, 0x84, 0x08, 0x1E, 0xE4, 0x00};    /* Bulbasaur's TM/HM bits */
static const uint8_t bulba_tutor[] = {0x9A, 0x40, 0xB4, 0x25};                           /* ... and tutor bits */
static const uint8_t tm_first[] = {0x08, 0x01, 0x51, 0x01, 0x60, 0x01, 0x5B, 0x01};      /* TM01..04: 264 337 352 347 */
static const uint8_t tutor_first[] = {5, 0, 14, 0, 25, 0, 34, 0, 38, 0, 68, 0};          /* Mega Punch, Swords Dance... */
static const uint8_t egg_first[] = {0x21, 0x4E, 113, 0, 130, 0};                         /* 20000 + Bulbasaur, Light Screen... */
static const uint8_t evo_bulba[] = {4, 0, 16, 0, 2, 0, 0, 0};                            /* at level 16 into Ivysaur */

SCAN static int national_at(const uint8_t *rom, uint32_t size, uint32_t o) {
    if (o + 2 * 411 > size) return 0;
    for (int k = 0; k < 251; k++) if (rd16(rom + o + 2 * k) != k + 1) return 0;
    return rd16(rom + o + 2 * 251) == 387 && rd16(rom + o + 2 * 276) == 252;
}

/* One pass over the ROM, one aligned word read per step: each table is
   checked in full only where a distinctive word of its start matches (byte
   compares at every offset, in three passes, took over a minute on the GBA).
   A table found at off - n was matched by a word n bytes into it. */
#define W(p) (*(const uint32_t *)(const void *)(p))
SCAN int romdata_find(romdata_t *rd, const uint8_t *rom, uint32_t size) {
    rd->rom = rom;
    rd->size = size;
    rd->species_names = rd->move_names = rd->items = rd->base_stats = rd->moves = 0;
    rd->items_max = 0;
    rd->mon_icons = rd->mon_icon_pal_idx = rd->mon_icon_pals = rd->item_icons = 0;
    rd->national = 0;
    rd->decor = 0;
    rd->lvlup = rd->tmhm = rd->tm_moves = rd->tutor_moves = rd->tutor_learn = rd->egg_moves = rd->evos = 0;
    rd->wild = rd->map_groups = 0;
    const uint32_t w_names = rd32(q10), w_decor = rd32(small_desk) << 8, w_stats = rd32(bulba_stats),
                   w_moves = rd32(pound_move), w_learn = rd32(bulba_learn), w_tmhm = rd32(bulba_tmhm),
                   w_tutor = rd32(bulba_tutor), w_evo = rd32(evo_bulba);
    const uint16_t h_tm = rd16(tm_first), h_tutor = rd16(tutor_first), h_egg = rd16(egg_first);
    uint32_t learn = 0;
    int found = 0, need = 6 + 3 + 7 + 2;          /* the five + decorations; icons; learnsets; wild, maps */
    for (uint32_t off = 0x200; off + 96 <= size && need; off += 4) {
        const uint8_t *p = rom + off;
        const uint32_t w = W(p);
        if (w == w_names) {                       /* "??????????" */
            if (!rd->species_names && at(p, q10, 11) && at(p + 11, bulbasaur, sizeof bulbasaur)) {
                rd->species_names = off; found++; need--;
            } else if (!rd->items && at(p, q8, sizeof q8) && at(p + 44, master_ball, sizeof master_ball)) {
                rd->items = off; found++; need--;
            }
        } else if ((w & 0xFFFF) == 0xFFAE) {      /* "-" */
            if (!rd->move_names && at(p + 13, pound, sizeof pound)) { rd->move_names = off; found++; need--; }
        } else if (w == w_decor) {                /* decorations: entries 0 and 1 are both the SMALL DESK */
            if (!rd->decor && p[32] == 1 && at(p + 1, small_desk, sizeof small_desk) &&
                at(p + 33, small_desk, sizeof small_desk)) { rd->decor = off; need--; }
        } else if (w == w_stats) {                /* Bulbasaur, after species 0's 28 bytes */
            if (!rd->base_stats && off >= 0x200 + 28 && at(p, bulba_stats, sizeof bulba_stats) && zero(p - 28, 8)) {
                rd->base_stats = off - 28; found++; need--;
            }
        } else if (w == w_moves) {                /* Pound, after move 0's 12 bytes; then Karate Chop */
            if (!rd->moves && off >= 0x200 + 12 && zero(p - 12, 12) && at(p, pound_move, sizeof pound_move) &&
                at(p + 12, chop_move, sizeof chop_move)) { rd->moves = off - 12; found++; need--; }
        }
        /* the Pokemon icon palette table: tags 0xDAC0..0xDAC5, 8 bytes apart */
        if ((w & 0xFFFF) == 0xDAC0 && !rd->mon_icon_pals && off >= ICON_SPECIES * 5 + 4) {
            const uint8_t *t = p - 4;
            if (rd16(t + 12) == 0xDAC1 && rd16(t + 20) == 0xDAC2 && rd16(t + 28) == 0xDAC3 &&
                rd16(t + 36) == 0xDAC4 && rd16(t + 44) == 0xDAC5 && rom_off(rd32(t), size, 32)) {
                const uint32_t idx = off - 4 - ICON_SPECIES, tab = idx - ICON_SPECIES * 4;
                int ok = 1;
                for (int k = 0; k < ICON_SPECIES && ok; k++)
                    ok = rom[idx + k] < 6 && rom_off(rd32(rom + tab + 4 * k), size, 1024);
                if (ok) { rd->mon_icon_pals = off - 4; rd->mon_icon_pal_idx = idx; rd->mon_icons = tab; need--; }
            }
        }
        /* internal species -> National Dex: halfwords, so either half of a word */
        if (!rd->national && (w == 0x00020001u || ((w >> 16) == 1 && rd16(p + 4) == 2))) {
            const uint32_t o = w == 0x00020001u ? off : off + 2;
            if (national_at(rom, size, o)) { rd->national = o; need--; }
        }
        /* the item icon table: 20 pairs in a row of {LZ77 288 bytes, LZ77 32} */
        if ((w >> 24) == 0x08 && !rd->item_icons && lz_of(rom, size, w, 288) && lz_of(rom, size, W(p + 4), 32)) {
            int ok = 1;
            for (int k = 1; k < 20 && ok; k++)
                ok = off + 8 * k + 8 <= size && lz_of(rom, size, rd32(p + 8 * k), 288) &&
                     lz_of(rom, size, rd32(p + 8 * k + 4), 32);
            if (ok) { rd->item_icons = off; need--; }
        }
        /* the wild Pokemon: Route 101, 102 and 103 (group 0, maps 16, 17, 18) first */
        if (w == 0x00001000u && !rd->wild && W(p + 20) == 0x00001100u && W(p + 40) == 0x00001200u &&
            rom_off(W(p + 4), size, 8)) { rd->wild = off; need--; }
        /* the map groups: group 0's maps 0, 9, 16, 17 are Petalburg, Littleroot,
           Routes 101 and 102 (region map sections 7, 0, 16, 17) */
        if ((w >> 24) == 0x08 && !rd->map_groups) {
            const uint32_t g = rom_off(w, size, 4 * 18);
            if (g && !(g & 3)) {
                const uint32_t h16 = rom_off(W(rom + g + 64), size, 0x1C);
                if (h16 && rom[h16 + 0x14] == 16) {
                    const uint32_t h17 = rom_off(W(rom + g + 68), size, 0x1C), h0 = rom_off(W(rom + g), size, 0x1C),
                                   h9 = rom_off(W(rom + g + 36), size, 0x1C);
                    if (h17 && h0 && h9 && rom[h17 + 0x14] == 17 && rom[h0 + 0x14] == 7 && rom[h9 + 0x14] == 0) {
                        rd->map_groups = off; need--;
                    }
                }
            }
        }
        /* learnsets: the bit tables and the evolutions start with species 0's empty entry */
        if (w == w_learn && !learn && at(p, bulba_learn, sizeof bulba_learn)) learn = off;
        if (w == w_tmhm && !rd->tmhm && off >= 0x200 + 8 && at(p, bulba_tmhm, 8) && zero(p - 8, 8) &&
            at(p + 8, bulba_tmhm, 8)) { rd->tmhm = off - 8; need--; }
        if (w == w_tutor && !rd->tutor_learn && off >= 0x200 + 4 && zero(p - 4, 4) && at(p + 4, bulba_tutor, 4)) {
            rd->tutor_learn = off - 4; need--;
        }
        if (w == w_evo && !rd->evos && off >= 0x200 + 40 && at(p, evo_bulba, 8) && zero(p - 40, 40) &&
            zero(p + 8, 32) && rd16(p + 40) == 4 && rd16(p + 42) == 32 && rd16(p + 44) == 3) {
            rd->evos = off - 40; need--;
        }
        if (learn && !rd->lvlup && w == 0x08000000u + learn && W(p + 4) == 0x08000000u + learn &&
            rom_off(W(p + 8), size, 2)) { rd->lvlup = off; need--; }
        for (int half = 0; half < 2; half++) {    /* the move lists are u16 arrays */
            const uint16_t h = (uint16_t)(w >> (16 * half));
            const uint8_t *q = p + 2 * half;
            if (h == h_tm && !rd->tm_moves && at(q, tm_first, sizeof tm_first)) { rd->tm_moves = off + 2 * half; need--; }
            if (h == h_tutor && !rd->tutor_moves && at(q, tutor_first, sizeof tutor_first)) {
                rd->tutor_moves = off + 2 * half; need--;
            }
            if (h == h_egg && !rd->egg_moves && at(q, egg_first, sizeof egg_first)) { rd->egg_moves = off + 2 * half; need--; }
        }
    }
    if (!rd->lvlup && learn)                      /* a second pass, for a table before its first learnset */
        for (uint32_t off = 0x200; off + 12 <= size; off += 4)
            if (W(rom + off) == 0x08000000u + learn && W(rom + off + 4) == 0x08000000u + learn &&
                rom_off(W(rom + off + 8), size, 2)) { rd->lvlup = off; break; }
    if (rd->items) {
        for (uint32_t k = 1; k < 1000 && rd->items + k * 44 + 16 <= size; k++) {
            const uint8_t *e = rom + rd->items + k * 44 + 14;
            const uint32_t id = e[0] | e[1] << 8;
            if (id == k) rd->items_max = (uint16_t)k;
            else if (id != 0) break;
        }
    }
    return found;
}

static void number(char *out, unsigned v) {
    char tmp[8];
    int n = 0;
    do { tmp[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    *out++ = '#';
    while (n) *out++ = tmp[--n];
    *out = 0;
}

void romdata_species_name(const romdata_t *rd, uint16_t species, char *out) {
    if (species == 412) { out[0] = 'E'; out[1] = 'g'; out[2] = 'g'; out[3] = 0; return; }
    if (!rd->species_names || species > RD_SPECIES_MAX) { number(out, species); return; }
    g3_decode(rd->rom + rd->species_names + species * 11, 10, out);
}

void romdata_move_name(const romdata_t *rd, uint16_t move, char *out) {
    if (move == 0) { out[0] = '-'; out[1] = 0; return; }
    if (!rd->move_names || move > RD_MOVES_MAX) { number(out, move); return; }
    g3_decode(rd->rom + rd->move_names + move * 13, 12, out);
}

uint16_t romdata_pre_evolution(const romdata_t *rd, uint16_t species) {
    if (!rd->evos) return 0;
    for (uint32_t s = 1; s <= RD_SPECIES_MAX; s++)
        for (int k = 0; k < 5; k++) {
            const uint8_t *e = rd->rom + rd->evos + s * 40 + k * 8;
            if (rd16(e) && rd16(e + 4) == species) return (uint16_t)s;
        }
    return 0;
}

/* the region map section of map group.num, or -1 */
static int map_section(const romdata_t *rd, uint8_t group, uint8_t num) {
    if (group >= 64) return -1;
    const uint32_t g = rom_off(rd32(rd->rom + rd->map_groups + 4 * group), rd->size, 4u * num + 4);
    const uint32_t h = g ? rom_off(rd32(rd->rom + g + 4 * num), rd->size, 0x1C) : 0;
    return h ? rd->rom[h + 0x14] : -1;
}

static int wild_as(const romdata_t *rd, uint8_t location, uint16_t sp, int level) {
    static const uint8_t slots[4] = {12, 5, 5, 10};          /* land, water, rock smash, fishing */
    for (uint32_t k = 0; k < 400; k++) {
        const uint32_t h = rd->wild + 20 * k;
        if (h + 20 > rd->size || rd->rom[h] == 0xFF) break;
        if (map_section(rd, rd->rom[h], rd->rom[h + 1]) != location) continue;
        for (int t = 0; t < 4; t++) {
            const uint32_t info = rom_off(rd32(rd->rom + h + 4 + 4 * t), rd->size, 8);
            const uint32_t mons = info ? rom_off(rd32(rd->rom + info + 4), rd->size, 4u * slots[t]) : 0;
            for (int s = 0; mons && s < slots[t]; s++) {
                const uint8_t *e = rd->rom + mons + 4 * s;
                if (rd16(e + 2) == sp && e[0] <= level && level <= e[1]) return 1;
            }
        }
    }
    return 0;
}

int romdata_wild_encounter(const romdata_t *rd, uint8_t location, uint16_t species, int level) {
    if (!rd->wild || !rd->map_groups || !rd->evos || species == 0 || species > RD_SPECIES_MAX) return -1;
    uint16_t sp = species;
    for (int depth = 0; sp && depth < 3; depth++, sp = romdata_pre_evolution(rd, sp))
        if (wild_as(rd, location, sp, level)) return 1;
    return 0;
}

#define SPECIES_SMEARGLE 235
static int learns_as(const romdata_t *rd, uint16_t sp, uint16_t move, int level) {
    /* level-up: u16 move | level << 9, to 0xFFFF */
    const uint32_t list = rom_off(rd32(rd->rom + rd->lvlup + 4 * sp), rd->size, 2);
    for (int k = 0; list && k < 64 && list + 2 * k + 2 <= rd->size; k++) {
        const uint16_t e = rd16(rd->rom + list + 2 * k);
        if (e == 0xFFFF) break;
        if ((e & 0x1FF) == move && (e >> 9) <= level) return 1;
    }
    /* TMs and HMs: bit k of the species' u64 for sTMHMMoves[k]; tutors: bit k of a u32 */
    for (int k = 0; k < 58; k++)
        if (rd16(rd->rom + rd->tm_moves + 2 * k) == move && (rd->rom[rd->tmhm + 8 * sp + k / 8] >> (k % 8) & 1)) return 1;
    for (int k = 0; k < 30; k++)
        if (rd16(rd->rom + rd->tutor_moves + 2 * k) == move && (rd->rom[rd->tutor_learn + 4 * sp + k / 8] >> (k % 8) & 1))
            return 1;
    /* egg moves: 20000 + species, then its moves, to 0xFFFF */
    int mine = 0;
    for (uint32_t o = rd->egg_moves; o + 2 <= rd->size && o < rd->egg_moves + 0x2000; o += 2) {
        const uint16_t v = rd16(rd->rom + o);
        if (v == 0xFFFF) break;
        if (v > 20000) mine = v - 20000 == sp;
        else if (mine && v == move) return 1;
    }
    return 0;
}

int romdata_learnable(const romdata_t *rd, uint16_t species, uint16_t move, int level) {
    if (!rd->lvlup || !rd->tmhm || !rd->tm_moves || !rd->tutor_moves || !rd->tutor_learn || !rd->egg_moves || !rd->evos ||
        species == 0 || species > RD_SPECIES_MAX)
        return -1;
    if (species == SPECIES_SMEARGLE) return 1;
    uint16_t sp = species;
    for (int depth = 0; sp && depth < 3; depth++, sp = romdata_pre_evolution(rd, sp))
        if (learns_as(rd, sp, move, level)) return 1;
    return 0;
}

void romdata_decor_name(const romdata_t *rd, uint16_t decor, char *out) {
    if (decor == 0) { out[0] = '-'; out[1] = 0; return; }
    if (!rd->decor || decor > RD_DECOR_MAX) { number(out, decor); return; }
    g3_decode(rd->rom + rd->decor + decor * 32 + 1, 16, out);
}

void romdata_item_name(const romdata_t *rd, uint16_t item, char *out) {
    if (item == 0) { out[0] = '-'; out[1] = 0; return; }
    if (!rd->items || item > rd->items_max) { number(out, item); return; }
    g3_decode(rd->rom + rd->items + item * 44, 14, out);
}

int romdata_species_stats(const romdata_t *rd, uint16_t species, species_stats_t *out) {
    if (!rd->base_stats || species == 0 || species > RD_SPECIES_MAX) return 0;
    const uint8_t *p = rd->rom + rd->base_stats + species * 28;
    for (int k = 0; k < 6; k++) out->base[k] = p[k];
    out->growth = p[19];
    out->abilities[0] = p[22];
    out->abilities[1] = p[23];
    out->egg_cycles = p[17];
    return 1;
}

uint8_t romdata_move_pp(const romdata_t *rd, uint16_t move) {
    if (!rd->moves || move == 0 || move > RD_MOVES_MAX) return 0;
    return rd->rom[rd->moves + move * 12 + 4];
}

int romdata_item_is_mail(uint16_t item) { return item >= ITEM_MAIL_FIRST && item <= ITEM_MAIL_LAST; }

int romdata_item_holdable(const romdata_t *rd, uint16_t item) {
    if (item == 0) return 1;
    if (!rd->items || item > rd->items_max || romdata_item_is_mail(item) || item == ITEM_ENIGMA_BERRY) return 0;
    const uint8_t *e = rd->rom + rd->items + item * 44;
    return (e[14] | e[15] << 8) == item && e[24] == 0;
}

uint16_t romdata_next_holdable(const romdata_t *rd, uint16_t cur, int delta) {
    const int n = rd->items_max + 1;
    if (n <= 1) return cur;
    const int step = delta < 0 ? -1 : 1;
    int v = cur;
    for (int left = delta < 0 ? -delta : delta; left > 0; left--) {
        int tries = n;
        do { v = (v + step + n) % n; } while (!romdata_item_holdable(rd, (uint16_t)v) && --tries);
    }
    return (uint16_t)v;
}

int lz77_decode(const uint8_t *src, uint32_t src_max, uint8_t *out, uint32_t cap) {
    if (src_max < 4 || src[0] != 0x10) return -1;
    const uint32_t n = rd32(src) >> 8;
    if (n > cap) return -1;
    uint32_t i = 4, o = 0;
    while (o < n) {
        if (i >= src_max) return -1;
        const uint8_t flags = src[i++];
        for (int b = 7; b >= 0 && o < n; b--) {
            if (flags >> b & 1) {
                if (i + 1 >= src_max) return -1;
                const uint32_t len = (uint32_t)(src[i] >> 4) + 3, disp = ((uint32_t)(src[i] & 15) << 8 | src[i + 1]) + 1;
                i += 2;
                if (disp > o) return -1;
                for (uint32_t k = 0; k < len && o < n; k++, o++) out[o] = out[o - disp];
            } else {
                if (i >= src_max) return -1;
                out[o++] = src[i++];
            }
        }
    }
    return (int)n;
}

const uint8_t *romdata_mon_icon(const romdata_t *rd, uint16_t species) {
    if (!rd->mon_icons || species >= ICON_SPECIES) return 0;
    const uint32_t o = rom_off(rd32(rd->rom + rd->mon_icons + 4u * species), rd->size, 1024);
    return o ? rd->rom + o : 0;
}

const uint16_t *romdata_mon_icon_palette(const romdata_t *rd, uint16_t species) {
    if (!rd->mon_icon_pals || species >= ICON_SPECIES) return 0;
    const uint8_t k = rd->rom[rd->mon_icon_pal_idx + species];
    const uint32_t o = rom_off(rd32(rd->rom + rd->mon_icon_pals + 8u * k), rd->size, 32);
    return o ? (const uint16_t *)(const void *)(rd->rom + o) : 0;
}

int romdata_item_icon(const romdata_t *rd, uint16_t item, uint8_t tiles[288], uint16_t pal[16]) {
    if (!rd->item_icons || item > rd->items_max) return -1;
    const uint8_t *e = rd->rom + rd->item_icons + 8u * item;
    const uint32_t t = rom_off(rd32(e), rd->size, 4), p = rom_off(rd32(e + 4), rd->size, 4);
    if (!t || !p) return -1;
    uint8_t pb[32];
    if (lz77_decode(rd->rom + t, rd->size - t, tiles, 288) != 288) return -1;
    if (lz77_decode(rd->rom + p, rd->size - p, pb, 32) != 32) return -1;
    for (int k = 0; k < 16; k++) pal[k] = (uint16_t)(pb[2 * k] | pb[2 * k + 1] << 8);
    return 0;
}

int romdata_mon_icon_palette_index(const romdata_t *rd, uint16_t species) {
    if (!rd->mon_icon_pal_idx || species >= ICON_SPECIES) return -1;
    return rd->rom[rd->mon_icon_pal_idx + species];
}

const uint16_t *romdata_icon_palette_n(const romdata_t *rd, int k);
const uint16_t *romdata_icon_palette_n(const romdata_t *rd, int k) {
    if (!rd->mon_icon_pals || k < 0 || k > 5) return 0;
    const uint32_t o = rom_off(rd32(rd->rom + rd->mon_icon_pals + 8u * (uint32_t)k), rd->size, 32);
    return o ? (const uint16_t *)(const void *)(rd->rom + o) : 0;
}

uint16_t romdata_national(const romdata_t *rd, uint16_t species) {
    if (!rd->national || species == 0 || species > RD_SPECIES_MAX) return 0;
    return rd16(rd->rom + rd->national + 2u * (species - 1u));
}

uint16_t romdata_species_of_national(const romdata_t *rd, uint16_t national) {
    if (!rd->national || national == 0) return 0;
    for (uint16_t s = 1; s <= RD_SPECIES_MAX; s++)
        if (rd16(rd->rom + rd->national + 2u * (s - 1u)) == national) return s;
    return 0;
}
