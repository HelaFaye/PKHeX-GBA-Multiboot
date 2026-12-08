/* test_core.c -- the editor's portable core on the host: the save format,
 * records, text and growth, with saves built here from nothing.
 *
 *   make test                       synthetic saves only
 *   make test ROM=emerald.gba SYM=pokeemerald.sym
 *                                   also the ROM tables, against pret's
 *                                   symbols for the ROM it rebuilds
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/g3save.h"
#include "../src/g3text.h"
#include "../src/growth.h"
#include "../src/mon.h"
#include "../src/romdata.h"
#include "../src/edit.h"

static int fails, checks;
#define CHECK(what, ok) do { checks++; if (!(ok)) { fails++; printf("  FAIL  %s (line %d)\n", what, __LINE__); } } while (0)

/* ---- a flash in memory ---------------------------------------------------- */
static uint8_t flash[32 * G3_SECTOR];
static int writes, fail_write_at = -1, corrupt_write_at = -1, fail_read_slot = -1;

static int rd(void *ctx, unsigned sector, uint8_t *buf) {
    (void)ctx;
    if (sector >= 32) return -1;
    if (fail_read_slot == 2 && sector < 28) return -1;
    if (fail_read_slot >= 0 && fail_read_slot < 2 && sector / G3_SECTIONS == (unsigned)fail_read_slot) return -1;
    memcpy(buf, flash + sector * G3_SECTOR, G3_SECTOR);
    return 0;
}
static int wr(void *ctx, unsigned sector, const uint8_t *buf) {
    (void)ctx;
    if (sector >= 32) return -1;
    if (writes++ == fail_write_at) return -1;
    memcpy(flash + sector * G3_SECTOR, buf, G3_SECTOR);
    if (writes - 1 == corrupt_write_at) flash[sector * G3_SECTOR + 100] ^= 1;
    return 0;
}

static void put32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }
static void put16(uint8_t *p, uint16_t v) { memcpy(p, &v, 2); }
static uint32_t get32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static uint16_t get16(const uint8_t *p) { uint16_t v; memcpy(&v, p, 2); return v; }

/* A slot as the game writes it, its sections filled from a seed. */
static void make_slot(int game, int slot, uint32_t counter, int rot, unsigned seed, uint8_t *sections) {
    srand(seed);
    for (int id = 0; id < G3_SECTIONS; id++) {
        uint8_t *sec = flash + (slot * G3_SECTIONS + (id + rot) % G3_SECTIONS) * G3_SECTOR;
        memset(sec, 0, G3_SECTOR);
        const uint32_t n = g3_section_size(game, id);
        for (uint32_t k = 0; k < n; k++) sec[k] = (uint8_t)rand();
        if (sections) memcpy(sections + id * G3_SECTOR_DATA, sec, G3_SECTOR_DATA);
        put16(sec + 0xFF4, (uint16_t)id);
        put16(sec + 0xFF6, g3_checksum(sec, n));
        put32(sec + 0xFF8, G3_SIGNATURE);
        put32(sec + 0xFFC, counter);
    }
}

static uint8_t data[G3_DATA_SIZE], tmp[G3_SECTOR], expect[G3_DATA_SIZE], other[G3_DATA_SIZE];

static void test_slots(void) {
    printf("save slots\n");
    g3_save_t s = {.game = G3_GAME_E, .data = data};
    CHECK("the checksum folds the word sum", ({ uint8_t b[8] = {1, 0, 1, 0, 0xFF, 0xFF, 0, 0};
          g3_checksum(b, 8) == 2; }));   /* 0x00010001 + 0x0000FFFF = 0x00020000: 2 + 0 */

    memset(flash, 0xFF, sizeof flash);
    CHECK("an erased flash has no save", g3_load(&s, rd, NULL, tmp) == G3_ERR_NO_SAVE);

    make_slot(G3_GAME_E, 0, 7, 3, 1, expect);
    make_slot(G3_GAME_E, 1, 8, 4, 2, other);
    CHECK("two whole slots load", g3_load(&s, rd, NULL, tmp) == G3_OK);
    CHECK("... the newer one (counter 8, slot 1)", s.slot == 1 && s.counter == 8 && s.rot == 4);
    CHECK("... its sections, by id, whatever the rotation", memcmp(data, other, G3_DATA_SIZE) == 0);

    make_slot(G3_GAME_E, 0, 9, 13, 1, expect);
    CHECK("the other slot when it is newer", g3_load(&s, rd, NULL, tmp) == G3_OK && s.slot == 0 &&
          memcmp(data, expect, G3_DATA_SIZE) == 0);

    make_slot(G3_GAME_E, 0, 0xFFFFFFFFu, 0, 1, NULL);
    make_slot(G3_GAME_E, 1, 0, 1, 2, NULL);
    CHECK("a counter that rolled over to 0 is the newer", g3_load(&s, rd, NULL, tmp) == G3_OK && s.slot == 1);
    CHECK("counters as PKHeX compares them", g3_newer_slot(5, 6) == 1 && g3_newer_slot(6, 5) == 0 &&
          g3_newer_slot(7, 7) == 0 && g3_newer_slot(0xFFFFFFFFu, 3) == 1 && g3_newer_slot(3, 0xFFFFFFFFu) == 0 &&
          g3_newer_slot(0xFFFFFFFFu, 0xFFFFFFFEu) == 0 && g3_newer_slot(0xFFFFFFFEu, 0xFFFFFFFFu) == 1);

    make_slot(G3_GAME_E, 0, 5, 0, 1, expect);
    make_slot(G3_GAME_E, 1, 6, 1, 2, NULL);
    flash[(1 * G3_SECTIONS + 5) * G3_SECTOR + 17] ^= 0x40;            /* a bad checksum in slot 1 */
    CHECK("a slot with a bad checksum is passed over", g3_load(&s, rd, NULL, tmp) == G3_OK &&
          s.slot == 0 && !s.valid[1] && memcmp(data, expect, G3_DATA_SIZE) == 0);

    make_slot(G3_GAME_E, 1, 6, 1, 2, NULL);
    put16(flash + (1 * G3_SECTIONS + 2) * G3_SECTOR + 0xFF4, 3);       /* section 3 twice, 2 missing */
    put16(flash + (1 * G3_SECTIONS + 2) * G3_SECTOR + 0xFF6,
          g3_checksum(flash + (1 * G3_SECTIONS + 2) * G3_SECTOR, G3_SECTOR_DATA));
    CHECK("a slot missing a section is passed over", g3_load(&s, rd, NULL, tmp) == G3_OK && s.slot == 0);

    make_slot(G3_GAME_E, 1, 6, 1, 2, NULL);
    put32(flash + (1 * G3_SECTIONS + 9) * G3_SECTOR + 0xFFC, 5);       /* one sector from another save */
    CHECK("a slot with mixed counters is passed over", g3_load(&s, rd, NULL, tmp) == G3_OK && s.slot == 0);

    /* the section sizes matter only to the checksum: bytes past a section's
     * size in its sector are not summed */
    make_slot(G3_GAME_E, 0, 5, 0, 1, NULL);
    make_slot(G3_GAME_E, 1, 6, 1, 2, NULL);
    flash[(1 * G3_SECTIONS + 1) * G3_SECTOR + 0xF2C + 4] = 0x55;      /* section 0 at sector 1, past 0xF2C */
    CHECK("bytes past the section's size are not checksummed", g3_load(&s, rd, NULL, tmp) == G3_OK && s.slot == 1);

    printf("writing\n");
    make_slot(G3_GAME_E, 0, 41, 6, 1, NULL);
    make_slot(G3_GAME_E, 1, 40, 5, 2, NULL);
    uint8_t extra[4 * G3_SECTOR];
    for (int k = 0; k < (int)sizeof extra; k++) flash[28 * G3_SECTOR + k] = extra[k] = (uint8_t)(k * 7);
    CHECK("load the newer slot (0)", g3_load(&s, rd, NULL, tmp) == G3_OK && s.slot == 0);
    memcpy(expect, data, G3_DATA_SIZE);
    for (int k = 0; k < 64; k++) data[0x238 + G3_SECTOR_DATA + k] ^= 0x5A;   /* an edit in the party */
    memcpy(expect, data, G3_DATA_SIZE);
    uint8_t slot0[G3_SECTIONS * G3_SECTOR];
    memcpy(slot0, flash, sizeof slot0);
    writes = 0;
    CHECK("commit", g3_commit(&s, rd, wr, NULL, tmp) == G3_OK);
    CHECK("... 14 sectors written", writes == 14);
    CHECK("... to the other slot, counter + 1, section 0 one sector on", s.slot == 1 && s.counter == 42 && s.rot == 7);
    CHECK("... the old slot untouched (a fall-back if the new one breaks)", memcmp(flash, slot0, sizeof slot0) == 0);
    CHECK("... sectors 28..31 untouched", memcmp(flash + 28 * G3_SECTOR, extra, sizeof extra) == 0);
    g3_save_t t = {.game = G3_GAME_E, .data = other};
    CHECK("it loads back as the newer slot", g3_load(&t, rd, NULL, tmp) == G3_OK && t.slot == 1 && t.counter == 42);
    CHECK("... with the edit", memcmp(other, expect, G3_DATA_SIZE) == 0);
    CHECK("... and both slots whole", t.valid[0] && t.valid[1]);

    writes = 0; corrupt_write_at = 5;
    CHECK("a sector that does not read back is caught", g3_commit(&s, rd, wr, NULL, tmp) == G3_ERR_VERIFY);
    corrupt_write_at = -1;
    CHECK("... and the save still loads, from the last good slot", g3_load(&t, rd, NULL, tmp) == G3_OK && t.counter == 42);
    writes = 0; fail_write_at = 3;
    data[0x238 + G3_SECTOR_DATA] ^= 0x77;                          /* an edit not yet written */
    memcpy(expect, data, G3_DATA_SIZE);
    const int slot_before = s.slot;
    const uint32_t counter_before = s.counter;
    CHECK("a failed write is reported", g3_commit(&s, rd, wr, NULL, tmp) == G3_ERR_IO);
    fail_write_at = -1;
    CHECK("... the edits are kept, and s still names the slot it loaded",
          !memcmp(data, expect, G3_DATA_SIZE) && s.slot == slot_before && s.counter == counter_before &&
          !s.valid[slot_before ^ 1]);
    CHECK("... the save still loads", g3_load(&t, rd, NULL, tmp) == G3_OK && t.counter == 42);
    writes = 0;
    CHECK("... and the same edits written again succeed", g3_commit(&s, rd, wr, NULL, tmp) == G3_OK &&
          g3_load(&t, rd, NULL, tmp) == G3_OK && !memcmp(other, expect, G3_DATA_SIZE) && t.counter == counter_before + 1);
    /* a slot that cannot be read: the other loads */
    fail_read_slot = 1;
    CHECK("slot 1 unreadable: slot 0 loads", g3_load(&t, rd, NULL, tmp) == G3_OK && t.slot == 0 && !t.valid[1]);
    fail_read_slot = 0;
    CHECK("slot 0 unreadable: slot 1 loads", g3_load(&t, rd, NULL, tmp) == G3_OK && t.slot == 1 && !t.valid[0]);
    fail_read_slot = 2;
    CHECK("both unreadable: an I/O error, not 'no save'", g3_load(&t, rd, NULL, tmp) == G3_ERR_IO);
    fail_read_slot = -1;

    printf("Hall of Fame\n");
    {
        static uint8_t hof[G3_HOF_SIZE];
        g3_save_t h = {.game = G3_GAME_E, .data = data, .hof = hof};
        memset(flash + 28 * G3_SECTOR, 0xFF, 4 * G3_SECTOR);     /* erased, as a new game leaves them */
        uint8_t slots_before[28 * G3_SECTOR];
        memcpy(slots_before, flash, sizeof slots_before);
        memset(hof, 0x55, sizeof hof);
        CHECK("erased sectors load as no entries (zeros)", g3_hof_load(&h, rd, NULL, tmp) == G3_OK &&
              hof[0] == 0 && hof[G3_HOF_SIZE - 1] == 0);
        writes = 0;
        CHECK("nothing changed: nothing written", g3_hof_commit(&h, rd, wr, NULL, tmp) == G3_OK && writes == 0);
        g3_hof_member(&h, 40, 2)[0] = 0x12;                     /* entry 41: in the second sector */
        CHECK("entry 41 is in sector 29", g3_hof_member(&h, 40, 2) - hof >= G3_SECTOR_DATA);
        CHECK("an edit writes its sector only", g3_hof_commit(&h, rd, wr, NULL, tmp) == G3_OK && writes == 1);
        const uint8_t *s29 = flash + 29 * G3_SECTOR;
        CHECK("... with the data's checksum at 0xFF4 and the signature at 0xFF8",
              get16(s29 + 0xFF4) == g3_checksum(s29, G3_SECTOR_DATA) && get32(s29 + 0xFF8) == G3_SIGNATURE);
        CHECK("... sector 28 still erased, the slots untouched",
              flash[28 * G3_SECTOR] == 0xFF && !memcmp(flash, slots_before, sizeof slots_before));
        CHECK("... sectors 30, 31 untouched", flash[30 * G3_SECTOR] == 0xFF && flash[32 * G3_SECTOR - 1] == 0xFF);
        memset(hof, 0, sizeof hof);
        CHECK("it loads back", g3_hof_load(&h, rd, NULL, tmp) == G3_OK && g3_hof_member(&h, 40, 2)[0] == 0x12);
        writes = 0;
        CHECK("written again unchanged: nothing written", g3_hof_commit(&h, rd, wr, NULL, tmp) == G3_OK && writes == 0);
        g3_hof_member(&h, 0, 0)[0] = 0x34;
        writes = 0; corrupt_write_at = 0;
        CHECK("a sector that does not read back is caught", g3_hof_commit(&h, rd, wr, NULL, tmp) == G3_ERR_VERIFY);
        corrupt_write_at = -1;
    }

    /* FRLG and RS: their own sizes, their own party offset */
    make_slot(G3_GAME_FRLG, 0, 3, 0, 5, NULL);
    make_slot(G3_GAME_FRLG, 1, 2, 0, 6, NULL);
    s.game = G3_GAME_FRLG;
    CHECK("a FireRed save loads", g3_load(&s, rd, NULL, tmp) == G3_OK && s.slot == 0);
    CHECK("... its party at SaveBlock1 + 0x38", g3_party_mon(&s, 0) == data + G3_SECTOR_DATA + 0x38);
    s.game = G3_GAME_E;
    CHECK("Emerald's party at SaveBlock1 + 0x238", g3_party_mon(&s, 1) == data + G3_SECTOR_DATA + 0x238 + 100);
    CHECK("the game from its code", g3_game_from_code("BPEE") == G3_GAME_E && g3_game_from_code("BPRE") == G3_GAME_FRLG &&
          g3_game_from_code("BPGE") == G3_GAME_FRLG && g3_game_from_code("AXVE") == G3_GAME_RS &&
          g3_game_from_code("AXPE") == G3_GAME_RS && g3_game_from_code("BPEJ") == G3_GAME_E &&
          g3_game_from_code("AGBJ") == G3_GAME_UNKNOWN);
}

/* ---- records ------------------------------------------------------------ */

/* The order of G, A, E, M for each PID % 24, as a table independent of mon.c's:
 * the 24 permutations in lexical order of the letters G < A < E < M. */
static void perm(int n, int out[4]) {
    int left[4] = {0, 1, 2, 3}, cnt = 4;
    const int f[4] = {6, 2, 1, 1};
    for (int k = 0; k < 4; k++) {
        const int i = n / f[k];
        n %= f[k];
        out[k] = left[i];
        for (int j = i; j < cnt - 1; j++) left[j] = left[j + 1];
        cnt--;
    }
}

static void test_records(void) {
    printf("records\n");
    int bad_orders = 0;
    for (uint32_t pid_mod = 0; pid_mod < 24; pid_mod++) {
        int o[4];
        perm((int)pid_mod, o);
        /* a record whose substructure k is all byte 0x10 + k, encrypted by hand */
        uint8_t raw[80] = {0};
        const uint32_t pid = 24 * 1000 + pid_mod, otid = 0x12345678;
        put32(raw, pid);
        put32(raw + 4, otid);
        raw[19] = 2;
        uint16_t sum = 0;
        for (int slot = 0; slot < 4; slot++)
            for (int k = 0; k < 12; k++) raw[32 + slot * 12 + k] = (uint8_t)(0x10 + o[slot]);
        for (int k = 32; k < 80; k += 2) sum = (uint16_t)(sum + get16(raw + k));
        put16(raw + 28, sum);
        for (int k = 32; k < 80; k += 4) put32(raw + k, get32(raw + k) ^ pid ^ otid);
        mon_t m;
        mon_load(&m, raw, 0);
        int ok = m.checksum_ok;
        for (int s = 0; s < 4; s++)
            for (int k = 0; k < 12; k++) ok &= m.b[32 + s * 12 + k] == 0x10 + s;
        uint8_t back[80];
        mon_store(&m, back);
        ok &= memcmp(back, raw, 80) == 0;
        bad_orders += !ok;
    }
    CHECK("all 24 substructure orders decrypt, checksum and re-encrypt exactly", bad_orders == 0);

    /* fields, on a made-up record */
    uint8_t raw[100] = {0};
    put32(raw, 0xDEADBEEF);
    put32(raw + 4, 0x0001E240);
    raw[19] = 2;
    mon_t m;
    mon_load(&m, raw, 1);
    CHECK("zero bytes on the cartridge decrypt to the key", m.b[32] == ((0xDEADBEEFu ^ 0x0001E240u) & 0xFF) && m.b[35] == (0xDEADBEEFu ^ 0x0001E240u) >> 24);
    memset(m.b + 32, 0, 48);
    m.b[32] = 25; m.b[33] = 0;                      /* species */
    mon_set_item(&m, 13);
    mon_set_exp(&m, 135);
    mon_set_move(&m, 2, 85, 15);
    for (int s = 0; s < 6; s++) { mon_set_iv(&m, s, (uint8_t)(s * 5 + 1)); mon_set_ev(&m, s, (uint8_t)(s * 40)); }
    mon_store(&m, raw);
    mon_t n;
    mon_load(&n, raw, 1);
    int ivs = 1;
    for (int s = 0; s < 6; s++) ivs &= mon_iv(&n, s) == s * 5 + 1 && mon_ev(&n, s) == s * 40;
    CHECK("fields survive a store and load", n.checksum_ok && mon_species(&n) == 25 && mon_item(&n) == 13 &&
          mon_exp(&n) == 135 && mon_move(&n, 2) == 85 && mon_pp(&n, 2) == 15 && ivs);
    CHECK("an IV write leaves the egg and ability bits", ({ mon_t q = n; uint8_t *w = q.b + 32 + 36 + 4;
          w[3] |= 0xC0; mon_set_iv(&q, 5, 0); mon_ability_bit(&q) == 1 && (w[3] & 0x40); }));
    CHECK("EV total", mon_ev_total(&n) == 0 + 40 + 80 + 120 + 160 + 200);
    CHECK("nature is PID % 25", mon_nature(&n) == (int)(0xDEADBEEFu % 25));
    raw[40] ^= 1;
    mon_load(&n, raw, 1);
    CHECK("a damaged record fails its checksum", !n.checksum_ok);
    CHECK("PP Ups cleared for a replaced move", ({ mon_t q = m; q.b[32 + 8] = 0xFF;
          mon_set_move(&q, 1, 33, 35); mon_pp_bonuses(&q) == 0xF3; }));

    /* .pk3 files: PKHeX's decrypted form out; either form, 80 or 100 bytes, in */
    raw[40] ^= 1;
    mon_load(&n, raw, 1);
    uint8_t pk[100], enc[100];
    mon_to_pk3(&n, pk);
    CHECK(".pk3: plain bytes, G A E M decrypted, the party stats", !memcmp(pk, n.b, 28) &&
          !memcmp(pk + 32, n.b + 32, 68) && get16(pk + 28) == mon_checksum(&n));
    mon_t f;
    CHECK(".pk3: read back (decrypted, 100)", mon_from_pk3(&f, pk, 100) && !f.party && !memcmp(f.b, pk, 80));
    CHECK(".pk3: read back (decrypted, 80)", mon_from_pk3(&f, pk, 80) && !f.party && !memcmp(f.b, pk, 80));
    n.party = 1;
    mon_store(&n, enc);
    CHECK(".pk3: read as the game keeps it (100)", mon_from_pk3(&f, enc, 100) && !memcmp(f.b, pk, 80) && !f.party);
    CHECK(".pk3: read as the game keeps it (80)", mon_from_pk3(&f, enc, 80) && !memcmp(f.b, pk, 80));
    CHECK(".pk3: other sizes refused", !mon_from_pk3(&f, pk, 79) && !mon_from_pk3(&f, pk, 136));
    pk[50] ^= 4;
    CHECK(".pk3: a damaged file refused", !mon_from_pk3(&f, pk, 80));
    pk[50] ^= 4;
    pk[19] = 0;
    CHECK(".pk3: no species flag, refused", !mon_from_pk3(&f, pk, 80));
}

/* ---- text and growth ------------------------------------------------------ */

static void test_text(void) {
    printf("text\n");
    const uint8_t s[] = {0xCA, 0xC9, 0xC5, 0x1B, 0xC7, 0xC9, 0xC8, 0x00, 0xA2, 0xAB, 0xFF, 0xBB};
    char out[16];
    g3_decode(s, 11, out);
    CHECK("POKeMON 1!", strcmp(out, "POK\x82MON 1!") == 0);
    int round = 1;
    for (int k = 0; k < g3_name_chars_count; k++) {
        const uint8_t c = g3_name_chars[k];
        round &= g3_from_font(g3_to_font(c)) == c || c == 0xB2 || c == 0xB4;   /* closing quotes read as opening */
    }
    CHECK("every name character has a glyph and comes back", round);
    CHECK("10 characters at most, without EOS", g3_decode((const uint8_t *)"\xBB\xBB\xBB\xBB\xBB\xBB\xBB\xBB\xBB\xBB\xBB", 10, out) == 10);
}

static void test_growth(void) {
    printf("growth\n");
    CHECK("Medium Fast: n^3", growth_exp(GROWTH_MEDIUM_FAST, 50) == 125000 && growth_exp(GROWTH_MEDIUM_FAST, 100) == 1000000);
    CHECK("the totals at 100", growth_exp(GROWTH_ERRATIC, 100) == 600000 && growth_exp(GROWTH_FLUCTUATING, 100) == 1640000 &&
          growth_exp(GROWTH_MEDIUM_SLOW, 100) == 1059860 && growth_exp(GROWTH_FAST, 100) == 800000 &&
          growth_exp(GROWTH_SLOW, 100) == 1250000);
    CHECK("Medium Slow level 2 (9)", growth_exp(GROWTH_MEDIUM_SLOW, 2) == 9);
    int mono = 1;
    for (int r = 0; r < 6; r++)
        for (int l = 1; l < 100; l++) mono &= growth_exp(r, l + 1) > growth_exp(r, l);
    CHECK("every rate rises with level", mono);
    int inv = 1;
    for (int r = 0; r < 6; r++)
        for (int l = 1; l <= 100; l++) {
            inv &= growth_level(r, growth_exp(r, l)) == l;
            if (l > 1) inv &= growth_level(r, growth_exp(r, l) - 1) == l - 1;
        }
    CHECK("the level from experience, at every boundary", inv);

    /* A worked example: Garchomp's base stats are not Gen 3, so a made-up
     * species with round numbers: base 100 everywhere, level 50, IV 31,
     * EV 252 in Atk; Adamant (+Atk, -SpA). */
    species_stats_t sp = {{100, 100, 100, 100, 100, 100}, 0, {0, 0}, 0};
    uint8_t iv[6] = {31, 31, 31, 31, 31, 31}, ev[6] = {0, 252, 0, 0, 0, 0};
    uint16_t st[6];
    growth_stats(&sp, 1, 50, 3, iv, ev, st);
    /* HP (200+31)*50/100+60 = 175; Atk ((200+31+63)*50/100+5)*1.1 = 167;
     * Def 120; SpA 120*0.9 = 108 */
    CHECK("stats: HP 175, Atk 167, Def 120, Spe 120, SpA 108, SpD 120",
          st[0] == 175 && st[1] == 167 && st[2] == 120 && st[3] == 120 && st[4] == 108 && st[5] == 120);
    growth_stats(&sp, SPECIES_SHEDINJA, 50, 0, iv, ev, st);
    CHECK("Shedinja's HP is 1", st[0] == 1);
    CHECK("nature effects: Hardy none, Lonely +Atk -Def, Modest +SpA -Atk",
          growth_nature_effect(0, 1) == 0 && growth_nature_effect(1, 1) == 1 && growth_nature_effect(1, 2) == -1 &&
          growth_nature_effect(15, 4) == 1 && growth_nature_effect(15, 1) == -1);
    CHECK("HP follows a new max as the game does",
          growth_new_hp(1, 20, 30, 40) == 30 && growth_new_hp(1, 0, 30, 40) == 0 && growth_new_hp(1, 0, 0, 40) == 40 &&
          growth_new_hp(1, 5, 30, 10) == 1);
}

/* ---- the ROM's own tables --------------------------------------------- */

static uint32_t sym(const char *path, const char *name) {
    FILE *f = fopen(path, "r");
    char line[256], n[128];
    unsigned a, sz;
    char t;
    while (f && fgets(line, sizeof line, f))
        if (sscanf(line, "%x %c %x %127s", &a, &t, &sz, n) == 4 && !strcmp(n, name)) { fclose(f); return a; }
    if (f) fclose(f);
    return 0;
}

static void test_rom(const char *rom_path, const char *sym_path) {
    printf("ROM tables (%s)\n", rom_path);
    FILE *f = fopen(rom_path, "rb");
    if (!f) { CHECK("the ROM opens", 0); return; }
    static uint8_t rom[32 << 20];
    const uint32_t size = (uint32_t)fread(rom, 1, sizeof rom, f);
    fclose(f);
    romdata_t rd;
    CHECK("all five tables found", romdata_find(&rd, rom, size) == 5);
    /* (the icons are found by the same scan; checked below) */
    CHECK("battle moves at gBattleMoves", rd.moves == sym(sym_path, "gBattleMoves") - 0x08000000);
    CHECK("holdable: nothing, Master Ball, Potion, Cheri Berry, TM01",
          romdata_item_holdable(&rd, 0) && romdata_item_holdable(&rd, 1) && romdata_item_holdable(&rd, 13) &&
          romdata_item_holdable(&rd, 133) && romdata_item_holdable(&rd, 289));
    CHECK("not holdable: HM01, the Mach Bike, an unused entry, mail, the Enigma Berry, past the end",
          !romdata_item_holdable(&rd, 339) && !romdata_item_holdable(&rd, 259) && !romdata_item_holdable(&rd, 52) &&
          !romdata_item_holdable(&rd, 121) && !romdata_item_holdable(&rd, 175) && !romdata_item_holdable(&rd, 377));
    uint16_t after51 = 52;
    while (!romdata_item_holdable(&rd, after51)) after51++;
    CHECK("stepping skips them: 51 +1 passes the unused run after it, 120 +1 is 133 (mail), TM50 +1 is nothing (HMs and key items after it)",
          after51 > 55 && romdata_next_holdable(&rd, 51, 1) == after51 && romdata_next_holdable(&rd, 120, 1) == 133 &&
          romdata_next_holdable(&rd, 338, 1) == 0);
    {
        int all = 1, count = 0;
        uint16_t v = 0;
        do { v = romdata_next_holdable(&rd, v, 1); all &= romdata_item_holdable(&rd, v); count++; } while (v && count < 1000);
        char msg[96];
        snprintf(msg, sizeof msg, "stepping round every item comes back to nothing, through %d holdable ones", count - 1);
        CHECK(msg, all && v == 0 && count > 200);
        CHECK("nothing -1 is the last holdable item: TM50", romdata_next_holdable(&rd, 0, -1) == 338);
    }
    CHECK("Pokemon icons where pret puts gMonIconTable, its palette indices and gMonIconPaletteTable",
          rd.mon_icons == sym(sym_path, "gMonIconTable") - 0x08000000 &&
          rd.mon_icon_pal_idx == sym(sym_path, "gMonIconPaletteIndices") - 0x08000000 &&
          rd.mon_icon_pals == sym(sym_path, "gMonIconPaletteTable") - 0x08000000);
    CHECK("item icons at gItemIconTable", rd.item_icons == sym(sym_path, "gItemIconTable") - 0x08000000);
    {
        int all = 1;
        for (uint16_t sp = 0; sp < 440; sp++) all &= romdata_mon_icon(&rd, sp) && romdata_mon_icon_palette(&rd, sp);
        CHECK("every species has an icon and a palette in the ROM; 440 and past have none",
              all && !romdata_mon_icon(&rd, 440));
        CHECK("species 0's icon entry is Bulbasaur's (pret's table)", romdata_mon_icon(&rd, 0) == romdata_mon_icon(&rd, 1));
    }
    {
        const uint16_t *pal = romdata_mon_icon_palette(&rd, 277);
        CHECK("Treecko's icon palette is one of gMonIconPalettes' three",
              pal && (const uint8_t *)pal >= rom + sym(sym_path, "gMonIconPalettes") - 0x08000000 &&
              (const uint8_t *)pal < rom + sym(sym_path, "gMonIconPalettes") - 0x08000000 + 0x60);
        uint8_t tiles[288];
        uint16_t ipal[16];
        int all = 1, nonblank = 0;
        for (uint16_t it = 0; it <= rd.items_max; it++) {
            if (romdata_item_icon(&rd, it, tiles, ipal)) { all = 0; break; }
            for (int k = 0; k < 288; k++) nonblank += tiles[k] != 0;
        }
        CHECK("every item icon decompresses (LZ77: 288 bytes of tiles, 16 colours)", all && nonblank > 1000);
        const uint8_t bad[] = {0x10, 0x20, 0, 0, 0x80, 0x00, 0x05};   /* a copy from before the start */
        CHECK("LZ77 refuses a copy from before the start, and a size past cap",
              lz77_decode(bad, sizeof bad, tiles, 288) == -1 && lz77_decode(bad, sizeof bad, tiles, 16) == -1);
    }
    {
        /* where SpeciesToNationalPokedexNum's literal pool says the table is */
        const uint32_t fn = sym(sym_path, "SpeciesToNationalPokedexNum") - 0x08000000;
        uint32_t table = 0;
        for (uint32_t k = 0; k < 0x24; k += 4) {
            const uint32_t w = get32(rom + fn + k);
            if (w >= 0x08000000 && w < 0x0A000000) { table = w - 0x08000000; break; }
        }
        CHECK("the National Dex table where SpeciesToNationalPokedexNum reads it", rd.national && rd.national == table);
        CHECK("Treecko (277) is National 252, Bulbasaur 1, Deoxys (410) 386",
              romdata_national(&rd, 277) == 252 && romdata_national(&rd, 1) == 1 && romdata_national(&rd, 410) == 386);
        CHECK("... and back: National 252 is species 277", romdata_species_of_national(&rd, 252) == 277);
    }
    CHECK("PP: Pound 35, Psycho Boost 5", romdata_move_pp(&rd, 1) == 35 && romdata_move_pp(&rd, 354) == 5);
    CHECK("species names where pret puts gSpeciesNames", rd.species_names == sym(sym_path, "gSpeciesNames") - 0x08000000);
    CHECK("move names at gMoveNames", rd.move_names == sym(sym_path, "gMoveNames") - 0x08000000);
    CHECK("items at gItems", rd.items == sym(sym_path, "gItems") - 0x08000000);
    CHECK("base stats at gSpeciesInfo", rd.base_stats == sym(sym_path, "gSpeciesInfo") - 0x08000000);
    {
        const uint32_t tm = sym(sym_path, "sTMHMMoves") - 0x08000000;
        CHECK("learnsets at gLevelUpLearnsets, gTMHMLearnsets, gTutorMoves, sTutorLearnsets, gEggMoves, gEvolutionTable",
              rd.lvlup == sym(sym_path, "gLevelUpLearnsets") - 0x08000000 &&
              rd.tmhm == sym(sym_path, "gTMHMLearnsets") - 0x08000000 &&
              rd.tutor_moves == sym(sym_path, "gTutorMoves") - 0x08000000 &&
              rd.tutor_learn == sym(sym_path, "sTutorLearnsets") - 0x08000000 &&
              rd.egg_moves == sym(sym_path, "gEggMoves") - 0x08000000 &&
              rd.evos == sym(sym_path, "gEvolutionTable") - 0x08000000);
        CHECK("the TM/HM moves: sTMHMMoves or a copy of it", rd.tm_moves && !memcmp(rom + rd.tm_moves, rom + tm, 116));
        /* Zigzagoon (288): Tackle at 1, Headbutt at 9 (pret's sZigzagoonLevelUpLearnset), Surf by HM03 */
        CHECK("Zigzagoon: Tackle at 1; Headbutt not at 3, at 9",
              romdata_learnable(&rd, 288, 33, 1) == 1 && romdata_learnable(&rd, 288, 29, 3) == 0 &&
              romdata_learnable(&rd, 288, 29, 9) == 1);
        CHECK("Zigzagoon: Surf (HM03), not Hydro Pump",
              romdata_learnable(&rd, 288, 57, 5) == 1 && romdata_learnable(&rd, 288, 56, 100) == 0);
        CHECK("Linoone (289) evolves from Zigzagoon", romdata_pre_evolution(&rd, 289) == 288);
        CHECK("Bulbasaur: a tutor move (Body Slam), an egg move (Light Screen)",
              romdata_learnable(&rd, 1, 34, 5) == 1 && romdata_learnable(&rd, 1, 113, 5) == 1);
        CHECK("Venusaur (3): Bulbasaur's egg move, two steps back", romdata_learnable(&rd, 3, 113, 50) == 1);
        CHECK("Smeargle (235): any move", romdata_learnable(&rd, 235, 56, 10) == 1);
        /* pret's wild_encounters.json: Route 101 (region map section 16) has
           Zigzagoon at 2 and 3; Petalburg City (7) has none */
        CHECK("wild: Zigzagoon on Route 101 at 3, not at 5; not in Petalburg",
              romdata_wild_encounter(&rd, 16, 288, 3) == 1 && romdata_wild_encounter(&rd, 16, 288, 5) == 0 &&
              romdata_wild_encounter(&rd, 7, 288, 3) == 0);
        CHECK("wild: Linoone met on Route 101 at 3 (as a Zigzagoon)", romdata_wild_encounter(&rd, 16, 289, 3) == 1);
        CHECK("wild: Magikarp (129) fished in Petalburg (old rod, 5)", romdata_wild_encounter(&rd, 7, 129, 5) == 1);
    }
    CHECK("decorations at gDecorations", rd.decor && rd.decor == sym(sym_path, "gDecorations") - 0x08000000);
    {
        char d[18], last[18];
        romdata_decor_name(&rd, 1, d);
        romdata_decor_name(&rd, RD_DECOR_MAX, last);
        CHECK("decoration 1 is the SMALL DESK, 120 the REGIROCK DOLL... read from the ROM",
              !strcmp(d, "SMALL DESK") && last[0] && last[0] != '#');
        romdata_decor_name(&rd, 0, d);
        romdata_decor_name(&rd, RD_DECOR_MAX + 1, last);
        CHECK("... 0 is none, past the table a number", !strcmp(d, "-") && last[0] == '#');
    }
    char s[16];
    romdata_species_name(&rd, 277, s);          /* internal 277: Treecko */
    CHECK("species 277 is TREECKO", !strcmp(s, "TREECKO"));
    romdata_move_name(&rd, 354, s);
    CHECK("move 354 is PSYCHO BOOST", !strcmp(s, "PSYCHO BOOST"));
    romdata_item_name(&rd, 1, s);
    CHECK("item 1 is MASTER BALL", !strcmp(s, "MASTER BALL"));
    CHECK("Emerald's last item is 376, read from its table", rd.items_max == 376);
    romdata_item_name(&rd, 376, s);
    CHECK("item 376 is OLD SEA MAP", !strcmp(s, "OLD SEA MAP"));
    romdata_item_name(&rd, 377, s);
    CHECK("item 377 is past the end: a number", !strcmp(s, "#377"));
    species_stats_t sp;
    CHECK("Treecko: 40/45/35/70/65/55, Medium Slow", romdata_species_stats(&rd, 277, &sp) &&
          sp.base[0] == 40 && sp.base[1] == 45 && sp.base[2] == 35 && sp.base[3] == 70 &&
          sp.base[4] == 65 && sp.base[5] == 55 && sp.growth == GROWTH_MEDIUM_SLOW);
    /* the experience tables: every rate, every level, against the ROM's */
    const uint32_t xt = sym(sym_path, "gExperienceTables") - 0x08000000;
    int same = 1;
    for (int r = 0; r < 6; r++)
        for (int l = 0; l <= 100; l++) {
            const uint32_t v = get32(rom + xt + (r * 101 + l) * 4);
            if (v != growth_exp(r, l)) {
                if (same) printf("    rate %d level %d: ROM %u, here %u\n", r, l, v, growth_exp(r, l));
                same = 0;
            }
        }
    CHECK("experience for every level and rate matches the ROM's tables", same);
}

static void test_edits(void) {
    printf("edits\n");
    species_stats_t sp = {{40, 45, 35, 70, 65, 55}, GROWTH_MEDIUM_SLOW, {65, 0}, 0};   /* Treecko's */
    uint8_t raw[100] = {0};
    put32(raw, 1234567);                       /* nature 1234567 % 25 = 17, Quiet: +SpA -Spe */
    put32(raw + 4, 0x0BADF00D);
    raw[19] = 2;
    mon_t m;
    mon_load(&m, raw, 1);
    memset(m.b + 32, 0, 48);
    m.b[32] = 277 & 0xFF; m.b[33] = 277 >> 8;
    edit_set_level(&m, &sp, 5);
    CHECK("level 5: experience 135 (Medium Slow), party level 5", mon_exp(&m) == 135 && mon_level(&m) == 5);
    CHECK("... and HP full from nothing (a new max)", mon_hp(&m) == mon_stat(&m, STAT_HP) && mon_hp(&m) > 0);
    for (int s = 0; s < 6; s++) edit_set_iv(&m, s, 31);
    edit_set_level(&m, &sp, 50);
    /* HP (80+31)*50/100+60 = 115; SpA (130+31)*50/100+5 = 85, Quiet: 93;
     * Speed (140+31)*50/100+5 = 90, Quiet: 81 */
    CHECK("level 50, IV 31: HP 115, SpA 93 (+), Speed 81 (-)", mon_level(&m) == 50 &&
          mon_stat(&m, STAT_HP) == 115 && mon_stat(&m, STAT_SPA) == 93 && mon_stat(&m, STAT_SPE) == 81);
    CHECK("an IV past 31 is held at 31", edit_set_iv(&m, 0, 40) == 31 && edit_set_iv(&m, 0, -3) == 0);
    edit_set_iv(&m, 0, 31);
    {
        mon_t q = m;
        for (int st = 0; st < 6; st++) mon_set_ev(&q, st, 200);       /* 1200: a record past 510 */
        CHECK("a record already past 510: an EV can be lowered", edit_set_ev(&q, 0, 150) == 150);
        CHECK("... not raised (held where it was), and never wrapped below 0",
              edit_set_ev(&q, 1, 210) == 200 && mon_ev(&q, 1) == 200 && edit_set_ev(&q, 2, -5) == 0);
    }
    CHECK("EVs: 252 + 252 + 6, then nothing more fits",
          edit_set_ev(&m, 1, 252) == 252 && edit_set_ev(&m, 3, 300) == 255 && edit_set_ev(&m, 3, 252) == 252 &&
          edit_set_ev(&m, 0, 10) == 6 && edit_set_ev(&m, 5, 1) == 0 && mon_ev_total(&m) == 510);
    const uint16_t hp_before = mon_hp(&m), max_before = mon_stat(&m, STAT_HP);
    edit_refresh(&m, &sp);
    CHECK("the 6 HP EVs give one more HP, and HP follows",
          mon_stat(&m, STAT_HP) == max_before + 1 && mon_hp(&m) == hp_before + 1);
    edit_set_move(&m, 0, 1, 35);
    edit_set_move(&m, 3, 0, 20);
    CHECK("moves: Pound with 35 PP; a cleared slot has none", mon_move(&m, 0) == 1 && mon_pp(&m, 0) == 35 &&
          mon_move(&m, 3) == 0 && mon_pp(&m, 3) == 0);
    const uint8_t name[10] = {0xCE, 0xCC, 0xBF, 0xBF, 0xFF, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB};
    edit_set_nickname(&m, name);
    CHECK("a nickname is padded with EOS after its end",
          !memcmp(mon_nickname(&m), "\xCE\xCC\xBF\xBF\xFF\xFF\xFF\xFF\xFF\xFF", 10));
    {
        mon_t q = m;
        edit_set_move(&q, 0, 33, 35);
        edit_set_move(&q, 1, 0, 0);
        edit_set_move(&q, 2, 45, 40);
        edit_set_move(&q, 3, 52, 25);
        mon_set_pp_bonuses(&q, (uint8_t)(1 << 0 | 2 << 4 | 3 << 6));   /* slot 0: 1, slot 2: 2, slot 3: 3 */
        q.b[32 + 12 + 8 + 2] = 7;                                    /* move 45 has 7 PP left */
        edit_compact_moves(&q);
        CHECK("compacting closes the gap; moves keep their PP and PP Ups",
              mon_move(&q, 0) == 33 && mon_move(&q, 1) == 45 && mon_move(&q, 2) == 52 && mon_move(&q, 3) == 0 &&
              mon_pp(&q, 1) == 7 && mon_pp(&q, 2) == 25 && mon_pp(&q, 3) == 0 &&
              mon_pp_bonuses(&q) == (1 << 0 | 2 << 2 | 3 << 4));
    }
    {
        mon_t q = m;
        edit_set_move(&q, 0, 1, 35);   /* Pound */
        edit_set_move(&q, 1, 2, 25);   /* Karate Chop */
        edit_set_move(&q, 2, 0, 0);
        edit_set_move(&q, 3, 0, 0);
        CHECK("no move twice: Pound +1 skips Karate Chop, which slot 2 knows", edit_next_move(&q, 0, 1) == 3);
        CHECK("an empty slot +1 skips both known moves", edit_next_move(&q, 2, 1) == 3);
        edit_set_move(&q, 0, 164, 10);
        CHECK("Struggle (165) is never offered", edit_next_move(&q, 0, 1) == 166);
        edit_set_move(&q, 1, 0, 0);
        edit_set_move(&q, 0, 1, 35);
        CHECK("the only move cannot become empty: 1 -1 wraps to 354", edit_next_move(&q, 0, -1) == 354);
        edit_set_move(&q, 1, 2, 25);
        CHECK("with another move kept, 1 -1 empties the slot", edit_next_move(&q, 0, -1) == 0);
        CHECK("ten on, still never a known move or Struggle", ({ int ok = 1; uint16_t v = 160;
              edit_set_move(&q, 0, v, 5);
              for (int i = 0; i < 40; i++) { v = edit_next_move(&q, 0, 10); ok &= v != 2 && v != 165; edit_set_move(&q, 0, v, 5); }
              ok; }));
        edit_set_move(&q, 0, 2, 25);
        edit_set_move(&q, 1, 2, 25);
        CHECK("a move known twice is warned of", edit_move_issue(&q, 0) && edit_move_issue(&q, 1));
        edit_set_move(&q, 1, 165, 1);
        CHECK("Struggle is warned of", edit_move_issue(&q, 1) && !edit_move_issue(&q, 0));
        for (int k = 0; k < 4; k++) edit_set_move(&q, k, 0, 0);
        CHECK("no moves at all is warned of", edit_move_issue(&q, 0) != 0);
        q.b[18] = 1;
        CHECK("language 1 is a Japanese name", edit_name_is_japanese(&q));
        q.b[18] = 2;
        CHECK("language 2 (English) is not", !edit_name_is_japanese(&q));
    }
    mon_store(&m, raw);
    mon_t n;
    mon_load(&n, raw, 1);
    CHECK("all of it stored with a good checksum", n.checksum_ok && mon_level(&n) == 50 && mon_ev_total(&n) == 510);
    mon_t box;
    mon_load(&box, raw, 0);
    edit_set_level(&box, &sp, 30);
    CHECK("a box record: level 30 is its experience alone", edit_level(&box, &sp) == 30 && box.b[84] == 0);
    edit_set_level(&box, &sp, 120);
    CHECK("level 120 is held at 100", edit_level(&box, &sp) == 100);
}

int main(int argc, char **argv) {
    test_edits();
    test_slots();
    test_records();
    test_text();
    test_growth();
    if (argc >= 3) test_rom(argv[1], argv[2]);
    printf("test_core: %d checks, %s\n", checks, fails ? "FAILED" : "all passed");
    return fails ? 1 : 0;
}
