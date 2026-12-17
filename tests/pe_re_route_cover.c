/* What a scripted run met, room by room. See pe_re_route_cover.h. */
#include <string.h>

#include "pe_re_route_cover.h"
#include "pe_re_objects.h"
#include "pe_re_scd.h"

#define BUILD_EVERY 8                   /* frames between looks at what is drawn */

static uint32_t s_has[PE_RE_COVER_ROOMS][PE_RE_COVER_WORDS];
static int s_order[PE_RE_COVER_ROOMS], s_reached;
static uint32_t s_met[256];             /* pe_re_scd_met at the last frame */
static const char *(*s_name)(unsigned op);
static unsigned s_frames;

static int has(const uint32_t *w, unsigned f) { return w[f / 32] >> (f % 32) & 1u; }

void pe_re_cover_begin(const char *(*name)(unsigned op)) {
    memset(s_has, 0, sizeof s_has);
    memset(s_order, 0, sizeof s_order);
    memcpy(s_met, pe_re_scd_met, sizeof s_met);
    s_reached = 0, s_frames = 0, s_name = name;
}

void pe_re_cover_note(int key, unsigned f) {
    if (key < 0 || key >= PE_RE_COVER_ROOMS || f >= PE_RE_COVER_FEATURES) return;
    if (!s_order[key]) s_order[key] = ++s_reached;
    s_has[key][f / 32] |= 1u << (f % 32);
}

void pe_re_cover_frame(PeReSession *s, int key) {
    if (key < 0 || key >= PE_RE_COVER_ROOMS) return;
    if (!s_order[key]) s_order[key] = ++s_reached;
    for (unsigned op = 0; op < 256; op++)
        if (pe_re_scd_met[op] != s_met[op]) pe_re_cover_note(key, op), s_met[op] = pe_re_scd_met[op];
    if (s->run.looks.mirror.on) pe_re_cover_note(key, PE_RE_COVER_MIRROR);
    if (s_frames++ % BUILD_EVERY) return;
    static PeReObjectFrame f;
    if (!pe_re_objects_build(s, &f)) return;
    if (f.count) pe_re_cover_note(key, PE_RE_COVER_OBJECTS);
    if (f.pieces) pe_re_cover_note(key, PE_RE_COVER_PARTED);
    for (int i = 0; i < f.count; i++) {
        const unsigned fl = f.object[i].flags;
        if (fl & PE_RE_SOBJ_BLEND) pe_re_cover_note(key, PE_RE_COVER_BLEND);
        if (fl & PE_RE_SOBJ_SURFACE) pe_re_cover_note(key, PE_RE_COVER_WATER);
        if (fl & PE_RE_SOBJ_SWAP_COLOURS) pe_re_cover_note(key, PE_RE_COVER_COLOURS);
        if (fl & PE_RE_SOBJ_SWAP_TEXELS) pe_re_cover_note(key, PE_RE_COVER_TEXELS);
    }
}

int pe_re_cover_pick(const uint32_t (*rooms_has)[PE_RE_COVER_WORDS], const int *order, int rooms, int *picked, int max) {
    uint32_t covered[PE_RE_COVER_WORDS] = {0};
    int n = 0;
    while (n < max) {
        int best = -1, best_gain = 0;
        for (int k = 0; k < rooms; k++) {
            if (!order[k]) continue;
            int gain = 0;
            for (int w = 0; w < PE_RE_COVER_WORDS; w++) gain += __builtin_popcount(rooms_has[k][w] & ~covered[w]);
            if (gain > best_gain || (gain && gain == best_gain && order[k] < order[best])) best = k, best_gain = gain;
        }
        if (best < 0) break;
        for (int w = 0; w < PE_RE_COVER_WORDS; w++) covered[w] |= rooms_has[best][w];
        picked[n++] = best;
    }
    for (int i = 1; i < n; i++)                           /* in the order the run reached them */
        for (int j = i; j > 0 && order[picked[j]] < order[picked[j - 1]]; j--) {
            const int t = picked[j];
            picked[j] = picked[j - 1], picked[j - 1] = t;
        }
    return n;
}

static const char *k_drawn[] = {"scene objects", "see-through objects", "water", "water parted by wading",
                                "colour changes", "texture changes", "a mirror"};

static const char *feature_name(unsigned f, char *out, size_t n) {
    if (f >= 256) return k_drawn[f - 256];
    const char *name = s_name ? s_name(f) : NULL;
    if (name && *name) snprintf(out, n, "%s", name);
    else snprintf(out, n, "op %02X", f);
    return out;
}

/* What room `key` adds to `covered`, as names: at most `most` listed, then how many more */
static void adds(int key, const uint32_t *covered, int most, char *out, size_t n) {
    char name[48];
    int listed = 0, more = 0;
    out[0] = 0;
    for (int pass = 0; pass < 2; pass++)                   /* drawn things first, then commands */
        for (unsigned f = pass ? 0 : 256; f < (pass ? 256u : (unsigned)PE_RE_COVER_FEATURES); f++) {
            if (!has(s_has[key], f) || has(covered, f)) continue;
            if (most >= 0 && listed >= most) { more++; continue; }
            snprintf(out + strlen(out), n - strlen(out), "%s%s", listed ? ", " : "", feature_name(f, name, sizeof name));
            listed++;
        }
    if (more) snprintf(out + strlen(out), n - strlen(out), " and %d more", more);
}

void pe_re_cover_report(FILE *out, const char *path, const char *(*room_name)(int key, char *out, size_t n)) {
    uint32_t all[PE_RE_COVER_WORDS] = {0};
    int rooms = 0;
    for (int k = 0; k < PE_RE_COVER_ROOMS; k++) {
        if (!s_order[k]) continue;
        rooms++;
        for (int w = 0; w < PE_RE_COVER_WORDS; w++) all[w] |= s_has[k][w];
    }
    int commands = 0;
    for (unsigned f = 0; f < 256; f++) commands += has(all, f);
    char line[4096], name[48], drawn[256] = "";
    for (unsigned f = 256; f < PE_RE_COVER_FEATURES; f++)
        if (has(all, f)) snprintf(drawn + strlen(drawn), sizeof drawn - strlen(drawn), "%s%s", *drawn ? ", " : "", k_drawn[f - 256]);
    fprintf(out, "coverage: %d commands met in %d rooms; drawn: %s\n", commands, rooms, *drawn ? drawn : "nothing");
    static int picked[PE_RE_COVER_ROOMS];
    const int n = pe_re_cover_pick((const uint32_t (*)[PE_RE_COVER_WORDS])s_has, s_order, PE_RE_COVER_ROOMS, picked,
                                   PE_RE_COVER_ROOMS);
    fprintf(out, "first playtest: %d rooms show everything met, in the order the run reached them:\n", n);
    FILE *f = path && *path ? fopen(path, "w") : NULL;
    uint32_t covered[PE_RE_COVER_WORDS] = {0};
    for (int i = 0; i < n; i++) {
        const int k = picked[i];
        adds(k, covered, 10, line, sizeof line);
        fprintf(out, "  %s: %s\n", room_name(k, name, sizeof name), line);
        if (f) {
            adds(k, covered, -1, line, sizeof line);
            fprintf(f, "%s\t%s\n", room_name(k, name, sizeof name), line);
        }
        for (int w = 0; w < PE_RE_COVER_WORDS; w++) covered[w] |= s_has[k][w];
    }
    if (f) fclose(f);
}

int pe_re_cover_self_check(void) {
    static uint32_t h[8][PE_RE_COVER_WORDS];
    int order[8] = {0}, picked[8];
    memset(h, 0, sizeof h);
    /* room 1: ops 1 2; room 2: ops 2 3 4 (more, reached later); room 3: op 5; room 4: op 1 only; room 5 not reached */
    h[1][0] = 1u << 1 | 1u << 2, order[1] = 1;
    h[2][0] = 1u << 2 | 1u << 3 | 1u << 4, order[2] = 2;
    h[3][8] = 1u << (PE_RE_COVER_WATER % 32), order[3] = 3;
    h[4][0] = 1u << 1, order[4] = 4;
    h[5][0] = 1u << 9;
    const int n = pe_re_cover_pick((const uint32_t (*)[PE_RE_COVER_WORDS])h, order, 8, picked, 8);
    /* 2 (three new), then 1 (op 1) and 3 (water) one each, tie to the earlier; 4 adds nothing, 5 unreached */
    return !(n == 3 && picked[0] == 1 && picked[1] == 2 && picked[2] == 3) ||
           pe_re_cover_pick((const uint32_t (*)[PE_RE_COVER_WORDS])h, order, 8, picked, 1) != 1 || picked[0] != 2;
}
