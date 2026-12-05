/* Release updates, call by call (the design's 4.11). Pure: texts in, texts out.
 *
 * A call file is cut into blocks: the header (comments and "format = 2" before the first section),
 * then one block per section: its [header] line, its settings and lines, and the comments and blank
 * lines just above it. A block is named by what it holds: a call by its full key ("pe1/park_wall",
 * the same in every file of the pack), anything else by its header ("defaults", "phone
 * central_park"), which only matches within the same file.
 *
 * Three copies of the pack are compared: the base (as the game last shipped it, kept hidden), the
 * player's and the new release's. A block the player didn't change takes the release's version
 * (updated, moved to another file, or removed); a block the player changed is kept, and when the
 * release changed it too, the release's version goes in <file>.new as a conflict. Calls new in the
 * release are added where the release puts them; calls the player deleted stay deleted. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_phone_core.h"

typedef struct PeBlock {
    char id[96];
    int file;                       /* index into its copy's files */
    const char *text;
    unsigned size;
    int used;                       /* output already has it (player's copy) */
} PeBlock;

typedef struct PeCopy {
    const PePhoneText *files;
    int file_count;
    PeBlock *blocks;
    int count, cap;
} PeCopy;

/* ---- cutting a file into blocks ---- */

static int pe_is_header(const char *s, unsigned n) {
    unsigned i = 0;
    while (i < n && (s[i] == ' ' || s[i] == '\t')) ++i;
    return i < n && s[i] == '[';
}

static int pe_is_quiet(const char *s, unsigned n) {   /* blank or a comment */
    unsigned i = 0;
    while (i < n && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r')) ++i;
    return i == n || s[i] == '#';
}

static int pe_lower(int c) { return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c; }

/* The block's name from its header line "[...]". */
static void pe_block_id(const char *line, unsigned n, const char *pack, char *out, unsigned cap) {
    char inside[96];
    unsigned i = 0, k = 0, space = 0;
    while (i < n && line[i] != '[') ++i;
    for (++i; i < n && line[i] != ']' && k + 1 < sizeof inside; ++i) {
        const char c = line[i];
        if (c == ' ' || c == '\t') { if (k && !space) { inside[k++] = ' '; space = 1; } continue; }
        inside[k++] = (char)pe_lower((unsigned char)c);
        space = 0;
    }
    while (k && inside[k - 1] == ' ') --k;
    inside[k] = 0;
    if (!strncmp(inside, "point ", 6)) memcpy(inside, "phone", 5);         /* [point x] is [phone x] */
    if (strchr(inside, ' ') || !strcmp(inside, "defaults") || strchr(inside, '/') || !pack || !*pack)
        snprintf(out, cap, "%s", inside);
    else
        snprintf(out, cap, "%s/%s", pack, inside);                          /* [park_wall] in pe1/ */
}

static int pe_is_call(const char *id) { return strchr(id, '/') && !strchr(id, ' '); }

static int pe_add(PeCopy *c, const char *id, int file, const char *text, unsigned size) {
    PeBlock *b;
    if (c->count == c->cap) {
        const int cap = c->cap ? c->cap * 2 : 128;
        PeBlock *more = (PeBlock *)realloc(c->blocks, (size_t)cap * sizeof *more);
        if (!more) return 0;
        c->blocks = more;
        c->cap = cap;
    }
    b = &c->blocks[c->count++];
    memset(b, 0, sizeof *b);
    snprintf(b->id, sizeof b->id, "%s", id);
    b->file = file;
    b->text = text;
    b->size = size;
    return 1;
}

/* Cuts one file into blocks; the header block (id "") is always first, perhaps empty. */
static int pe_cut(PeCopy *c, int file, const char *text, unsigned size, const char *pack) {
    unsigned at = 0, start = 0, quiet_from = 0;
    int in_quiet = 0;
    char id[96] = "";
    while (at < size) {
        unsigned end = at;
        while (end < size && text[end] != '\n') ++end;
        if (pe_is_header(text + at, end - at)) {
            const unsigned cut = in_quiet ? quiet_from : at;   /* comments just above go with it */
            if (!pe_add(c, id, file, text + start, cut - start)) return 0;
            pe_block_id(text + at, end - at, pack, id, sizeof id);
            start = cut;
            in_quiet = 0;
        } else if (pe_is_quiet(text + at, end - at)) {
            if (!in_quiet) { in_quiet = 1; quiet_from = at; }
        } else {
            in_quiet = 0;
        }
        at = end < size ? end + 1 : end;
    }
    return pe_add(c, id, file, text + start, size - start);
}

static int pe_load(PeCopy *c, const PePhoneText *files, int count, const char *pack) {
    int i;
    memset(c, 0, sizeof *c);
    c->files = files;
    c->file_count = count;
    for (i = 0; i < count; ++i)
        if (!pe_cut(c, i, files[i].text, files[i].size, pack)) return 0;
    return 1;
}

static int pe_file_at(const PeCopy *c, const char *name) {
    int i;
    for (i = 0; name && i < c->file_count; ++i) if (!strcmp(c->files[i].name, name)) return i;
    return -1;
}

/* A block by name: calls anywhere in the copy, anything else in the file of that name. */
static PeBlock *pe_find(const PeCopy *c, const char *id, const char *file) {
    int i;
    const int f = pe_is_call(id) ? -1 : pe_file_at(c, file);
    if (!pe_is_call(id) && f < 0) return NULL;
    for (i = 0; i < c->count; ++i)
        if ((f < 0 || c->blocks[i].file == f) && !strcmp(c->blocks[i].id, id)) return &c->blocks[i];
    return NULL;
}

/* The same text, ignoring \r and blank lines or spaces at the end. */
static unsigned pe_meaningful(const char *s, unsigned n) {
    while (n && (s[n - 1] == '\n' || s[n - 1] == '\r' || s[n - 1] == ' ' || s[n - 1] == '\t')) --n;
    return n;
}

static int pe_same(const char *a, unsigned an, const char *b, unsigned bn) {
    unsigned i = 0, k = 0;
    an = pe_meaningful(a, an);
    bn = pe_meaningful(b, bn);
    while (i < an || k < bn) {
        if (i < an && a[i] == '\r') { ++i; continue; }
        if (k < bn && b[k] == '\r') { ++k; continue; }
        if (i >= an || k >= bn || a[i] != b[k]) return 0;
        ++i;
        ++k;
    }
    return 1;
}

static int pe_same_block(const PeBlock *a, const PeBlock *b) { return a && b && pe_same(a->text, a->size, b->text, b->size); }

/* ---- growing texts ---- */

typedef struct PeOut { char *s; unsigned n, cap; } PeOut;

static int pe_put(PeOut *o, const char *s, unsigned n) {
    if (o->n + n + 2 > o->cap) {
        unsigned cap = o->cap ? o->cap : 1024;
        char *more;
        while (o->n + n + 2 > cap) cap *= 2;
        if (!(more = (char *)realloc(o->s, cap))) return 0;
        o->s = more;
        o->cap = cap;
    }
    memcpy(o->s + o->n, s, n);
    o->n += n;
    o->s[o->n] = 0;
    return 1;
}

/* A block's text, starting on a line of its own. */
static int pe_put_block(PeOut *o, const char *s, unsigned n) {
    if (!n) return 1;
    if (o->n && o->s[o->n - 1] != '\n' && !pe_put(o, "\n", 1)) return 0;
    return pe_put(o, s, n);
}

static void pe_note(PePhoneUpdate *u, const char *what, const char *id, const char *file) {
    char line[256];
    const int n = snprintf(line, sizeof line, "%-10s %s%s%s%s\n", what, id && *id ? id : "(the top of the file)",
                           file ? " (" : "", file ? file : "", file ? ")" : "");
    PeOut o = {u->report, u->report_size, u->report_cap};
    if (n > 0 && pe_put(&o, line, (unsigned)n)) { u->report = o.s; u->report_size = o.n; u->report_cap = o.cap; }
}

/* ---- the update ---- */

typedef struct PeSlot { const PeBlock *block; const char *id; } PeSlot;   /* an output block and its name */

static int pe_slot_at(const PeSlot *slots, int n, const char *id) {
    int i;
    for (i = 0; i < n; ++i) if (!strcmp(slots[i].id, id)) return i;
    return -1;
}

static int pe_update_file(PePhoneUpdate *u, const char *name, PeCopy *base, PeCopy *mine, PeCopy *rel) {
    PeSlot *slots;
    PeOut out = {0, 0, 0}, clash = {0, 0, 0};
    PePhoneUpdateFile *uf;
    const int pf = pe_file_at(mine, name), rf = pe_file_at(rel, name), bf = pe_file_at(base, name);
    int n = 0, i, k, blocks_left = 0;
    if (u->file_count >= PE_PHONE_STORE_FILES) return 0;
    if (pf < 0 && bf >= 0) { pe_note(u, "not back", "", name); return 1; }   /* the player deleted the file */
    slots = (PeSlot *)calloc((size_t)(mine->count + rel->count + 1), sizeof *slots);
    if (!slots) return 0;

    /* the player's blocks, in their order */
    for (i = 0; pf >= 0 && i < mine->count; ++i) {
        PeBlock *pb = &mine->blocks[i];
        PeBlock *b, *s;
        if (pb->file != pf) continue;
        b = pe_find(base, pb->id, name);
        s = pe_find(rel, pb->id, name);
        if (!b && pe_same_block(pb, s)) {                         /* already the release's */
            slots[n].block = s; slots[n++].id = pb->id;
        } else if (b && pe_same_block(pb, b)) {                   /* unchanged by the player */
            if (!s) {
                if (*pb->id) { u->removed += pe_is_call(pb->id); pe_note(u, "removed", pb->id, name); }
                else { slots[n].block = pb; slots[n++].id = pb->id; }   /* a header the release dropped: keep */
            } else if (pe_is_call(pb->id) && strcmp(rel->files[s->file].name, name)) {
                ++u->moved;                                        /* moved to another file: added there */
                pe_note(u, "moved", pb->id, rel->files[s->file].name);
            } else {
                if (!pe_same_block(b, s)) { u->updated += pe_is_call(pb->id); pe_note(u, "updated", pb->id, name); }
                slots[n].block = s; slots[n++].id = pb->id;
            }
        } else {                                                  /* the player's edit (or their own) */
            slots[n].block = pb; slots[n++].id = pb->id;
            if (s && (!b || !pe_same_block(b, s)) && !pe_same_block(pb, s)) {
                ++u->conflicts;                                   /* any block: the player must look */
                pe_note(u, "conflict", pb->id, name);
                if (!pe_put_block(&clash, s->text, s->size)) goto fail;
            } else if (b && !s && *pb->id) {
                u->kept += pe_is_call(pb->id);
                pe_note(u, "not shipped", pb->id, name);
            }
        }
        pb->used = 1;
    }

    /* the release's blocks the player's copy doesn't have: new ones, and calls moved here */
    for (i = 0; rf >= 0 && i < rel->count; ++i) {
        const PeBlock *s = &rel->blocks[i];
        const PeBlock *pb, *b;
        int at;
        if (s->file != rf || pe_slot_at(slots, n, s->id) >= 0) continue;
        pb = pe_is_call(s->id) ? pe_find(mine, s->id, NULL) : NULL;
        b = pe_find(base, s->id, name);
        if (pb) {                                                /* in another of the player's files */
            const PeBlock *pbase = pe_find(base, s->id, NULL);
            if (!pbase || !pe_same_block(pb, pbase)) continue;    /* edited there: stays there */
        } else if (b || (pe_is_call(s->id) && pe_find(base, s->id, NULL))) {
            if (!pe_same_block(b ? b : pe_find(base, s->id, NULL), s)) pe_note(u, "deleted", s->id, name);
            continue;                                            /* the player deleted it: stays deleted */
        } else if (!*s->id && pf >= 0) {
            continue;
        } else if (*s->id) {
            u->added += pe_is_call(s->id);
            pe_note(u, "added", s->id, name);
        }
        /* after the release's block before it, if the output has it; else after the header */
        at = -1;
        for (k = i - 1; k >= 0 && at < 0; --k)
            if (rel->blocks[k].file == rf) at = pe_slot_at(slots, n, rel->blocks[k].id);
        if (at < 0 && *s->id) at = n && !*slots[0].id ? 0 : -1;
        memmove(&slots[at + 2], &slots[at + 1], (size_t)(n - at - 1) * sizeof *slots);
        slots[at + 1].block = s;
        slots[at + 1].id = s->id;
        ++n;
    }

    for (i = 0; i < n; ++i) {
        if (*slots[i].id) ++blocks_left;
        if (!pe_put_block(&out, slots[i].block->text, slots[i].block->size)) goto fail;
    }
    uf = &u->files[u->file_count++];
    memset(uf, 0, sizeof *uf);
    snprintf(uf->name, sizeof uf->name, "%s", name);
    if (rf < 0 && !blocks_left) {
        uf->action = pf >= 0 ? PE_UPDATE_REMOVE : PE_UPDATE_SAME;
        free(out.s);
    } else if (pf >= 0 && out.n == mine->files[pf].size && (!out.n || !memcmp(out.s, mine->files[pf].text, out.n))) {
        uf->action = PE_UPDATE_SAME;
        free(out.s);
    } else {
        uf->action = PE_UPDATE_WRITE;
        uf->text = out.s ? out.s : (char *)calloc(1, 1);
        uf->size = out.n;
    }
    uf->conflicts = clash.s;
    uf->conflicts_size = clash.n;
    free(slots);
    return 1;
fail:
    free(out.s);
    free(clash.s);
    free(slots);
    return 0;
}

int pe_phone_update(const PePhoneText *base, int base_count, const PePhoneText *mine, int mine_count,
                    const PePhoneText *release, int release_count, const char *pack, PePhoneUpdate *u) {
    PeCopy b, m, r;
    int i, ok = 1;
    memset(u, 0, sizeof *u);
    if (!pe_load(&b, base, base_count, pack) || !pe_load(&m, mine, mine_count, pack) || !pe_load(&r, release, release_count, pack)) ok = 0;
    for (i = 0; ok && i < mine_count; ++i) ok = pe_update_file(u, mine[i].name, &b, &m, &r);
    for (i = 0; ok && i < release_count; ++i)
        if (pe_file_at(&m, release[i].name) < 0) ok = pe_update_file(u, release[i].name, &b, &m, &r);
    free(b.blocks);
    free(m.blocks);
    free(r.blocks);
    if (!ok) pe_phone_update_free(u);
    return ok;
}

void pe_phone_update_free(PePhoneUpdate *u) {
    int i;
    for (i = 0; i < u->file_count; ++i) {
        free(u->files[i].text);
        free(u->files[i].conflicts);
    }
    free(u->report);
    memset(u, 0, sizeof *u);
}

int pe_phone_blocks(const char *text, unsigned size, const char *pack, PePhoneBlock *out, int cap) {
    PeCopy c;
    PePhoneText one;
    int i, n = 0;
    one.name = "";
    one.text = text;
    one.size = size;
    if (!pe_load(&c, &one, 1, pack)) { free(c.blocks); return -1; }
    for (i = 0; i < c.count && n < cap; ++i, ++n) {
        snprintf(out[n].id, sizeof out[n].id, "%s", c.blocks[i].id);
        out[n].at = (unsigned)(c.blocks[i].text - text);
        out[n].size = c.blocks[i].size;
    }
    free(c.blocks);
    return n;
}

char *pe_phone_block_alone(const char *text, unsigned size, const char *pack, const char *what, unsigned *out_size) {
    PeCopy c;
    PePhoneText one;
    PeOut o = {0, 0, 0};
    const PeBlock *hit = NULL;
    int i;
    one.name = "";
    one.text = text;
    one.size = size;
    if (!pe_load(&c, &one, 1, pack)) { free(c.blocks); return NULL; }
    for (i = 0; i < c.count; ++i) if (!strcmp(c.blocks[i].id, what)) hit = &c.blocks[i];
    if (hit) {
        for (i = 0; i < c.count; ++i)                            /* its file's header and [defaults] */
            if (!*c.blocks[i].id || !strcmp(c.blocks[i].id, "defaults")) (void)pe_put_block(&o, c.blocks[i].text, c.blocks[i].size);
        if (!pe_put_block(&o, hit->text, hit->size)) { free(o.s); o.s = NULL; }
    }
    free(c.blocks);
    if (out_size) *out_size = o.n;
    return o.s;
}
