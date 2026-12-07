/* test_sav.c -- the trainer and bag editors (src/sav3.c) on a save PKHeX made:
 * every trainer field and an item in each pouch set, with a security key
 * that is not 0, written through g3_commit, and read back here. With the
 * PKHeX oracle, test/test_sav.py then reads the written save through PKHeX.
 *
 *   build/test_sav <blank-e.sav> <out.sav>
 */
#include <stdio.h>
#include <string.h>

#include "../src/g3save.h"
#include "../src/g3text.h"
#include "../src/sav3.h"
#include "../src/mon.h"

static int fails, checks;
#define CHECK(what, ok) do { checks++; if (!(ok)) { fails++; printf("  FAIL  %s\n", what); } } while (0)

static uint8_t flash[0x20000], data[G3_DATA_SIZE], tmp[G3_SECTOR];
static int rd(void *c, unsigned s, uint8_t *b) { (void)c; if (s >= 32) return -1; memcpy(b, flash + s * G3_SECTOR, G3_SECTOR); return 0; }
static int wr(void *c, unsigned s, const uint8_t *b) { (void)c; if (s >= 32) return -1; memcpy(flash + s * G3_SECTOR, b, G3_SECTOR); return 0; }

static const sfield_t *by_name(const char *n) {
    for (int k = 0; k < sav3e_trainer_count; k++) if (!strcmp(sav3e_trainer[k].f.name, n)) return &sav3e_trainer[k];
    return NULL;
}

/* what the test sets: the same in test_sav.py */
static const struct { const char *name; uint32_t v; } want[] = {
    {"Gender", 0}, {"TID", 4242}, {"SID", 777}, {"Money", 987654}, {"Coins", 1234}, {"Battle Points", 321},
    {"BP earned", 999}, {"Berry Powder", 55555}, {"Hours", 123}, {"Minutes", 45}, {"Seconds", 6}, {"Frames", 7},
    {"Registered item", 259}, {"Button mode", 1},
};
static const uint16_t items[POUCHES][2][2] = {
    {{13, 42}, {17, 5}}, {{259, 1}, {0, 0}}, {{4, 77}, {0, 0}}, {{289, 3}, {0, 0}}, {{133, 500}, {0, 0}}, {{1, 999}, {0, 0}},
};

int main(int argc, char **argv) {
    if (argc != 3) { printf("test_sav <blank-e.sav> <out.sav>\n"); return 2; }
    FILE *f = fopen(argv[1], "rb");
    if (!f || fread(flash, 1, sizeof flash, f) != sizeof flash) { printf("cannot read %s\n", argv[1]); return 2; }
    fclose(f);
    g3_save_t s = {.game = G3_GAME_E, .data = data};
    CHECK("PKHeX's blank Emerald save loads", g3_load(&s, rd, NULL, tmp) == G3_OK);
    CHECK("... is supported", sav3_supported(&s));
    char msg[128];
    CHECK("its trainer: TID 12345, SID 54321, money 3000 (as the oracle made it)",
          sav3_get(&s, by_name("TID")) == 12345 && sav3_get(&s, by_name("SID")) == 54321 &&
          sav3_get(&s, by_name("Money")) == 3000);
    /* a key that is not 0, so every keyed field is really XORed */
    sav3_set_key(&s, 0x12345678u);
    CHECK("a new key keeps money's value (re-encrypted)", sav3_get(&s, by_name("Money")) == 3000);
    sav3_item_set(&s, &sav3e_pouches[0], 5, 20, 33);
    sav3_set_key(&s, 0x9E3779B9u);
    {
        uint16_t it, ct;
        sav3_item_get(&s, &sav3e_pouches[0], 5, &it, &ct);
        CHECK("... and a pouch count too", it == 20 && ct == 33 && sav3_get(&s, by_name("Money")) == 3000);
        sav3_item_set(&s, &sav3e_pouches[0], 5, 0, 0);
    }
    const char *name = "ALISHA";
    uint8_t *n = sav3_block(&s, by_name("Name"));
    for (int k = 0; k < 7; k++) n[k] = k < 6 ? g3_from_font((uint8_t)name[k]) : 0xFF;
    for (unsigned k = 0; k < sizeof want / sizeof want[0]; k++) sav3_set(&s, by_name(want[k].name), want[k].v);
    for (int p = 0; p < POUCHES; p++)
        for (int i = 0; i < 2; i++) sav3_item_set(&s, &sav3e_pouches[p], i, items[p][i][0], items[p][i][1]);
    CHECK("money is stored XORed with the key, not as itself",
          (uint32_t)(g3_sb1(&s)[0x490] | g3_sb1(&s)[0x491] << 8 | g3_sb1(&s)[0x492] << 16 | (uint32_t)g3_sb1(&s)[0x493] << 24) ==
          (987654u ^ 0x9E3779B9u));
    CHECK("the PC's counts are not keyed: stored as they are",
          (g3_sb1(&s)[sav3e_pouches[5].off + 2] | g3_sb1(&s)[sav3e_pouches[5].off + 3] << 8) == 999);
    /* the Pokedex, box names and wallpapers, event flags and variables */
    static const int caught[] = {1, 25, 151, 252, 386}, seen_only[] = {2, 200, 385};
    for (unsigned k = 0; k < 5; k++) { sav3_dex_set_caught(&s, caught[k], 1); sav3_dex_set_seen(&s, caught[k], 1); }
    for (unsigned k = 0; k < 3; k++) sav3_dex_set_seen(&s, seen_only[k], 1);
    int mirrors = 1;
    for (int n = 1; n <= DEX_MAX; n++) {
        const int a = g3_sb2(&s)[0x5C + (n - 1) / 8] >> ((n - 1) % 8) & 1;
        mirrors &= a == (g3_sb1(&s)[0x988 + (n - 1) / 8] >> ((n - 1) % 8) & 1) &&
                   a == (g3_sb1(&s)[0x3B24 + (n - 1) / 8] >> ((n - 1) % 8) & 1);
    }
    CHECK("seen is set in all three places Emerald keeps it", mirrors);
    const char *box = "FAVES";
    uint8_t *bn = g3_box_name(&s, 3);
    for (int k = 0; k < 9; k++) bn[k] = k < 5 ? g3_from_font((uint8_t)box[k]) : 0xFF;
    *sav3_box_wallpaper(&s, 3) = 7;
    *sav3_box_wallpaper(&s, 13) = 15;
    static const int flags[] = {0x86, 0x867, 1000, 2399};
    for (unsigned k = 0; k < 4; k++) sav3_set_flag(&s, flags[k], 1);
    sav3_set_var(&s, 0, 0x1234);
    sav3_set_var(&s, 200, 9);
    sav3_set_var(&s, 255, 0xFFFF);
    /* the Misc fields, a Pokemon in the daycare, two Pokeblocks */
    static const struct { const char *name; uint32_t v; } misc[] = {
        {"Roamer species", 277}, {"Roamer active", 1}, {"Roamer level", 40}, {"Roamer HP", 120},
        {"Roamer PID", 0xCAFEBABE}, {"Roamer IVs", 0x3FFFFFFF}, {"Clock start day", 10}, {"Clock start hour", 23},
        {"Clock start min", 59}, {"Clock start sec", 58}, {"Clock run days", 365}, {"Clock run hours", 1},
        {"Clock run mins", 2}, {"Clock run secs", 3}, {"Daycare 2 EXP", 4321}, {"Daycare seed", 0xDEADBEEF},
    };
    for (unsigned k = 0; k < sizeof misc / sizeof misc[0]; k++) {
        const sfield_t *f = NULL;
        for (int j = 0; j < sav3e_misc_count; j++) if (!strcmp(sav3e_misc[j].f.name, misc[k].name)) f = &sav3e_misc[j];
        if (!f) { printf("no field %s\n", misc[k].name); fails++; continue; }
        sav3_set(&s, f, misc[k].v);
    }
    {
        mon_t m;
        memset(&m, 0, sizeof m);
        const uint32_t pid = 0x01020304, otid = 0x0BADF00D;
        memcpy(m.b, &pid, 4);
        memcpy(m.b + 4, &otid, 4);
        const char *nick = "PIKA";
        for (int k = 0; k < 10; k++) m.b[8 + k] = k < 4 ? g3_from_font((uint8_t)nick[k]) : 0xFF;
        m.b[0x12] = 2; m.b[0x13] = 2; m.b[0x20] = 25; m.b[0x24] = 200;
        mon_store(&m, sav3_daycare_mon(&s, 1));
    }
    static const struct { const char *name; uint32_t v; } misc2[] = {
        {"Swarm species", 283}, {"Swarm map num", 17}, {"Swarm map group", 0}, {"Swarm level", 3},
        {"Swarm move 1", 33}, {"Swarm move 4", 354}, {"Swarm chance", 50}, {"Swarm days left", 7},
        {"Gift ribbon 1", 1}, {"Gift ribbon 6", 66}, {"Gift ribbon 11", 255},
    };
    for (unsigned k = 0; k < sizeof misc2 / sizeof misc2[0]; k++)
        for (int j = 0; j < sav3e_misc_count; j++)
            if (!strcmp(sav3e_misc[j].f.name, misc2[k].name)) sav3_set(&s, &sav3e_misc[j], misc2[k].v);
    /* PC mail 2 (mail 8): every field */
    for (int j = 0; j < sav3e_mail_count; j++) {
        sfield_t f = sav3_at(&sav3e_mail[j], sav3_mail_base(7));
        if (f.f.kind == FK_TEXT) {
            const char *a = "ALISHA";
            uint8_t *t = sav3_block(&s, &f) + f.f.off;
            for (int k = 0; k < 7; k++) t[k] = k < 6 ? g3_from_font((uint8_t)a[k]) : 0xFF;
            sav3_block(&s, &f)[f.f.off + 7] = 0xFF;    /* the name's terminator */
        } else {
            sav3_set(&s, &f, j < 9 ? 0x100u + (uint32_t)j : j == 10 ? 1111 : j == 11 ? 2222 : j == 12 ? 25 : 122);
        }
    }
    /* the Frontier: every valid record a distinct value, and every symbol */
    int bf_n = 0;
    for (int f = 0; f < BF_FACILITIES; f++) {
        uint8_t st[4];
        const int ns = bf_stats(f, st);
        for (int k = 0; k < ns; k++)
            for (int m = 0; m < bf_modes(f); m++)
                for (int r = 0; r < 2; r++) {
                    const int o = bf_offset(f, m, r, st[k]);
                    if (o < 0) { printf("no offset %d %d %d %d\n", f, m, r, st[k]); fails++; continue; }
                    sav3_bf_set(&s, o, (uint16_t)(1000 + 10 * f + 100 * m + r * 3 + st[k] * 1000 % 7000));
                    bf_n++;
                }
        sav3_set_flag(&s, bf_symbol_flag(f, 0), 1);
        sav3_set_flag(&s, bf_symbol_flag(f, 1), f & 1);
    }
    snprintf(msg, sizeof msg, "the Frontier: %d records set", bf_n);
    CHECK(msg, bf_n == 66);
    const uint8_t blk0[8] = {3, 10, 20, 30, 40, 50, 60, 0}, blk39[8] = {12, 255, 0, 0, 0, 0, 99, 0};
    memcpy(sav3_pokeblock(&s, 0), blk0, 8);
    memcpy(sav3_pokeblock(&s, 39), blk39, 8);
    CHECK("the edits written (g3_commit)", g3_commit(&s, rd, wr, NULL, tmp) == G3_OK);
    memset(data, 0, sizeof data);
    g3_save_t t = {.game = G3_GAME_E, .data = data};
    CHECK("... and loaded again", g3_load(&t, rd, NULL, tmp) == G3_OK);
    int all = 1;
    for (unsigned k = 0; k < sizeof want / sizeof want[0]; k++) {
        const uint32_t got = sav3_get(&t, by_name(want[k].name));
        if (got != want[k].v) { printf("      %s: %u, want %u\n", want[k].name, got, want[k].v); all = 0; }
    }
    CHECK("every trainer field reads back", all);
    for (int p = 0; p < POUCHES; p++)
        for (int i = 0; i < 2; i++) {
            uint16_t it, ct;
            sav3_item_get(&t, &sav3e_pouches[p], i, &it, &ct);
            snprintf(msg, sizeof msg, "%s slot %d: item %u x%u", sav3e_pouches[p].name, i, it, ct);
            CHECK(msg, it == items[p][i][0] && ct == items[p][i][1]);
        }
    f = fopen(argv[2], "wb");
    fwrite(flash, 1, sizeof flash, f);
    fclose(f);
    printf("test_sav: %d checks, %s\n", checks, fails ? "FAILED" : "all passed");
    return fails != 0;
}
