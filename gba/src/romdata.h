/* romdata.h -- the names and base stats the editor shows, read from the
 * game cartridge itself, so the editor carries no game data.
 *
 * Each table is found by what its first entries hold, on a 4-byte boundary
 * (where the games' linkers put them), not at an address typed in per
 * version:
 *   species names  11-byte entries: "??????????", then "BULBASAUR"
 *   move names     13-byte entries: "-", then "POUND"
 *   items          44-byte entries (RS, FRLG and Emerald alike), the name
 *                  first: "????????", then "MASTER BALL"
 *   base stats     28-byte entries: species 1 is 45/49/49/45/65/65,
 *                  Grass/Poison; growth rate at byte 19
 *   battle moves   12-byte entries: none, then Pound (power 40, Normal,
 *                  100%, 35 PP), Karate Chop (50, Fighting, 100%, 25 PP);
 *                  base PP at byte 4
 * English games only, for the names; a table not found shows numbers.
 */
#ifndef ROMDATA_H
#define ROMDATA_H
#include <stdint.h>

typedef struct {
    const uint8_t *rom;
    uint32_t size;
    uint32_t species_names, move_names, items, base_stats, moves;   /* offsets; 0: not found */
    uint16_t items_max;           /* this game's last item: 0 when the item table is not found */
    /* icons: Pokemon (32x32, two frames, a palette index each) and items
     * (24x24, LZ77 tiles and palette); 0: not found */
    uint32_t mon_icons, mon_icon_pal_idx, mon_icon_pals, item_icons;
    /* internal species -> National Dex number (u16, index species - 1); 0: not found */
    uint32_t national;
    /* decorations (pret's gDecorations: 32 bytes each, the name at byte 1);
     * 0: not found (FireRed/LeafGreen have none) */
    uint32_t decor;
    /* what a species can learn (pret: gLevelUpLearnsets, gTMHMLearnsets,
     * sTMHMMoves, gTutorMoves, sTutorLearnsets, gEggMoves) and its
     * evolutions (gEvolutionTable); 0: not found */
    uint32_t lvlup, tmhm, tm_moves, tutor_moves, tutor_learn, egg_moves, evos;
    /* Emerald's wild Pokemon (pret's gWildMonHeaders: 20 bytes a map, to map
     * group 0xFF) and its maps (gMapGroups: a map header's byte 0x14 is its
     * region map section, the met location); 0: not found */
    uint32_t wild, map_groups;
} romdata_t;
#define RD_DECOR_MAX    120       /* DECOR_COUNT - 1 */

#define RD_SPECIES_MAX  411       /* internal species 1..411 (412 is the egg) */
#define RD_MOVES_MAX    354
#define RD_ITEMS_MAX    376       /* Emerald's last item; romdata_find reads each game's own */

/* Find the tables in rom[0..size). Returns how many were found (0..5). */
int romdata_find(romdata_t *rd, const uint8_t *rom, uint32_t size);
/* Names, decoded to font codes into out (12 bytes for species, 13 for
 * moves, 15 for items). A table not found gives "#123". */
void romdata_species_name(const romdata_t *rd, uint16_t species, char *out);
void romdata_move_name(const romdata_t *rd, uint16_t move, char *out);
void romdata_item_name(const romdata_t *rd, uint16_t item, char *out);
/* A decoration's name (17 bytes); 0 gives "-". */
void romdata_decor_name(const romdata_t *rd, uint16_t decor, char *out);
/* A species' base stats and growth rate; 0 when the table is not found. */
#include "growth.h"
int romdata_species_stats(const romdata_t *rd, uint16_t species, species_stats_t *out);
/* The item table's length is not stored: each entry holds its own number
 * (u16 at byte 14), or 0 for an unused one, so the table ends where an
 * entry holds neither. items_max is the last entry holding its number. */
/* Items a Pokemon may be given to hold, as the games' own GIVE allows: an
 * entry in use (it holds its own number), not important (byte 24: key items,
 * HMs). Not offered either, though the game allows them:
 *   - mail (items 121..132, the games' ItemIsMail): a letter goes with it,
 *     written in the game;
 *   - the Enigma Berry (175): its effect is the e-Reader berry saved with it.
 * Item 0 (nothing) is always allowed. */
#define ITEM_MAIL_FIRST    121
#define ITEM_MAIL_LAST     132
#define ITEM_ENIGMA_BERRY  175
int romdata_item_is_mail(uint16_t item);
int romdata_item_holdable(const romdata_t *rd, uint16_t item);
/* |delta| holdable items on from cur, wrapping through 0 (nothing). */
uint16_t romdata_next_holdable(const romdata_t *rd, uint16_t cur, int delta);
/* Icons, found by what is around them, not by address:
 *   Pokemon   the icon palette table is six entries {palette, tag 0xDAC0+k};
 *             just before it, one palette index a species (440 bytes), and
 *             before that one icon pointer a species (440 words)
 *   items     pairs {LZ77 tiles of 288 bytes, LZ77 palette of 32}, one an item
 * The icon of a Pokemon: 1024 bytes (two 32x32 4bpp frames, 512 each),
 * pointing into the ROM, or 0. */
const uint8_t *romdata_mon_icon(const romdata_t *rd, uint16_t species);
/* Which of the icon palettes it uses (0..5), or -1. */
int romdata_mon_icon_palette_index(const romdata_t *rd, uint16_t species);
/* Icon palette k (0..5), 16 colours, or 0. */
const uint16_t *romdata_icon_palette_n(const romdata_t *rd, int k);
/* Its palette, 16 colours (BGR555), or 0. */
const uint16_t *romdata_mon_icon_palette(const romdata_t *rd, uint16_t species);
/* An item's icon: 24x24 4bpp tiles (288 bytes, 3x3 tiles) and 16 colours;
 * 0 on success. */
int romdata_item_icon(const romdata_t *rd, uint16_t item, uint8_t tiles[288], uint16_t pal[16]);
/* The GBA's LZ77 (type 0x10), as the BIOS decompresses it: the size it
 * holds, written to out (at most cap), or -1 if it is not LZ77 or too big. */
int lz77_decode(const uint8_t *src, uint32_t src_max, uint8_t *out, uint32_t cap);
/* National Dex numbers. The table is found by its run 1, 2, 3 ... 251, then
 * 387 for species 252 (the placeholders) and 252 for 277 (Treecko). */
uint16_t romdata_national(const romdata_t *rd, uint16_t species);
/* The internal species of a National Dex number, or 0. */
uint16_t romdata_species_of_national(const romdata_t *rd, uint16_t national);
/* Whether species can know move at level: by level-up (at that level or
 * below), TM/HM, tutor or egg move, its own or a pre-evolution's. 1 yes, 0 no,
 * -1 unknown (a table not found). Smeargle (Sketch) can know any. Events and
 * other games' tutors are not in the cartridge: a 0 may still be legal. */
int romdata_learnable(const romdata_t *rd, uint16_t species, uint16_t move, int level);
/* Whether a wild species (or one it evolved from) is in a land, water, rock
 * smash or fishing slot at that met location (region map section) and level.
 * 1 yes, 0 no, -1 unknown (a table not found). Gifts, static encounters,
 * swarms and Feebas are not in these tables: a 0 may still be legal. */
int romdata_wild_encounter(const romdata_t *rd, uint8_t location, uint16_t species, int level);
/* The species that evolves into this one, or 0. */
uint16_t romdata_pre_evolution(const romdata_t *rd, uint16_t species);
/* A move's base PP; 0 when the table is not found. */
uint8_t romdata_move_pp(const romdata_t *rd, uint16_t move);
#endif
