/* test_legal.c -- the legality checker on a Pokemon built as the game makes
 * one (a wild Zigzagoon met on Route 101, Method 1 from a seed), and on copies
 * of it broken one way each.
 *
 *   test_legal <dir> [rom]   writes <dir>/<case>.pk3 and <dir>/cases.txt ("case codes");
 *                            with a ROM, its own tables in place of the fakes
 *   test_legal judge <dir> <rom> checks every .pk3 in dir (each one PKHeX made
 *                            and found legal: oracle gen-legal): no error may
 *                            be reported; warnings are counted
 *
 * test/test_legal.py then has PKHeX judge the same files: the base must be
 * legal to both, and each copy failed by PKHeX for what this checker says.
 */
#include <stdio.h>
#include <string.h>
#include "../src/legal.h"
#include "../src/mon.h"
#include "../src/romdata.h"
#include <dirent.h>

static int checks, fails;
#define CHECK(what, cond) do { checks++; if (!(cond)) { fails++; printf("  FAIL  %s\n", what); } } while (0)

/* Zigzagoon (internal 288), Tackle (33) and Growl (45), from pret's tables */
static int fake_stats(void *c, uint16_t sp, species_stats_t *o) {
    (void)c;
    if (sp != 288) return 0;
    static const species_stats_t z = {{38, 30, 41, 60, 30, 41}, GROWTH_MEDIUM_FAST, {53, 0}, 15};   /* Pickup; 15 egg cycles */
    *o = z;
    return 1;
}
static uint8_t fake_pp(void *c, uint16_t mv) { (void)c; return mv == 33 ? 35 : mv == 45 ? 40 : mv == 29 ? 15 : mv == 39 ? 30 : 5; }
static int fake_holdable(void *c, uint16_t item) { (void)c; return item == 0 || item == 13; }
/* Zigzagoon's own: Tackle, Growl, Tail Whip at 5, Headbutt at 9 (pret's sZigzagoonLevelUpLearnset) */
static int fake_learnable(void *c, uint16_t sp, uint16_t mv, int level) {
    (void)c;
    if (sp != 288) return -1;
    return mv == 33 || mv == 45 || (mv == 39 && level >= 5) || (mv == 29 && level >= 9);
}
/* Route 101 (region map section 16): Zigzagoon at 2 and 3, among others */
static int fake_wild(void *c, uint8_t loc, uint16_t sp, int level) {
    (void)c;
    return loc == 16 && sp == 288 && level >= 2 && level <= 3;
}
static legal_env_t env = {fake_stats, fake_pp, fake_holdable, fake_learnable, fake_wild, 3, NULL, 1};

static uint32_t lcg(uint32_t s) { return s * 0x41C64E6Du + 0x6073u; }

typedef struct {
    const char *name;
    int want;                      /* the code this checker must report; 0: none */
    void (*edit)(mon_t *m);
} kase_t;

static void put16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v) { put16(p, v); put16(p + 2, v >> 16); }

static void base(mon_t *m) {
    memset(m, 0, sizeof *m);
    uint32_t s = lcg(0x1234);
    const uint32_t lo = s >> 16; s = lcg(s);
    const uint32_t hi = s >> 16; s = lcg(s);
    const uint32_t iv1 = (s >> 16) & 0x7FFF; s = lcg(s);
    const uint32_t iv2 = (s >> 16) & 0x7FFF;
    uint8_t *b = m->b;
    put32(b, hi << 16 | lo);
    put32(b + 4, 12345u | 54321u << 16);
    static const uint8_t nick[10] = {0xD4, 0xC3, 0xC1, 0xD4, 0xBB, 0xC1, 0xC9, 0xC9, 0xC8, 0xFF};   /* ZIGZAGOON */
    memcpy(b + 8, nick, 10);
    b[0x12] = 2;                   /* English */
    b[0x13] = 2;                   /* has species */
    static const uint8_t ot[7] = {0xBB, 0xCD, 0xC2, 0xFF, 0xFF, 0xFF, 0xFF};   /* ASH */
    memcpy(b + 0x14, ot, 7);
    put16(b + 0x20, 288);
    put32(b + 0x24, 27);           /* level 3, medium fast */
    b[0x29] = 70;                  /* friendship: Zigzagoon's base */
    put16(b + 0x2C, 33); put16(b + 0x2E, 45);
    b[0x34] = 35; b[0x35] = 40;
    b[0x45] = 16;                  /* Route 101 */
    put16(b + 0x46, 3 | 3 << 7 | 4 << 11);   /* met level 3, Emerald, Poke Ball */
    put32(b + 0x48, iv1 | iv2 << 15);
    m->checksum_ok = 1;
}

static void ev_total(mon_t *m) { m->b[0x38] = 255; m->b[0x39] = 255; m->b[0x3A] = 1; }
static void move_dup(mon_t *m) { put16(m->b + 0x2E, 33); m->b[0x35] = 35; }
static void move_range(mon_t *m) { put16(m->b + 0x2E, 355); m->b[0x35] = 5; }
static void no_moves(mon_t *m) { memset(m->b + 0x2C, 0, 12); }
static void move_gap(mon_t *m) { put16(m->b + 0x2C, 0); m->b[0x34] = 0; put16(m->b + 0x30, 45); m->b[0x36] = 40; put16(m->b + 0x2E, 33); m->b[0x35] = 35; }
static void ability(mon_t *m) { m->b[0x4B] |= 0x80; }
static void ball0(mon_t *m) { m->b[0x47] &= 0x87; }
static void ball13(mon_t *m) { m->b[0x47] = (uint8_t)((m->b[0x47] & 0x87) | 13 << 3); }
static void origin6(mon_t *m) { put16(m->b + 0x46, 3 | 6 << 7 | 4 << 11); }
static void met_level(mon_t *m) { put16(m->b + 0x46, 50 | 3 << 7 | 4 << 11); }
static void exp_max(mon_t *m) { put32(m->b + 0x24, 2000000); }
static void item_key(mon_t *m) { put16(m->b + 0x22, 259); }
static void item_range(mon_t *m) { put16(m->b + 0x22, 400); }
static void ribbon5(mon_t *m) { m->b[0x4C] = 5; }
static void pokerus(mon_t *m) { m->b[0x44] = 3; }
static void lang0(mon_t *m) { m->b[0x12] = 0; }
static void lang6(mon_t *m) { m->b[0x12] = 6; }
static void species_unused(mon_t *m) { put16(m->b + 0x20, 260); }
static void ppups_empty(mon_t *m) { m->b[0x28] = 3 << 4; }
static void pp_over(mon_t *m) { m->b[0x34] = 36; }
static void pidiv(mon_t *m) { m->b[0x48] ^= 1; }
static void unlearnt(mon_t *m) { put16(m->b + 0x2E, 56); m->b[0x35] = 5; }          /* Hydro Pump */
static void too_soon(mon_t *m) { put16(m->b + 0x2E, 29); m->b[0x35] = 15; }         /* Headbutt, at level 3 */
static void checksum(mon_t *m) { (void)m; }        /* broken after it is stored */

/* An egg as pret's daycare makes one (SetInitialEggData): level 5, Japanese,
 * named "tamago", a Poke Ball, met level 0 where it was made (Route 117, the
 * daycare), the hatch counter (its species' egg cycles) in the friendship byte. */
static void egg(mon_t *m) {
    uint8_t *b = m->b;
    static const uint8_t tamago[10] = {0x60, 0x6F, 0x8B, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    memcpy(b + 8, tamago, 10);
    b[0x12] = 1;                   /* Japanese */
    b[0x13] = 2 | 4;               /* has species, egg name */
    put32(b + 0x24, 125);          /* level 5, medium fast */
    b[0x29] = 15;                  /* Zigzagoon's egg cycles */
    b[0x45] = 32;                  /* Route 117 */
    put16(b + 0x46, 0 | 3 << 7 | 4 << 11);   /* met level 0, Emerald, Poke Ball */
    /* a PID drawn apart from the IVs, as the daycare draws it: the base's
       Method 1 PID and IVs make PKHeX look for a wild encounter instead */
    put32(b, 385097016u);
    b[0x4B] |= 0x40;               /* the egg bit (IVs' bit 30) */
    put16(b + 0x30, 39); b[0x36] = 30;   /* Tail Whip: an egg knows every level-up move to level 5 */
}
/* ... and hatched: the game's name and language again, friendship 120 */
static void hatched(mon_t *m) {
    egg(m);
    static const uint8_t nick[10] = {0xD4, 0xC3, 0xC1, 0xD4, 0xBB, 0xC1, 0xC9, 0xC9, 0xC8, 0xFF};   /* ZIGZAGOON */
    memcpy(m->b + 8, nick, 10);
    m->b[0x12] = 2;
    m->b[0x13] = 2;
    m->b[0x29] = 120;
    m->b[0x4B] &= (uint8_t)~0x40;
}
static void no_wild(mon_t *m) { m->b[0x45] = 7; }   /* Petalburg City: no Zigzagoon */
static void egg_item(mon_t *m) { egg(m); put16(m->b + 0x22, 13); }
static void egg_lang(mon_t *m) { egg(m); m->b[0x12] = 2; }
static void egg_cycles(mon_t *m) { egg(m); m->b[0x29] = 16; }
static void egg_level(mon_t *m) { egg(m); put32(m->b + 0x24, 216); }   /* level 6 */
static void egg_contest(mon_t *m) { egg(m); m->b[0x3E] = 10; }
static void egg_ball(mon_t *m) { egg(m); m->b[0x47] = (uint8_t)((m->b[0x47] & 0x87) | 3 << 3); }
static void hatched_ball(mon_t *m) { hatched(m); m->b[0x47] = (uint8_t)((m->b[0x47] & 0x87) | 3 << 3); }

static const kase_t cases[] = {
    {"base", 0, NULL},
    {"ev_total", LEGAL_EVS, ev_total}, {"move_dup", LEGAL_MOVE_DUP, move_dup},
    {"move_range", LEGAL_MOVE_RANGE, move_range}, {"no_moves", LEGAL_NO_MOVES, no_moves},
    {"move_gap", LEGAL_MOVE_GAP, move_gap}, {"ability", LEGAL_ABILITY, ability},
    {"ball0", LEGAL_BALL, ball0}, {"ball13", LEGAL_BALL, ball13}, {"origin6", LEGAL_ORIGIN, origin6},
    {"met_level", LEGAL_MET_LEVEL, met_level}, {"exp_max", LEGAL_EXP, exp_max},
    {"item_key", LEGAL_ITEM, item_key}, {"item_range", LEGAL_ITEM, item_range},
    {"ribbon5", LEGAL_RIBBON, ribbon5}, {"pokerus", LEGAL_POKERUS, pokerus},
    {"lang0", LEGAL_LANGUAGE, lang0}, {"lang6", LEGAL_LANGUAGE, lang6},
    {"species_unused", LEGAL_SPECIES, species_unused}, {"ppups_empty", LEGAL_PP_UPS_EMPTY, ppups_empty},
    {"pp_over", LEGAL_PP, pp_over}, {"unlearnt", LEGAL_UNLEARNT, unlearnt}, {"too_soon", LEGAL_UNLEARNT, too_soon}, {"pidiv", LEGAL_PIDIV, pidiv}, {"checksum", LEGAL_CHECKSUM, checksum},
    {"egg", 0, egg}, {"hatched", 0, hatched},
    {"egg_item", LEGAL_EGG_ITEM, egg_item}, {"egg_lang", LEGAL_EGG_LANG, egg_lang},
    {"egg_cycles", LEGAL_EGG_CYCLES, egg_cycles}, {"egg_level", LEGAL_EGG_LEVEL, egg_level},
    {"egg_contest", LEGAL_EGG_CONTEST, egg_contest}, {"egg_ball", LEGAL_EGG_BALL, egg_ball},
    {"hatched_ball", LEGAL_EGG_BALL, hatched_ball}, {"no_wild", LEGAL_NO_WILD, no_wild},
};

static romdata_t rd;
static int r_stats(void *c, uint16_t sp, species_stats_t *o) { (void)c; return romdata_species_stats(&rd, sp, o); }
static uint8_t r_pp(void *c, uint16_t mv) { (void)c; return romdata_move_pp(&rd, mv); }
static int r_hold(void *c, uint16_t it) { (void)c; return romdata_item_holdable(&rd, it); }
static int r_learn(void *c, uint16_t sp, uint16_t mv, int lv) { (void)c; return romdata_learnable(&rd, sp, mv, lv); }
static int r_wild(void *c, uint8_t loc, uint16_t sp, int lv) { (void)c; return romdata_wild_encounter(&rd, loc, sp, lv); }

static int load_rom(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); return 0; }
    static uint8_t rom[32 << 20];
    const uint32_t size = (uint32_t)fread(rom, 1, sizeof rom, f);
    fclose(f);
    romdata_find(&rd, rom, size);
    return 1;
}

/* Every record in dir, which PKHeX found legal: no error may be reported. */
static int judge(const char *dir, const char *rom_path) {
    if (!load_rom(rom_path)) return 1;
    env = (legal_env_t){r_stats, r_pp, r_hold, r_learn, r_wild, 3, NULL, 1};
    DIR *d = opendir(dir);
    if (!d) { perror(dir); return 1; }
    int n = 0, bad = 0, warned[LEGAL_CODES] = {0};
    struct dirent *e;
    char path[1024];
    while ((e = readdir(d))) {
        const size_t len = strlen(e->d_name);
        if (len < 4 || strcmp(e->d_name + len - 4, ".pk3")) continue;
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        FILE *f = fopen(path, "rb");
        uint8_t raw[100];
        if (!f || fread(raw, 1, 80, f) != 80) { if (f) fclose(f); continue; }
        fclose(f);
        mon_t m;
        mon_load(&m, raw, 0);
        legal_issue_t is[16];
        const int k = legal_check(&m, &env, is, 16);
        int errors = 0;
        for (int j = 0; j < k && j < 16; j++) {
            if (legal_is_warning(is[j].code)) {
                warned[is[j].code]++;
                printf("  warn  %s: %s\n", e->d_name, legal_text(is[j].code));
                continue;
            }
            errors++;
            printf("  FAIL  %s: %s (%d)\n", e->d_name, legal_text(is[j].code), is[j].arg);
        }
        n++;
        bad += errors != 0;
    }
    closedir(d);
    printf("test_legal judge: %d records PKHeX found legal, %d with an error reported", n, bad);
    for (int c = 1; c < LEGAL_CODES; c++)
        if (warned[c]) printf("; %d warned: %s", warned[c], legal_text(c));
    printf("\n");
    return bad != 0 || n == 0;
}

int main(int argc, char **argv) {
    if (argc == 4 && !strcmp(argv[1], "judge")) return judge(argv[2], argv[3]);
    if (argc != 2 && argc != 3) { fprintf(stderr, "usage: test_legal <dir> [rom] | test_legal judge <dir> <rom>\n"); return 2; }
    if (argc == 3) {
        if (!load_rom(argv[2])) return 1;
        CHECK("the ROM's learnsets found", romdata_learnable(&rd, 288, 33, 1) == 1);
        env = (legal_env_t){r_stats, r_pp, r_hold, r_learn, r_wild, 3, NULL, 1};
        printf("test_legal: the ROM's own tables\n");
    }
    char path[512], msg[160];
    snprintf(path, sizeof path, "%s/cases.txt", argv[1]);
    FILE *list = fopen(path, "w");
    if (!list) { perror(path); return 1; }
    for (unsigned k = 0; k < sizeof cases / sizeof cases[0]; k++) {
        mon_t m;
        base(&m);
        if (cases[k].edit) cases[k].edit(&m);
        uint8_t raw[80];
        mon_store(&m, raw);
        if (cases[k].edit == checksum) raw[40] ^= 1;
        mon_t back;
        mon_load(&back, raw, 0);
        legal_issue_t is[16];
        const int n = legal_check(&back, &env, is, 16);
        fprintf(list, "%s", cases[k].name);
        int has = 0;
        for (int j = 0; j < n && j < 16; j++) {
            fprintf(list, " %s", legal_text(is[j].code));
            has |= is[j].code == cases[k].want;
        }
        fprintf(list, "\n");
        if (cases[k].want) {
            snprintf(msg, sizeof msg, "%s: reported (%s)", cases[k].name, legal_text(cases[k].want));
            CHECK(msg, has);
        } else {
            snprintf(msg, sizeof msg, "%s: nothing reported (%d issues)", cases[k].name, n);
            CHECK(msg, n == 0);
        }
        snprintf(path, sizeof path, "%s/%s.pk3", argv[1], cases[k].name);
        FILE *f = fopen(path, "wb");
        if (!f) { perror(path); return 1; }
        fwrite(raw, 1, sizeof raw, f);
        fclose(f);
    }
    fclose(list);
    {   /* every text fits the report's line: 30 columns, after "! " or "? " */
        int fits = 1;
        for (int c = 1; c < LEGAL_CODES; c++) fits &= strlen(legal_text(c)) <= 28;
        CHECK("every legality text fits 28 columns", fits);
    }
    {   /* an in-game trade (met location 254) has a fixed PID: no PID/IV
           warning. Not a case above: PKHeX finds no such trade for it. */
        mon_t m, back;
        base(&m);
        pidiv(&m);
        m.b[0x45] = 254;
        uint8_t raw[80];
        mon_store(&m, raw);
        mon_load(&back, raw, 0);
        legal_issue_t is[16];
        const int n = legal_check(&back, &env, is, 16);
        int warned = 0;
        for (int j = 0; j < n && j < 16; j++) warned |= is[j].code == LEGAL_PIDIV;
        CHECK("trade: no PID/IV warning", !warned);
    }
    /* the three methods from one seed: PID from calls 1, 2; IVs from 3, 4
     * (Method 1), 4, 5 (Method 2: a call skipped) or 3, 5 (Method 4) */
    uint32_t r[6], s = 0xDEADBEEF;
    for (int k = 0; k < 6; k++) { s = lcg(s); r[k] = s >> 16; }
    const uint32_t pid = r[1] << 16 | r[0];
    CHECK("Method 1 found", legal_pidiv_method(pid, (r[2] & 0x7FFF) | (r[3] & 0x7FFF) << 15) == 1);
    CHECK("Method 2 found", legal_pidiv_method(pid, (r[3] & 0x7FFF) | (r[4] & 0x7FFF) << 15) == 2);
    CHECK("Method 4 found", legal_pidiv_method(pid, (r[2] & 0x7FFF) | (r[4] & 0x7FFF) << 15) == 4);
    CHECK("IVs from no method: 0", legal_pidiv_method(pid, ((r[2] & 0x7FFF) ^ 1) | (r[3] & 0x7FFF) << 15) == 0);
    printf("test_legal: %d checks, %s\n", checks, fails ? "FAILED" : "all passed");
    return fails != 0;
}
