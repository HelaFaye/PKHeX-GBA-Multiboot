/* romdata.c -- see romdata.h. */
#include "romdata.h"
#include "g3text.h"

/* "BULBASAUR" etc. in the game's characters, EOS-terminated */
static const uint8_t q10[] = {0xAC, 0xAC, 0xAC, 0xAC, 0xAC, 0xAC, 0xAC, 0xAC, 0xAC, 0xAC, 0xFF};
static const uint8_t bulbasaur[] = {0xBC, 0xCF, 0xC6, 0xBC, 0xBB, 0xCD, 0xBB, 0xCF, 0xCC, 0xFF};
static const uint8_t dash[] = {0xAE, 0xFF};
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
static int lz_of(const uint8_t *rom, uint32_t size, uint32_t ptr, uint32_t want) {
    const uint32_t o = rom_off(ptr, size, 4);
    return o && rom[o] == 0x10 && (rd32(rom + o) >> 8) == want;
}

static int national_at(const uint8_t *rom, uint32_t size, uint32_t o) {
    if (o + 2 * 411 > size) return 0;
    for (int k = 0; k < 251; k++) if (rd16(rom + o + 2 * k) != k + 1) return 0;
    return rd16(rom + o + 2 * 251) == 387 && rd16(rom + o + 2 * 276) == 252;
}

static void find_icons(romdata_t *rd, const uint8_t *rom, uint32_t size) {
    int need = 3;
    for (uint32_t off = 0x200; off + 48 <= size && need; off += 4) {
        const uint8_t *p = rom + off;
        /* the Pokemon icon palette table: tags 0xDAC0..0xDAC5, 8 bytes apart */
        if (!rd->mon_icon_pals && rd16(p + 4) == 0xDAC0 && rd16(p + 12) == 0xDAC1 && rd16(p + 20) == 0xDAC2 &&
            rd16(p + 28) == 0xDAC3 && rd16(p + 36) == 0xDAC4 && rd16(p + 44) == 0xDAC5 &&
            off >= ICON_SPECIES * 5 && rom_off(rd32(p), size, 32)) {
            const uint32_t idx = off - ICON_SPECIES, tab = idx - ICON_SPECIES * 4;
            int ok = 1;
            for (int k = 0; k < ICON_SPECIES && ok; k++)
                ok = rom[idx + k] < 6 && rom_off(rd32(rom + tab + 4 * k), size, 1024);
            if (ok) { rd->mon_icon_pals = off; rd->mon_icon_pal_idx = idx; rd->mon_icons = tab; need--; }
        }
        /* internal species -> National Dex: halfwords, so either half of a word */
        if (!rd->national && ((rd16(p) == 1 && rd16(p + 2) == 2) || (rd16(p + 2) == 1 && rd16(p + 4) == 2))) {
            const uint32_t o = rd16(p) == 1 ? off : off + 2;
            if (national_at(rom, size, o)) { rd->national = o; need--; }
        }
        /* the item icon table: 20 pairs in a row of {LZ77 288 bytes, LZ77 32} */
        if (!rd->item_icons && lz_of(rom, size, rd32(p), 288) && lz_of(rom, size, rd32(p + 4), 32)) {
            int ok = 1;
            for (int k = 1; k < 20 && ok; k++)
                ok = off + 8 * k + 8 <= size && lz_of(rom, size, rd32(p + 8 * k), 288) &&
                     lz_of(rom, size, rd32(p + 8 * k + 4), 32);
            if (ok) { rd->item_icons = off; need--; }
        }
    }
}

int romdata_find(romdata_t *rd, const uint8_t *rom, uint32_t size) {
    rd->rom = rom;
    rd->size = size;
    rd->species_names = rd->move_names = rd->items = rd->base_stats = rd->moves = 0;
    rd->items_max = 0;
    rd->mon_icons = rd->mon_icon_pal_idx = rd->mon_icon_pals = rd->item_icons = 0;
    rd->national = 0;
    rd->decor = 0;
    int found = 0;
    for (uint32_t off = 0x200; off + 64 <= size && (found < 5 || !rd->decor); off += 4) {
        const uint8_t *p = rom + off;
        /* the cheapest test first: one byte of each table's first entry */
        if (p[0] == 0xAC) {
            if (!rd->species_names && at(p, q10, 11) && at(p + 11, bulbasaur, sizeof bulbasaur)) {
                rd->species_names = off; found++;
            } else if (!rd->items && at(p, q8, sizeof q8) && at(p + 44, master_ball, sizeof master_ball)) {
                rd->items = off; found++;
            }
        } else if (p[0] == 0xAE) {
            if (!rd->move_names && at(p, dash, 2) && at(p + 13, pound, sizeof pound)) {
                rd->move_names = off; found++;
            }
        } else if (p[0] == 0) {
            /* decorations: entries 0 and 1 are both the SMALL DESK, numbered 0 and 1 */
            if (!rd->decor && p[32] == 1 && at(p + 1, small_desk, sizeof small_desk) &&
                at(p + 33, small_desk, sizeof small_desk)) {
                rd->decor = off;
            } else if (!rd->base_stats && at(p + 28, bulba_stats, sizeof bulba_stats) && zero(p, 8)) {
                rd->base_stats = off; found++;
            } else if (!rd->moves && zero(p, 12) && at(p + 12, pound_move, sizeof pound_move) &&
                       at(p + 24, chop_move, sizeof chop_move)) {
                rd->moves = off; found++;
            }
        }
    }
    find_icons(rd, rom, size);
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
