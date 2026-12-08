/* legal.c -- see legal.h. Each rule names the PKHeX check that fails the
 * same record (LegalityCheckResultCode), as test/test_legal.py found it. */
#include "legal.h"

static const char *const texts[LEGAL_CODES] = {
    0,
    "Checksum wrong (Bad Egg)",          /* PK3.Valid */
    "No such species",                   /* EncInvalid */
    "EXP above level 100",               /* LevelEXPTooHigh */
    "EVs above 510",                     /* EffortAbove510 */
    "No moves",                          /* EmptyInvalid */
    "Empty move before a move",          /* EmptyInvalid */
    "A move twice",                      /* Duplicate */
    "No such move",                      /* Unobtainable */
    "PP above its most",                 /* MovePPTooHigh */
    "PP Ups on an empty move",           /* MovePPUpsTooHigh */
    "Second ability: it has one",        /* AbilityMismatchFlag */
    "No such ball",                      /* BallEncMismatch */
    "Not a Gen 3 game",                  /* EncInvalid */
    "No such language",                  /* OTLanguageShouldBeLeq */
    "Met above its level",               /* LevelMetBelow */
    "Item cannot be held",               /* ItemUnreleased */
    "Contest ribbons past 4",            /* RibbonsInvalid */
    "Pokerus days, no strain",           /* PokerusDaysLEQ */
    "PID/IV: no Method 1, 2, 4",         /* PIDTypeMismatch (wild) */
    "Not learnt so (an event's?)",       /* Unobtainable */
    "Egg holding an item",               /* ItemEgg */
    "Egg not Japanese",                  /* OTLanguageShouldBe_0 */
    "Egg: hatch counter too high",       /* EggHatchCycles */
    "Egg: EXP not level 5's",            /* EggEXP */
    "Egg with contest stats",            /* EggContest */
    "Egg/hatched: not a Poke Ball",      /* BallEncMismatch */
    "No wild slot here (gift?)",         /* EncInvalid */
};

const char *legal_text(int code) { return code > 0 && code < LEGAL_CODES ? texts[code] : "?"; }
int legal_is_warning(int code) { return code == LEGAL_PIDIV || code == LEGAL_UNLEARNT || code == LEGAL_NO_WILD; }

static uint32_t next(uint32_t s) { return s * 0x41C64E6Du + 0x6073u; }

int legal_pidiv_method(uint32_t pid, uint32_t ivs) {
    const uint32_t lo = pid & 0xFFFF, hi = pid >> 16, iv1 = ivs & 0x7FFF, iv2 = (ivs >> 15) & 0x7FFF;
    for (uint32_t x = 0; x < 0x10000; x++) {
        const uint32_t s1 = lo << 16 | x, s2 = next(s1);
        if (s2 >> 16 != hi) continue;
        const uint32_t s3 = next(s2), s4 = next(s3), s5 = next(s4);
        const uint32_t a = (s3 >> 16) & 0x7FFF, b = (s4 >> 16) & 0x7FFF, c = (s5 >> 16) & 0x7FFF;
        if (a == iv1 && b == iv2) return 1;
        if (b == iv1 && c == iv2) return 2;
        if (a == iv1 && c == iv2) return 4;
    }
    return 0;
}

static int add(legal_issue_t *out, int n, int max, int code, int arg) {
    if (n < max) { out[n].code = (uint8_t)code; out[n].arg = (uint8_t)arg; }
    return n + 1;
}

int legal_check(const mon_t *m, const legal_env_t *env, legal_issue_t *out, int max) {
    int n = 0;
    const uint8_t *b = m->b;
    if (!m->checksum_ok) n = add(out, n, max, LEGAL_CHECKSUM, 0);
    const uint16_t sp = mon_species(m);
    if (sp == 0 || (sp >= 252 && sp <= 276) || sp > 411) n = add(out, n, max, LEGAL_SPECIES, 0);
    species_stats_t st;
    const int known = env->stats && sp && env->stats(env->ctx, sp, &st);
    int level = 0;
    if (known) {
        if (mon_exp(m) > growth_exp(st.growth, 100)) n = add(out, n, max, LEGAL_EXP, 0);
        level = growth_level(st.growth, mon_exp(m));
        if (mon_ability_bit(m) && st.abilities[1] == 0) n = add(out, n, max, LEGAL_ABILITY, 0);
    }
    if (mon_ev_total(m) > 510) n = add(out, n, max, LEGAL_EVS, 0);
    /* moves */
    int any = 0;
    for (int k = 0; k < 4; k++) any |= mon_move(m, k) != 0;
    if (!any) n = add(out, n, max, LEGAL_NO_MOVES, 0);
    const uint8_t ups = mon_pp_bonuses(m);
    for (int k = 0; k < 4; k++) {
        const uint16_t mv = mon_move(m, k);
        const int u = ups >> (2 * k) & 3;
        if (!mv) {
            if (any && k < 3) {
                int later = 0;
                for (int j = k + 1; j < 4; j++) later |= mon_move(m, j) != 0;
                if (later) n = add(out, n, max, LEGAL_MOVE_GAP, k + 1);
            }
            if (u) n = add(out, n, max, LEGAL_PP_UPS_EMPTY, k + 1);
            continue;
        }
        if (mv > 354) { n = add(out, n, max, LEGAL_MOVE_RANGE, k + 1); continue; }
        for (int j = 0; j < k; j++)
            if (mon_move(m, j) == mv) { n = add(out, n, max, LEGAL_MOVE_DUP, k + 1); break; }
        if (known && env->learnable && !mon_is_egg(m) && env->learnable(env->ctx, sp, mv, level) == 0)
            n = add(out, n, max, LEGAL_UNLEARNT, k + 1);
        const uint8_t base = env->move_pp ? env->move_pp(env->ctx, mv) : 0;
        if (base && mon_pp(m, k) > base * (5 + u) / 5) n = add(out, n, max, LEGAL_PP, k + 1);
    }
    /* where it came from */
    const uint16_t met = (uint16_t)(b[0x46] | b[0x47] << 8);
    const int met_level = met & 0x7F, origin = met >> 7 & 0xF, ball = met >> 11 & 0xF;
    if (ball == 0 || ball > 12) n = add(out, n, max, LEGAL_BALL, 0);
    if (!((origin >= 1 && origin <= 5) || origin == 15)) n = add(out, n, max, LEGAL_ORIGIN, 0);
    const uint8_t lang = b[0x12];
    if (lang == 0 || lang == 6 || lang > 7) n = add(out, n, max, LEGAL_LANGUAGE, 0);
    if (known && !mon_is_egg(m) && met_level > level) n = add(out, n, max, LEGAL_MET_LEVEL, 0);
    if (env->holdable && !env->holdable(env->ctx, mon_item(m))) n = add(out, n, max, LEGAL_ITEM, 0);
    /* eggs (pret's SetInitialEggData): level 5, Japanese, a Poke Ball, met
       level 0, the hatch counter in the friendship byte */
    if (mon_is_egg(m)) {
        if (mon_item(m)) n = add(out, n, max, LEGAL_EGG_ITEM, 0);
        if (lang != 1) n = add(out, n, max, LEGAL_EGG_LANG, 0);
        if (known && b[0x29] > st.egg_cycles) n = add(out, n, max, LEGAL_EGG_CYCLES, 0);
        if (known && mon_exp(m) != growth_exp(st.growth, 5)) n = add(out, n, max, LEGAL_EGG_LEVEL, 0);
        int contest = 0;
        for (int k = 0x3E; k < 0x44; k++) contest |= b[k];
        if (contest) n = add(out, n, max, LEGAL_EGG_CONTEST, 0);
    }
    if ((mon_is_egg(m) || met_level == 0) && ball != 4) n = add(out, n, max, LEGAL_EGG_BALL, 0);
    /* a wild encounter, in the cartridge's own game: not a trade (254), a
       fateful encounter (255, or the flag), an egg or one hatched */
    if (env->wild && origin == env->wild_origin && !mon_is_egg(m) && met_level != 0 && b[0x45] < 254 &&
        !(b[0x4F] & 0x80) && sp && env->wild(env->ctx, b[0x45], sp, met_level) == 0)
        n = add(out, n, max, LEGAL_NO_WILD, 0);
    const uint32_t rib = (uint32_t)(b[0x4C] | b[0x4D] << 8 | b[0x4E] << 16 | (uint32_t)b[0x4F] << 24);
    for (int k = 0; k < 5; k++)
        if ((rib >> (3 * k) & 7) > 4) { n = add(out, n, max, LEGAL_RIBBON, 0); break; }
    if ((b[0x44] >> 4) == 0 && (b[0x44] & 15)) n = add(out, n, max, LEGAL_POKERUS, 0);
    /* the warning last: it takes the longest. In-game trades (met
       location 254) have fixed PIDs, so no method applies to them. */
    if (env->pidiv && !mon_is_egg(m) && met_level != 0 && b[0x45] != 254 && sp) {
        const uint32_t ivs = (uint32_t)(b[0x48] | b[0x49] << 8 | b[0x4A] << 16 | (uint32_t)b[0x4B] << 24);
        if (!legal_pidiv_method(mon_pid(m), ivs)) n = add(out, n, max, LEGAL_PIDIV, 0);
    }
    return n;
}
