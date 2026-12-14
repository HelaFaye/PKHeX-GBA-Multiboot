/* main.c -- the save editor on the GBA: the game cartridge's own save, read,
 * viewed, edited and written back, with the cartridge in the slot and this
 * program multibooted (doc: gba/README.md).
 *
 * Laid out as PKHeX is, in its dark mode, so it is familiar:
 * - Home has three tabs, switched with SELECT: Box (the 6x5 grid of icons,
 *   L/R for the next box), Party, and SAV (the trainer, writing, undoing).
 * - A Pokemon opens in the editor: its icon and name on top, then PKHeX's
 *   tabs (Main, Met, Stats, Moves, OT/Misc), switched with L/R. SELECT there
 *   shows All fields, raw.
 * Icons and names come from the cartridge (src/romdata.c). Edits stay in RAM
 * until SAV > Write to cartridge, which writes the other save slot as the
 * game would and reads it back.
 */
#include <stdint.h>

#include "../src/edit.h"
#include "../src/fields.h"
#include "../src/g3save.h"
#include "../src/g3text.h"
#include "../src/legal.h"
#include "../src/mem.h"
#include "../src/romdata.h"
#include "../src/rtc.h"
#include "../src/sav3.h"
#include "../src/slots.h"
#include "../src/xfer.h"
#include "flash.h"
#include "hw.h"
#include "link.h"

#define ROM ((const uint8_t *)0x08000000)
#define ROM_SCAN 0x01000000u              /* 16 MB: every Generation 3 game */

/* The editor's state, where a test can find it, at a fixed address
 * (editor.ld: 0x0203EF00). */
typedef struct {
    uint32_t magic;                       /* "PKGB" when the save is loaded */
    uint32_t screen;
    uint32_t writes;                      /* saves written */
    int32_t last_write;                   /* G3_OK or an error */
    uint32_t chip_id;
    uint32_t tables;                      /* ROM tables found */
    uint32_t field;                       /* the field selected in All fields */
    uint32_t tab;                         /* Home's tab: 0 Box, 1 Party, 2 SAV */
    uint32_t cursor;                      /* Home's cursor: a slot, or a SAV entry */
    uint32_t box;                         /* the box shown */
    uint32_t etab;                        /* the editor's tab */
    uint32_t erow;                        /* the editor's row */
    uint32_t broker;                      /* a file broker answered (BROKER.md) */
    int32_t last_xfer;                    /* the last transfer: XF_OK, XF_ERR_*, -1 the link */
    uint8_t rtc[8];                       /* the cartridge clock's last reading: year - 2000, month,
                                             day, weekday, hour, minute, second; 1 if it was a date */
    int32_t rtc_status;                   /* its status byte */
    int32_t rtc_set;                      /* clock writes: 0 none, 1 read back as set, -1 not */
} status_t;
__attribute__((section(".status"))) volatile status_t g_status;

static uint8_t s_data[G3_DATA_SIZE];
static uint8_t s_tmp[G3_SECTOR];
static uint8_t s_hof[G3_HOF_SIZE];        /* the Hall of Fame: sectors 28 and 29 */
static g3_save_t s_save;
static romdata_t s_rd;
static char s_code[5];
static int s_dirty;

enum { SCR_MON = 3, SCR_NAME, SCR_CONFIRM, SCR_ERROR, SCR_FIELDS, SCR_HOME, SCR_TRAINER, SCR_BAG,
       SCR_DEX, SCR_BOXES, SCR_EVENTS, SCR_MISC, SCR_DAYCARE, SCR_BLOCKS, SCR_MAIL, SCR_FRONTIER, SCR_SLOTMENU,
       SCR_HOF, SCR_MISCMENU, SCR_LEGAL, SCR_LINK, SCR_IMPORT, SCR_BUSY, SCR_CLOCK };

static char buf[32];

/* ---- helpers ------------------------------------------------------------- */

static void header(const char *title) {
    cls();
    putn(0, 0, PAL_HEAD, title, 30);
    if (s_dirty) put(23, 0, PAL_HEAD, "edited");
}

static void footer(const char *help) {
    putn(0, 19, PAL_DIM, help, 30);
}

static int wait_key(void) {
    for (;;) {
        vsync();
        const int k = keys_poll();
        if (k) return k;
    }
}

static void fail(const char *a, const char *b) {
    header("PKHeX GBA");
    put(1, 4, PAL_WARN, a);
    if (b) put(1, 6, PAL_TEXT, b);
    g_status.screen = SCR_ERROR;
    for (;;) vsync();
}

/* A Pokemon's level (box records keep only experience). */
static int mon_level_of(mon_t *m) {
    if (m->party) return mon_level(m);
    species_stats_t sp;
    return romdata_species_stats(&s_rd, mon_species(m), &sp) ? edit_level(m, &sp) : 0;
}

/* A record's name in font codes: its own nickname, or for a Japanese one (in
 * a character set the font lacks) its species name in brackets. */
static void name_of(mon_t *m, char *out) {
    /* an egg's name is the game's word for egg, in its own language (eggs are
     * marked Japanese): shown as PKHeX does, "Egg" */
    if (mon_is_egg(m)) { out[0] = 'E'; out[1] = 'g'; out[2] = 'g'; out[3] = 0; return; }
    if (!edit_name_is_japanese(m)) { g3_decode(mon_nickname(m), 10, out); return; }
    char sp[12];
    romdata_species_name(&s_rd, mon_species(m), sp);
    out[0] = '(';
    int k = 0;
    while (sp[k] && k < 8) { out[1 + k] = sp[k]; k++; }
    out[1 + k] = ')';
    out[2 + k] = 0;
}

/* Is it shiny: (TID ^ SID ^ PID high ^ PID low) < 8. */
static int mon_shiny(mon_t *m) {
    const uint32_t pid = mon_pid(m), id = mon_otid(m);
    return ((id & 0xFFFF) ^ (id >> 16) ^ (pid & 0xFFFF) ^ (pid >> 16)) < 8;
}

/* ---- icons --------------------------------------------------------------- */

/* The cartridge's icon palettes go in OBJ banks 0..5 once; an item's in 8. */
static void icons_init(void) {
    for (int k = 0; k < 6; k++) icon_palette(k, romdata_icon_palette_n(&s_rd, k));
}

/* A Pokemon's icon (frame 0), as sprite n from slot n, its top left at x, y. */
static void show_mon_icon(int n, int x, int y, mon_t *m) {
    const uint16_t sp = mon_is_egg(m) ? 412 : mon_species(m);
    const uint8_t *t = romdata_mon_icon(&s_rd, sp);
    const int bank = romdata_mon_icon_palette_index(&s_rd, sp);
    if (!t || bank < 0) return;
    icon_tiles(n, t);
    icon_show(n, x, y, n, bank);
}

static void show_item_icon(int n, int x, int y, uint16_t item) {
    static uint8_t tiles[288];
    uint16_t pal[16];
    if (!item || romdata_item_icon(&s_rd, item, tiles, pal)) return;
    icon_palette(8, pal);
    icon_tiles_24(n, tiles);
    icon_show(n, x, y, n, 8);
}

/* ---- loading and writing ------------------------------------------------- */

static void load_or_fail(void) {
    const int r = g3_load(&s_save, flash_read, 0, s_tmp);
    if (r == G3_ERR_NO_SAVE) fail("No save on this cartridge.", "Play and save once first.");
    if (r) fail("The save could not be read.", 0);
    /* the Hall of Fame is apart from the save: if it does not read, it is
     * neither shown nor written */
    s_save.hof = s_hof;
    if (g3_hof_load(&s_save, flash_read, 0, s_tmp)) s_save.hof = 0;
    s_dirty = 0;
    g_status.magic = 0x42474B50;          /* "PKGB" */
}

static int confirm(const char *q) {
    g_status.screen = SCR_CONFIRM;
    header("Confirm");
    put(1, 6, PAL_TEXT, q);
    footer("A: yes   B: no");
    for (;;) {
        const int k = wait_key();
        if (k & KEY_A) return 1;
        if (k & KEY_B) return 0;
    }
}

static void write_save(void) {
    header("Writing the save");
    put(1, 3, PAL_TEXT, "Keep the GBA on.");
    put(1, 5, PAL_TEXT, "Slot ");
    fmt_u(buf, (uint32_t)(s_save.slot ^ 1), 1);
    put(6, 5, PAL_TEXT, buf);
    put(8, 5, PAL_TEXT, "save count ");
    fmt_u(buf, s_save.counter + 1, 1);
    put(19, 5, PAL_TEXT, buf);
    vsync();
    const int r = g3_commit(&s_save, flash_read, flash_write, 0, s_tmp);
    g_status.last_write = r;
    if (r == G3_OK) {
        s_dirty = 0;
        put(1, 8, PAL_GOOD, "Written and read back.");
        put(1, 10, PAL_TEXT, "The game loads it next.");
        /* then the Hall of Fame: only a sector that changed is written */
        const int h = g3_hof_commit(&s_save, flash_read, flash_write, 0, s_tmp);
        if (h) {
            g_status.last_write = (uint32_t)(0x100 | (h & 0xFF));
            put(1, 12, PAL_WARN, "The Hall of Fame did not");
            put(1, 13, PAL_WARN, "write: write again to retry.");
            s_dirty = 1;
        }
        g_status.writes++;                /* counted once all of it is written */
    } else {
        put(1, 8, PAL_WARN, r == G3_ERR_VERIFY ? "It did not read back." : "The flash did not answer.");
        put(1, 10, PAL_TEXT, "The last save is still");
        put(1, 11, PAL_TEXT, "there: the game loads that.");
        put(1, 13, PAL_TEXT, "Your edits are kept: write");
        put(1, 14, PAL_TEXT, "again to try once more.");
        /* g3_commit leaves the edits and the loaded slot as they were */
    }
    footer("A: back");
    while (!(wait_key() & (KEY_A | KEY_B))) {}
}

/* ---- names and raw fields --------------------------------------------------- */

/* Edit len game characters (a nickname: 10; a trainer's name: 7; a Mystery
 * Gift line: 40, shown 20 at a time). */
#define NAME_MAX 40
static int name_editor(uint8_t *name, int len, const char *title) {
    uint8_t work[NAME_MAX];
    if (len > NAME_MAX) len = NAME_MAX;
    mem_copy(work, name, (size_t)len);
    int pos = 0;
    for (;;) {
        header(title);
        const int win = len > 20 ? 20 : len, first = pos < win ? 0 : pos - win + 1, x = len > 10 ? 5 : 10;
        char shown[21];
        for (int k = 0; k < win; k++) shown[k] = (char)(work[first + k] == 0xFF ? '_' : g3_to_font(work[first + k]));
        shown[win] = 0;
        put(x, 6, PAL_TEXT, shown);
        put(x + pos - first, 7, PAL_SEL, "^");
        if (len > win) {
            fmt_u(buf, (uint32_t)pos + 1, 1);
            put(x, 9, PAL_DIM, buf);
        }
        footer("Up/Dn:letter <>:move SEL:end");
        put(0, 17, PAL_DIM, "A: done   B: cancel");
        g_status.screen = SCR_NAME;
        const int k = wait_key();
        int idx = 0;
        for (int c = 0; c < g3_name_chars_count; c++) if (g3_name_chars[c] == work[pos]) idx = c;
        if (k & (KEY_UP | KEY_DOWN)) {
            if (work[pos] == 0xFF) idx = (k & KEY_UP) ? 0 : g3_name_chars_count - 1;
            else idx = (idx + ((k & KEY_UP) ? 1 : g3_name_chars_count - 1)) % g3_name_chars_count;
            work[pos] = g3_name_chars[idx];
            for (int j = 0; j < pos; j++) if (work[j] == 0xFF) work[j] = 0x00;   /* no gaps */
        }
        if ((k & KEY_RIGHT) && pos < len - 1) pos++;
        if ((k & KEY_LEFT) && pos > 0) pos--;
        if (k & KEY_SELECT) for (int j = pos; j < len; j++) work[j] = 0xFF;
        if (k & KEY_B) return 0;
        if ((k & (KEY_A | KEY_START)) && work[0] != 0xFF) {
            mem_copy(name, work, (size_t)len);
            return 1;
        }
    }
}

/* Every field of a record (src/fields.c), PKHeX's tabs in one list: any
 * value of each field's width can be set. Nothing is worked out again here:
 * these are the raw values (the main screen recalculates stats). */
static int field_screen(mon_t *m) {
    const int n = m->party ? pk3_fields_count : pk3_fields_party_first;
    int sel = 0, top = 0, changed = 0;
    for (;;) {
        g_status.screen = SCR_FIELDS;
        g_status.field = (uint32_t)sel;
        header("All fields");
        if (sel < top) top = sel;
        if (sel >= top + 17) top = sel - 16;
        for (int r = 0; r < 17 && top + r < n; r++) {
            const field_t *f = &pk3_fields[top + r];
            const int pal = top + r == sel ? PAL_SEL : PAL_TEXT;
            char v[24];
            const uint32_t x = field_get(f, m->b);
            switch (f->kind) {
            case FK_TEXT: g3_decode(m->b + f->off, f->size, v); break;
            case FK_BOOL: v[0] = x ? 'Y' : 'N'; v[1] = 'e'; v[2] = 's'; v[3] = 0; if (!x) { v[1] = 'o'; v[2] = 0; } break;
            case FK_HEX: fmt_hex(v, x, f->size * 2 > 8 ? 8 : (f->bits ? (f->bits + 3) / 4 : f->size * 2)); break;
            case FK_NATURE: { const char *nm = nature_names[mon_pid(m) % 25]; int k = 0; while (nm[k] && k < 20) { v[k] = nm[k]; k++; } v[k] = 0; break; }
            case FK_SPECIES: romdata_species_name(&s_rd, (uint16_t)x, v); break;
            case FK_MOVE: romdata_move_name(&s_rd, (uint16_t)x, v); break;
            case FK_ITEM: romdata_item_name(&s_rd, (uint16_t)x, v); break;
            default: fmt_u(v, x, 1); break;
            }
            putn(0, 1 + r, pal, f->name, 14);
            putn(14, 1 + r, pal, v, 16);
        }
        footer("<>:1 LR:16 A:name B:back");
        const int k = wait_key();
        if (k & KEY_B) return changed;
        if (k & KEY_UP) sel = (sel + n - 1) % n;
        if (k & KEY_DOWN) sel = (sel + 1) % n;
        const field_t *f = &pk3_fields[sel];
        if ((k & KEY_A) && f->kind == FK_TEXT) {
            uint8_t nm[16];
            mem_copy(nm, m->b + f->off, f->size);
            if (name_editor(nm, f->size, f->name)) { mem_copy(m->b + f->off, nm, f->size); changed = 1; }
            continue;
        }
        int32_t d = 0;
        if (k & KEY_RIGHT) d = 1;
        if (k & KEY_LEFT) d = -1;
        if (k & KEY_R) d = 16;
        if (k & KEY_L) d = -16;
        if (!d || f->kind == FK_TEXT) continue;
        /* nature lives in the PID: stepping it steps the PID, which moves
         * the nature by the same amount (and changes what else the PID says) */
        field_step(f->kind == FK_NATURE ? &pk3_fields[3] : f, m->b, d);
        changed = 1;
    }
}

/* ---- the Pokemon editor: PKHeX's tabs ------------------------------------------ */

/* A tab's rows: a field of src/fields.c by its index, or one of these. */
enum { R_LEVEL = -1, R_STAT0 = -10, R_END = -99 };   /* R_STAT0 - s: a computed stat */
static const char *const tab_names[5] = {"Main", "Met", "Stats", "Moves", "OT/Misc"};
static const int8_t tab_main[] = {R_LEVEL, 0, 1, 2, 6, 4, 3, 5, 7, 8, 9, 10, 11, R_END};
static const int8_t tab_met[] = {15, 16, 17, 18, 19, R_END};
static const int8_t tab_stats[] = {20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31,
                                   R_STAT0, R_STAT0 - 1, R_STAT0 - 2, R_STAT0 - 3, R_STAT0 - 4, R_STAT0 - 5,
                                   32, 33, 34, 35, 36, 37, R_END};
static const int8_t tab_moves[] = {38, 42, 46, 39, 43, 47, 40, 44, 48, 41, 45, 49, R_END};
static const int8_t tab_ot[] = {50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 64, 65, 66, 67, 68,
                                69, 70, 71, 72, 73, 74, R_END};
static const int8_t *const tab_rows[5] = {tab_main, tab_met, tab_stats, tab_moves, tab_ot};
static const char *const stat_names[6] = {"Max HP", "Attack", "Defense", "Speed", "Sp. Atk", "Sp. Def"};

static int rows_in(int tab, int party) {
    int n = 0;
    while (tab_rows[tab][n] != R_END) n++;
    if (!party && tab == 2) n -= 6;                 /* a box record keeps no stats */
    return n;
}

static int row_at(int tab, int i, int party) {
    int r = tab_rows[tab][i];
    if (!party && tab == 2 && i >= 12) r = tab_rows[tab][i + 6];
    return r;
}

/* A field's value as the editor shows it. */
static void field_text(const field_t *f, mon_t *m, char *v) {
    const uint32_t x = field_get(f, m->b);
    switch (f->kind) {
    case FK_TEXT: g3_decode(m->b + f->off, f->size, v); break;
    case FK_BOOL: v[0] = x ? 'Y' : 'N'; v[1] = x ? 'e' : 'o'; v[2] = x ? 's' : 0; v[3] = 0; break;
    case FK_HEX: fmt_hex(v, x, f->bits ? (f->bits + 3) / 4 : f->size * 2); break;
    case FK_NATURE: { const char *nm = nature_names[mon_pid(m) % 25]; int k = 0; while (nm[k] && k < 20) { v[k] = nm[k]; k++; } v[k] = 0; break; }
    case FK_SPECIES: romdata_species_name(&s_rd, (uint16_t)x, v); break;
    case FK_MOVE: romdata_move_name(&s_rd, (uint16_t)x, v); break;
    case FK_ITEM: romdata_item_name(&s_rd, (uint16_t)x, v); break;
    default: fmt_u(v, x, 1); break;
    }
}

/* What the game would object to in a row, or 0 (the editor allows it). */
static const char *row_warning(mon_t *m, int r, int have_stats) {
    if (mon_is_egg(m)) return "An egg: edits may break it";
    if (r == 6 && romdata_item_is_mail(mon_item(m))) return "Mail: its letter is not here";
    if (r == 6 && !romdata_item_holdable(&s_rd, mon_item(m))) return "The game would not give this";
    if (r >= 38 && r <= 41) return edit_move_issue(m, r - 38);
    if ((r == 1 || r == 50) && (s_code[3] == 'J' || edit_name_is_japanese(m))) return "Japanese: written in Western";
    if (r >= 26 && r <= 31 && mon_ev_total(m) > EV_TOTAL_MAX) return "EVs over 510 in all";
    if (r == R_LEVEL && !have_stats) return "No base stats: level fixed";
    return 0;
}

static legal_env_t legal_env(int pidiv);

static void draw_editor(mon_t *m, int party, int tab, int row, int top) {
    char nm[12], sp[12];
    header(party ? "Party Pokemon" : "Box Pokemon");
    show_mon_icon(0, 0, 8, m);
    name_of(m, nm);
    romdata_species_name(&s_rd, mon_species(m), sp);
    put(5, 1, PAL_TEXT, nm);
    put(5, 2, PAL_DIM, mon_is_egg(m) ? "Egg" : sp);
    fmt_u(buf, (uint32_t)mon_level_of(m), 1);
    put(5, 3, PAL_DIM, "Lv");
    put(8, 3, PAL_TEXT, buf);
    if (mon_shiny(m)) put(12, 3, PAL_WARN, "Shiny");
    put(17, 1, PAL_DIM, nature_names[mon_nature(m)]);
    {   /* the quick rules each time it is drawn; START for all of them */
        legal_issue_t is[16];
        const legal_env_t e = legal_env(0);
        const int n = legal_check(m, &e, is, 16);
        if (!n) put(17, 2, PAL_GOOD, "Rules OK (ST)");
        else {
            fmt_u(buf, (uint32_t)n, 1);
            put(17, 2, PAL_WARN, "!");
            put(19, 2, PAL_WARN, buf);
            put(n < 10 ? 21 : 22, 2, PAL_WARN, n == 1 ? "issue" : "issues");
        }
    }
    if (mon_item(m)) show_item_icon(1, 208, 8, mon_item(m));
    /* the tab strip */
    static const uint8_t tab_w[5] = {5, 4, 6, 6, 9};   /* 30 cells in all */
    for (int t = 0, x = 0; t < 5; t++) {
        const int w = tab_w[t];
        putn(x, 5, t == tab ? PAL_TAB : PAL_TABOFF, tab_names[t], w);
        x += w;
    }
    const int n = rows_in(tab, party);
    for (int i = 0; i < 12 && top + i < n; i++) {
        const int r = row_at(tab, top + i, party), y = 6 + i;
        const int sel = top + i == row;
        char v[24];
        const char *label;
        if (r == R_LEVEL) { label = "Level"; fmt_u(v, (uint32_t)mon_level_of(m), 1); }
        else if (r <= R_STAT0) { label = stat_names[R_STAT0 - r]; fmt_u(v, mon_stat(m, R_STAT0 - r), 1); }
        else { label = pk3_fields[r].name; field_text(&pk3_fields[r], m, v); }
        putn(0, y, sel ? PAL_SEL : PAL_TEXT, label, 13);
        putn(13, y, sel ? PAL_SEL : (r <= R_STAT0 ? PAL_TEXT : PAL_FIELD), v, 17);
    }
}

/* The legality checker's view of the cartridge: a table not found is a rule not checked. */
static int env_stats_l(void *c, uint16_t sp, species_stats_t *o) { (void)c; return romdata_species_stats(&s_rd, sp, o); }
static uint8_t env_pp_l(void *c, uint16_t mv) { (void)c; return romdata_move_pp(&s_rd, mv); }
static int env_hold_l(void *c, uint16_t it) { (void)c; return romdata_item_holdable(&s_rd, it); }
static int env_learn_l(void *c, uint16_t sp, uint16_t mv, int lv) { (void)c; return romdata_learnable(&s_rd, sp, mv, lv); }
static int env_wild_l(void *c, uint8_t loc, uint16_t sp, int lv) { (void)c; return romdata_wild_encounter(&s_rd, loc, sp, lv); }
static legal_env_t legal_env(int pidiv) {
    /* the wild tables found are Emerald's (origin game 3) */
    legal_env_t e = {s_rd.base_stats ? env_stats_l : 0, s_rd.moves ? env_pp_l : 0, s_rd.items ? env_hold_l : 0,
                     env_learn_l, s_save.game == G3_GAME_E ? env_wild_l : 0, 3, 0, pidiv};
    return e;
}

/* What the checker finds, as PKHeX's legality report: every rule it knows. */
static void legal_screen(const mon_t *m) {
    header("Legality");
    put(0, 1, PAL_DIM, "Searching the PID/IV seed...");
    vsync();
    legal_issue_t is[16];
    const legal_env_t e = legal_env(1);
    const int n = legal_check(m, &e, is, 16);
    header("Legality");
    g_status.screen = SCR_LEGAL;
    g_status.erow = (uint32_t)n;
    if (!n) {
        put(1, 2, PAL_GOOD, "Nothing found.");
        put(1, 4, PAL_DIM, "These rules are some of");
        put(1, 5, PAL_DIM, "PKHeX's: it knows the");
        put(1, 6, PAL_DIM, "encounters too, and may");
        put(1, 7, PAL_DIM, "find more.");
    }
    for (int k = 0; k < n && k < 16; k++) {
        const int w = legal_is_warning(is[k].code);
        put(0, 1 + k, w ? PAL_DIM : PAL_WARN, w ? "?" : "!");
        putn(2, 1 + k, w ? PAL_DIM : PAL_WARN, legal_text(is[k].code), 28);
        if (is[k].arg) { fmt_u(buf, is[k].arg, 1); put(29, 1 + k, PAL_DIM, buf); }
    }
    footer("B: back");
    while (!(wait_key() & (KEY_A | KEY_B))) {}
}

/* Show and edit one Pokemon; src is its record in the save buffer. */
static void mon_screen(uint8_t *src, int party) {
    mon_t m;
    mon_load(&m, src, party);
    if (!mon_present(&m) || !m.checksum_ok) return;
    species_stats_t sp;
    int have_stats = romdata_species_stats(&s_rd, mon_species(&m), &sp);
    int tab = 0, row = 0, top = 0, changed = 0;
    for (;;) {
        const int n = rows_in(tab, party);
        if (row >= n) row = n - 1;
        if (row < top) top = row;
        if (row >= top + 12) top = row - 11;
        g_status.screen = SCR_MON;
        g_status.etab = (uint32_t)tab;
        g_status.erow = (uint32_t)row;
        draw_editor(&m, party, tab, row, top);
        const int r = row_at(tab, row, party);
        const char *w = row_warning(&m, r, have_stats);
        if (w) put(0, 18, PAL_WARN, w);
        footer(r >= 0 && pk3_fields[r].kind == FK_TEXT ? "A:edit LR:tab SEL:all B:done"
                                                         : "<>:1 A+<>:10 LR:tab SEL:all");
        const int k = wait_key();
        if (k & KEY_B) break;
        if (k & KEY_START) { legal_screen(&m); continue; }
        if (k & KEY_R) { tab = (tab + 1) % 5; row = top = 0; continue; }
        if (k & KEY_L) { tab = (tab + 4) % 5; row = top = 0; continue; }
        if (k & KEY_UP) row = (row + n - 1) % n;
        if (k & KEY_DOWN) row = (row + 1) % n;
        if (k & KEY_SELECT) {                         /* every field, raw */
            if (field_screen(&m)) changed = 1;
            have_stats = romdata_species_stats(&s_rd, mon_species(&m), &sp);
            continue;
        }
        if ((k & KEY_A) && r >= 0 && pk3_fields[r].kind == FK_TEXT) {
            uint8_t nm[16];
            const field_t *f = &pk3_fields[r];
            mem_copy(nm, m.b + f->off, f->size);
            if (name_editor(nm, f->size, f->name)) { mem_copy(m.b + f->off, nm, f->size); changed = 1; }
            continue;
        }
        int d = 0;
        if (k & KEY_RIGHT) d = 1;
        if (k & KEY_LEFT) d = -1;
        if (keys_held() & KEY_A) d *= 10;             /* A held: by ten */
        if (!d || r <= R_STAT0) continue;
        if (r == R_LEVEL) {
            if (have_stats) edit_set_level(&m, &sp, mon_level_of(&m) + d);
        } else if (r >= 38 && r <= 41) {               /* a move: with its base PP, no PP Ups */
            const int n2 = RD_MOVES_MAX + 1;
            const uint16_t v = (uint16_t)((((int)mon_move(&m, r - 38) + d) % n2 + n2) % n2);
            edit_set_move(&m, r - 38, v, romdata_move_pp(&s_rd, v));
        } else if (pk3_fields[r].kind == FK_NATURE) {
            field_step(&pk3_fields[3], m.b, d);        /* the nature lives in the PID */
        } else {
            field_step(&pk3_fields[r], m.b, d);
        }
        changed = 1;
        have_stats = romdata_species_stats(&s_rd, mon_species(&m), &sp);
        if (have_stats) edit_refresh(&m, &sp);         /* as PKHeX: stats follow */
    }
    if (changed) {
        edit_compact_moves(&m);                       /* no empty slot before a used one */
        mon_store(&m, src);
        s_dirty = 1;
    }
}

/* ---- Home: Box, Party, SAV ---------------------------------------------------- */

static void tabs_home(int tab) {
    static const char *const names[3] = {"Box", "Party", "SAV"};
    fill(0, 0, 30, 1, PAL_TABOFF);
    for (int t = 0; t < 3; t++) putn(t * 7, 0, t == tab ? PAL_TAB : PAL_TABOFF, names[t], 7);
    if (s_dirty) put(23, 0, PAL_WARN, "edited");
}

/* The summary of a slot under the grid, as PKHeX's tooltip. */
static void slot_summary(mon_t *m, int y) {
    char nm[12], sp[12];
    if (!mon_present(m)) { putn(0, y, PAL_DIM, "(empty)", 30); return; }
    if (!m->checksum_ok) { putn(0, y, PAL_WARN, "(bad record)", 30); return; }
    name_of(m, nm);
    romdata_species_name(&s_rd, mon_species(m), sp);
    putn(0, y, PAL_TEXT, nm, 11);
    putn(11, y, PAL_DIM, mon_is_egg(m) ? "Egg" : sp, 11);
    fmt_u(buf, (uint32_t)mon_level_of(m), 3);
    put(22, y, PAL_DIM, "Lv");
    put(25, y, PAL_TEXT, buf);
    if (mon_shiny(m)) put(29, y, PAL_WARN, "*");
}

static void draw_box(int box, int sel) {
    char nm[10];
    cls();
    tabs_home(0);
    g3_decode(g3_box_name(&s_save, box), 8, nm);
    fill(0, 1, 30, 1, PAL_HEAD);
    put(0, 1, PAL_HEAD, "<");
    fmt_u(buf, (uint32_t)box + 1, 2);
    put(3, 1, PAL_HEAD, "Box");
    put(7, 1, PAL_HEAD, buf);
    put(10, 1, PAL_HEAD, nm);
    put(29, 1, PAL_HEAD, ">");
    for (int k = 0; k < G3_BOX_SLOTS; k++) {
        const int c = k % 6, r = k / 6;
        fill(c * 5, 2 + r * 3, 5, 3, k == sel ? PAL_SEL : ((c + r) & 1 ? PAL_CELL : PAL_TEXT));
        mon_t m;
        mon_load(&m, g3_box_mon(&s_save, box, k), 0);
        if (mon_present(&m)) show_mon_icon(2 + k, c * 40 + 4, (2 + r * 3) * 8 - 8, &m);
    }
    mon_t m;
    mon_load(&m, g3_box_mon(&s_save, box, sel), 0);
    slot_summary(&m, 17);
    footer("A:open ST:move LR:box SEL:tab");
}

static void draw_party(int sel) {
    cls();
    tabs_home(1);
    const int n = g3_party_count(&s_save);
    for (int k = 0; k < 6; k++) {
        const int c = k % 2, r = k / 2, x = c * 15, y = 2 + r * 5;
        fill(x, y, 15, 5, k == sel ? PAL_SEL : PAL_CELL);
        if (k >= n) continue;
        mon_t m;
        mon_load(&m, g3_party_mon(&s_save, k), 1);
        char nm[12];
        name_of(&m, nm);
        show_mon_icon(2 + k, x * 8, y * 8 + 4, &m);
        putn(x + 5, y + 1, k == sel ? PAL_SEL : PAL_CELL, nm, 10);
        fmt_u(buf, mon_level(&m), 1);
        put(x + 5, y + 3, k == sel ? PAL_SEL : PAL_CELL, "Lv");
        put(x + 8, y + 3, k == sel ? PAL_SEL : PAL_CELL, buf);
        fmt_u(buf, mon_hp(&m), 1);
        put(x + 11, y + 3, k == sel ? PAL_SEL : PAL_CELL, buf);
    }
    mon_t m;
    mon_load(&m, g3_party_mon(&s_save, sel), 1);
    if (sel < n) slot_summary(&m, 17);
    footer("A:open  ST:move  SEL:tab");
}

/* ---- the SAV tab's editors: the trainer, the bag ------------------------------- */

static int step_of(int k) {
    int d = (k & KEY_RIGHT) ? 1 : (k & KEY_LEFT) ? -1 : 0;
    if (keys_held() & KEY_A) d *= 10;            /* A held: by ten */
    return d;
}

/* A list of the save's own fields (src/sav3.c): Trainer info, Misc. */
static void list_screen(const char *title, const sfield_t *table, int n, int screen, uint32_t base) {
    int sel = 0, top = 0;
    for (;;) {
        g_status.screen = (uint32_t)screen;
        g_status.erow = (uint32_t)sel;
        if (sel < top) top = sel;
        if (sel >= top + 17) top = sel - 16;
        header(title);
        for (int r = 0; r < 17 && top + r < n; r++) {
            const sfield_t fb = sav3_at(&table[top + r], base), *f = &fb;
            const int on = top + r == sel;
            char v[24];
            const uint32_t x = sav3_get(&s_save, f);
            if (f->f.kind == FK_TEXT) g3_decode(sav3_block(&s_save, f) + f->f.off, f->f.size, v);
            else if (f->f.kind == FK_HEX) fmt_hex(v, x, 8);
            else if (f->f.kind == FK_ITEM) romdata_item_name(&s_rd, (uint16_t)x, v);
            else if (f->f.kind == FK_SPECIES && !x) { v[0] = '-'; v[1] = 0; }
            else if (f->f.kind == FK_SPECIES) romdata_species_name(&s_rd, (uint16_t)x, v);
            else if (f->f.kind == FK_DECOR) romdata_decor_name(&s_rd, (uint16_t)x, v);
            else fmt_u(v, x, 1);
            putn(0, 1 + r, on ? PAL_SEL : PAL_TEXT, f->f.name, 16);
            putn(16, 1 + r, on ? PAL_SEL : PAL_FIELD, v, 14);
        }
        footer("<>:1 A+<>:10 A:name B:back");
        const int k = wait_key();
        if (k & KEY_B) return;
        if (k & KEY_UP) sel = (sel + n - 1) % n;
        if (k & KEY_DOWN) sel = (sel + 1) % n;
        const sfield_t fs = sav3_at(&table[sel], base), *f = &fs;
        if (f->f.kind == FK_TEXT) {
            if (k & KEY_A) {
                uint8_t nm[NAME_MAX];
                uint8_t *at = sav3_block(&s_save, f) + f->f.off;
                mem_copy(nm, at, f->f.size);
                if (name_editor(nm, f->f.size, f->f.name)) { mem_copy(at, nm, f->f.size); s_dirty = 1; }
            }
            continue;
        }
        const int d = step_of(k);
        if (!d) continue;
        const uint64_t m = (uint64_t)field_max(&f->f) + 1;
        const uint32_t v = (uint32_t)((((int64_t)sav3_get(&s_save, f) + d) % (int64_t)m + (int64_t)m) % (int64_t)m);
        if (f->f.off == 0xAC && f->block == SB_SMALL) sav3_set_key(&s_save, v);   /* re-encrypts what it hides */
        else sav3_set(&s_save, f, v);
        s_dirty = 1;
    }
}

static void bag_screen(void) {
    int p = 0, sel = 0, top = 0, col = 0;
    for (;;) {
        const pouch_t *pc = &sav3e_pouches[p];
        if (sel >= pc->slots) sel = pc->slots - 1;
        if (sel < top) top = sel;
        if (sel >= top + 14) top = sel - 13;
        g_status.screen = SCR_BAG;
        g_status.etab = (uint32_t)p;
        g_status.erow = (uint32_t)sel;
        g_status.field = (uint32_t)col;
        cls();
        fill(0, 0, 30, 1, PAL_TABOFF);
        putn(0, 0, PAL_TAB, pc->name, 12);
        fmt_u(buf, (uint32_t)p + 1, 1);
        put(13, 0, PAL_TABOFF, buf);
        put(14, 0, PAL_TABOFF, "/6  L/R: pouch");
        put(0, 2, PAL_DIM, "Item");
        put(23, 2, PAL_DIM, "Count");
        for (int r = 0; r < 14 && top + r < pc->slots; r++) {
            uint16_t it, ct;
            sav3_item_get(&s_save, pc, top + r, &it, &ct);
            const int on = top + r == sel;
            char v[16];
            romdata_item_name(&s_rd, it, v);
            putn(0, 3 + r, on && col == 0 ? PAL_SEL : PAL_FIELD, v, 22);
            fmt_u(buf, ct, 5);
            putn(23, 3 + r, on && col == 1 ? PAL_SEL : PAL_FIELD, buf, 7);
        }
        uint16_t it, ct;
        sav3_item_get(&s_save, pc, sel, &it, &ct);
        if (it) show_item_icon(0, 208, 128, it);
        footer(col ? "<>:count A+:10 ST:item B:back" : "<>:item A+:10 ST:count B:back");
        const int k = wait_key();
        if (k & KEY_B) return;
        if (k & KEY_R) { p = (p + 1) % POUCHES; sel = top = 0; continue; }
        if (k & KEY_L) { p = (p + POUCHES - 1) % POUCHES; sel = top = 0; continue; }
        if (k & KEY_START) col ^= 1;
        if (k & KEY_UP) sel = (sel + pc->slots - 1) % pc->slots;
        if (k & KEY_DOWN) sel = (sel + 1) % pc->slots;
        const int d = step_of(k);
        if (!d) continue;
        if (col == 0) {
            const int n = s_rd.items_max ? s_rd.items_max + 1 : 65536;
            it = (uint16_t)((((int)it + d) % n + n) % n);
            if (it && !ct) ct = 1;                       /* a new item: one of it */
        } else {
            ct = (uint16_t)(((int)ct + d) & 0xFFFF);
        }
        sav3_item_set(&s_save, pc, sel, it, ct);
        s_dirty = 1;
    }
}

static void trainer_screen(void) { list_screen("Trainer info", sav3e_trainer, sav3e_trainer_count, SCR_TRAINER, 0); }
/* A list of choices: the one picked, or -1 for B. */
static int choose(const char *title, const char *const *items, int n, int screen, int *sel) {
    for (;;) {
        g_status.screen = (uint32_t)screen;
        g_status.erow = (uint32_t)*sel;
        header(title);
        for (int k = 0; k < n; k++) putn(1, 2 + k, k == *sel ? PAL_SEL : PAL_FIELD, items[k], 28);
        footer("A:open  B:back");
        const int k = wait_key();
        if (k & KEY_B) return -1;
        if (k & KEY_UP) *sel = (*sel + n - 1) % n;
        if (k & KEY_DOWN) *sel = (*sel + 1) % n;
        if (k & KEY_A) return *sel;
    }
}

/* Mystery Gift: each structure's checksum is set again only if it was edited. */
static void gifts_screen(void) {
    if (s_code[3] == 'J') {
        header("Mystery Gift");
        put(1, 6, PAL_WARN, "Japanese saves: not yet.");
        footer("B: back");
        while (!(wait_key() & (KEY_A | KEY_B))) {}
        return;
    }
    static const char *items[GIFTS];
    static uint8_t before[448];
    for (int g = 0; g < GIFTS; g++) items[g] = sav3e_gifts[g].name;
    int sel = 0, k;
    while ((k = choose("Mystery Gift", items, GIFTS, SCR_MISCMENU, &sel)) >= 0) {
        const sav3_gift_t *g = &sav3e_gifts[k];
        uint8_t *at = g3_sb1(&s_save) + g->off;
        mem_copy(before, at, g->size);
        list_screen(g->name, sav3e_gift_fields[k], sav3e_gift_field_count[k], SCR_MISC, g->off);
        if (!mem_equal(before, at, g->size)) sav3_gift_fix(&s_save, g);
    }
}

/* The e-Reader berry: its checksum is set again only if it was edited. The
 * checksum field itself can be edited too; an edit there is kept as made. */
static void eberry_screen(void) {
    static uint8_t before[EBERRY_SIZE];
    uint8_t *at = g3_sb1(&s_save) + EBERRY_OFF;
    mem_copy(before, at, EBERRY_SIZE);
    list_screen("e-Reader berry", sav3e_eberry, sav3e_eberry_count, SCR_MISC, EBERRY_OFF);
    if (!mem_equal(before, at, EBERRY_SIZE - 4)) sav3_eberry_fix(&s_save);
}

static void paintings_screen(void) {
    static const char *const items[PAINTINGS] = {"Painting 1 (Cool)", "Painting 2 (Beauty)", "Painting 3 (Cute)",
                                                 "Painting 4 (Smart)", "Painting 5 (Tough)"};
    int sel = 0, k;
    while ((k = choose("Paintings", items, PAINTINGS, SCR_MISCMENU, &sel)) >= 0)
        list_screen(items[k], sav3e_painting, sav3e_painting_count, SCR_MISC, sav3_painting_base(k));
}

/* The cartridge's clock (rtc.h), as RTCread and FlashGBX set it: read, edited
 * here, written (reset, 24-hour mode, the date), read back. */
#define GPIO_DATA (*(volatile uint16_t *)0x080000C4)
#define GPIO_DIR  (*(volatile uint16_t *)0x080000C6)
#define GPIO_RDEN (*(volatile uint16_t *)0x080000C8)
static void gp_data(void *c, uint16_t v) { (void)c; GPIO_DATA = v; }
static uint16_t gp_read(void *c) { (void)c; return GPIO_DATA; }
static void gp_dir(void *c, uint16_t v) { (void)c; GPIO_DIR = v; }
static void gp_enable(void *c, uint16_t v) { (void)c; GPIO_RDEN = v; }
static const rtc_port_t s_rtc = {gp_data, gp_read, gp_dir, gp_enable, 0};

static int clock_read(rtc_time_t *t) {
    const int st = rtc_get_status(&s_rtc);
    const int ok = rtc_get(&s_rtc, t) == 0;
    g_status.rtc_status = st;
    const uint8_t v[8] = {(uint8_t)(t->year - 2000), t->month, t->day, t->weekday, t->hour, t->minute, t->second,
                          (uint8_t)ok};
    for (int k = 0; k < 8; k++) g_status.rtc[k] = ok || k == 7 ? v[k] : 0;
    return ok;
}

static void put2(int x, int y, int pal, int v) {
    char t[3] = {(char)('0' + v / 10 % 10), (char)('0' + v % 10), 0};
    put(x, y, pal, t);
}

static void clock_screen(void) {
    static const char *const rows[] = {"Year", "Month", "Day", "Hour", "Minute", "Second"};
    static const char *const days[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    rtc_time_t now = {2000, 1, 1, 6, 0, 0, 0}, set = now;
    if (clock_read(&now)) set = now;
    int sel = 0, said = 0;
    for (;;) {
        const int ok = clock_read(&now);
        g_status.screen = SCR_CLOCK;
        g_status.erow = (uint32_t)sel;
        header("Cartridge clock");
        put(1, 2, PAL_DIM, "The cartridge reads");
        if (ok) {
            fmt_u(buf, now.year, 4);
            put(1, 3, PAL_TEXT, buf);
            put(5, 3, PAL_TEXT, "-");
            put2(6, 3, PAL_TEXT, now.month);
            put(8, 3, PAL_TEXT, "-");
            put2(9, 3, PAL_TEXT, now.day);
            put(12, 3, PAL_TEXT, days[now.weekday]);
            put2(17, 3, PAL_TEXT, now.hour);
            put(19, 3, PAL_TEXT, ":");
            put2(20, 3, PAL_TEXT, now.minute);
            put(22, 3, PAL_TEXT, ":");
            put2(23, 3, PAL_TEXT, now.second);
        } else {
            put(1, 3, PAL_WARN, "no date: no clock answered");
        }
        if (ok && (g_status.rtc_status & RTC_STATUS_POWER)) put(1, 4, PAL_WARN, "Its power failed: set it");
        put(1, 6, PAL_DIM, "Set it to");
        const int v[6] = {set.year, set.month, set.day, set.hour, set.minute, set.second};
        for (int r = 0; r < 6; r++) {
            put(1, 7 + r, r == sel ? PAL_SEL : PAL_DIM, rows[r]);
            fmt_u(buf, (uint32_t)v[r], 4);
            putn(10, 7 + r, r == sel ? PAL_SEL : PAL_FIELD, buf, 5);
        }
        put(16, 9, PAL_DIM, days[rtc_weekday(set.year, set.month, set.day)]);
        if (said > 0) put(1, 14, PAL_GOOD, "Written, and read back.");
        if (said < 0) put(1, 14, PAL_WARN, "Written: did not read back.");
        footer("<>:1 LR:10 A:write B:back");
        const int k = wait_key();
        if (k & KEY_B) return;
        if (k & KEY_UP) sel = (sel + 5) % 6;
        if (k & KEY_DOWN) sel = (sel + 1) % 6;
        const int d = (k & KEY_RIGHT ? 1 : 0) - (k & KEY_LEFT ? 1 : 0) + (k & KEY_R ? 10 : 0) - (k & KEY_L ? 10 : 0);
        if (d) {
            static const int lo[6] = {2000, 1, 1, 0, 0, 0}, hi[6] = {2099, 12, 31, 23, 59, 59};
            int w[6] = {set.year, set.month, set.day, set.hour, set.minute, set.second};
            const int span = hi[sel] - lo[sel] + 1;
            w[sel] = lo[sel] + ((w[sel] - lo[sel] + d) % span + span) % span;
            const int dim = rtc_days_in_month(w[0], w[1]);
            if (w[2] > dim) w[2] = dim;
            set.year = (uint16_t)w[0]; set.month = (uint8_t)w[1]; set.day = (uint8_t)w[2];
            set.hour = (uint8_t)w[3]; set.minute = (uint8_t)w[4]; set.second = (uint8_t)w[5];
            said = 0;
        }
        if ((k & KEY_A) && confirm("Set the cartridge's clock?")) {
            rtc_time_t back;
            rtc_set(&s_rtc, &set);
            /* read back: the date set, the seconds at most a few on */
            const int same = clock_read(&back) && back.year == set.year && back.month == set.month &&
                             back.day == set.day && back.hour == set.hour && back.minute == set.minute &&
                             back.second >= set.second && back.second - set.second < 3;
            said = same ? 1 : -1;
            g_status.rtc_set = said;
        }
    }
}

/* PKHeX's Misc editors: roamer, clock, swarm and gift ribbons; the game
 * stats; Trainer Hill, the Blender and trendy words; decorations; paintings;
 * Mystery Gift; the e-Reader berry; the RTC editor's Reset and Berry Fix;
 * and the cartridge's own clock, as RTCread sets it. */
static void misc_screen(void) {
    static const char *const items[] = {"Roamer, clock, swarm", "Records (game stats)",
                                        "Trainer Hill, Blender, words", "Decorations", "Paintings",
                                        "Mystery Gift", "e-Reader berry", "Clock: reset to 0",
                                        "Clock: berry fix", "Cartridge clock"};
    static sfield_t deco[DECOR_SLOTS];
    if (!deco[0].f.name) sav3e_decor_table(deco);
    int sel = 0, k;
    while ((k = choose("Misc", items, 10, SCR_MISCMENU, &sel)) >= 0) {
        if (k == 0) list_screen("Misc", sav3e_misc, sav3e_misc_count, SCR_MISC, 0);
        if (k == 1) list_screen("Records", sav3e_records, sav3e_records_count, SCR_MISC, 0);
        if (k == 2) list_screen("Trainer Hill etc.", sav3e_hill, sav3e_hill_count, SCR_MISC, 0);
        if (k == 3) list_screen("Decorations", deco, DECOR_SLOTS, SCR_MISC, 0);
        if (k == 4) paintings_screen();
        if (k == 5) gifts_screen();
        if (k == 6) eberry_screen();
        /* PKHeX's RTC editor's two buttons (SAV_RTC3: Reset, Berry Fix) */
        if (k == 7 && confirm("Set the clock's times to 0?")) { sav3_clock_reset(&s_save); s_dirty = 1; }
        if (k == 8 && confirm("Run days to at least 734?")) { sav3_clock_berry_fix(&s_save); s_dirty = 1; }
        if (k == 9) clock_screen();
    }
}

/* Mail: the party's 6 and the PC mailbox's 10, as PKHeX's Mailbox editor. */
static void mail_screen(void) {
    int sel = 0;
    for (;;) {
        g_status.screen = SCR_MAIL;
        g_status.erow = (uint32_t)sel;
        header("Mailbox");
        for (int k = 0; k < MAILS; k++) {
            const int on = k == sel;
            const sfield_t ty = sav3_at(&sav3e_mail[13], sav3_mail_base(k)), au = sav3_at(&sav3e_mail[9], sav3_mail_base(k));
            char v[16], a[10];
            const uint32_t t = sav3_get(&s_save, &ty);
            if (t) romdata_item_name(&s_rd, (uint16_t)t, v); else { v[0] = '-'; v[1] = 0; }
            g3_decode(sav3_block(&s_save, &au) + au.f.off, 7, a);
            put(0, 1 + k, on ? PAL_SEL : PAL_DIM, k < 6 ? "Party" : "PC");
            fmt_u(buf, (uint32_t)(k < 6 ? k + 1 : k - 5), 2);
            put(5, 1 + k, on ? PAL_SEL : PAL_DIM, buf);
            putn(8, 1 + k, on ? PAL_SEL : PAL_FIELD, v, 13);
            putn(21, 1 + k, on ? PAL_SEL : PAL_FIELD, t ? a : "", 9);
        }
        footer("A:open  B:back");
        const int k = wait_key();
        if (k & KEY_B) return;
        if (k & KEY_UP) sel = (sel + MAILS - 1) % MAILS;
        if (k & KEY_DOWN) sel = (sel + 1) % MAILS;
        if (k & KEY_A) list_screen(sel < 6 ? "Party mail" : "PC mail", sav3e_mail, sav3e_mail_count, SCR_MISC, sav3_mail_base(sel));
    }
}

/* The Hall of Fame: 50 teams of 6, as PKHeX's Hall of Fame editor. A team,
 * then a member, opens its fields (species, level, nickname, PID, IDs). */
static int hof_name(int e, int m, char *out) {
    const sfield_t sp = sav3_at(&sav3_hof_member[0], (uint32_t)(g3_hof_member(&s_save, e, m) - s_hof));
    const uint32_t x = sav3_get(&s_save, &sp);
    if (x) romdata_species_name(&s_rd, (uint16_t)x, out); else { out[0] = '-'; out[1] = 0; }
    return x != 0;
}

static void hof_team(int e) {
    int sel = 0;
    for (;;) {
        g_status.screen = SCR_HOF;
        g_status.etab = 1;
        g_status.erow = (uint32_t)sel;
        header("Hall of Fame team");
        fmt_u(buf, (uint32_t)e + 1, 1);
        put(19, 0, PAL_TEXT, buf);
        for (int m = 0; m < 6; m++) {
            const int on = m == sel;
            const uint32_t base = (uint32_t)(g3_hof_member(&s_save, e, m) - s_hof);
            const sfield_t lv = sav3_at(&sav3_hof_member[1], base), nk = sav3_at(&sav3_hof_member[2], base);
            char v[16], n[12];
            const int any = hof_name(e, m, v);
            g3_decode(sav3_block(&s_save, &nk) + nk.f.off, 10, n);
            fill(0, 2 + 2 * m, 30, 2, on ? PAL_SEL : PAL_CELL);
            putn(1, 2 + 2 * m, on ? PAL_SEL : PAL_CELL, v, 11);
            if (any) {
                put(13, 2 + 2 * m, on ? PAL_SEL : PAL_CELL, "Lv");
                fmt_u(buf, sav3_get(&s_save, &lv), 1);
                put(15, 2 + 2 * m, on ? PAL_SEL : PAL_CELL, buf);
                putn(19, 2 + 2 * m, on ? PAL_SEL : PAL_CELL, n, 10);
            }
        }
        footer("A:open  B:back");
        const int k = wait_key();
        if (k & KEY_B) return;
        if (k & KEY_UP) sel = (sel + 5) % 6;
        if (k & KEY_DOWN) sel = (sel + 1) % 6;
        if (k & KEY_A)
            list_screen("Hall of Fame member", sav3_hof_member, sav3_hof_member_count, SCR_HOF,
                        (uint32_t)(g3_hof_member(&s_save, e, sel) - s_hof));
    }
}

static void hof_screen(void) {
    if (!s_save.hof) {
        header("Hall of Fame");
        put(1, 6, PAL_WARN, "It could not be read.");
        footer("B: back");
        while (!(wait_key() & (KEY_A | KEY_B))) {}
        return;
    }
    int sel = 0, top = 0;
    for (;;) {
        if (sel < top) top = sel;
        if (sel >= top + 17) top = sel - 16;
        g_status.screen = SCR_HOF;
        g_status.etab = 0;
        g_status.erow = (uint32_t)sel;
        header("Hall of Fame");
        for (int r = 0; r < 17 && top + r < G3_HOF_ENTRIES; r++) {
            const int e = top + r, on = e == sel;
            char v[16];
            fmt_u(buf, (uint32_t)e + 1, 2);
            put(0, 1 + r, on ? PAL_SEL : PAL_DIM, buf);
            hof_name(e, 0, v);
            putn(4, 1 + r, on ? PAL_SEL : PAL_FIELD, v, 11);
            int n = 0;
            for (int m = 0; m < 6; m++) { char t[16]; n += hof_name(e, m, t); }
            if (n) { fmt_u(buf, (uint32_t)n, 1); put(16, 1 + r, on ? PAL_SEL : PAL_FIELD, buf); put(18, 1 + r, on ? PAL_SEL : PAL_FIELD, "in team"); }
        }
        footer("A:open  B:back");
        const int k = wait_key();
        if (k & KEY_B) return;
        if (k & KEY_UP) sel = (sel + G3_HOF_ENTRIES - 1) % G3_HOF_ENTRIES;
        if (k & KEY_DOWN) sel = (sel + 1) % G3_HOF_ENTRIES;
        if (k & KEY_A) hof_team(sel);
    }
}

/* The daycare's two Pokemon, each opened in the editor as a box record. */
static void daycare_screen(void) {
    int sel = 0;
    for (;;) {
        g_status.screen = SCR_DAYCARE;
        g_status.erow = (uint32_t)sel;
        header("Daycare");
        for (int k = 0; k < 2; k++) {
            mon_t m;
            mon_load(&m, sav3_daycare_mon(&s_save, k), 0);
            fill(0, 2 + 5 * k, 30, 4, k == sel ? PAL_SEL : PAL_CELL);
            if (mon_present(&m)) {
                char nm[12];
                name_of(&m, nm);
                show_mon_icon(2 + k, 0, (2 + 5 * k) * 8, &m);
                put(5, 3 + 5 * k, k == sel ? PAL_SEL : PAL_CELL, nm);
                fmt_u(buf, (uint32_t)mon_level_of(&m), 1);
                put(17, 3 + 5 * k, k == sel ? PAL_SEL : PAL_CELL, "Lv");
                put(20, 3 + 5 * k, k == sel ? PAL_SEL : PAL_CELL, buf);
            } else {
                put(5, 3 + 5 * k, k == sel ? PAL_SEL : PAL_CELL, "(empty)");
            }
        }
        footer("A:open  B:back");
        const int k = wait_key();
        if (k & KEY_B) return;
        if (k & (KEY_UP | KEY_DOWN)) sel ^= 1;
        if (k & KEY_A) mon_screen(sav3_daycare_mon(&s_save, sel), 0);
    }
}

/* The Pokeblock case: 40 blocks, colour and the five flavours and feel. */
static void blocks_screen(void) {
    static const char *const cols[7] = {"Col", "Spi", "Dry", "Swe", "Bit", "Sou", "Fee"};
    int sel = 0, top = 0, col = 0;
    for (;;) {
        if (sel < top) top = sel;
        if (sel >= top + 16) top = sel - 15;
        g_status.screen = SCR_BLOCKS;
        g_status.erow = (uint32_t)sel;
        g_status.field = (uint32_t)col;
        header("Pokeblocks");
        for (int c = 0; c < 7; c++) put(3 + 4 * c, 1, c == col ? PAL_TEXT : PAL_DIM, cols[c]);
        for (int r = 0; r < 16 && top + r < POKEBLOCKS; r++) {
            const uint8_t *b = sav3_pokeblock(&s_save, top + r);
            fmt_u(buf, (uint32_t)(top + r + 1), 2);
            put(0, 2 + r, PAL_DIM, buf);
            for (int c = 0; c < 7; c++) {
                fmt_u(buf, b[c], 3);
                putn(3 + 4 * c, 2 + r, top + r == sel && c == col ? PAL_SEL : PAL_FIELD, buf, 4);
            }
        }
        footer("<>:1 A+<>:10 ST:column B:back");
        const int k = wait_key();
        if (k & KEY_B) return;
        if (k & KEY_START) col = (col + 1) % 7;
        if (k & KEY_UP) sel = (sel + POKEBLOCKS - 1) % POKEBLOCKS;
        if (k & KEY_DOWN) sel = (sel + 1) % POKEBLOCKS;
        const int d = step_of(k);
        if (d) { uint8_t *b = sav3_pokeblock(&s_save, sel); b[col] = (uint8_t)(b[col] + d); s_dirty = 1; }
    }
}

/* The Battle Frontier: a tab a facility (L/R), its records and symbols, as
 * PKHeX's Frontier editor. */
static void frontier_screen(void) {
    static const char *const modes[4] = {"Single", "Double", "Multi", "Link"};
    int f = 0, sel = 0, top = 0;
    for (;;) {
        /* the rows: each valid (stat, mode, level), then Silver and Gold */
        int16_t offs[40];
        uint8_t st[4], rm[40], rr[40], rs[40];
        int n = 0;
        const int ns = bf_stats(f, st);
        for (int k = 0; k < ns; k++)
            for (int m = 0; m < bf_modes(f); m++)
                for (int r = 0; r < 2; r++) {
                    offs[n] = (int16_t)bf_offset(f, m, r, st[k]);
                    rm[n] = (uint8_t)m; rr[n] = (uint8_t)r; rs[n] = st[k];
                    n++;
                }
        const int rows = n + 2;
        if (sel >= rows) sel = rows - 1;
        if (sel < top) top = sel;
        if (sel >= top + 16) top = sel - 15;
        g_status.screen = SCR_FRONTIER;
        g_status.etab = (uint32_t)f;
        g_status.erow = (uint32_t)sel;
        cls();
        fill(0, 0, 30, 1, PAL_TABOFF);
        putn(0, 0, PAL_TAB, bf_facility_names[f], 9);
        put(10, 0, PAL_TABOFF, "L/R: facility");
        for (int i = 0; i < 16 && top + i < rows; i++) {
            const int row = top + i, on = row == sel;
            char label[24];
            int k = 0;
            if (row < n) {
                const char *a = modes[rm[row]], *b = rr[row] ? " Open " : " Lv50 ", *c = bf_stat_names[rs[row]];
                while (*a) label[k++] = *a++;
                while (*b) label[k++] = *b++;
                while (*c && k < 22) label[k++] = *c++;
                label[k] = 0;
                fmt_u(buf, sav3_bf_get(&s_save, offs[row]), 5);
            } else {
                const int gold = row == n + 1;
                const char *a = gold ? "Gold symbol" : "Silver symbol";
                while (*a) label[k++] = *a++;
                label[k] = 0;
                buf[0] = 0;
                const char *v = sav3_flag(&s_save, bf_symbol_flag(f, gold)) ? "  Yes" : "   No";
                for (int j = 0; j < 6; j++) buf[j] = v[j];
            }
            putn(0, 2 + i, on ? PAL_SEL : PAL_TEXT, label, 22);
            putn(22, 2 + i, on ? PAL_SEL : PAL_FIELD, buf, 8);
        }
        footer("<>:1 A+<>:10 L/R:facility B");
        const int k = wait_key();
        if (k & KEY_B) return;
        if (k & KEY_R) { f = (f + 1) % BF_FACILITIES; sel = top = 0; continue; }
        if (k & KEY_L) { f = (f + BF_FACILITIES - 1) % BF_FACILITIES; sel = top = 0; continue; }
        if (k & KEY_UP) sel = (sel + rows - 1) % rows;
        if (k & KEY_DOWN) sel = (sel + 1) % rows;
        const int d = step_of(k);
        if (!d) continue;
        if (sel < n) sav3_bf_set(&s_save, offs[sel], (uint16_t)(sav3_bf_get(&s_save, offs[sel]) + d));
        else { const int fl = bf_symbol_flag(f, sel == n + 1); sav3_set_flag(&s_save, fl, !sav3_flag(&s_save, fl)); }
        s_dirty = 1;
    }
}

/* A list's window: keep sel within the rows shown. */
static void scroll(int sel, int *top, int rows) {
    if (sel < *top) *top = sel;
    if (sel >= *top + rows) *top = sel - rows + 1;
}

/* The Pokedex, by National Dex number, as PKHeX's: seen and caught. */
static void dex_screen(void) {
    int sel = 0, top = 0;
    for (;;) {
        scroll(sel, &top, 16);
        g_status.screen = SCR_DEX;
        g_status.erow = (uint32_t)sel;
        header("Pokedex");
        put(22, 1, PAL_DIM, "Seen Got");
        for (int r = 0; r < 16 && top + r < DEX_MAX; r++) {
            const int n = top + r + 1, on = top + r == sel;
            char nm[12];
            fmt_u(buf, (uint32_t)n, 3);
            if (buf[0] == ' ') buf[0] = '0';
            if (buf[1] == ' ') buf[1] = '0';
            putn(0, 2 + r, on ? PAL_SEL : PAL_DIM, buf, 4);
            romdata_species_name(&s_rd, romdata_species_of_national(&s_rd, (uint16_t)n), nm);
            putn(4, 2 + r, on ? PAL_SEL : PAL_TEXT, nm, 18);
            putn(22, 2 + r, on ? PAL_SEL : PAL_FIELD, sav3_dex_seen(&s_save, n) ? " Yes" : "  - ", 5);
            putn(27, 2 + r, on ? PAL_SEL : PAL_FIELD, sav3_dex_caught(&s_save, n) ? "Yes" : " - ", 3);
        }
        footer("A:caught ST:seen <>:page B");
        const int k = wait_key();
        if (k & KEY_B) return;
        if (k & KEY_UP) sel = (sel + DEX_MAX - 1) % DEX_MAX;
        if (k & KEY_DOWN) sel = (sel + 1) % DEX_MAX;
        if (k & KEY_RIGHT) sel = (sel + 16) % DEX_MAX;
        if (k & KEY_LEFT) sel = (sel + DEX_MAX - 16) % DEX_MAX;
        const int n = sel + 1;
        if (k & KEY_A) {                              /* caught implies seen, as in the game */
            const int c = !sav3_dex_caught(&s_save, n);
            sav3_dex_set_caught(&s_save, n, c);
            if (c) sav3_dex_set_seen(&s_save, n, 1);
            s_dirty = 1;
        }
        if (k & KEY_START) { sav3_dex_set_seen(&s_save, n, !sav3_dex_seen(&s_save, n)); s_dirty = 1; }
    }
}

/* The 14 boxes: names and wallpapers, as PKHeX's box layout. */
static void boxes_screen(void) {
    int sel = 0;
    for (;;) {
        g_status.screen = SCR_BOXES;
        g_status.erow = (uint32_t)sel;
        header("Boxes");
        put(16, 1, PAL_DIM, "Wallpaper");
        for (int b = 0; b < G3_BOXES; b++) {
            const int on = b == sel;
            char nm[10];
            g3_decode(g3_box_name(&s_save, b), 8, nm);
            fmt_u(buf, (uint32_t)b + 1, 2);
            putn(0, 2 + b, on ? PAL_SEL : PAL_DIM, buf, 3);
            putn(3, 2 + b, on ? PAL_SEL : PAL_FIELD, nm, 12);
            fmt_u(buf, *sav3_box_wallpaper(&s_save, b), 3);
            putn(16, 2 + b, on ? PAL_SEL : PAL_FIELD, buf, 9);
        }
        footer("A:rename <>:wallpaper B:back");
        const int k = wait_key();
        if (k & KEY_B) return;
        if (k & KEY_UP) sel = (sel + G3_BOXES - 1) % G3_BOXES;
        if (k & KEY_DOWN) sel = (sel + 1) % G3_BOXES;
        const int d = step_of(k);
        if (d) { uint8_t *w = sav3_box_wallpaper(&s_save, sel); *w = (uint8_t)(*w + d); s_dirty = 1; }
        if (k & KEY_A) {
            uint8_t nm[9];
            mem_copy(nm, g3_box_name(&s_save, sel), 9);
            if (name_editor(nm, 8, "Box name")) {
                mem_copy(g3_box_name(&s_save, sel), nm, 8);
                g3_box_name(&s_save, sel)[8] = 0xFF;  /* the end of string the game reads */
                s_dirty = 1;
            }
        }
    }
}

/* Event flags and variables, raw, as PKHeX's Event Flags editor. */
static void events_screen(void) {
    int vars = 0, sel = 0, top = 0;
    for (;;) {
        const int n = vars ? VARS_E : FLAGS_E;
        if (sel >= n) sel = n - 1;
        scroll(sel, &top, 16);
        g_status.screen = SCR_EVENTS;
        g_status.etab = (uint32_t)vars;
        g_status.erow = (uint32_t)sel;
        header(vars ? "Event variables (0x4000+)" : "Event flags");
        for (int r = 0; r < 16 && top + r < n; r++) {
            const int i = top + r, on = i == sel;
            fmt_hex(buf, (uint32_t)(vars ? 0x4000 + i : i), 4);
            putn(1, 2 + r, on ? PAL_SEL : PAL_DIM, buf, 8);
            if (vars) { fmt_u(buf, sav3_var(&s_save, i), 5); putn(10, 2 + r, on ? PAL_SEL : PAL_FIELD, buf, 8); }
            else putn(10, 2 + r, on ? PAL_SEL : PAL_FIELD, sav3_flag(&s_save, i) ? "Set" : " - ", 8);
        }
        footer(vars ? "<>:1 A+<>:16 LR:16 ST:flags" : "A:toggle LR:jump16 ST:vars");
        const int k = wait_key();
        if (k & KEY_B) return;
        if (k & KEY_START) { vars ^= 1; sel = top = 0; continue; }
        if (k & KEY_UP) sel = (sel + n - 1) % n;
        if (k & KEY_DOWN) sel = (sel + 1) % n;
        if (k & KEY_R) sel = (sel + 16) % n;
        if (k & KEY_L) sel = (sel + n - 16) % n;
        if (!vars && (k & KEY_A)) { sav3_set_flag(&s_save, sel, !sav3_flag(&s_save, sel)); s_dirty = 1; }
        if (vars) {
            int d = (k & KEY_RIGHT) ? 1 : (k & KEY_LEFT) ? -1 : 0;
            if (keys_held() & KEY_A) d *= 16;
            if (d) { sav3_set_var(&s_save, sel, (uint16_t)(sav3_var(&s_save, sel) + d)); s_dirty = 1; }
        }
    }
}

static const char *const sav_items[] = {"Trainer info", "Bag", "Pokedex", "Boxes", "Event flags",
                                        "Misc, records, decorations", "Daycare", "Pokeblocks", "Mailbox",
                                        "Battle Frontier", "Hall of Fame",
                                        "Write to cartridge", "Undo all edits"};
#define SAV_ITEMS 13

static void draw_sav(int sel) {
    cls();
    tabs_home(2);
    char t[13];
    for (int k = 0; k < 12; k++) t[k] = (char)ROM[0xA0 + k];
    t[12] = 0;
    uint8_t *sb2 = g3_sb2(&s_save);
    put(1, 2, PAL_DIM, "Game");
    put(9, 2, PAL_TEXT, t);
    put(22, 2, PAL_TEXT, s_code);
    g3_decode(sb2, 7, buf);
    put(1, 3, PAL_DIM, "Trainer");
    put(9, 3, PAL_TEXT, buf);
    put(17, 3, PAL_TEXT, sb2[8] ? "\x81" : "\x80");
    put(1, 4, PAL_DIM, "TID/SID");
    fmt_u(buf, (uint32_t)(sb2[0xA] | sb2[0xB] << 8), 5);
    put(9, 4, PAL_TEXT, buf);
    fmt_u(buf, (uint32_t)(sb2[0xC] | sb2[0xD] << 8), 5);
    put(15, 4, PAL_TEXT, buf);
    put(1, 5, PAL_DIM, "Save");
    put(9, 5, PAL_TEXT, "slot");
    fmt_u(buf, (uint32_t)s_save.slot, 1);
    put(14, 5, PAL_TEXT, buf);
    put(16, 5, PAL_TEXT, "count");
    fmt_u(buf, s_save.counter, 1);
    put(22, 5, PAL_TEXT, buf);
    put(21, 4, PAL_DIM, "fl");
    fmt_hex(buf, g_status.chip_id, 4);
    put(24, 4, PAL_TEXT, buf);
    put(19, 3, s_rd.species_names ? PAL_DIM : PAL_WARN, s_rd.species_names ? "ROM names" : "no names");
    for (int k = 0; k < SAV_ITEMS; k++) putn(1, 6 + k, k == sel ? PAL_SEL : PAL_FIELD, sav_items[k], 28);
    if (!sav3_supported(&s_save)) put(1, 1, PAL_WARN, "The SAV editors: Emerald only");
    footer(s_dirty ? "Edits are not written yet." : "A:choose  SEL:tab");
}

/* What the slot operations need from the cartridge. */
static int env_stats(void *c, uint16_t sp, species_stats_t *o) { (void)c; return romdata_species_stats(&s_rd, sp, o); }
static uint8_t env_pp(void *c, uint16_t mv) { (void)c; return romdata_move_pp(&s_rd, mv); }
static const slot_env_t s_env = {env_stats, env_pp, 0};

/* ---- the file broker (BROKER.md) ------------------------------------------
 * Import and Export are offered only while a broker answers: it is looked
 * for when the editor starts and each time Home's SAV tab opens. */
static xlink_t s_link;
static xfer_t s_xf;
static int s_broker;
static uint16_t s_files;

/* Each round of a transfer: a frame; B cancels. */
static int xfer_tick(void *ctx, uint32_t round) {
    (void)ctx; (void)round;
    vsync();
    return !(keys_poll() & KEY_B);
}

static void broker_probe(void) {
    static int linked;
    uint8_t v;
    if (!s_link.word) {
        s_link.word = link_word;
        xfer_init(&s_xf, &s_link);        /* once: sequence numbers run on across looks */
        s_xf.tick = xfer_tick;
    }
    link_init();
    s_broker = 0;
    s_xf.give_up = 40;
    if (linked)                           /* still linked: just ask */
        s_broker = xfer_hello(&s_xf, &v, &s_files) == XF_OK;
    if (!s_broker) {
        /* 18 words: two whole rounds if the adapter is past its handshake */
        linked = xlink_connect(&s_link, 18);
        if (linked) s_broker = xfer_hello(&s_xf, &v, &s_files) == XF_OK;
    }
    s_xf.give_up = 600;                   /* 10 s without a reply, once it has answered */
    g_status.broker = (uint32_t)s_broker;
}

static void xfer_result(const char *title, int r, const char *good) {
    g_status.last_xfer = r;
    g_status.screen = SCR_LINK;
    header(title);
    if (r == XF_OK) put(1, 6, PAL_GOOD, good);
    else {
        static const char *const why[] = {"", "No such file.", "Too big, or out of range.", "It arrived damaged.",
                                          "The broker was not ready.", "The broker could not save it."};
        put(1, 6, PAL_WARN, r < 0 ? "The link did not answer." : r <= XF_ERR_IO ? why[r] : "The broker refused it.");
        if (r < 0) { s_broker = 0; g_status.broker = 0; put(1, 8, PAL_TEXT, "Open SAV to look again."); }
    }
    footer("A: back");
    while (!(wait_key() & (KEY_A | KEY_B))) {}
}

static void export_mon(slot_t at) {
    mon_t m;
    uint8_t pk[100];
    mon_load(&m, slot_ptr(&s_save, at), slot_is_party(at));
    slot_party_form(&s_env, &m);          /* PKHeX's .pk3: 100 bytes, as it saves them */
    mon_to_pk3(&m, pk);
    /* PKHeX-like: species, PID, .pk3 (letters the font has) */
    char name[40], sp[12];
    int n = 0;
    romdata_species_name(&s_rd, mon_species(&m), sp);
    for (int k = 0; sp[k] && n < 12; k++)
        if ((sp[k] >= 'A' && sp[k] <= 'Z') || (sp[k] >= 'a' && sp[k] <= 'z') || (sp[k] >= '0' && sp[k] <= '9'))
            name[n++] = sp[k];
    name[n++] = ' ';
    fmt_hex(name + n, mon_pid(&m), 8);
    n += 8;
    const char *ext = ".pk3";
    for (int k = 0; k < 5; k++) name[n++] = ext[k];
    g_status.screen = SCR_BUSY;
    header("Export");
    put(1, 4, PAL_TEXT, "Sending");
    put(1, 5, PAL_FIELD, name);
    footer("B: cancel");
    xfer_result("Export", xfer_put(&s_xf, name, pk, 100), "Sent to the broker.");
}

/* START on an empty box slot: a .pk3 from the broker's folder. */
#define IMPORT_MAX 64
static void import_mon(slot_t at) {
    static char names[IMPORT_MAX][29];
    static uint8_t got[IMPORT_MAX];
    uint8_t v;
    g_status.screen = SCR_BUSY;
    header("Import");
    put(1, 4, PAL_TEXT, "Asking the broker...");
    footer("B: cancel");
    int r = xfer_hello(&s_xf, &v, &s_files);
    if (r != XF_OK) { xfer_result("Import", r, ""); return; }
    const int n = s_files < IMPORT_MAX ? s_files : IMPORT_MAX;
    if (n == 0) { xfer_result("Import", XF_ERR_NOFILE, ""); return; }
    mem_set(got, 0, sizeof got);
    int sel = 0;
    for (;;) {
        const int top = sel / 16 * 16;
        g_status.screen = SCR_BUSY;           /* until the page's names are in */
        header("Import a .pk3");
        for (int k = top; k < n && k < top + 16; k++) {
            if (!got[k]) {
                putn(1, 2 + k - top, PAL_DIM, "...", 28);
                vsync();
                r = xfer_name(&s_xf, (uint16_t)k, names[k], 29);
                if (r != XF_OK) { xfer_result("Import", r, ""); return; }
                got[k] = 1;
            }
            putn(1, 2 + k - top, k == sel ? PAL_SEL : PAL_FIELD, names[k], 28);
        }
        footer("A:import  B:back");
        g_status.screen = SCR_IMPORT;
        g_status.erow = (uint32_t)sel;
        const int k = wait_key();
        if (k & KEY_B) return;
        if (k & KEY_UP) sel = (sel + n - 1) % n;
        if (k & KEY_DOWN) sel = (sel + 1) % n;
        if (k & KEY_R) sel = (sel + 16) % n;
        if (k & KEY_L) sel = (sel + n - 16 + n) % n;
        if (!(k & KEY_A)) continue;
        uint8_t file[100];
        uint32_t size = 0;
        g_status.screen = SCR_BUSY;
        header("Import");
        put(1, 4, PAL_TEXT, "Receiving");
        put(1, 5, PAL_FIELD, names[sel]);
        footer("B: cancel");
        r = xfer_get(&s_xf, (uint16_t)sel, file, sizeof file, &size);
        if (r != XF_OK) { xfer_result("Import", r, ""); return; }
        mon_t m;
        if (!mon_from_pk3(&m, file, size)) {
            g_status.last_xfer = XF_ERR_CHECK;
            header("Import");
            put(1, 6, PAL_WARN, "Not a Generation 3 record:");
            put(1, 7, PAL_WARN, "its size or checksum is wrong.");
            footer("A: back");
            while (!(wait_key() & (KEY_A | KEY_B))) {}
            continue;
        }
        if (!confirm("Put this Pokemon here?")) continue;
        mon_store(&m, slot_ptr(&s_save, at));
        s_dirty = 1;
        xfer_result("Import", XF_OK, "In the box: not written yet.");
        return;
    }
}

/* START on a Pokemon: Move, Clone or Delete, as PKHeX's slot menu, and
 * Export while a broker answers. Returns 1 for a move, 2 for a clone (then
 * a slot is picked), 0 otherwise. */
static int slot_menu(slot_t at) {
    static const char *const ops[4] = {"Move", "Clone", "Delete", "Export"};
    const int n = s_broker ? 4 : 3;
    int sel = 0;
    for (;;) {
        fill(0, 17, 30, 2, PAL_HEAD);
        for (int k = 0; k < n; k++) putn(1 + 7 * k, 17, k == sel ? PAL_SEL : PAL_HEAD, ops[k], 6);
        put(1, 18, PAL_HEAD, "A: choose  B: cancel");
        g_status.screen = SCR_SLOTMENU;
        g_status.field = (uint32_t)sel;
        const int k = wait_key();
        if (k & KEY_B) return 0;
        if (k & KEY_RIGHT) sel = (sel + 1) % n;
        if (k & KEY_LEFT) sel = (sel + n - 1) % n;
        if (!(k & KEY_A)) continue;
        if (sel < 2) return sel + 1;
        if (sel == 3) { export_mon(at); return 0; }
        if (confirm("Delete this Pokemon?")) { slot_delete(&s_save, at); s_dirty = 1; }
        return 0;
    }
}

static void home(void) {
    int tab = 0, box = g3_current_box(&s_save), bsel = 0, psel = 0, ssel = 0;
    int held = 0;                                   /* 1 moving, 2 cloning */
    slot_t from = {0, 0, 0};
    for (;;) {
        g_status.screen = SCR_HOME;
        g_status.tab = (uint32_t)tab;
        g_status.box = (uint32_t)box;
        g_status.cursor = (uint32_t)(tab == 0 ? bsel : tab == 1 ? psel : ssel);
        g_status.etab = (uint32_t)held;
        if (tab == 0) draw_box(box, bsel);
        else if (tab == 1) draw_party(psel);
        else draw_sav(ssel);
        if (held) footer(held == 1 ? "MOVE: A:put here  B:cancel" : "CLONE: A:put here  B:cancel");
        const int k = wait_key();
        if (k & KEY_SELECT) {
            tab = (tab + 1) % (held ? 2 : 3);       /* holding: Box and Party */
            if (tab == 2) broker_probe();
            continue;
        }
        const slot_t here = tab == 0 ? (slot_t){SLOT_BOX, (uint8_t)box, (uint8_t)bsel}
                                     : (slot_t){SLOT_PARTY, 0, (uint8_t)psel};
        if (held && tab < 2) {
            if (k & KEY_B) { held = 0; continue; }
            if (k & KEY_A) {
                if (held == 1) slot_move(&s_save, &s_env, from, here);
                else slot_clone(&s_save, &s_env, from, here);
                held = 0;
                s_dirty = 1;
                continue;
            }
        } else if ((k & KEY_START) && tab < 2 && slot_present(&s_save, here)) {
            held = slot_menu(here);
            from = here;
            continue;
        } else if ((k & KEY_START) && tab == 0 && s_broker) {
            import_mon(here);
            continue;
        }
        if (tab == 0) {
            if (k & KEY_R) box = (box + 1) % G3_BOXES;
            if (k & KEY_L) box = (box + G3_BOXES - 1) % G3_BOXES;
            if (k & KEY_RIGHT) bsel = bsel % 6 == 5 ? bsel - 5 : bsel + 1;
            if (k & KEY_LEFT) bsel = bsel % 6 == 0 ? bsel + 5 : bsel - 1;
            if (k & KEY_DOWN) bsel = (bsel + 6) % G3_BOX_SLOTS;
            if (k & KEY_UP) bsel = (bsel + G3_BOX_SLOTS - 6) % G3_BOX_SLOTS;
            if ((k & KEY_A) && !held) mon_screen(g3_box_mon(&s_save, box, bsel), 0);
        } else if (tab == 1) {
            const int n = g3_party_count(&s_save);
            if (k & KEY_RIGHT) psel ^= 1;
            if (k & KEY_LEFT) psel ^= 1;
            if (k & KEY_DOWN) psel = (psel + 2) % 6;
            if (k & KEY_UP) psel = (psel + 4) % 6;
            if ((k & KEY_A) && psel < n && !held) mon_screen(g3_party_mon(&s_save, psel), 1);
        } else {
            if (k & KEY_DOWN) ssel = (ssel + 1) % SAV_ITEMS;
            if (k & KEY_UP) ssel = (ssel + SAV_ITEMS - 1) % SAV_ITEMS;
            const int ok = sav3_supported(&s_save);
            if ((k & KEY_A) && ssel == 0 && ok) trainer_screen();
            if ((k & KEY_A) && ssel == 1 && ok) bag_screen();
            if ((k & KEY_A) && ssel == 2) dex_screen();
            if ((k & KEY_A) && ssel == 3) boxes_screen();
            if ((k & KEY_A) && ssel == 4 && ok) events_screen();
            if ((k & KEY_A) && ssel == 5 && ok) misc_screen();
            if ((k & KEY_A) && ssel == 6 && ok) daycare_screen();
            if ((k & KEY_A) && ssel == 7 && ok) blocks_screen();
            if ((k & KEY_A) && ssel == 8 && ok) mail_screen();
            if ((k & KEY_A) && ssel == 9 && ok) frontier_screen();
            if ((k & KEY_A) && ssel == 10 && ok) hof_screen();
            if ((k & KEY_A) && ssel == 11 && confirm("Write the save to the game?")) write_save();
            if ((k & KEY_A) && ssel == 12 && s_dirty && confirm("Undo every edit?")) load_or_fail();
        }
    }
}

int main(void) {
    mem_set((void *)&g_status, 0, sizeof g_status);   /* outside .bss: not zeroed by crt0 */
    hw_init();
    header("PKHeX GBA");
    put(1, 3, PAL_TEXT, "Reading the cartridge...");
    vsync();
    for (int k = 0; k < 4; k++) s_code[k] = (char)ROM[0xAC + k];
    s_save.game = g3_game_from_code(s_code);
    s_save.data = s_data;
    if (s_save.game == G3_GAME_UNKNOWN)
        fail("Not a Generation 3 Pokemon game.", s_code);
    g_status.chip_id = flash_chip_id();
    if (flash_chip_size(g_status.chip_id) != 0x20000)
        fail("The save chip is not a known", "128 KB flash.");
    g_status.tables = (uint32_t)romdata_find(&s_rd, ROM, ROM_SCAN);
    icons_init();
    load_or_fail();
    broker_probe();
    home();
    return 0;
}
