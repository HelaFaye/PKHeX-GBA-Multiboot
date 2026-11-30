/* test_flash.c -- gba/flash.c on the host, against a model of the 128 KB
 * flash chips GBA Pokemon cartridges carry (Sanyo LE26FV10N1TS, Macronix
 * MX29L010), and through it the whole save write (g3_commit).
 *
 * The model keeps to the chips' data sheets where flash.c depends on them:
 * - commands are AA to 5555, 55 to 2AAA, then the command to 5555;
 * - B0 then a write to 0000 picks the 64 KB bank;
 * - 90 is ID mode (0000: maker, 0001: device), F0 leaves it;
 * - 80 then AA, 55, 30 to an address erases its 4 KB sector;
 * - A0 then a byte programs it.
 *
 * Programming only clears bits, as flash does. While busy, a read gives DQ7
 * inverted (data polling), for a set number of reads.
 *
 * Faults:
 * - an erase that leaves a byte unerased;
 * - a byte that will not take;
 * - a chip that stays busy (never answers);
 * - a sector erase that leaves another sector half-erased (a stray address
 *   line).
 * Each must end in a reported failure, with the save the game loads intact.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/g3save.h"
#include "../gba/flash.h"

static int fails, checks;
#define CHECK(what, ok) do { checks++; if (!(ok)) { fails++; printf("  FAIL  %s (line %d)\n", what, __LINE__); } } while (0)

/* ---- the chip -------------------------------------------------------------- */
static uint8_t mem[0x20000];
static uint16_t chip_id;
static int bank, stage, mode;                 /* mode: 0 read, 1 id, 2 erase armed, 3 program, 4 bank */
static int busy_reads, busy_level;           /* data polling: reads left, the final byte */
static int busy_per_op = 3;                   /* reads a program or erase stays busy */
/* faults */
static int stuck_erase_at = -1, stuck_bit_at = -1, never_ready = 0, stray_erase = 0;
volatile uint16_t fl_waitcnt, fl_ime;
static long programs, erases;

uint8_t fl_rd(uint32_t off) {
    const uint32_t a = (uint32_t)bank * 0x10000 + (off & 0xFFFF);
    if (mode == 1) return off == 0 ? (uint8_t)chip_id : off == 1 ? (uint8_t)(chip_id >> 8) : 0;
    if (busy_reads > 0 || never_ready) {
        if (busy_reads > 0) busy_reads--;
        return (uint8_t)(~busy_level & 0x80);     /* DQ7 inverted while busy */
    }
    return mem[a];
}

void fl_wr(uint32_t off, uint8_t v) {
    const uint32_t a = (uint32_t)bank * 0x10000 + (off & 0xFFFF);
    if (mode == 4) { if (off == 0) bank = v & 1; mode = 0; return; }
    if (mode == 3) {                              /* the byte to program */
        programs++;
        uint8_t nv = mem[a] & v;                  /* flash only clears bits */
        if ((int)a == stuck_bit_at) nv = mem[a];  /* a byte that will not program */
        mem[a] = nv;
        busy_reads = busy_per_op;
        busy_level = nv;
        mode = 0;
        return;
    }
    if (stage == 0 && off == 0x5555 && v == 0xAA) { stage = 1; return; }
    if (stage == 1 && off == 0x2AAA && v == 0x55) { stage = 2; return; }
    if (stage == 2) {
        stage = 0;
        if (mode == 2 && v == 0x30) {             /* sector erase */
            erases++;
            const uint32_t s = a & ~0xFFFu;
            memset(mem + s, 0xFF, 0x1000);
            if ((int)s <= stuck_erase_at && stuck_erase_at < (int)s + 0x1000) mem[stuck_erase_at] = 0x00;
            if (stray_erase) memset(mem + ((s + 0x1000) % 0x20000), 0xFF, 0x800);
            busy_reads = busy_per_op;
            busy_level = 0xFF;
            mode = 0;
            return;
        }
        if (off != 0x5555) { mode = 0; return; }
        switch (v) {
        case 0x90: mode = 1; break;
        case 0xF0: mode = 0; break;
        case 0x80: mode = 2; break;
        case 0xA0: mode = 3; break;
        case 0xB0: mode = 4; break;
        default: mode = 0;
        }
        return;
    }
    stage = 0;                                    /* anything else ends a sequence */
}

static void chip_reset(uint16_t id) {
    chip_id = id;
    bank = stage = mode = busy_reads = 0;
    stuck_erase_at = stuck_bit_at = -1;
    never_ready = stray_erase = 0;
    programs = erases = 0;
}

/* ---- a save on the chip -------------------------------------------------- */
static uint8_t data[G3_DATA_SIZE], tmp[G3_SECTOR], other[G3_DATA_SIZE];

static void put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v) { for (int k = 0; k < 4; k++) p[k] = (uint8_t)(v >> (8 * k)); }

/* Slot 0 as the game would write it, straight into the chip's memory. */
static void game_slot0(uint32_t counter) {
    memset(mem, 0xFF, sizeof mem);
    srand(11);
    for (int id = 0; id < G3_SECTIONS; id++) {
        uint8_t *sec = mem + id * G3_SECTOR;
        memset(sec, 0, G3_SECTOR);
        const uint32_t n = g3_section_size(G3_GAME_E, id);
        for (uint32_t k = 0; k < n; k++) sec[k] = (uint8_t)rand();
        put16(sec + 0xFF4, (uint16_t)id);
        put16(sec + 0xFF6, g3_checksum(sec, n));
        put32(sec + 0xFF8, G3_SIGNATURE);
        put32(sec + 0xFFC, counter);
    }
}

static void family(const char *name, uint16_t id) {
    printf("%s (%04X)\n", name, id);
    char msg[160];
    chip_reset(id);
    snprintf(msg, sizeof msg, "the ID reads back, and the size is 128 KB (%04X)", flash_chip_id());
    CHECK(msg, flash_chip_id() == id && flash_chip_size(id) == 0x20000);
    CHECK("... and the chip is back in read mode after", mode == 0);

    /* a sector in each bank, through flash_write and flash_read */
    uint8_t w[G3_SECTOR], r[G3_SECTOR];
    memset(mem, 0x00, sizeof mem);                /* all programmed: the erase must happen */
    for (unsigned s = 0; s < 32; s += 31) {
        for (int k = 0; k < G3_SECTOR; k++) w[k] = (uint8_t)(k * 13 + s);
        w[5] = 0xFF;                              /* a byte left erased (skipped) */
        const long p0 = programs;
        CHECK(s ? "sector 31 (bank 1) written" : "sector 0 (bank 0) written", flash_write(NULL, s, w) == 0);
        flash_read(NULL, s, r);
        CHECK("... reads back byte for byte", !memcmp(w, r, G3_SECTOR));
        CHECK("... in the right bank's memory", !memcmp(mem + s * G3_SECTOR, w, G3_SECTOR));
        long want = 0;
        for (int k = 0; k < G3_SECTOR; k++) want += w[k] != 0xFF;
        snprintf(msg, sizeof msg, "... one program per byte not 0xFF (%ld of %ld)", programs - p0, want);
        CHECK(msg, programs - p0 == want);
        CHECK("... and bank 0 is selected again after", bank == 0);
    }
    CHECK("sector 1 untouched by writing 0 and 31", mem[G3_SECTOR] == 0x00 && mem[2 * G3_SECTOR - 1] == 0x00);
    CHECK("a sector past the end is refused", flash_write(NULL, 32, w) != 0 && flash_read(NULL, 32, r) != 0);

    /* the whole save, as the editor writes it */
    game_slot0(20);
    g3_save_t s = {.game = G3_GAME_E, .data = data};
    CHECK("the game's save loads from the chip", g3_load(&s, flash_read, NULL, tmp) == G3_OK && s.slot == 0);
    data[0xF80 + 0x238] ^= 0x5A;
    memcpy(other, data, G3_DATA_SIZE);
    uint8_t slot0[G3_SECTIONS * G3_SECTOR];
    memcpy(slot0, mem, sizeof slot0);
    CHECK("an edit written to slot 1, verified", g3_commit(&s, flash_read, flash_write, NULL, tmp) == G3_OK && s.slot == 1);
    g3_save_t t = {.game = G3_GAME_E, .data = data};
    memset(data, 0, sizeof data);
    CHECK("... and it loads as the newer save, edit and all",
          g3_load(&t, flash_read, NULL, tmp) == G3_OK && t.slot == 1 && t.counter == 21 && !memcmp(data, other, G3_DATA_SIZE));
    CHECK("... slot 0 untouched", !memcmp(mem, slot0, sizeof slot0));

    /* faults: each a failure, the game's save intact, the edits kept */
    struct { const char *what; int erase_at, bit_at, never, stray, want; } f[] = {
        /* want: the error, or 0 for any failure (where the driver may catch
         * it while programming or the read-back may: either is right) */
        {"an erase that leaves a byte", 14 * G3_SECTOR + 0x123, -1, 0, 0, 0},
        {"a byte that will not program (the footer's counter)", -1, 15 * G3_SECTOR + 0xFFC, 0, 0, G3_ERR_IO},
        {"a chip that stays busy", -1, -1, 1, 0, G3_ERR_IO},
        {"an erase that also hits the next sector", -1, -1, 0, 1, 0},
    };
    for (unsigned k = 0; k < sizeof f / sizeof f[0]; k++) {
        game_slot0(20);
        g3_save_t u = {.game = G3_GAME_E, .data = data};
        g3_load(&u, flash_read, NULL, tmp);
        data[0xF80 + 0x238] ^= 0x5A;
        memcpy(other, data, G3_DATA_SIZE);
        memcpy(slot0, mem, sizeof slot0);
        stuck_erase_at = f[k].erase_at;
        stuck_bit_at = f[k].bit_at;
        never_ready = f[k].never;
        stray_erase = f[k].stray;
        const int r2 = g3_commit(&u, flash_read, flash_write, NULL, tmp);
        never_ready = 0;
        snprintf(msg, sizeof msg, "%s: the write fails (%d, want %d)", f[k].what, r2, f[k].want);
        CHECK(msg, f[k].want ? r2 == f[k].want : r2 != G3_OK);
        CHECK("... the edits kept, the slot loaded unchanged",
              !memcmp(data, other, G3_DATA_SIZE) && u.slot == 0 && u.counter == 20);
        stuck_erase_at = stuck_bit_at = -1;
        stray_erase = 0;
        static uint8_t back[G3_DATA_SIZE];
        g3_save_t v = {.game = G3_GAME_E, .data = back};
        const int lr = g3_load(&v, flash_read, NULL, tmp);
        if (f[k].stray) {
            /* the stray erase reached slot 0's sector 0: the game's save is
             * then the broken one, and no write can avoid that: it must not
             * be reported as a success */
            CHECK("... and it is not reported as written", r2 != G3_OK);
        } else {
            CHECK("... the game still loads slot 0, as it was", lr == G3_OK && v.slot == 0 && v.counter == 20 &&
                  !memcmp(mem, slot0, sizeof slot0));
        }
        CHECK("... and the chip is left in read mode", mode == 0);
    }
}

int main(void) {
    family("Sanyo LE26FV10N1TS", 0x1362);
    family("Macronix MX29L010", 0x09C2);
    busy_per_op = 50;
    family("Macronix, slow (50 polls a byte)", 0x09C2);
    printf("test_flash: %d checks, %s\n", checks, fails ? "FAILED" : "all passed");
    return fails != 0;
}
