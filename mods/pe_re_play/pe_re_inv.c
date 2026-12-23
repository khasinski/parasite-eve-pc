#include "pe_re_inv.h"

#include <stdio.h>
#include <string.h>

static void say_msg(char *say, size_t n, const char *msg) {
    if (say && n) snprintf(say, n, "%s", msg ? msg : "");
}

static int rule_width(const PeReItemRules *rules, uint16_t item) {
    const int w = rules && rules->slot_width ? rules->slot_width(item) : 1;
    return w > 1 ? 2 : w == 1;
}

static int rule_box_max(const PeReItemRules *rules) {
    const int cap = rules && rules->box_slots > 0 ? rules->box_slots : PE_RE_BOX_MAX;
    return cap > PE_RE_BOX_MAX ? PE_RE_BOX_MAX : cap;
}

static int stacks_pair(uint16_t a, uint16_t b) {
    return a > 1 || b > 1;
}

static void drop_held(PeReHeld *list, int *count, int idx) {
    for (int i = idx + 1; i < *count; i++) list[i - 1] = list[i];
    (*count)--;
}

static int ref_valid(const PeReInvState *st, PeReInvRef ref, PeReInvSource expected) {
    return st && st->session_generation != 0 &&
           ref.session_generation == st->session_generation &&
           ref.revision == st->revision &&
           ref.source == expected;
}

void pe_re_inv_reset(PeReInvState *st) {
    if (!st) return;
    st->session_generation++;
    if (st->session_generation == 0) st->session_generation = 1;
    st->revision = 1;
}

void pe_re_inv_touch(PeReInvState *st) {
    if (!st) return;
    if (st->session_generation == 0) st->session_generation = 1;
    st->revision++;
    if (st->revision == 0) st->revision = 1;
}

int pe_re_inv_slots_used(const PeReProgress *p, const PeReItemRules *rules) {
    if (!p) return 0;
    int used = 0;
    for (int i = 0; i < p->held; i++) used += rule_width(rules, p->pocket[i].item);
    return used;
}

int pe_re_inv_slots_max(const PeReProgress *p, unsigned player, const PeReItemRules *rules) {
    if (!rules || !rules->pocket_slots) return pe_re_pocket_capacity(p);   /* the progress's own, as pickups count */
    const int cap = rules->pocket_slots(p, player);
    return cap > 0 && cap <= PE_RE_POCKET_MAX ? cap : PE_RE_POCKET_SLOTS;
}

static int pocket_can_fit(const PeReProgress *p, unsigned player, const PeReItemRules *rules,
                          uint16_t item, uint16_t count) {
    for (int i = 0; i < p->held; i++)
        if (p->pocket[i].item == item && stacks_pair(p->pocket[i].count, count))
            return 1;
    if (p->held >= PE_RE_POCKET_MAX) return 0;
    return pe_re_inv_slots_used(p, rules) + rule_width(rules, item) <= pe_re_inv_slots_max(p, player, rules);
}

static int pocket_give_with_rules(PeReProgress *p, unsigned player, const PeReItemRules *rules,
                                  uint16_t item, uint16_t count) {
    if (!pocket_can_fit(p, player, rules, item, count)) return -1;
    for (int i = 0; i < p->held; i++) {
        if (p->pocket[i].item == item && stacks_pair(p->pocket[i].count, count)) {
            const uint32_t sum = (uint32_t)p->pocket[i].count + count;
            p->pocket[i].count = (uint16_t)(sum > 0xFFFFu ? 0xFFFFu : sum);
            return 0;
        }
    }
    p->pocket[p->held++] = (PeReHeld){item, count};
    return 0;
}

static int box_can_fit(const PeReProgress *p, const PeReItemRules *rules, uint16_t item, uint16_t count) {
    for (int i = 0; i < p->boxed; i++)
        if (p->box[i].item == item && stacks_pair(p->box[i].count, count)) return 1;
    return pe_re_box_total_used(p) < rule_box_max(rules);
}

static const PeReCombineRecipe *weapon_recipe(const PeReItemRules *rules, uint16_t part, uint16_t weapon) {
    return rules && rules->weapon_recipe && part && weapon ? rules->weapon_recipe(part, weapon) : NULL;
}

int pe_re_inv_part_fits(const PeReSession *s, const PeReItemRules *rules, uint16_t part) {
    if (!s || !s->weapon_upgrade) return 0;
    for (int i = 0; i < PE_RE_OWNED_WEAPONS; i++) {
        const PeReOwnedWeapon *w = &s->progress.weapons[i];
        if (w->item && !w->stored && weapon_recipe(rules, part, w->item)) return 1;
    }
    return 0;
}

static int has_combine_partner(const PeReSession *s, const PeReItemRules *rules, int slot) {
    const PeReProgress *p = &s->progress;
    if (slot < 0 || slot >= p->held) return 0;
    if (pe_re_inv_part_fits(s, rules, p->pocket[slot].item)) return 1;
    if (!rules || !rules->combine_recipe) return 0;
    const uint16_t a = p->pocket[slot].item;
    for (int i = 0; i < p->held; i++) {
        if (i == slot) continue;
        if (rules->combine_recipe(a, p->pocket[i].item)) return 1;
    }
    return 0;
}

int pe_re_inv_list_pocket(const PeReInvState *st, const PeReSession *s, const PeReItemRules *rules,
                          PeReInvEntry *out, int max) {
    if (!st || !s) return 0;
    const PeReProgress *p = &s->progress;
    const int total = p->held;
    const int limit = out && max > 0 ? (total < max ? total : max) : 0;
    for (int i = 0; i < limit; i++) {
        const PeReHeld *h = &p->pocket[i];
        PeReInvEntry *e = &out[i];
        memset(e, 0, sizeof *e);
        e->ref = (PeReInvRef){st->session_generation, st->revision, PE_RE_INV_POCKET, (uint32_t)i};
        e->item = h->item;
        e->count = h->count;
        e->unlimited = rules && rules->is_unlimited ? (uint8_t)(rules->is_unlimited(h->item, h->count) != 0) : 0;
        e->width = (uint8_t)rule_width(rules, h->item);
        e->category = rules && rules->category ? (uint8_t)rules->category(h->item) : (uint8_t)PE_RE_CAT_MISC;
        e->can_use = 1;
        e->can_combine = (uint8_t)has_combine_partner(s, rules, i);
        e->can_store = (uint8_t)((!rules || !rules->can_store_in_box || rules->can_store_in_box(h->item)) &&
                                 box_can_fit(p, rules, h->item, h->count));
        pe_re_item_name(s->items, h->item, e->name, sizeof e->name);
    }
    return total;
}

int pe_re_inv_list_box(const PeReInvState *st, const PeReSession *s, const PeReItemRules *rules,
                       PeReInvEntry *out, int max) {
    if (!st || !s) return 0;
    const PeReProgress *p = &s->progress;
    int total = 0;
    for (int i = 0; i < p->boxed; i++) {
        if (out && total < max) {
            const PeReHeld *h = &p->box[i];
            PeReInvEntry *e = &out[total];
            memset(e, 0, sizeof *e);
            e->ref = (PeReInvRef){st->session_generation, st->revision, PE_RE_INV_BOX, (uint32_t)i};
            e->item = h->item;
            e->count = h->count;
            e->unlimited = rules && rules->is_unlimited ? (uint8_t)(rules->is_unlimited(h->item, h->count) != 0) : 0;
            e->width = (uint8_t)rule_width(rules, h->item);
            e->category = rules && rules->category ? (uint8_t)rules->category(h->item) : (uint8_t)PE_RE_CAT_MISC;
            e->can_withdraw = (uint8_t)(pocket_can_fit(p, s->player, rules, h->item, h->count) ||
                                        (e->category == PE_RE_CAT_WEAPON && s->pickup_weapon != NULL));
            pe_re_item_name(s->items, h->item, e->name, sizeof e->name);
        }
        total++;
    }
    /* Stored guest weapons (Phase D): preserve exact loaded rounds and selected ammo_item. */
    for (int i = 0; i < PE_RE_OWNED_WEAPONS; i++) {
        const PeReOwnedWeapon *w = &p->weapons[i];
        if (!w->item || !w->stored) continue;
        if (out && total < max) {
            PeReInvEntry *e = &out[total];
            memset(e, 0, sizeof *e);
            e->ref = (PeReInvRef){st->session_generation, st->revision, PE_RE_INV_GUEST_WEAPON, (uint32_t)i};
            e->item = w->item;
            e->count = w->loaded;
            e->ammo_item = w->ammo_item;
            e->unlimited = rules && rules->is_unlimited ? (uint8_t)(rules->is_unlimited(w->item, w->loaded) != 0) : 0;
            e->width = (uint8_t)rule_width(rules, w->item);
            e->category = PE_RE_CAT_WEAPON;
            e->can_withdraw = (uint8_t)(s->weapon_withdraw != NULL);
            pe_re_item_name(s->items, w->item, e->name, sizeof e->name);
        }
        total++;
    }
    return total;
}

int pe_re_inv_list_weapons(const PeReInvState *st, const PeReSession *s, const PeReItemRules *rules,
                           PeReInvEntry *out, int max) {
    if (!st || !s) return 0;
    const PeReProgress *p = &s->progress;
    const int box_has_room = pe_re_box_total_used(p) < rule_box_max(rules);
    int total = 0;
    for (int i = 0; i < PE_RE_OWNED_WEAPONS; i++) {
        const PeReOwnedWeapon *w = &p->weapons[i];
        if (!w->item || w->stored) continue;
        if (out && total < max) {
            PeReInvEntry *e = &out[total];
            memset(e, 0, sizeof *e);
            e->ref = (PeReInvRef){st->session_generation, st->revision, PE_RE_INV_GUEST_WEAPON, (uint32_t)i};
            e->item = w->item;
            e->count = w->loaded;
            e->ammo_item = w->ammo_item;
            e->unlimited = rules && rules->is_unlimited ? (uint8_t)(rules->is_unlimited(w->item, w->loaded) != 0) : 0;
            e->width = (uint8_t)rule_width(rules, w->item);
            e->equipped = (uint8_t)(p->equipped_weapon == w->item);
            e->category = PE_RE_CAT_WEAPON;
            e->can_store = (uint8_t)(s->weapon_store != NULL && box_has_room);
            pe_re_item_name(s->items, w->item, e->name, sizeof e->name);
        }
        total++;
    }
    return total;
}

PeReInvResult pe_re_inv_put_box(PeReInvState *st, PeReSession *s, const PeReItemRules *rules,
                                PeReInvRef ref, char *say, size_t n) {
    say_msg(say, n, "");
    if (!st || !s) return PE_RE_INV_FAILED;
    PeReProgress *p = &s->progress;
    if (ref.source == PE_RE_INV_GUEST_WEAPON) {
        if (!ref_valid(st, ref, PE_RE_INV_GUEST_WEAPON)) return PE_RE_INV_STALE;
        if (ref.entry_key >= PE_RE_OWNED_WEAPONS) return PE_RE_INV_STALE;
        const PeReOwnedWeapon *w = &p->weapons[ref.entry_key];
        if (!w->item || w->stored) return PE_RE_INV_STALE;
        if (!s->weapon_store) {
            say_msg(say, n, "Weapon storage isn't supported in this host.");
            return PE_RE_INV_UNAVAILABLE;
        }
        if (pe_re_box_total_used(p) >= rule_box_max(rules)) {
            say_msg(say, n, "The item box is full.");
            return PE_RE_INV_FULL;
        }
        const char *gid = s->game && s->game->game ? s->game->game : (rules && rules->game ? rules->game : "");
        if (!s->weapon_store(gid, w->item, say, n)) {
            if (say && n && !say[0]) say_msg(say, n, "You can't store that weapon right now.");
            return PE_RE_INV_FAILED;
        }
        pe_re_inv_touch(st);
        return PE_RE_INV_OK;
    }
    if (!ref_valid(st, ref, PE_RE_INV_POCKET)) return PE_RE_INV_STALE;
    if (ref.entry_key >= (uint32_t)p->held) return PE_RE_INV_STALE;
    const int idx = (int)ref.entry_key;
    const PeReHeld h = p->pocket[idx];
    if (rules && rules->can_store_in_box && !rules->can_store_in_box(h.item)) {
        say_msg(say, n, "You can't store that in the item box.");
        return PE_RE_INV_INCOMPATIBLE;
    }
    if (!box_can_fit(p, rules, h.item, h.count)) {
        say_msg(say, n, "The item box is full.");
        return PE_RE_INV_FULL;
    }
    /* Commit atomically: preflight already verified destination space. */
    int k = 0;
    while (k < p->boxed && !(p->box[k].item == h.item && stacks_pair(p->box[k].count, h.count))) k++;
    if (k == p->boxed) p->box[p->boxed++] = h;
    else {
        const uint32_t sum = (uint32_t)p->box[k].count + h.count;
        p->box[k].count = (uint16_t)(sum > 0xFFFFu ? 0xFFFFu : sum);
    }
    drop_held(p->pocket, &p->held, idx);
    pe_re_inv_touch(st);
    return PE_RE_INV_OK;
}

PeReInvResult pe_re_inv_take_box(PeReInvState *st, PeReSession *s, const PeReItemRules *rules,
                                 PeReInvRef ref, char *say, size_t n) {
    say_msg(say, n, "");
    if (!st || !s) return PE_RE_INV_FAILED;
    PeReProgress *p = &s->progress;
    if (ref.source == PE_RE_INV_GUEST_WEAPON) {
        if (!ref_valid(st, ref, PE_RE_INV_GUEST_WEAPON)) return PE_RE_INV_STALE;
        if (ref.entry_key >= PE_RE_OWNED_WEAPONS) return PE_RE_INV_STALE;
        const PeReOwnedWeapon *w = &p->weapons[ref.entry_key];
        if (!w->item || !w->stored) return PE_RE_INV_STALE;
        if (!s->weapon_withdraw) {
            say_msg(say, n, "Weapon withdrawal isn't supported in this host.");
            return PE_RE_INV_UNAVAILABLE;
        }
        const char *gid = s->game && s->game->game ? s->game->game : (rules && rules->game ? rules->game : "");
        if (!s->weapon_withdraw(gid, w->item, say, n)) {
            if (say && n && !say[0]) say_msg(say, n, "You can't withdraw that weapon right now.");
            return PE_RE_INV_FAILED;
        }
        pe_re_inv_touch(st);
        return PE_RE_INV_OK;
    }
    if (!ref_valid(st, ref, PE_RE_INV_BOX)) return PE_RE_INV_STALE;
    if (ref.entry_key >= (uint32_t)p->boxed) return PE_RE_INV_STALE;
    const int idx = (int)ref.entry_key;
    const PeReHeld h = p->box[idx];
    const char *game = s->game ? s->game->game : (rules ? rules->game : NULL);

    /* If the host weapon router handles this item, let it grant before removing from the box. */
    if (s->pickup_weapon) {
        const int routed = s->pickup_weapon(game, h.item, h.count);
        if (routed < 0) {
            say_msg(say, n, "You can't carry any more.");
            return PE_RE_INV_FULL;
        }
        if (routed > 0) {
            drop_held(p->box, &p->boxed, idx);
            pe_re_inv_touch(st);
            return PE_RE_INV_OK;
        }
    }
    if (pocket_give_with_rules(p, s->player, rules, h.item, h.count) != 0) {
        say_msg(say, n, "You can't carry any more.");
        return PE_RE_INV_FULL;
    }
    drop_held(p->box, &p->boxed, idx);
    pe_re_inv_touch(st);
    return PE_RE_INV_OK;
}

PeReInvResult pe_re_inv_combine(PeReInvState *st, PeReSession *s, const PeReItemRules *rules,
                                PeReInvRef ref_a, PeReInvRef ref_b,
                                uint16_t *out_made, char *say, size_t n) {
    if (out_made) *out_made = 0;
    say_msg(say, n, "");
    if (!st || !s || !rules || !rules->combine_recipe) return PE_RE_INV_UNAVAILABLE;
    if (!ref_valid(st, ref_a, PE_RE_INV_POCKET) || !ref_valid(st, ref_b, PE_RE_INV_POCKET))
        return PE_RE_INV_STALE;
    PeReProgress *p = &s->progress;
    if (ref_a.entry_key >= (uint32_t)p->held || ref_b.entry_key >= (uint32_t)p->held)
        return PE_RE_INV_STALE;
    if (ref_a.entry_key == ref_b.entry_key) {
        say_msg(say, n, "Those can't be combined.");
        return PE_RE_INV_INCOMPATIBLE;
    }
    const int ia = (int)ref_a.entry_key, ib = (int)ref_b.entry_key;
    const PeReHeld ha = p->pocket[ia], hb = p->pocket[ib];
    const PeReCombineRecipe *r = rules->combine_recipe(ha.item, hb.item);
    if (!r) {
        say_msg(say, n, "Those can't be combined.");
        return PE_RE_INV_INCOMPATIBLE;
    }
    const int swapped = (r->item_a != ha.item);
    const uint16_t need_a = swapped ? (r->qty_b ? r->qty_b : 1) : (r->qty_a ? r->qty_a : 1);
    const uint16_t need_b = swapped ? (r->qty_a ? r->qty_a : 1) : (r->qty_b ? r->qty_b : 1);
    const uint16_t prod_qty = r->result_qty ? r->result_qty : 1;
    const uint16_t have_a = ha.count ? ha.count : 1;
    const uint16_t have_b = hb.count ? hb.count : 1;
    if (have_a < need_a || have_b < need_b) {
        say_msg(say, n, "Not enough to combine.");
        return PE_RE_INV_INCOMPATIBLE;
    }

    /* Preflight logical slot usage after consuming ingredients and adding result. */
    const int drop_a = (have_a == need_a);
    const int drop_b = (have_b == need_b);
    int used_after = pe_re_inv_slots_used(p, rules);
    if (drop_a) used_after -= rule_width(rules, ha.item);
    if (drop_b) used_after -= rule_width(rules, hb.item);
    int stacks_into_existing = 0;
    for (int i = 0; i < p->held; i++) {
        if ((i == ia && drop_a) || (i == ib && drop_b)) continue;
        if (p->pocket[i].item == r->result && stacks_pair(p->pocket[i].count, prod_qty)) {
            stacks_into_existing = 1;
            break;
        }
    }
    const int new_slots = stacks_into_existing ? 0 : rule_width(rules, r->result);
    if (used_after + new_slots > pe_re_inv_slots_max(p, s->player, rules)) {
        say_msg(say, n, "You can't carry any more.");
        return PE_RE_INV_FULL;
    }

    /* Commit: remove higher index first so lower index remains valid. */
    const int hi = ia > ib ? ia : ib, lo = ia > ib ? ib : ia;
    const int drop_hi = (hi == ia) ? drop_a : drop_b;
    const int drop_lo = (lo == ia) ? drop_a : drop_b;
    const uint16_t need_hi = (hi == ia) ? need_a : need_b;
    const uint16_t need_lo = (lo == ia) ? need_a : need_b;
    if (drop_hi) drop_held(p->pocket, &p->held, hi);
    else p->pocket[hi].count = (uint16_t)(p->pocket[hi].count - need_hi);
    if (drop_lo) drop_held(p->pocket, &p->held, lo);
    else p->pocket[lo].count = (uint16_t)(p->pocket[lo].count - need_lo);

    pocket_give_with_rules(p, s->player, rules, r->result, prod_qty);
    pe_re_inv_touch(st);
    if (out_made) *out_made = r->result;
    char name[48];
    pe_re_item_name(s->items, r->result, name, sizeof name);
    if (say && n) snprintf(say, n, "Combined: the %s.", name);
    return PE_RE_INV_OK;
}

PeReInvResult pe_re_inv_use(PeReInvState *st, PeReSession *s, const PeReItemRules *rules,
                            PeReInvRef ref, char *say, size_t n) {
    say_msg(say, n, "");
    if (!st || !s) return PE_RE_INV_FAILED;
    if (!ref_valid(st, ref, PE_RE_INV_POCKET)) return PE_RE_INV_STALE;
    PeReProgress *p = &s->progress;
    if (ref.entry_key >= (uint32_t)p->held) return PE_RE_INV_STALE;
    const int idx = (int)ref.entry_key;
    const uint16_t item = p->pocket[idx].item;
    char name[48];
    pe_re_item_name(s->items, item, name, sizeof name);

    /* Room script puzzle/key use takes priority when FG_USE is armed for this item. */
    if (pe_re_flag(&p->flags, PE_RE_FG_USE, item)) {
        p->flags.work[PE_RE_WORK_USE_ID] = (int16_t)item;
        s->uses++;
        pe_re_inv_touch(st);
        if (say && n) snprintf(say, n, "Used the %s.", name);
        return PE_RE_INV_OK;
    }

    /* Field recovery item (e.g. Green/Blue/Mixed Herb, First Aid Spray). */
    PeReHealSpec heal = {0};
    if (rules && rules->heal_spec && rules->heal_spec(item, &heal) && heal.usable_in_field) {
        if (s->recover) {
            const int rc = s->recover(heal.heal_pct, heal.cure_poison, 0, say, n);
            if (rc == 0) {
                if (say && n && !say[0]) snprintf(say, n, "You don't need the %s right now.", name);
                return PE_RE_INV_NO_EFFECT;
            }
            if (rc < 0) {
                if (say && n && !say[0]) say_msg(say, n, "Recovery is unavailable right now.");
                return PE_RE_INV_FAILED;
            }
        } else if (s->heal) {
            s->heal();
        } else {
            say_msg(say, n, "Recovery is unavailable right now.");
            return PE_RE_INV_UNAVAILABLE;
        }
        if (p->pocket[idx].count > 1) p->pocket[idx].count--;
        else drop_held(p->pocket, &p->held, idx);
        pe_re_inv_touch(st);
        if (say && n && !say[0]) snprintf(say, n, "Used the %s.", name);
        return PE_RE_INV_OK;
    }

    if (say && n) snprintf(say, n, "You can't use the %s here.", name);
    return PE_RE_INV_NO_EFFECT;
}

int pe_re_inv_list_battle_recovery(const PeReInvState *st, const PeReSession *s,
                                   const PeReItemRules *rules, PeReInvEntry *out, int max) {
    if (!st || !s || !rules || !rules->heal_spec) return 0;
    const PeReProgress *p = &s->progress;
    int total = 0;
    for (int i = 0; i < p->held; i++) {
        const PeReHeld *h = &p->pocket[i];
        PeReHealSpec spec = {0};
        if (!rules->heal_spec(h->item, &spec) || !spec.usable_in_battle) continue;
        if (out && total < max) {
            PeReInvEntry *e = &out[total];
            memset(e, 0, sizeof *e);
            e->ref = (PeReInvRef){st->session_generation, st->revision, PE_RE_INV_POCKET, (uint32_t)i};
            e->item = h->item;
            e->count = h->count;
            e->width = (uint8_t)rule_width(rules, h->item);
            e->category = PE_RE_CAT_RECOVERY;
            e->can_use = (uint8_t)(s->recover != NULL);
            pe_re_item_name(s->items, h->item, e->name, sizeof e->name);
        }
        total++;
    }
    return total;
}

PeReInvResult pe_re_inv_use_battle(PeReInvState *st, PeReSession *s, const PeReItemRules *rules,
                                   PeReInvRef ref, char *say, size_t n) {
    say_msg(say, n, "");
    if (!st || !s) return PE_RE_INV_FAILED;
    if (!ref_valid(st, ref, PE_RE_INV_POCKET)) return PE_RE_INV_STALE;
    PeReProgress *p = &s->progress;
    if (ref.entry_key >= (uint32_t)p->held) return PE_RE_INV_STALE;
    const int idx = (int)ref.entry_key;
    const uint16_t item = p->pocket[idx].item;
    char name[48];
    pe_re_item_name(s->items, item, name, sizeof name);

    PeReHealSpec heal = {0};
    if (!rules || !rules->heal_spec || !rules->heal_spec(item, &heal) || !heal.usable_in_battle) {
        if (say && n) snprintf(say, n, "You can't use the %s in battle.", name);
        return PE_RE_INV_INCOMPATIBLE;
    }
    if (!s->recover) {
        say_msg(say, n, "Battle recovery is unavailable in this host.");
        return PE_RE_INV_UNAVAILABLE;
    }
    const int rc = s->recover(heal.heal_pct, heal.cure_poison, 1, say, n);
    if (rc == 0) {
        if (say && n && !say[0]) snprintf(say, n, "You don't need the %s right now.", name);
        return PE_RE_INV_NO_EFFECT;
    }
    if (rc < 0) {
        if (say && n && !say[0]) say_msg(say, n, "Recovery failed.");
        return PE_RE_INV_FAILED;
    }
    if (p->pocket[idx].count > 1) p->pocket[idx].count--;
    else drop_held(p->pocket, &p->held, idx);
    pe_re_inv_touch(st);
    if (say && n && !say[0]) snprintf(say, n, "Used the %s.", name);
    return PE_RE_INV_OK;
}

PeReInvResult pe_re_inv_upgrade(PeReInvState *st, PeReSession *s, const PeReItemRules *rules,
                                PeReInvRef ref_a, PeReInvRef ref_b,
                                uint16_t *out_made, char *say, size_t n) {
    if (out_made) *out_made = 0;
    say_msg(say, n, "");
    if (!st || !s || !rules) return PE_RE_INV_UNAVAILABLE;
    if (ref_a.source == PE_RE_INV_GUEST_WEAPON) {      /* weapon first: the same, the other way round */
        const PeReInvRef t = ref_a;
        ref_a = ref_b, ref_b = t;
    }
    if (!ref_valid(st, ref_a, PE_RE_INV_POCKET) || !ref_valid(st, ref_b, PE_RE_INV_GUEST_WEAPON))
        return PE_RE_INV_STALE;
    PeReProgress *p = &s->progress;
    if (ref_a.entry_key >= (uint32_t)p->held || ref_b.entry_key >= PE_RE_OWNED_WEAPONS) return PE_RE_INV_STALE;
    const int ia = (int)ref_a.entry_key;
    const PeReOwnedWeapon w = p->weapons[ref_b.entry_key];
    if (!w.item || w.stored) return PE_RE_INV_STALE;
    const PeReCombineRecipe *r = weapon_recipe(rules, p->pocket[ia].item, w.item);
    if (!r || !r->result) {
        say_msg(say, n, "Those can't be combined.");
        return PE_RE_INV_INCOMPATIBLE;
    }
    if (!s->weapon_upgrade) {
        say_msg(say, n, "Those can't be combined.");
        return PE_RE_INV_UNAVAILABLE;
    }
    const uint16_t made = r->result, part = p->pocket[ia].item;
    const char *gid = s->game && s->game->game ? s->game->game : (rules->game ? rules->game : "");
    if (!s->weapon_upgrade(gid, w.item, made, say, n)) {
        if (say && n && !say[0]) say_msg(say, n, "Those can't be combined.");
        return PE_RE_INV_FAILED;
    }
    /* the host has turned the weapon; now the part goes (one of a stack) */
    int at = ia;
    if (at >= p->held || p->pocket[at].item != part)   /* the host moved the pocket: find the part again */
        for (at = 0; at < p->held && p->pocket[at].item != part; at++) {}
    if (at < p->held) {
        if (p->pocket[at].count > 1) p->pocket[at].count--;
        else drop_held(p->pocket, &p->held, at);
    }
    if (out_made) *out_made = made;
    if (say && n && !say[0]) {
        char name[48];
        pe_re_item_name(s->items, made, name, sizeof name);
        snprintf(say, n, "Made the %s.", name);
    }
    pe_re_inv_touch(st);
    return PE_RE_INV_OK;
}
