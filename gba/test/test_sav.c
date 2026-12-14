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
#include "../src/slots.h"

static int fails, checks;
#define CHECK(what, ok) do { checks++; if (!(ok)) { fails++; printf("  FAIL  %s\n", what); } } while (0)

static uint8_t flash[0x20000], data[G3_DATA_SIZE], tmp[G3_SECTOR];
static int rd(void *c, unsigned s, uint8_t *b) { (void)c; if (s >= 32) return -1; memcpy(b, flash + s * G3_SECTOR, G3_SECTOR); return 0; }
static int wr(void *c, unsigned s, const uint8_t *b) { (void)c; if (s >= 32) return -1; memcpy(flash + s * G3_SECTOR, b, G3_SECTOR); return 0; }

/* What the cartridge would say, for the two species the slot test uses
 * (internal 25 Pikachu, 277 Treecko: their real base stats and growth),
 * and the base PP of the moves it uses. */
static int fake_stats(void *c, uint16_t sp, species_stats_t *o) {
    (void)c;
    static const species_stats_t pika = {{35, 55, 30, 90, 50, 40}, GROWTH_MEDIUM_FAST},
                                 treecko = {{40, 45, 35, 70, 65, 55}, GROWTH_MEDIUM_SLOW};
    if (sp == 25) { *o = pika; return 1; }
    if (sp == 277) { *o = treecko; return 1; }
    return 0;
}
static uint8_t fake_pp(void *c, uint16_t mv) {
    (void)c;
    switch (mv) { case 84: return 30; case 45: return 40; case 1: return 35; case 98: return 30; default: return 5; }
}

static void make_mon(uint8_t *dst, uint16_t species, uint32_t pid, uint32_t exp, const char *nick) {
    mon_t m;
    memset(&m, 0, sizeof m);
    const uint32_t otid = 0x0BADF00D;
    memcpy(m.b, &pid, 4);
    memcpy(m.b + 4, &otid, 4);
    for (int k = 0; k < 10; k++) m.b[8 + k] = k < (int)strlen(nick) ? g3_from_font((uint8_t)nick[k]) : 0xFF;
    m.b[0x12] = 2; m.b[0x13] = 2;
    m.b[0x20] = (uint8_t)species; m.b[0x21] = (uint8_t)(species >> 8);
    memcpy(m.b + 0x24, &exp, 4);
    mon_set_move(&m, 0, 84, 1);                      /* PP run down: a deposit restores it */
    mon_set_move(&m, 1, 45, 2);
    mon_set_pp_bonuses(&m, 2);                       /* 2 PP Ups on the first move */
    for (int k = 0; k < 6; k++) mon_set_iv(&m, k, (uint8_t)(10 + k));
    mon_store(&m, dst);
}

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
    /* the clock's Reset and Berry fix (PKHeX's SAV_RTC3): set every clock
     * field and RTC3's spare bytes, reset; then the berry fix from below and
     * from above its 734 days */
    {
        uint8_t *rtc = g3_sb2(&s) + 0x98;
        CHECK("the clock fields are the eight from Clock start day to Clock run secs",
              !strcmp(sav3_clock_field(0)->f.name, "Clock start day") && !strcmp(sav3_clock_field(7)->f.name, "Clock run secs"));
        for (int k = 0; k < 16; k++) rtc[k] = (uint8_t)(0xA0 + k);
        uint8_t before = rtc[-1], after = rtc[16];
        sav3_clock_reset(&s);
        int zero = 1;
        for (int k = 0; k < 8; k++) zero &= sav3_get(&s, sav3_clock_field(k)) == 0;
        CHECK("Reset: start and running day, hour, minute, second all 0", zero);
        CHECK("... RTC3's spare bytes and the bytes around it unchanged",
              rtc[5] == 0xA5 && rtc[6] == 0xA6 && rtc[7] == 0xA7 && rtc[13] == 0xAD && rtc[14] == 0xAE &&
              rtc[15] == 0xAF && rtc[-1] == before && rtc[16] == after);
        sav3_set(&s, sav3_clock_field(4), 365);
        sav3_set(&s, sav3_clock_field(5), 7);
        sav3_clock_berry_fix(&s);
        CHECK("Berry fix: 365 running days become 734, the hours kept",
              sav3_get(&s, sav3_clock_field(4)) == 734 && sav3_get(&s, sav3_clock_field(5)) == 7);
        sav3_set(&s, sav3_clock_field(4), 1000);
        sav3_clock_berry_fix(&s);
        CHECK("... and 1000 stay 1000", sav3_get(&s, sav3_clock_field(4)) == 1000);
    }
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
    /* slots, as PKHeX moves them: box 1 has Pikachu (0) and Treecko (1) */
    slot_env_t env = {fake_stats, fake_pp, NULL};
    make_mon(g3_box_mon(&s, 0, 0), 25, 0x11112222, 8000, "PIKA");
    make_mon(g3_box_mon(&s, 0, 1), 277, 0x33334444, 9000, "TREE");
    const slot_t b0 = {SLOT_BOX, 0, 0}, b1 = {SLOT_BOX, 0, 1}, b5 = {SLOT_BOX, 0, 5}, p0 = {SLOT_PARTY, 0, 0},
                 p3 = {SLOT_PARTY, 0, 3};
    CHECK("move box 1/1 to the empty party (slot 4 means the end: slot 1)",
          slot_move(&s, &env, b0, p3) == 0 && g3_party_count(&s) == 1 && !slot_present(&s, b0));
    CHECK("clone box 1/2 into the party: two", slot_clone(&s, &env, b1, (slot_t){SLOT_PARTY, 0, 1}) == 0 &&
          g3_party_count(&s) == 2 && slot_present(&s, b1));
    CHECK("move party 1 to an empty box slot: the party moves up", slot_move(&s, &env, p0, b5) == 0 &&
          g3_party_count(&s) == 1);
    CHECK("swap box 1/6 and party 1", slot_move(&s, &env, b5, p0) == 0 && g3_party_count(&s) == 1);
    slot_delete(&s, b1);
    CHECK("delete box 1/2", !slot_present(&s, b1));
    CHECK("an empty slot moves nowhere", slot_move(&s, &env, b0, b1) == -1);
    /* game stats: record k = 1000 + k (keyed); then the key changed: they must hold */
    for (int k = 0; k < sav3e_records_count; k++) sav3_set(&s, &sav3e_records[k], 1000u + (uint32_t)k);
    const uint32_t key0 = sav3_key(&s);
    sav3_set_key(&s, 0x5A5AA5A5u);
    int rec_ok = 1;
    for (int k = 0; k < sav3e_records_count; k++) rec_ok &= sav3_get(&s, &sav3e_records[k]) == 1000u + (uint32_t)k;
    sav3_set_key(&s, key0);                      /* and back: PKHeX is told the first key */
    CHECK("52 game stats set, and unchanged by a new security key", rec_ok && sav3e_records_count == 52);
    /* Trainer Hill, Blender, trendy words 0, 7, 32 */
    for (int k = 0; k < sav3e_hill_count; k++) {
        const char *n = sav3e_hill[k].f.name;
        if (k < 4) sav3_set(&s, &sav3e_hill[k], 3600u * (uint32_t)(k + 1));
        else if (k < 7) sav3_set(&s, &sav3e_hill[k], 100u + (uint32_t)k);
        else if (!strcmp(n, "KTHXBYE") || !strcmp(n, "ONEHITKO") || !strcmp(n, "UGLY")) sav3_set(&s, &sav3e_hill[k], 1);
    }
    /* decorations: Desk 1 = 1, Ornament 30 = 77, Cushion 10 = 120 */
    static sfield_t deco[DECOR_SLOTS];
    sav3e_decor_table(deco);
    CHECK("decoration names", !strcmp(deco[0].f.name, "Desk 1") && !strcmp(deco[59].f.name, "Ornament 30") &&
          !strcmp(deco[149].f.name, "Cushion 10"));
    sav3_set(&s, &deco[0], 1);
    sav3_set(&s, &deco[59], 77);
    sav3_set(&s, &deco[149], 120);
    /* painting 3: every field */
    for (int j = 0; j < sav3e_painting_count; j++) {
        sfield_t f = sav3_at(&sav3e_painting[j], sav3_painting_base(2));
        if (f.f.kind == FK_TEXT) {
            const char *a = j == 1 ? "ZIGGY" : "MAY";
            uint8_t *t = sav3_block(&s, &f) + f.f.off;
            memset(t, 0xFF, f.f.size);
            for (int c = 0; a[c]; c++) t[c] = g3_from_font((uint8_t)a[c]);
        } else {
            static const uint32_t v[] = {288, 0, 0, 7, 0xCAFEF00D, 4242, 2424};   /* 288: Zigzagoon */
            sav3_set(&s, &f, v[j]);
        }
    }
    /* Mystery Gift: a field or two of each, the text at both ends of the card,
     * then each structure's checksum (PKHeX checks them) */
    {
        const struct { int g; const char *name; uint32_t v; const char *text; } gv[] = {
            {0, "News ID", 7, 0}, {0, "Title", 0, "NEWS FOR YOU"}, {0, "Body 10", 0, "LAST LINE"},
            {1, "Flag ID", 1234, 0}, {1, "ID number", 0x12345678u, 0}, {1, "Background", 9, 0},
            {1, "Max stamps", 6, 0}, {1, "Title", 0, "MYSTERY CARD"}, {1, "Subtitle", 0, "SUB"},
            {1, "Footer 2", 0, "THE END"},
            {2, "Wins", 11, 0}, {2, "Losses", 22, 0}, {2, "Trades", 33, 0}, {2, "Stamp ID 7", 0xBEEF, 0},
            {3, "Max", 5, 0}, {3, "Count", 3, 0}, {3, "Item", 13, 0},
        };
        int found = 0;
        for (unsigned k = 0; k < sizeof gv / sizeof gv[0]; k++)
            for (int j = 0; j < sav3e_gift_field_count[gv[k].g]; j++) {
                const sfield_t *t = &sav3e_gift_fields[gv[k].g][j];
                if (strcmp(t->f.name, gv[k].name)) continue;
                sfield_t f = sav3_at(t, sav3e_gifts[gv[k].g].off);
                found++;
                if (!gv[k].text) { sav3_set(&s, &f, gv[k].v); continue; }
                uint8_t *p = sav3_block(&s, &f) + f.f.off;
                memset(p, 0xFF, f.f.size);
                for (int c = 0; gv[k].text[c]; c++) p[c] = g3_from_font((uint8_t)gv[k].text[c]);
            }
        CHECK("every Mystery Gift field named", found == (int)(sizeof gv / sizeof gv[0]));
        for (int g = 0; g < GIFTS; g++) sav3_gift_fix(&s, &sav3e_gifts[g]);
        int ok = 1;
        for (int g = 0; g < GIFTS; g++) ok &= sav3_gift_ok(&s, &sav3e_gifts[g]);
        CHECK("... and their checksums good by our own reckoning", ok);
    }
    /* the e-Reader berry: a name and numbers; its checksum (Emerald's byte sum) */
    {
        const struct { const char *name; uint32_t v; const char *text; } ev[] = {
            {"Name", 0, "ABCDEF"}, {"Firmness", 3, 0}, {"Size (mm)", 1234, 0}, {"Max yield", 6, 0}, {"Min yield", 2, 0},
            {"Stage hours", 18, 0}, {"Sour", 40, 0}, {"Smoothness", 20, 0}, {"Item effect 18", 7, 0},
            {"Hold effect", 1, 0}, {"Hold effect arg", 50, 0},
        };
        int found = 0;
        for (unsigned k = 0; k < sizeof ev / sizeof ev[0]; k++)
            for (int j = 0; j < sav3e_eberry_count; j++) {
                if (strcmp(sav3e_eberry[j].f.name, ev[k].name)) continue;
                sfield_t f = sav3_at(&sav3e_eberry[j], EBERRY_OFF);
                found++;
                if (!ev[k].text) { sav3_set(&s, &f, ev[k].v); continue; }
                uint8_t *p = sav3_block(&s, &f) + f.f.off;
                memset(p, 0xFF, f.f.size);
                for (int c = 0; ev[k].text[c]; c++) p[c] = g3_from_font((uint8_t)ev[k].text[c]);
            }
        CHECK("every e-Reader berry field named", found == (int)(sizeof ev / sizeof ev[0]));
        CHECK("... its checksum wrong before it is set", !sav3_eberry_ok(&s));
        sav3_eberry_fix(&s);
        CHECK("... and good after", sav3_eberry_ok(&s));
        g3_sb1(&s)[EBERRY_OFF + 0x15] ^= 1;
        CHECK("... and wrong again with one byte changed", !sav3_eberry_ok(&s));
        g3_sb1(&s)[EBERRY_OFF + 0x15] ^= 1;
    }
    /* Hall of Fame entry 42 (sector 29): two members; entry 1 member 6 (sector 28) */
    static uint8_t hof[G3_HOF_SIZE];
    s.hof = hof;
    CHECK("the Hall of Fame loads (blank: no entries)", g3_hof_load(&s, rd, NULL, tmp) == G3_OK);
    static const struct { int e, m; uint32_t v[6]; const char *nick; } hm[] = {
        {41, 0, {277, 100, 0, 0xDEADBEEF, 12345, 54321}, "TREECKO"},   /* internal 277: Treecko, national 252 */
        {41, 1, {1, 5, 0, 7, 1, 2}, "B"},
        {0, 5, {410, 77, 0, 0x01020304, 65535, 0}, "DEOXYS"},          /* internal 410: Deoxys, national 386 */
    };
    for (unsigned k = 0; k < sizeof hm / sizeof hm[0]; k++) {
        const int base = (int)(g3_hof_member(&s, hm[k].e, hm[k].m) - hof);
        for (int j = 0; j < sav3_hof_member_count; j++) {
            sfield_t f = sav3_at(&sav3_hof_member[j], base);
            if (f.f.kind == FK_TEXT) {
                uint8_t *t = sav3_block(&s, &f) + f.f.off;
                memset(t, 0xFF, 10);
                for (int c = 0; hm[k].nick[c]; c++) t[c] = g3_from_font((uint8_t)hm[k].nick[c]);
            } else {
                sav3_set(&s, &f, hm[k].v[j]);
            }
        }
    }
    CHECK("the edits written (g3_commit)", g3_commit(&s, rd, wr, NULL, tmp) == G3_OK);
    CHECK("the Hall of Fame written (g3_hof_commit)", g3_hof_commit(&s, rd, wr, NULL, tmp) == G3_OK);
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
