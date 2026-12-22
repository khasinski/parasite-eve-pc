/* pe_re_audio.h */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pe_re_audio.h"
#include "pe_re_scd.h"
#include "pe_imp_logic.h"
#include "pe_imp_rdt.h"

/* ---- the audit ---- */

typedef struct {
    const PeReAudioSource *src;
    const PeImpAuditLimits *limits;
    PeReAudioReport report;
    void *u;
    PeReAudioSummary *sum;
    char **ids;                /* every clip ID, sorted, for the missing-wave check */
    unsigned n, cap;
    char **played;             /* every clip an effect table plays, sorted once the tables are read */
    unsigned np, capp;
    int oom;
} Audit;

#if defined(__GNUC__)
__attribute__((format(printf, 2, 3)))
#endif
static void say(Audit *a, const char *fmt, ...) {
    if (!a->report) return;
    char line[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    a->report(a->u, line);
}

static void push_id(Audit *a, char ***ids, unsigned *n, unsigned *cap, const char *id) {
    if (*n == *cap) {
        const unsigned c = *cap ? *cap * 2 : 256;
        char **grown = realloc(*ids, c * sizeof *grown);
        if (!grown) { a->oom = 1; return; }
        *ids = grown, *cap = c;
    }
    const size_t len = strlen(id) + 1;
    if (!((*ids)[*n] = malloc(len))) { a->oom = 1; return; }
    memcpy((*ids)[*n], id, len);
    (*n)++;
}

static void collect(void *u, const char *id) {
    Audit *a = u;
    push_id(a, &a->ids, &a->n, &a->cap, id);
}

static int by_id(const void *x, const void *y) { return strcmp(*(char *const *)x, *(char *const *)y); }

static int in_ids(char *const *ids, unsigned n, const char *id) {
    return n && bsearch(&id, ids, n, sizeof *ids, by_id) != NULL;
}

static int has_id(const Audit *a, const char *id) { return in_ids(a->ids, a->n, id); }

static void audit_wave(Audit *a, const char *id) {
    PeImpSound *s = a->src->sound(a->src->ctx, id);
    a->sum->waves++;
    if (!s) {
        a->sum->unreadable++;
        say(a, "%s: doesn't load", id);
        return;
    }
    PeImpAuditWave w;
    const unsigned flags = pe_imp_audit_pcm(s->pcm, s->frames, a->limits, &w);
    free(s);
    if (!flags) return;
    /* A bank's silent filler slot (RE2's wave 1 in most banks) that no effect plays is not a fault: count
     * it apart. Silence an effect does play stays a finding, as does anything else wrong with a clip. */
    if (flags == PE_IMP_AUDIT_EMPTY && !in_ids(a->played, a->np, id)) {
        a->sum->unplayed_silent++;
        return;
    }
    a->sum->flagged_waves++;
    char what[96] = "";
    for (unsigned b = 0; b < PE_IMP_AUDIT_FLAGS; b++) {
        if (!(flags >> b & 1)) continue;
        a->sum->flags[b]++;
        size_t at = strlen(what);
        snprintf(what + at, sizeof what - at, "%s%s", at ? ", " : "", pe_imp_audit_flag_name(1u << b));
    }
    say(a, "%s: %s (frames %u, mean %d, peak %d, end peak %d over rms %d, last %d, clip run %u)", id, what,
        (unsigned)w.frames, w.mean, w.peak, w.end_peak, w.body_rms, w.last, (unsigned)w.clip_run);
}

static void audit_table(void *u, const PeReAudioTable *t) {
    Audit *a = u;
    a->sum->tables++;
    const char *where = t->where ? t->where : t->bank;
    for (unsigned se = 0; se < t->edt_len / 4; se++) {
        a->sum->effects++;
        const PeReSeMap m = pe_re_se_map(t->edt, t->edt_len, se, t->vh, t->vh_len);
        if (m == PE_RE_SE_EMPTY) { a->sum->empty++; continue; }
        if (m == PE_RE_SE_BROKEN) {
            a->sum->broken++;
            say(a, "%s: effect %u keys no wave in its bank", where, se);
            continue;
        }
        if (m == PE_RE_SE_PARTIAL) {
            a->sum->partial++;
            say(a, "%s: effect %u keys a tone with no wave", where, se);
        } else {
            a->sum->ok++;
        }
        uint8_t waves[8];
        const unsigned n = pe_re_se_waves(t->edt, t->edt_len, se, t->vh, t->vh_len, waves);
        for (unsigned k = 0; k < n; k++) {
            char id[64];
            snprintf(id, sizeof id, "sound/%s/wave%02u", t->bank ? t->bank : "", waves[k]);
            push_id(a, &a->played, &a->np, &a->capp, id);
            if (has_id(a, id)) continue;
            a->sum->missing++;
            say(a, "%s: effect %u plays %s, which the import didn't keep", where, se, id);
        }
    }
}

int pe_re_audio_audit(const PeReAudioSource *src, const PeImpAuditLimits *limits, PeReAudioReport report, void *u,
                      PeReAudioSummary *out) {
    PeReAudioSummary sum;
    memset(&sum, 0, sizeof sum);
    Audit a = {.src = src, .limits = limits, .report = report, .u = u, .sum = &sum};
    int rc = 0;
    if (!src || !src->sounds || !src->sound || src->sounds(src->ctx, collect, &a) || a.oom) {
        rc = -1;
    } else {
        if (a.n) qsort(a.ids, a.n, sizeof *a.ids, by_id);
        /* tables first: which clips an effect plays decides whether a silent one is a fault */
        if (src->tables && src->tables(src->ctx, audit_table, &a)) rc = -1;
        if (a.np) qsort(a.played, a.np, sizeof *a.played, by_id);
        if (a.oom) rc = -1;
        for (unsigned i = 0; !rc && i < a.n; i++) audit_wave(&a, a.ids[i]);
    }
    for (unsigned i = 0; i < a.n; i++) free(a.ids[i]);
    for (unsigned i = 0; i < a.np; i++) free(a.played[i]);
    free(a.ids);
    free(a.played);
    if (out) *out = sum;
    return rc;
}

int pe_re_audio_clean(const PeReAudioSummary *s) {
    return s && !s->unreadable && !s->flagged_waves && !s->partial && !s->broken && !s->missing;
}

/* ---- a store as a source ---- */

/* Rooms whose RDT carries their own effect table: which sections hold the EDT and the VAB header, and how
 * the importer names the room's wave bank from the logic ID "logic/<stage><room>-<player>". */
typedef struct { const char *game; unsigned edt, vh; } RoomRule;
static const RoomRule k_room_rules[] = {
    {"re2", 0, 1},                                  /* ROOM.C pEdt0, pVh0; pe_imp_rdt.c emit_room_sounds */
};

typedef struct {
    char root[PE_IMP_PATH_MAX], game[16];
    PeImpAsset *assets;
    int n;
    const RoomRule *room;
} Store;

/* A catalog names its assets with the game in front ("re2:sound/core00/wave01"); the audit works
 * on the id within the game, and adds the game back when it reads one. */
static const char *local_id(const Store *s, const char *id) {
    const size_t n = strlen(s->game);
    return !strncmp(id, s->game, n) && id[n] == ':' ? id + n + 1 : id;
}

static int store_sounds(void *ctx, PeReAudioEachId each, void *u) {
    const Store *s = ctx;
    for (int i = 0; i < s->n; i++) {
        const char *id = local_id(s, s->assets[i].id);
        if (!strcmp(s->assets[i].type, "Sound") && !strncmp(id, "sound/", 6)) each(u, id);
    }
    return 0;
}

static PeImpSound *store_sound(void *ctx, const char *id) {
    const Store *s = ctx;
    char full[PE_IMP_ID_MAX + 24], why[160];
    PeImpSound *clip = NULL;
    snprintf(full, sizeof full, "%s:%s", s->game, id);
    if (pe_imp_catalog_sound(s->root, full, &clip, why, sizeof why)) {
        free(clip);
        return NULL;
    }
    return clip;
}

static void one_table(PeReAudioEachTable each, void *u, const char *where, const char *bank, const uint8_t *edt,
                      uint32_t el, const uint8_t *vh, uint32_t vl) {
    const PeReAudioTable t = {.where = where, .bank = bank, .edt = edt, .edt_len = el, .vh = vh, .vh_len = vl};
    each(u, &t);
}

static int store_tables(void *ctx, PeReAudioEachTable each, void *u) {
    const Store *s = ctx;
    for (int i = 0; i < s->n; i++) {
        const PeImpAsset *a = &s->assets[i];
        const char *id = local_id(s, a->id);
        char full[PE_IMP_ID_MAX + 24], why[160], bank[48];
        PeImpRoomLogic *l = NULL;
        uint32_t el = 0, vl = 0;
        snprintf(full, sizeof full, "%s:%s", s->game, id);
        if (!strcmp(a->type, "RoomLogic") && !strncmp(id, "soundtable/", 11)) {
            if (pe_imp_catalog_roomlogic(s->root, full, &l, why, sizeof why) == 0) {
                const uint8_t *edt = pe_imp_logic_section(l, PE_IMP_SOUND_EDT0, NULL, &el);
                const uint8_t *vh = pe_imp_logic_section(l, PE_IMP_SOUND_VAB0, NULL, &vl);
                one_table(each, u, id, id + 11, edt, el, vh, vl);
            }
        } else if (!strcmp(a->type, "DoorScene") && !strncmp(id, "door/", 5)) {
            /* door/<stage>-<name> or door/<name>; its waves are bank door<name> (pe_imp_door.c) */
            const char *dash = strchr(id + 5, '-');
            snprintf(bank, sizeof bank, "door%s", dash ? dash + 1 : id + 5);
            if (pe_imp_catalog_doorscene(s->root, full, &l, why, sizeof why) == 0) {
                const uint8_t *edt = pe_imp_logic_section(l, PE_IMP_DOOR_EDT0, NULL, &el);
                const uint8_t *vh = pe_imp_logic_section(l, PE_IMP_DOOR_VAB0, NULL, &vl);
                if (edt && vh) one_table(each, u, id, bank, edt, pe_re_door_edt_len(edt, el), vh, vl);
            }
        } else if (s->room && !strcmp(a->type, "RoomLogic") && !strncmp(id, "logic/", 6)) {
            /* logic/<s><rr>-<p>: bank room<s><rr><p> */
            const char *dash = strchr(id + 6, '-');
            if (!dash || dash - (id + 6) != 3) continue;
            snprintf(bank, sizeof bank, "room%.3s%s", id + 6, dash + 1);
            if (pe_imp_catalog_roomlogic(s->root, full, &l, why, sizeof why) == 0) {
                uint32_t size = 0, eo, vo;
                const uint8_t *rdt = pe_imp_logic_section(l, PE_IMP_LOGIC_RDT0, NULL, &size);
                if (rdt && !pe_imp_rdt_section(rdt, size, s->room->edt, &eo, &el) &&
                    !pe_imp_rdt_section(rdt, size, s->room->vh, &vo, &vl) && vl >= 4 && !memcmp(rdt + vo, "pBAV", 4))
                    one_table(each, u, id, bank, rdt + eo, el, rdt + vo, vl);
            }
        }
        free(l);
    }
    return 0;
}

PeReAudioSource *pe_re_audio_store(const char *root, const char *game) {
    if (!root || !game) return NULL;
    Store *s = calloc(1, sizeof *s);
    PeReAudioSource *src = calloc(1, sizeof *src);
    if (!s || !src) { free(s), free(src); return NULL; }
    snprintf(s->root, sizeof s->root, "%s", root);
    snprintf(s->game, sizeof s->game, "%s", game);
    s->n = pe_imp_catalog_assets(root, game, &s->assets);
    if (s->n < 0) { free(s->assets), free(s), free(src); return NULL; }
    for (size_t i = 0; i < sizeof k_room_rules / sizeof *k_room_rules; i++)
        if (!strcmp(k_room_rules[i].game, game)) s->room = &k_room_rules[i];
    *src = (PeReAudioSource){.ctx = s, .sounds = store_sounds, .sound = store_sound, .tables = store_tables};
    return src;
}

void pe_re_audio_store_free(PeReAudioSource *src) {
    if (!src) return;
    Store *s = src->ctx;
    if (s) free(s->assets);
    free(s);
    free(src);
}
