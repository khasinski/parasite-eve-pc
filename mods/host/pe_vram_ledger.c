#include "pe_vram_ledger.h"

#include <string.h>

#define PAGE_W 1024
#define PAGE_H 512

void pe_vram_ledger_init(PeVramLedger *l, PeVramTell tell, void *user) {
    memset(l, 0, sizeof *l);
    l->tell = tell;
    l->user = user;
}

int pe_vram_overlap(const PeVramRect *a, const PeVramRect *b) {
    return a->w > 0 && a->h > 0 && b->w > 0 && b->h > 0 && a->x < b->x + b->w && b->x < a->x + a->w &&
           a->y < b->y + b->h && b->y < a->y + a->h;
}

static int contains(const PeVramRect *a, const PeVramRect *b) {
    return b->x >= a->x && b->y >= a->y && b->x + b->w <= a->x + a->w && b->y + b->h <= a->y + a->h;
}

/* Two that make one rectangle: one holds the other, or they share a whole edge. */
static int merge(PeVramRect *a, const PeVramRect *b) {
    if (contains(a, b)) return 1;
    if (contains(b, a)) return *a = *b, 1;
    if (a->y == b->y && a->h == b->h && (a->x + a->w == b->x || b->x + b->w == a->x)) {
        const int x = a->x < b->x ? a->x : b->x;
        a->w += b->w, a->x = x;
        return 1;
    }
    if (a->x == b->x && a->w == b->w && (a->y + a->h == b->y || b->y + b->h == a->y)) {
        const int y = a->y < b->y ? a->y : b->y;
        a->h += b->h, a->y = y;
        return 1;
    }
    return 0;
}

static uint32_t key(uint32_t handle, char kind, const PeVramRect *r) {
    uint32_t h = 2166136261u;
    const int v[] = {(int)handle, kind, r->x, r->y, r->w, r->h};
    for (unsigned i = 0; i < sizeof v / sizeof *v; i++) h = (h ^ (uint32_t)v[i]) * 16777619u;
    return h ? h : 1;
}

static void tell(PeVramLedger *l, const char *kind, const PeVramRect *game, const PeVramClaim *c, const char *other) {
    const uint32_t k = key(c->handle, kind[0], game);
    ++l->clashes;
    for (int i = 0; i < l->told_count; i++)
        if (l->told[i] == k) return;
    if (l->told_count == PE_VRAM_TOLD) return;   /* counted, not told: the log has enough */
    l->told[l->told_count++] = k;
    if (l->tell) l->tell(l->user, kind, game, c->owner, c->tag, &c->at, other);
}

uint32_t pe_vram_ledger_claim(PeVramLedger *l, const char *owner, const char *tag, PeVramRect at, PeTexScope scope) {
    return pe_vram_ledger_claim_as(l, owner, tag, at, scope, PE_VRAM_HOLD);
}

uint32_t pe_vram_ledger_claim_as(PeVramLedger *l, const char *owner, const char *tag, PeVramRect at, PeTexScope scope,
                                 int kind) {
    if (kind != PE_VRAM_HOLD && kind != PE_VRAM_PATCH) return 0;
    if (at.w <= 0 || at.h <= 0 || at.x < 0 || at.y < 0 || at.x + at.w > PAGE_W || at.y + at.h > PAGE_H) return 0;
    if (scope > PE_TEX_SCOPE_SESSION) return 0;
    for (int i = 0; i < PE_VRAM_CLAIMS; i++) {
        PeVramClaim *c = &l->claim[i];
        if (c->handle) continue;
        if (!++l->next) ++l->next;
        *c = (PeVramClaim){.handle = l->next, .scope = scope, .kind = kind, .at = at};
        strncpy(c->owner, owner ? owner : "?", sizeof c->owner - 1);
        strncpy(c->tag, tag ? tag : "", sizeof c->tag - 1);
        if (l->in_battle)
            for (int m = 0; m < l->map_count; m++)
                if (pe_vram_overlap(&l->map[m], &at)) tell(l, "covers", &l->map[m], c, NULL);
        for (int o = 0; o < PE_VRAM_CLAIMS; o++) {
            const PeVramClaim *d = &l->claim[o];
            if (o != i && d->handle && strcmp(d->owner, c->owner) && pe_vram_overlap(&d->at, &at))
                tell(l, "meets", &d->at, c, d->owner);
        }
        return c->handle;
    }
    return 0;
}

int pe_vram_ledger_live(const PeVramLedger *l, uint32_t handle) {
    for (int i = 0; handle && i < PE_VRAM_CLAIMS; i++)
        if (l->claim[i].handle == handle) return 1;
    return 0;
}

void pe_vram_ledger_release(PeVramLedger *l, uint32_t handle) {
    for (int i = 0; handle && i < PE_VRAM_CLAIMS; i++)
        if (l->claim[i].handle == handle) memset(&l->claim[i], 0, sizeof l->claim[i]);
}

int pe_vram_ledger_game_upload(PeVramLedger *l, PeVramRect at) {
    int hits = 0;
    if (at.w <= 0 || at.h <= 0) return 0;
    ++l->uploads;
    for (int i = 0; i < PE_VRAM_CLAIMS; i++)
        if (l->claim[i].handle && pe_vram_overlap(&l->claim[i].at, &at)) {
            if (l->claim[i].kind == PE_VRAM_PATCH) ++l->patched;   /* the mod edits what the game loads */
            else tell(l, "over", &at, &l->claim[i], NULL), ++hits;
        }
    if (l->in_battle) {
        int m = 0;
        while (m < l->map_count && !merge(&l->map[m], &at)) m++;
        if (m == l->map_count) {
            if (l->map_count < PE_VRAM_MAP) l->map[l->map_count++] = at;
            else ++l->dropped;
        }
    }
    return hits;
}

void pe_vram_ledger_battle(PeVramLedger *l, int on) {
    if (on && !l->in_battle) l->map_count = 0, l->dropped = 0;
    if (!on && l->in_battle) pe_vram_ledger_end(l, PE_TEX_SCOPE_BATTLE);
    l->in_battle = on != 0;
}

void pe_vram_ledger_end(PeVramLedger *l, PeTexScope scope) {
    for (int i = 0; i < PE_VRAM_CLAIMS; i++)
        if (l->claim[i].handle && l->claim[i].scope <= scope) memset(&l->claim[i], 0, sizeof l->claim[i]);
}

int pe_vram_ledger_map(const PeVramLedger *l, const PeVramRect **out) {
    if (out) *out = l->map;
    return l->map_count;
}
