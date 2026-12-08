/* slots.h -- PKHeX's slot operations on the GBA: move (swap), clone, delete,
 * between boxes, the party and the daycare.
 *
 * A record changes format as PKHeX's SAV3 changes it (SaveFile.SetPartySlot,
 * SAV3.ConditionForSlot, DeletePartySlot):
 *  - into the party: level from EXP, stats worked out, HP full, no status,
 *    mail ID 0xFF unless the held item is mail;
 *  - into a box or the daycare: the party part is dropped, the mail ID is 0,
 *    and the moves' PP are restored (base * (5 + PP Ups) / 5), as Gen 3 heals
 *    a deposited Pokemon;
 *  - the party stays packed: a Pokemon put past its end is put at its end,
 *    and one taken out moves the others up (verbatim) and lowers the count.
 */
#ifndef SLOTS_H
#define SLOTS_H
#include "g3save.h"
#include "growth.h"
#include "mon.h"

enum { SLOT_BOX, SLOT_PARTY, SLOT_DAYCARE };
typedef struct { uint8_t kind, box, idx; } slot_t;

/* What the cartridge knows: base stats, and a move's base PP. */
typedef struct {
    int (*stats)(void *ctx, uint16_t species, species_stats_t *out);
    uint8_t (*move_pp)(void *ctx, uint16_t move);
    void *ctx;
} slot_env_t;

uint8_t *slot_ptr(g3_save_t *s, slot_t at);
int slot_is_party(slot_t at);
/* Whether a Pokemon is there (party: within the count). */
int slot_present(g3_save_t *s, slot_t at);
/* Move from onto to: a swap if to holds one. 0, or -1 if from is empty. */
int slot_move(g3_save_t *s, const slot_env_t *env, slot_t from, slot_t to);
/* Copy from onto to, replacing whatever is there. */
int slot_clone(g3_save_t *s, const slot_env_t *env, slot_t from, slot_t to);
/* A box record as a party one: level and stats from the cartridge, HP
 * full, no status, no mail (as the game does on withdrawal). */
void slot_party_form(const slot_env_t *env, mon_t *m);
/* Empty a slot (the party moves up). */
void slot_delete(g3_save_t *s, slot_t at);
#endif
