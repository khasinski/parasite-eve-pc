/* Upgrading a call file from format 1 to format 2 (the design's 12.4). Pure: text in, text out.
 *
 * Line by line, keeping comments, order and dialogue exactly:
 *   - "format = 2" goes in before everything (after the copy stamp, if there is one);
 *   - a rooms list that is exactly a phone's rooms becomes "phones = name", exactly an area's
 *     becomes "areas = name"; anything else stays rooms;
 *   - "phone.crossovers" in needs becomes "pool = crossover"; "kind = crossover" becomes
 *     "kind = story" with the pool;
 *   - a priority above 0 without a kind gets "kind = story" (format 2's default is chatter);
 *   - a setting format 2 doesn't read in a call is kept as a comment, so the call still loads.
 * A file already in format 2 is left as it is, so upgrading twice changes nothing. Each change is
 * one line of the report. A later format adds one more step like this one. */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_phone_core.h"

typedef struct PeBuf { char *s; unsigned n, cap; } PeBuf;

static int pe_put(PeBuf *b, const char *s, unsigned n) {
    if (b->n + n + 1 > b->cap) {
        unsigned cap = b->cap ? b->cap : 4096;
        char *more;
        while (b->n + n + 1 > cap) cap *= 2;
        if (!(more = (char *)realloc(b->s, cap))) return 0;
        b->s = more;
        b->cap = cap;
    }
    memcpy(b->s + b->n, s, n);
    b->n += n;
    b->s[b->n] = 0;
    return 1;
}
static int pe_puts(PeBuf *b, const char *s) { return pe_put(b, s, (unsigned)strlen(s)); }

/* Puts `s` in at offset `at` (moving the rest along). */
static int pe_insert(PeBuf *b, unsigned at, const char *s) {
    const unsigned n = (unsigned)strlen(s), old = b->n;
    if (!pe_put(b, s, n)) return 0;
    memmove(b->s + at + n, b->s + at, old - at);
    memcpy(b->s + at, s, n);
    return 1;
}

static void pe_said(PeBuf *report, int line, const char *key, const char *what) {
    char buf[300];
    if (key && *key) snprintf(buf, sizeof buf, "line %d [%s]: %s\n", line, key, what);
    else snprintf(buf, sizeof buf, "line %d: %s\n", line, what);
    (void)pe_puts(report, buf);
}

static int pe_is_section(const char *l, unsigned n) {
    unsigned i = 0;
    while (i < n && (l[i] == ' ' || l[i] == '\t')) ++i;
    return i < n && l[i] == '[';
}

/* "name = value" -> name (lower case) and value, trimmed. 0: not a setting line. */
static int pe_split(const char *line, unsigned n, char *name, unsigned ncap, char *value, unsigned vcap) {
    unsigned i = 0, k = 0, e;
    while (i < n && (line[i] == ' ' || line[i] == '\t')) ++i;
    if (i == n || line[i] == '#' || line[i] == '[') return 0;
    for (e = i; e < n && line[e] != '=' && line[e] != ':'; ++e) {}
    if (e == n || line[e] != '=') return 0;
    while (i < e && k + 1 < ncap) name[k++] = (char)tolower((unsigned char)line[i++]);
    while (k && (name[k - 1] == ' ' || name[k - 1] == '\t')) --k;
    name[k] = 0;
    for (i = e + 1; i < n && (line[i] == ' ' || line[i] == '\t'); ++i) {}
    for (k = 0; i < n && line[i] != '\r' && k + 1 < vcap; ) value[k++] = line[i++];
    while (k && (value[k - 1] == ' ' || value[k - 1] == '\t')) --k;
    value[k] = 0;
    return name[0] != 0;
}

static int pe_cmp_short(const void *a, const void *b) { return *(const short *)a - *(const short *)b; }

/* The rooms of a list as numbers, sorted; -1 when one isn't a plain number. */
static int pe_rooms(const char *value, short *out, int cap) {
    int n = 0;
    const char *at = value;
    while (*at) {
        char *end;
        long v;
        while (*at == ' ' || *at == ',' || *at == '\t') ++at;
        if (!*at) break;
        v = strtol(at, &end, 0);
        if (end == at || v < 1 || v > 999 || (*end && *end != ' ' && *end != ',' && *end != '\t') || n >= cap) return -1;
        out[n++] = (short)v;
        at = end;
    }
    qsort(out, (size_t)n, sizeof *out, pe_cmp_short);
    return n;
}

/* The phone (or else area) whose rooms are exactly these. */
static const PePhoneRoomSet *pe_match(const char *value, const PePhoneRoomSet *sets, int count) {
    short mine[PE_PHONE_ROOM_SET], theirs[PE_PHONE_ROOM_SET];
    const int n = pe_rooms(value, mine, PE_PHONE_ROOM_SET);
    int pass, i;
    if (n <= 0) return NULL;
    for (pass = 0; pass < 2; ++pass)
        for (i = 0; i < count; ++i) {
            if (sets[i].area != pass || sets[i].count != n) continue;
            memcpy(theirs, sets[i].rooms, (size_t)n * sizeof *theirs);
            qsort(theirs, (size_t)n, sizeof *theirs, pe_cmp_short);
            if (!memcmp(mine, theirs, (size_t)n * sizeof *mine)) return &sets[i];
        }
    return NULL;
}

/* What a call said, while its lines are copied; added lines go in when it ends. */
typedef struct PeCall {
    char key[96];
    int line;
    int priority, has_kind, has_pool, wants_pool;
    unsigned priority_at;               /* output offset just after the priority line */
    unsigned settings_at;               /* just after its last setting (or its header) */
} PeCall;

static int pe_finish(PeBuf *out, PeBuf *report, PeCall *c) {
    if (!c->key[0]) return 1;
    if (c->wants_pool && !c->has_pool) {
        if (!pe_insert(out, c->settings_at, "pool = crossover\n")) return 0;
        pe_said(report, c->line, c->key, "a crossover call: added pool = crossover");
    }
    if (c->priority > 0 && !c->has_kind) {                  /* format 2's default kind is chatter */
        if (!pe_insert(out, c->priority_at, "kind = story\n")) return 0;
        pe_said(report, c->line, c->key, "a priority without a kind: added kind = story");
    }
    memset(c, 0, sizeof *c);
    return 1;
}

/* Is `name` a setting a format 2 call reads? */
static int pe_call_reads(const char *name) {
    const PePhoneSettingRow *row = pe_phone_setting_find(name);
    return row && (row->sections & PE_SEC_CALL) && row->status == PE_ROW_ACTIVE;
}

static int pe_line_out(PeBuf *out, const char *l, unsigned n) { return pe_put(out, l, n) && pe_puts(out, "\n"); }

char *pe_phone_upgrade(const char *text, unsigned size, const PePhoneRoomSet *sets, int set_count,
                       char **report_out, unsigned *out_size) {
    PeBuf out = {0, 0, 0}, report = {0, 0, 0};
    PeCall call;
    unsigned at = 0;
    int line = 0, in_call = 0;
    char name[64], value[1024], changed[1200];
    memset(&call, 0, sizeof call);
    if (report_out) *report_out = NULL;
    /* already format 2 or later: the first setting before any section says so */
    while (at < size) {
        unsigned end = at;
        while (end < size && text[end] != '\n') ++end;
        if (pe_is_section(text + at, end - at)) break;
        if (pe_split(text + at, end - at, name, sizeof name, value, sizeof value)) {
            if (!strcmp(name, "format") && atoi(value) >= 2) return NULL;
            break;
        }
        at = end + 1;
    }
    for (at = 0; at < size; ) {
        unsigned end = at, n;
        const char *l = text + at;
        while (end < size && text[end] != '\n') ++end;
        n = end - at;
        ++line;
        if (line == 1) {                                         /* the marker: after a copy stamp */
            const int stamp = n >= 11 && !memcmp(l, "# pe1 copy ", 11);
            if (stamp && !pe_line_out(&out, l, n)) goto fail;
            if (!pe_puts(&out, "format = 2\n\n")) goto fail;
            pe_said(&report, line, NULL, "added format = 2");
            if (stamp) goto next;
        }
        if (pe_is_section(l, n)) {
            const char *close = memchr(l, ']', n);
            if (in_call && !pe_finish(&out, &report, &call)) goto fail;
            in_call = 0;
            if (!pe_line_out(&out, l, n)) goto fail;
            if (close) {
                unsigned i = 0, k = 0;
                int space = 0;
                while (l[i] != '[') ++i;
                for (++i; l + i < close; ++i) {
                    if (l[i] == ' ' || l[i] == '\t') { if (k) space = 1; continue; }
                    if (k + 1 < sizeof call.key) call.key[k++] = l[i];
                }
                call.key[k] = 0;
                in_call = !space && strcmp(call.key, "defaults") != 0;
                if (in_call) { call.line = line; call.settings_at = call.priority_at = out.n; }
                else call.key[0] = 0;
            }
            goto next;
        }
        if (in_call && pe_split(l, n, name, sizeof name, value, sizeof value)) {
            if (!strcmp(name, "rooms") || !strcmp(name, "room")) {
                const PePhoneRoomSet *hit = pe_match(value, sets, set_count);
                if (hit) {
                    snprintf(changed, sizeof changed, "%s = %s", hit->area ? "areas" : "phones", hit->name);
                    if (!pe_line_out(&out, changed, (unsigned)strlen(changed))) goto fail;
                    snprintf(changed, sizeof changed, "rooms = %s became %s = %s", value, hit->area ? "areas" : "phones", hit->name);
                    pe_said(&report, line, call.key, changed);
                } else if (!pe_line_out(&out, l, n)) goto fail;
            } else if (!strcmp(name, "needs") && strstr(value, "phone.crossovers")) {
                char kept[1024] = "", buf[1024], *tok;
                snprintf(buf, sizeof buf, "%s", value);
                for (tok = strtok(buf, " ,\t"); tok; tok = strtok(NULL, " ,\t"))
                    if (strcmp(tok, "phone.crossovers")) {
                        const size_t have = strlen(kept);
                        snprintf(kept + have, sizeof kept - have, "%s%s", have ? " " : "", tok);
                    }
                call.wants_pool = 1;
                if (*kept) {
                    snprintf(changed, sizeof changed, "needs = %s", kept);
                    if (!pe_line_out(&out, changed, (unsigned)strlen(changed))) goto fail;
                }
                pe_said(&report, line, call.key, "needs phone.crossovers: now pool = crossover");
            } else if (!strcmp(name, "kind") && !strcmp(value, "crossover")) {
                call.has_kind = call.wants_pool = 1;
                if (!pe_puts(&out, "kind = story\n")) goto fail;
                pe_said(&report, line, call.key, "kind = crossover became kind = story in pool crossover");
            } else if (!pe_call_reads(name)) {
                if (!pe_puts(&out, "# (format 2 doesn't read this in a call) ") || !pe_line_out(&out, l, n)) goto fail;
                snprintf(changed, sizeof changed, "\"%s\" isn't read in format 2: kept as a comment", name);
                pe_said(&report, line, call.key, changed);
            } else {
                if (!pe_line_out(&out, l, n)) goto fail;
                if (!strcmp(name, "kind")) call.has_kind = 1;
                if (!strcmp(name, "pool")) call.has_pool = 1;
                if (!strcmp(name, "priority")) { call.priority = atoi(value); call.priority_at = out.n; }
            }
            call.settings_at = out.n;
            goto next;
        }
        if (!pe_put(&out, l, n) || (end < size && !pe_puts(&out, "\n"))) goto fail;
    next:
        at = end < size ? end + 1 : end;
    }
    if (in_call && !pe_finish(&out, &report, &call)) goto fail;
    if (!size && !pe_puts(&out, "format = 2\n")) goto fail;
    if (out_size) *out_size = out.n;
    if (report_out) *report_out = report.s; else free(report.s);
    return out.s ? out.s : (char *)calloc(1, 1);
fail:
    free(out.s);
    free(report.s);
    return NULL;
}

/* ---- fitting a call into a file with [defaults] ---- */

/* Values that mean what a format 1 call meant when it didn't set them. */
static const struct { const char *name, *value; } k_neutral[] = {
    {"day", "any"}, {"days", "any"}, {"story", "any"}, {"tone", "serious"}, {"weight", "1"}, {"once", "no"},
    {"priority", "0"}, {"after", "none"}, {"until", "none"}, {"needs", "none"}, {"rooms", "any"}, {"room", "any"},
    {"phones", "any"}, {"points", "any"}, {"areas", "any"}, {"pool", "general"}, {"kind", "chatter"},
    {"medium", "call"}, {"game", "pe1"},
};

/* The value of setting `name` in a block's lines from `from`, or NULL. */
static const char *pe_block_value(const char *block, unsigned size, unsigned from, const char *name, char *value, unsigned cap) {
    char n2[64];
    while (from < size) {
        unsigned e = from;
        while (e < size && block[e] != '\n') ++e;
        if (pe_split(block + from, e - from, n2, sizeof n2, value, cap) && !strcmp(n2, name)) return value;
        from = e + 1;
    }
    return NULL;
}

char *pe_phone_upgrade_fit(const char *block, unsigned size, const char *defaults, unsigned dsize, unsigned *out_size) {
    PeBuf out = {0, 0, 0};
    char name[64], value[1024], line[1200];
    unsigned at, head = 0;
    int i;
    while (head < size) {                                       /* past the [key] line */
        unsigned end = head;
        while (end < size && block[end] != '\n') ++end;
        const int section = pe_is_section(block + head, end - head);
        head = end < size ? end + 1 : end;
        if (section) break;
    }
    if (!pe_put(&out, block, head)) goto fail;
    for (at = 0; at < dsize; ) {
        unsigned end = at;
        while (end < dsize && defaults[end] != '\n') ++end;
        if (pe_split(defaults + at, end - at, name, sizeof name, value, sizeof value) &&
            !pe_block_value(block, size, head, name, value, sizeof value))
            for (i = 0; i < (int)(sizeof k_neutral / sizeof k_neutral[0]); ++i) {
                if (strcmp(k_neutral[i].name, name)) continue;
                if (!strcmp(name, "kind")) {                     /* a set call keeps its kind: story */
                    const char *p = pe_block_value(block, size, head, "priority", value, sizeof value);
                    snprintf(line, sizeof line, "kind = %s\n", p && atoi(p) > 0 ? "story" : "chatter");
                } else {
                    snprintf(line, sizeof line, "%s = %s\n", name, k_neutral[i].value);
                }
                if (!pe_puts(&out, line)) goto fail;
            }
        at = end + 1;
    }
    if (!pe_put(&out, block + head, size - head)) goto fail;
    if (out_size) *out_size = out.n;
    return out.s;
fail:
    free(out.s);
    return NULL;
}
