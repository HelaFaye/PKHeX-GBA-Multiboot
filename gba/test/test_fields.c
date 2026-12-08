/* test_fields.c -- every field of the PK3 table (src/fields.c), one at a time:
 * set on a base record through the field engine, encrypted and stored as a
 * save holds it, loaded back, and read again; no other field may move. With
 * a directory argument it also writes each record there as <n>.pk3 and the
 * value set as expected.tsv, for test/test_fields.py to read through PKHeX.
 *
 *   build/test_fields [dir]
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/fields.h"
#include "../src/g3text.h"
#include "../src/mon.h"

static int fails, checks;
#define CHECK(what, ok) do { checks++; if (!(ok)) { fails++; printf("  FAIL  %s\n", what); } } while (0)

static void base(mon_t *m) {
    memset(m, 0, sizeof *m);
    m->party = 1;
    const uint32_t pid = 0x12345678, otid = 0x9ABCDEF0;
    memcpy(m->b, &pid, 4);
    memcpy(m->b + 4, &otid, 4);
    const char *nick = "PIKA", *ot = "ASH";
    for (int k = 0; k < 10; k++) m->b[8 + k] = k < 4 ? g3_from_font((uint8_t)nick[k]) : 0xFF;
    for (int k = 0; k < 7; k++) m->b[0x14 + k] = k < 3 ? g3_from_font((uint8_t)ot[k]) : 0xFF;
    m->b[0x12] = 2;                         /* English */
    m->b[0x13] = 2;                         /* has species */
    m->b[0x20] = 25;                        /* species */
    m->b[0x24] = 135;                       /* exp */
    m->b[0x2C] = 1; m->b[0x34] = 35;        /* Pound, 35 PP */
    m->b[0x54] = 5;                         /* level */
}

/* A value for a field: something not the base's, within its width, and
 * not all ones or zeros where that could hide a misplaced bit. */
static uint32_t value_for(const field_t *f, int i) {
    const uint32_t max = field_max(f);
    if (f->kind == FK_BOOL) return 1;
    if (max <= 7) return max;
    return (0x5A3C96E1u ^ (uint32_t)i * 0x9E3779B9u) & max ? (0x5A3C96E1u ^ (uint32_t)i * 0x9E3779B9u) & max : 1;
}

int main(int argc, char **argv) {
    const char *dir = argc > 1 ? argv[1] : NULL;
    FILE *exp = NULL;
    if (dir) {
        char p[512];
        snprintf(p, sizeof p, "%s/expected.tsv", dir);
        exp = fopen(p, "w");
        if (!exp) { printf("cannot write %s\n", p); return 2; }
    }
    printf("PK3 fields: %d\n", pk3_fields_count);
    for (int i = 0; i < pk3_fields_count; i++) {
        const field_t *f = &pk3_fields[i];
        if (f->kind == FK_NATURE) continue;           /* derived from the PID, not stored */
        mon_t m, before;
        base(&m);
        before = m;
        uint32_t v = 0;
        char text[16] = {0};
        if (f->kind == FK_TEXT) {
            const char *s = f->size == 10 ? "PKHEXGBA" : "TRAINER";
            const int len = (int)strlen(s);
            for (int k = 0; k < f->size; k++) m.b[f->off + k] = k < len ? g3_from_font((uint8_t)s[k]) : 0xFF;
            snprintf(text, sizeof text, "%s", s);
        } else {
            v = value_for(f, i);
            field_set(f, m.b, v);
        }
        uint8_t raw[100];
        mon_store(&m, raw);
        mon_t back;
        mon_load(&back, raw, 1);
        char msg[160];
        if (f->kind != FK_TEXT) {
            snprintf(msg, sizeof msg, "%-18s set %#x, reads %#x after store and load", f->name, v, field_get(f, back.b));
            CHECK(msg, field_get(f, back.b) == v && back.checksum_ok);
        }
        /* nothing else moved: every other field as in the base (or as this
         * one's bits make it, for fields sharing bits) */
        int others = 1;
        for (int j = 0; j < pk3_fields_count; j++) {
            const field_t *g = &pk3_fields[j];
            if (j == i || g->kind == FK_NATURE || g->kind == FK_TEXT) continue;
            const int overlap = g->off < f->off + f->size && f->off < g->off + g->size &&
                                !(f->bits && g->bits && (g->shift >= f->shift + f->bits || f->shift >= g->shift + g->bits));
            if (overlap && !(f->kind == FK_TEXT)) {
                /* fields over the same bits as this one (PID, flags): skip */
                if (!(g->bits && f->bits)) continue;
            }
            if (field_get(g, back.b) != field_get(g, before.b) &&
                !(g->off == f->off && !g->bits) && !(f->off == 0 && g->off == 0)) {
                others = 0;
                printf("      %s moved %s: %#x -> %#x\n", f->name, g->name, field_get(g, before.b), field_get(g, back.b));
            }
        }
        snprintf(msg, sizeof msg, "%-18s leaves every other field where it was", f->name);
        CHECK(msg, others);
        if (dir) {
            char p[512];
            snprintf(p, sizeof p, "%s/%02d.pk3", dir, i);
            FILE *o = fopen(p, "wb");
            fwrite(raw, 1, 100, o);
            fclose(o);
            /* and as the editor exports it (mon_to_pk3): PKHeX's .pk3 */
            mon_t e;
            uint8_t file[100];
            mon_load(&e, raw, 1);
            mon_to_pk3(&e, file);
            snprintf(p, sizeof p, "%s/%02d.file.pk3", dir, i);
            o = fopen(p, "wb");
            fwrite(file, 1, 100, o);
            fclose(o);
            if (f->kind == FK_TEXT) fprintf(exp, "%02d\t%s\ttext\t%s\n", i, f->name, text);
            else fprintf(exp, "%02d\t%s\tnum\t%u\n", i, f->name, v);
        }
    }
    if (exp) fclose(exp);
    printf("test_fields: %d checks, %s\n", checks, fails ? "FAILED" : "all passed");
    return fails != 0;
}
