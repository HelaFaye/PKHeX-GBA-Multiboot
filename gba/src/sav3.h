/* sav3.h -- the save's own fields (not a Pokemon's): the trainer and the bag,
 * as PKHeX.Core lays them out for Emerald (SaveBlock3SmallE, SaveBlock3LargeE,
 * PlayerBag3E). Ruby/Sapphire and FireRed/LeafGreen keep them elsewhere, and
 * are not here yet: sav3_supported() says so.
 *
 * Emerald hides some numbers with the security key (SaveBlock2 + 0xAC): money,
 * coins, Berry Powder, and the counts in every bag pouch but the PC's are
 * stored XORed with it (its low 16 bits for a 16-bit count).
 */
#ifndef SAV3_H
#define SAV3_H
#include "fields.h"
#include "g3save.h"

enum { SB_SMALL, SB_LARGE };   /* SaveBlock2 (section 0), SaveBlock1 (sections 1..4) */

typedef struct {
    field_t f;
    uint8_t block;
    uint8_t keyed;              /* stored XORed with the security key */
} sfield_t;

int sav3_supported(const g3_save_t *s);
uint32_t sav3_key(g3_save_t *s);
/* Change the security key, re-encrypting every value it hides (money, coins,
 * Berry Powder, the pouches' counts), so what they hold is unchanged. */
void sav3_set_key(g3_save_t *s, uint32_t key);
uint32_t sav3_get(g3_save_t *s, const sfield_t *f);
void sav3_set(g3_save_t *s, const sfield_t *f, uint32_t v);
/* The block a field is in. */
uint8_t *sav3_block(g3_save_t *s, const sfield_t *f);

extern const sfield_t sav3e_trainer[];
extern const int sav3e_trainer_count;

typedef struct {
    const char *name;
    uint16_t off;               /* in SaveBlock1 */
    uint8_t slots;
    uint8_t keyed;
    uint16_t max_count;         /* the game's most a slot holds (PKHeX's) */
} pouch_t;

#define POUCHES 6
extern const pouch_t sav3e_pouches[POUCHES];
void sav3_item_get(g3_save_t *s, const pouch_t *p, int slot, uint16_t *item, uint16_t *count);
void sav3_item_set(g3_save_t *s, const pouch_t *p, int slot, uint16_t item, uint16_t count);
#endif
