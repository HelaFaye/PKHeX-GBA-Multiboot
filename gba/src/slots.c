/* slots.c -- see slots.h. */
#include "slots.h"
#include "edit.h"
#include "mem.h"

static int is_mail(uint16_t item) { return item >= 121 && item <= 132; }

uint8_t *slot_ptr(g3_save_t *s, slot_t at) {
    switch (at.kind) {
    case SLOT_PARTY: return g3_party_mon(s, at.idx);
    case SLOT_DAYCARE: return g3_sb1(s) + 0x3030 + 0x8C * at.idx;
    default: return g3_box_mon(s, at.box, at.idx);
    }
}

int slot_is_party(slot_t at) { return at.kind == SLOT_PARTY; }

static uint8_t *party_count(g3_save_t *s) { return g3_party_mon(s, 0) - 4; }

int slot_present(g3_save_t *s, slot_t at) {
    if (at.kind == SLOT_PARTY && at.idx >= g3_party_count(s)) return 0;
    mon_t m;
    mon_load(&m, slot_ptr(s, at), at.kind == SLOT_PARTY);
    return mon_present(&m);
}

static void load(g3_save_t *s, slot_t at, mon_t *m) { mon_load(m, slot_ptr(s, at), at.kind == SLOT_PARTY); }

void slot_party_form(const slot_env_t *env, mon_t *m) {
    if (m->party) return;
    m->party = 1;
    mem_set(m->b + 80, 0, 20);
    species_stats_t sp;
    if (env->stats(env->ctx, mon_species(m), &sp)) {
        uint8_t iv[6], ev[6];
        for (int k = 0; k < 6; k++) { iv[k] = mon_iv(m, k); ev[k] = mon_ev(m, k); }
        uint16_t st[6];
        const int level = edit_level(m, &sp);
        growth_stats(&sp, mon_species(m), level, mon_nature(m), iv, ev, st);
        mon_set_party_stats(m, (uint8_t)level, st, st[0]);   /* HP full, no status */
    }
    if (!is_mail(mon_item(m))) m->b[85] = 0xFF;   /* no mail */
}

/* Write m into at, in at's format; a party slot past the end is the end. */
static void put(g3_save_t *s, const slot_env_t *env, slot_t at, mon_t m) {
    if (at.kind == SLOT_PARTY) {
        const int n = g3_party_count(s);
        if (at.idx >= n) at.idx = (uint8_t)n;
        if (at.idx >= 6) return;
        if (!m.party) slot_party_form(env, &m);      /* from a box: a party record */
        else if (!is_mail(mon_item(&m))) m.b[85] = 0xFF;   /* no mail */
        mon_store(&m, slot_ptr(s, at));
        if (at.idx >= n) *party_count(s) = (uint8_t)(n + 1);
    } else {
        m.party = 0;
        m.b[85] = 0;
        for (int k = 0; k < 4; k++) {                /* Gen 3 restores PP on deposit */
            const uint16_t mv = mon_move(&m, k);
            const int ups = mon_pp_bonuses(&m) >> (2 * k) & 3;
            if (mv) m.b[32 + 12 + 8 + k] = (uint8_t)(env->move_pp(env->ctx, mv) * (5 + ups) / 5);
        }
        mon_store(&m, slot_ptr(s, at));
    }
}

void slot_delete(g3_save_t *s, slot_t at) {
    if (at.kind != SLOT_PARTY) {
        mem_set(slot_ptr(s, at), 0, G3_MON_BOX);
        return;
    }
    const int n = g3_party_count(s);
    if (at.idx >= n) return;
    for (int k = at.idx + 1; k < n; k++)              /* verbatim, as PKHeX moves them */
        mem_copy(g3_party_mon(s, k - 1), g3_party_mon(s, k), G3_MON_PARTY);
    mem_set(g3_party_mon(s, n - 1), 0, G3_MON_PARTY);
    *party_count(s) = (uint8_t)(n - 1);
}

int slot_clone(g3_save_t *s, const slot_env_t *env, slot_t from, slot_t to) {
    if (!slot_present(s, from)) return -1;
    mon_t a;
    load(s, from, &a);
    put(s, env, to, a);
    return 0;
}

int slot_move(g3_save_t *s, const slot_env_t *env, slot_t from, slot_t to) {
    if (!slot_present(s, from)) return -1;
    if (from.kind == to.kind && from.box == to.box && from.idx == to.idx) return 0;
    mon_t a, b;
    load(s, from, &a);
    const int other = slot_present(s, to);
    if (other) load(s, to, &b);
    if (other) {
        put(s, env, to, a);
        put(s, env, from, b);
        return 0;
    }
    /* into an empty slot: put it there, then take it out of where it was. A
     * party to the party end moves within the party: take it out first. */
    if (from.kind == SLOT_PARTY && to.kind == SLOT_PARTY) {
        slot_delete(s, from);
        to.idx = (uint8_t)g3_party_count(s);
        put(s, env, to, a);
        return 0;
    }
    put(s, env, to, a);
    slot_delete(s, from);
    return 0;
}
