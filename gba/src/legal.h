/* legal.h -- a legality check of one Pokemon record, on the GBA.
 *
 * A subset of PKHeX's LegalityAnalysis: each rule here is one that PKHeX also
 * fails a record for (test/test_legal.py checks that against PKHeX itself).
 * It does not know encounters, so a record it passes may still be one PKHeX
 * fails: it reports what it finds, and never says more than that.
 */
#ifndef LEGAL_H
#define LEGAL_H
#include "growth.h"
#include "mon.h"

typedef struct {
    int (*stats)(void *ctx, uint16_t species, species_stats_t *out);   /* 0: unknown */
    uint8_t (*move_pp)(void *ctx, uint16_t move);                       /* base PP; 0: unknown */
    int (*holdable)(void *ctx, uint16_t item);                          /* the game lets it be held */
    /* 1: species can know move at level (level-up, TM/HM, tutor, egg move); 0: no; -1: unknown */
    int (*learnable)(void *ctx, uint16_t species, uint16_t move, int level);
    void *ctx;
    int pidiv;          /* also search for the PID/IV seed (65536 tries: a fraction of a second on the GBA) */
} legal_env_t;

enum {
    LEGAL_CHECKSUM = 1,   /* the record's checksum is wrong: the game shows a Bad Egg */
    LEGAL_SPECIES,        /* no such species (0, the unused 252..276, past 411) */
    LEGAL_EXP,            /* more experience than level 100 needs */
    LEGAL_EVS,            /* EVs above 510 in all */
    LEGAL_NO_MOVES,
    LEGAL_MOVE_GAP,       /* an empty move slot before a move */
    LEGAL_MOVE_DUP,
    LEGAL_MOVE_RANGE,     /* no such move */
    LEGAL_PP,             /* PP above the move's most with its PP Ups */
    LEGAL_PP_UPS_EMPTY,   /* PP Ups on an empty slot */
    LEGAL_ABILITY,        /* the second ability, on a species with one */
    LEGAL_BALL,           /* not a ball (0, past 12) */
    LEGAL_ORIGIN,         /* not a Gen 3 game */
    LEGAL_LANGUAGE,
    LEGAL_MET_LEVEL,      /* met above its level */
    LEGAL_ITEM,           /* an item that cannot be held, or none such */
    LEGAL_RIBBON,         /* a contest ribbon count past 4 */
    LEGAL_POKERUS,        /* days of Pokerus with no strain */
    LEGAL_PIDIV,          /* warning: PID and IVs from no Method 1, 2 or 4 seed */
    LEGAL_UNLEARNT,       /* warning: a move it learns no way the cartridge knows (an event's?) */
    LEGAL_CODES
};

typedef struct { uint8_t code, arg; } legal_issue_t;   /* arg: the move slot (1..4), where it applies */

/* Check m; up to max issues into out, the number found returned (0: none
 * found). A warning (LEGAL_PIDIV) is not checked for eggs or Pokemon met at
 * level 0 (hatched), whose PID and IVs the game does not tie together. */
int legal_check(const mon_t *m, const legal_env_t *env, legal_issue_t *out, int max);
const char *legal_text(int code);            /* at most 28 characters */
int legal_is_warning(int code);
/* The method (1, 2 or 4) a seed gives this PID and these IVs by, or 0. */
int legal_pidiv_method(uint32_t pid, uint32_t ivs);
#endif
