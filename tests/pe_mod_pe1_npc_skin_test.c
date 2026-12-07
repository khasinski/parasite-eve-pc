/* Parasite Eve's own characters as skins (pe1_npc_skin.c), built from the player's discs and
 * compared file by file with the bridge's build_skin.py output for the same discs. Needs the
 * discs, so it is skipped (77) unless at least one region is set:
 *   PE_TEST_DISC          Parasite Eve (USA) disc 1 .cue (disc 2 beside it is used too)
 *   PE_TEST_JP_DISC       Parasite Eve (Japan) disc 1 .cue (disc 2 beside it is used too)
 *   PE_TEST_PE1_SKINS_US  optional: build_skin.py's skins folder for the USA discs (one folder per costume)
 *   PE_TEST_PE1_SKINS_JP  optional: the same for the Japanese discs
 *   PE_TEST_PE1_SKINS     optional: only these costumes, comma separated
 * Every costume must pass the start-up check, from the whole room and from the start of it only;
 * build; and, with a reference, match it byte for byte (meta.bin may add GWN1 for gowns). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "pe_imp_pe.h"
#include "adapters/pe1/pe1_npc_skin.h"
#include "adapters/pe1/pe1_skins_table.h"

static int s_fail;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #c); s_fail = 1; } } while (0)

static int read_file(const char *path, PeImpBuf *out) {
    FILE *f = fopen(path, "rb");
    long n;
    out->b = NULL, out->n = 0;
    if (!f) return -1;
    fseek(f, 0, SEEK_END), n = ftell(f), fseek(f, 0, SEEK_SET);
    if (n < 0 || !(out->b = malloc(n ? (size_t)n : 1)) || fread(out->b, 1, (size_t)n, f) != (size_t)n) {
        fclose(f), pe_imp_buf_free(out);
        return -1;
    }
    fclose(f);
    out->n = (uint32_t)n;
    return 0;
}

static int same(const char *name, const char *file, const PeImpBuf *got, const char *ref_dir, int gown) {
    char path[1200];
    PeImpBuf want;
    uint32_t n, at = 0;
    snprintf(path, sizeof path, "%s/%s/%s", ref_dir, name, file);
    if (read_file(path, &want)) { fprintf(stderr, "  %s: no reference %s\n", name, path); return 0; }
    n = want.n;
    if (gown && !strcmp(file, "meta.bin")) {          /* PEMT, gun part, then our GWN1 */
        const int ok = got->n == 12 && want.n == 8 && !memcmp(got->b, want.b, 8) && !memcmp(got->b + 8, "GWN1", 4);
        if (!ok) fprintf(stderr, "  %s/%s: not the reference plus GWN1\n", name, file);
        pe_imp_buf_free(&want);
        return ok;
    }
    if (got->n == want.n && !memcmp(got->b, want.b, n)) { pe_imp_buf_free(&want); return 1; }
    while (at < got->n && at < want.n && got->b[at] == want.b[at]) at++;
    fprintf(stderr, "  %s/%s: %u bytes, reference %u; first difference at 0x%X\n", name, file, got->n, want.n, at);
    pe_imp_buf_free(&want);
    return 0;
}

static int wanted(const char *name) {
    const char *only = getenv("PE_TEST_PE1_SKINS");
    size_t len = strlen(name);
    if (!only || !*only) return 1;
    for (const char *p = only; (p = strstr(p, name)); p += len)
        if ((p == only || p[-1] == ',') && (p[len] == ',' || !p[len])) return 1;
    return 0;
}

/* The start-up check from the start of the room only, reading more as it asks. */
static int check_prefix(const PeImpBuf *aya, const PeImpBuf *room, const Pe1NpcSpec *spec, uint32_t *read) {
    uint32_t want = 64u << 10, need = 0;
    char why[160] = "";
    for (int tries = 0; tries < 8; tries++) {
        PeImpBuf part = {room->b, want < room->n ? (want + 2047) / 2048 * 2048 : room->n};
        if (part.n > room->n) part.n = room->n;
        const int r = pe1_npc_skin_check(aya, &part, spec, &need, why, sizeof why);
        *read = part.n;
        if (r != -1) {
            if (r != 1) fprintf(stderr, "  %s: prefix check: %s\n", spec->name, why);
            return r;
        }
        if (need <= part.n) return 0;
        want = need;
    }
    return 0;
}

static void region(const char *label, const char *disc1, const char *ref_dir) {
    char disc2[1200], why[300] = "";
    PeImpBuf aya;
    double scan_s = 0;
    int built = 0;
    uint64_t prefix_total = 0;
    snprintf(disc2, sizeof disc2, "%s", disc1);
    char *d1 = strstr(disc2, "Disc 1");
    if (d1) d1[5] = '2';
    PeImpPe *pe = pe_imp_pe_open(disc1, d1 ? disc2 : NULL, why, sizeof why);
    if (!pe) { fprintf(stderr, "%s: %s\n", label, why); s_fail = 1; return; }
    if (getenv("PE_TEST_ROOMS")) pe_imp_pe_set_rooms(pe, atoi(getenv("PE_TEST_ROOMS")));
    CHECK(!pe_imp_pe_image(pe, 20, &aya));
    printf("%s discs, %d rooms scanned\n", label, pe_imp_pe_rooms(pe));
    for (int i = 0; i < (int)(sizeof s_pe1_skins / sizeof s_pe1_skins[0]); i++) {
        const PePe1SkinSource *s = &s_pe1_skins[i];
        const Pe1NpcSpec spec = {s->folder, s->map, s->slot, s->disc, s->gown_follow};
        PeImpBuf room;
        PeSkinOut out;
        uint32_t need = 0, read = 0;
        int ok = 1;
        if (!wanted(s->folder)) continue;
        if (pe_imp_pe_room(pe, s->map, s->disc, &room)) { fprintf(stderr, "  %s: room %d unreadable\n", s->folder, s->map); s_fail = 1; continue; }
        if (pe1_npc_skin_check(&aya, &room, &spec, &need, why, sizeof why) != 1) {
            fprintf(stderr, "  %s: check: %s\n", s->folder, why);
            s_fail = 1;
        }
        CHECK(check_prefix(&aya, &room, &spec, &read) == 1);
        prefix_total += read;
        pe_imp_buf_free(&room);
        const clock_t t0 = clock();
        if (pe1_npc_skin_build(pe, &spec, NULL, &out, why, sizeof why)) {
            fprintf(stderr, "  %s: build: %s\n", s->folder, why);
            s_fail = 1;
            continue;
        }
        const double secs = (double)(clock() - t0) / CLOCKS_PER_SEC;
        if (!built) scan_s = secs;
        built++;
        if (ref_dir && *ref_dir) {
            static const char *days[8] = {"day1.bin", "day2.bin", "day3.bin", "day4.bin", "day5.bin", "day6.bin", "day7.bin", "day8.bin"};
            const int gown = s->gown_follow > 0;
            ok &= same(s->folder, "model.bin", &out.model, ref_dir, gown);
            ok &= same(s->folder, "texture.bin", &out.texture, ref_dir, gown);
            ok &= same(s->folder, "rooms.bin", &out.rooms, ref_dir, gown);
            ok &= same(s->folder, "meta.bin", &out.meta, ref_dir, gown);
            for (int d = 0; d < 8; d++) ok &= same(s->folder, days[d], &out.day[d], ref_dir, gown);
            if (!ok) s_fail = 1;
        }
        printf("  %-14s %s  %.2fs  %s\n", s->folder, ref_dir && *ref_dir ? (ok ? "same" : "DIFFERENT") : "built", secs, out.log);
        pe_skin_files_free(&out);
    }
    printf("%s: %d built; the first (with the room scan) took %.1fs; the start-up check read %.1f MB of rooms\n",
           label, built, scan_s, (double)prefix_total / (1 << 20));
    pe_imp_buf_free(&aya);
    pe_imp_pe_close(pe);
}

int main(void) {
    const char *us = getenv("PE_TEST_DISC"), *jp = getenv("PE_TEST_JP_DISC");
    if ((!us || !*us) && (!jp || !*jp)) { printf("PE_TEST_DISC and PE_TEST_JP_DISC not set: skipped\n"); return 77; }
    if (us && *us) region("USA", us, getenv("PE_TEST_PE1_SKINS_US"));
    if (jp && *jp) region("Japanese", jp, getenv("PE_TEST_PE1_SKINS_JP"));
    printf(s_fail ? "pe1 npc skins: FAILED\n" : "pe1 npc skins: all passed\n");
    return s_fail;
}
