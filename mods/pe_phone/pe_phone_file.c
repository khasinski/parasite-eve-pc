/* Reading call files (pe_calls/README.txt, from pe_phone_readme, explains the format for writers).
 * Pure: bytes in, sections out, mistakes reported through a callback with the file and line.
 *
 *   # a note                     (a line starting with #; blank lines are ignored)
 *   format = 2                   before any section: the file's format (none: format 1)
 *   [pack/name]                  a call: its key ([name] alone in a pack folder)
 *   [phone name]                 also [point], [area], [pool], [pack], [caller] and [defaults]
 *   setting = value              checked against the settings table (pe_phone_settings.c)
 *   them: text / aya: text       a line of the call, in order
 *
 * A call is kept only if all of it is valid; otherwise every mistake in it is reported and the call
 * is left out. Names (phones, pools, callers...) are matched later, across every file, by
 * pe_phone_store_resolve. Format 1 files keep format 1's rules: an unknown setting is a note and the
 * call still loads. In format 2 it is a mistake. */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_phone_core.h"

typedef struct PeParse {
    PePhoneStore *store;
    PePhoneFile *f;
    int file;                       /* store->files index */
    PePhoneProblem problem;
    void *user;
    unsigned sec;                   /* the section being read (PE_SEC_*), 0 before the first */
    int skip;                       /* ignoring lines up to the next header */
    int sections;                   /* sections started so far */
    int sec_line, bad, stop;
    PePhoneMsg *msg;
    PePhonePoint pt;                /* other sections are read into these, then merged (pe_end) */
    PePhoneArea ar;
    PePhonePool pl;
    PePhonePack pk;
    PePhoneCaller cl;
    int replace;
    int lines_at, rooms_at, text_at; /* store marks: undone if the call is dropped */
    int added;
} PeParse;

static void pe_report(PeParse *p, int line, const char *fmt, const char *arg) {
    char what[240];
    snprintf(what, sizeof what, fmt, arg ? arg : "");
    if (p->problem) p->problem(p->user, p->f ? p->f->name : "?", line, what);
}

static const char *pe_keep(PeParse *p, const char *s, int n) {
    PePhoneStore *st = p->store;
    char *out;
    if (st->text_used + n + 1 > PE_PHONE_STORE_TEXT) return NULL;
    out = st->text + st->text_used;
    memcpy(out, s, (size_t)n);
    out[n] = 0;
    st->text_used += n + 1;
    return out;
}

static const char *pe_keeps(PeParse *p, const char *s) { return pe_keep(p, s, (int)strlen(s)); }

static char *pe_trim(char *s) {
    char *e;
    while (*s == ' ' || *s == '\t') ++s;
    e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r')) *--e = 0;
    return s;
}

static int pe_eq(const char *a, const char *b) {
    for (; *a && *b; ++a, ++b) if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
    return !*a && !*b;
}

static int pe_number(const char *s, long *out) {
    char *end;
    long v;
    if (!*s) return 0;
    v = strtol(s, &end, 0);
    if (*pe_trim(end)) return 0;
    *out = v;
    return 1;
}

/* "1", "2-5", "any" (or empty): from..to, 0 0 for any. */
static int pe_range(const char *s, long *from, long *to) {
    char buf[64], *dash;
    if (!*s || pe_eq(s, "any")) { *from = *to = 0; return 1; }
    snprintf(buf, sizeof buf, "%s", s);
    dash = strchr(buf + 1, '-');
    if (!dash) return pe_number(buf, from) && (*to = *from, 1);
    *dash = 0;
    return pe_number(pe_trim(buf), from) && pe_number(pe_trim(dash + 1), to) && *from <= *to;
}

/* A name: letters, digits and . _ - /, up to 63 characters. */
static int pe_name_ok(const char *s) {
    int n = 0;
    for (; s[n]; ++n)
        if (n >= 63 || !(isalnum((unsigned char)s[n]) || s[n] == '.' || s[n] == '_' || s[n] == '-' || s[n] == '/')) return 0;
    return n > 0;
}

/* A list of names separated by spaces or commas, each passing `ok`, kept with single spaces.
 * "any", "none", "-" or nothing: an empty list (NULL). Returns 0 on a bad name (reported). */
static int pe_list(PeParse *p, int line, const char *setting, const char *value, int (*ok)(const char *),
                   const char **out) {
    char buf[1024], joined[1024], *tok;
    int n = 0;
    *out = NULL;
    if (!*value || pe_eq(value, "any") || pe_eq(value, "none") || pe_eq(value, "-")) return 1;
    snprintf(buf, sizeof buf, "%s", value);
    joined[0] = 0;
    for (tok = strtok(buf, " ,\t"); tok; tok = strtok(NULL, " ,\t")) {
        if (!ok(tok)) {
            char what[160];
            snprintf(what, sizeof what, "%s: %s", setting, tok);
            pe_report(p, line, "%s is not a name this setting takes (letters, digits, . _ - /)", what);
            return 0;
        }
        n += snprintf(joined + n, sizeof joined - (size_t)n, "%s%s", n ? " " : "", tok);
        if (n >= (int)sizeof joined - 1) { pe_report(p, line, "%s: the list is too long", setting); return 0; }
    }
    if (n && !(*out = pe_keeps(p, joined))) { pe_report(p, line, "out of room for text%s", ""); return 0; }
    return 1;
}

static int pe_condition_ok(const char *s) { return pe_phone_condition_name_ok(*s == '!' ? s + 1 : s); }
static int pe_room_ok(const char *s) {      /* a room as the game names it: 75, 1-03, dryfield_motel */
    int n = 0;
    for (; s[n]; ++n) if (n >= 23 || !(isalnum((unsigned char)s[n]) || s[n] == '-' || s[n] == '_' || s[n] == '.')) return 0;
    return n > 0;
}

static int pe_yes_no(const char *value, int *out) {
    if (pe_eq(value, "yes") || pe_eq(value, "on")) { *out = 1; return 1; }
    if (pe_eq(value, "no") || pe_eq(value, "off")) { *out = 0; return 1; }
    return 0;
}

/* A text the player sees (a caller's name, a place): only what the game's font shows. */
static int pe_shown(PeParse *p, int line, const char *setting, const char *value, const char **out) {
    if (!*value || !pe_phone_text_ok(value)) {
        pe_report(p, line, "%s: only letters, digits, spaces and . , : ! ? ' - + * %% /", setting);
        return 0;
    }
    if (!(*out = pe_keeps(p, value))) { pe_report(p, line, "out of room for text%s", ""); return 0; }
    return 1;
}

/* A setting every call can have (PE_SET_*), into `s`. 0: a mistake (reported). */
static int pe_call_setting(PeParse *p, int line, int id, const char *name, char *value, PePhoneSettings *s) {
    long a, b;
    switch (id) {
    case PE_SET_CALLER:                                 /* a [caller] name (chief_baker) or the name as shown */
        if (pe_name_ok(value) && !strchr(value, '/') && !pe_phone_text_ok(value)) {
            if (!(s->caller = pe_keeps(p, value))) { pe_report(p, line, "out of room for text%s", ""); return 0; }
        } else if (!pe_shown(p, line, "caller", value, &s->caller)) {
            return 0;
        }
        break;
    case PE_SET_TONE:
        if (pe_eq(value, "serious")) s->tone = PE_CALL_SERIOUS;
        else if (pe_eq(value, "funny")) s->tone = PE_CALL_FUNNY;
        else { pe_report(p, line, "tone = %s: serious or funny", value); return 0; }
        break;
    case PE_SET_DAY:
        if (!pe_range(value, &a, &b) || a < 0 || b > 6) { pe_report(p, line, "day = %s: 1 to 6, a range like 2-5, or any", value); return 0; }
        s->day_from = (int)a;
        s->day_to = (int)b;
        break;
    case PE_SET_STORY:
        if (!pe_range(value, &a, &b) || a < 0) { pe_report(p, line, "story = %s: a value or range like 0x80-0xE8, or any", value); return 0; }
        s->story_from = (unsigned)a;
        s->story_to = (unsigned)b;
        break;
    case PE_SET_WEIGHT:
        if (!pe_number(value, &a) || a < 1 || a > 1000) { pe_report(p, line, "weight = %s: a number from 1", value); return 0; }
        s->weight = (int)a;
        break;
    case PE_SET_PRIORITY:
        if (!pe_number(value, &a) || a < 0 || a > 1000) { pe_report(p, line, "priority = %s: 0 or more", value); return 0; }
        s->priority = (int)a;
        break;
    case PE_SET_ONCE:
        if (!pe_yes_no(value, &s->once)) { pe_report(p, line, "once = %s: yes or no", value); return 0; }
        break;
    case PE_SET_AFTER:
        if (!pe_list(p, line, name, value, pe_name_ok, &s->after)) return 0;
        if (s->after && strchr(s->after, ' ')) { pe_report(p, line, "after: one call's key%s", ""); return 0; }
        break;
    case PE_SET_UNTIL:
        if (!pe_list(p, line, name, value, pe_name_ok, &s->until)) return 0;
        if (s->until && strchr(s->until, ' ')) { pe_report(p, line, "until: one call's key%s", ""); return 0; }
        break;
    case PE_SET_NEEDS: {
        char buf[512], *tok;
        snprintf(buf, sizeof buf, "%s", value);
        for (tok = strtok(buf, " ,\t"); tok; tok = strtok(NULL, " ,\t"))
            if (!pe_condition_ok(tok)) {
                pe_report(p, line, "needs: %s is not a condition name (letters, digits, . _ -, ! in front for not)", tok);
                return 0;
            }
        if (!pe_list(p, line, name, value, pe_condition_ok, &s->needs)) return 0;
        break;
    }
    case PE_SET_ROOMS:
        if (!pe_list(p, line, name, value, pe_room_ok, &s->rooms)) return 0;
        break;
    case PE_SET_PHONES:
        if (!pe_list(p, line, name, value, pe_name_ok, &s->phones)) return 0;
        break;
    case PE_SET_AREAS:
        if (!pe_list(p, line, name, value, pe_name_ok, &s->areas)) return 0;
        break;
    case PE_SET_POOL:
        if (!pe_list(p, line, name, value, pe_name_ok, &s->pool)) return 0;
        if (s->pool && strchr(s->pool, ' ')) { pe_report(p, line, "pool: one pool's name%s", ""); return 0; }
        break;
    case PE_SET_KIND:
        if (pe_eq(value, "gameplay")) s->kind = PE_CALL_KIND_GAMEPLAY;
        else if (pe_eq(value, "story")) s->kind = PE_CALL_KIND_STORY;
        else if (pe_eq(value, "chatter")) s->kind = PE_CALL_KIND_CHATTER;
        else if (pe_eq(value, "crossover")) {             /* format 1's crossover calls: story calls in the crossover pool */
            s->kind = PE_CALL_KIND_STORY;
            if (!(s->set & PE_SET_BIT(PE_SET_POOL))) { s->pool = "crossover"; s->set |= PE_SET_BIT(PE_SET_POOL); }
        } else { pe_report(p, line, "kind = %s: gameplay, story or chatter", value); return 0; }
        break;
    case PE_SET_MEDIUM:
        if (pe_eq(value, "call")) s->medium = "call";
        else if (pe_eq(value, "radio")) s->medium = "radio";
        else if (pe_eq(value, "letter") || pe_eq(value, "note")) {
            pe_report(p, line, "medium = %s: works in a newer version of Phone Calls", value);
            return 0;
        } else { pe_report(p, line, "medium = %s: call, radio, letter or note", value); return 0; }
        break;
    case PE_SET_GAME:
        if (pe_eq(value, "any")) { s->game = "any"; break; }          /* every game (the design's 10.3) */
        if (!pe_list(p, line, name, value, pe_name_ok, &s->game) || !s->game || strchr(s->game, ' ')) {
            pe_report(p, line, "game = %s: one game's name, like pe1 or re2, or any", value);
            return 0;
        }
        break;
    case PE_SET_PROGRESS: {
        char *sp, *rest;
        if (pe_eq(value, "any") || pe_eq(value, "none")) {
            s->progress_name = NULL;
            s->progress_from = s->progress_to = 0;
            break;
        }
        sp = value;
        while (*sp && *sp != ' ' && *sp != '\t') ++sp;
        if (!*sp) { pe_report(p, line, "progress = %s: name and range, like pe1.story 0x80-0xE8", value); return 0; }
        *sp++ = 0;
        while (*sp == ' ' || *sp == '\t') ++sp;
        rest = sp;
        if (!pe_phone_condition_name_ok(value)) {
            pe_report(p, line, "progress: %s is not a progress name (letters, digits, . _ -)", value);
            return 0;
        }
        if (!pe_range(rest, &a, &b) || a < 0) {
            pe_report(p, line, "progress %s = %s: a value or range like 0x80-0xE8, or any", value);
            return 0;
        }
        if (!(s->progress_name = pe_keeps(p, value))) { pe_report(p, line, "out of room for text%s", ""); return 0; }
        s->progress_from = (unsigned)a;
        s->progress_to = (unsigned)b;
        break;
    }
    case PE_SET_DOES: {
        char buf[512], out[512], *at, *comma;
        size_t used = 0;
        if (pe_eq(value, "none")) { s->does = NULL; break; }
        snprintf(buf, sizeof buf, "%s", value);
        out[0] = 0;
        at = buf;
        while (*at) {
            char *item, *end, *sp;
            while (*at == ' ' || *at == '\t' || *at == ',') ++at;
            if (!*at) break;
            comma = strchr(at, ',');
            if (comma) *comma = 0;
            item = at;
            end = item + strlen(item);
            while (end > item && (end[-1] == ' ' || end[-1] == '\t')) *--end = 0;
            sp = item;
            while (*sp && *sp != ' ' && *sp != '\t') ++sp;
            if (*sp) {
                char saved = *sp;
                *sp = 0;
                if (!pe_phone_condition_name_ok(item)) {
                    pe_report(p, line, "does: %s is not an action name (letters, digits, . _ -)", item);
                    return 0;
                }
                *sp = saved;
            } else if (!pe_phone_condition_name_ok(item)) {
                pe_report(p, line, "does: %s is not an action name (letters, digits, . _ -)", item);
                return 0;
            }
            used += (size_t)snprintf(out + used, sizeof out - used, "%s%s", used ? ", " : "", item);
            if (!comma) break;
            at = comma + 1;
        }
        if (!out[0]) { pe_report(p, line, "does: name an action or none%s", ""); return 0; }
        if (!(s->does = pe_keeps(p, out))) { pe_report(p, line, "out of room for text%s", ""); return 0; }
        break;
    }
    case PE_SET_ASK: {
        int yes = 1;
        if (!pe_yes_no(value, &yes)) { pe_report(p, line, "ask = %s: yes or no", value); return 0; }
        s->ask_no = !yes;
        break;
    }
    case PE_SET_GROUP:
        if (pe_eq(value, "none")) { s->group = NULL; break; }
        if (!pe_list(p, line, name, value, pe_name_ok, &s->group) || !s->group || strchr(s->group, ' ')) {
            pe_report(p, line, "group = %s: one group's name, or none", value);
            return 0;
        }
        break;
    case PE_SET_DISC:
        if (pe_eq(value, "any") || pe_eq(value, "none")) { s->disc = 0; break; }
        if (!pe_number(value, &a) || a < 1 || a > 2) { pe_report(p, line, "disc = %s: 1, 2, or any", value); return 0; }
        s->disc = (int)a;
        break;
    default:
        return 0;
    }
    s->set |= PE_SET_BIT(id);
    return 1;
}

/* ---- sections ---- */

/* Remembers what was left out, so the game's own version can take its place. */
static void pe_broken(PePhoneStore *st, int file, const char *kind, const char *name) {
    PePhoneBroken *b;
    if (st->broken_count >= PE_PHONE_STORE_BROKEN || !name) return;
    b = &st->broken[st->broken_count++];
    snprintf(b->what, sizeof b->what, "%s%s%s", kind ? kind : "", kind ? " " : "", name);
    b->file = file;
}

static void pe_drop_call(PeParse *p) {
    PePhoneStore *st = p->store;
    st->line_count = p->lines_at;
    st->room_count = p->rooms_at;
    st->text_used = p->text_at;
    --st->call_count;
}

/* Merging a list: "a b" + "c" -> "a b c". */
static const char *pe_join(PeParse *p, const char *a, const char *b) {
    char buf[1024];
    if (!a) return b;
    if (!b) return a;
    snprintf(buf, sizeof buf, "%s %s", a, b);
    return pe_keeps(p, buf);
}

static void pe_fill(const char **dst, const char *src) { if (!*dst) *dst = src; }

/* A second [pool] of the same name: the options the first didn't give. */
static void pe_pool_take(PePhonePool *t, const PePhonePool *src, uint32_t add) {
    int i;
    if (add & PE_OPT_BIT(PE_OPT_SHARE)) t->share = src->share;
    if (add & PE_OPT_BIT(PE_OPT_COOLDOWN)) t->cooldown = src->cooldown;
    if (add & PE_OPT_BIT(PE_OPT_FALLBACK)) t->fallback = src->fallback;
    if (add & PE_OPT_BIT(PE_OPT_LIMIT)) { t->limit_per = src->limit_per; t->limit_count = src->limit_count; }
    if (add & PE_OPT_BIT(PE_OPT_PREFER)) t->prefer = src->prefer;
    if (add & PE_OPT_BIT(PE_OPT_BOOST)) for (i = 0; i < PE_LEVEL_COUNT; ++i) t->boost[i] = src->boost[i];
    if (add & PE_OPT_BIT(PE_OPT_SWITCH)) t->switch_label = src->switch_label;
    if (add & PE_OPT_BIT(PE_OPT_SWITCH_HELP)) t->switch_help = src->switch_help;
    if (add & PE_OPT_BIT(PE_OPT_SWITCH_DEFAULT)) t->switch_default = src->switch_default;
    t->opts |= add;
}

/* Ends the section being read: a call is kept or left out, other sections merge into the store. */
static void pe_end(PeParse *p) {
    PePhoneStore *st = p->store;
    int i;
    switch (p->sec) {
    case PE_SEC_CALL:
        if (!p->msg) break;
        if (p->msg->call.line_count == 0 && !p->bad) {
            pe_report(p, p->sec_line, "call %s has no lines (them: ... / aya: ...)", p->msg->call.key);
            p->bad = 1;
        }
        if (p->bad) {
            pe_report(p, p->sec_line, "call %s left out (see the lines above)", p->msg->call.key);
            pe_broken(st, p->file, NULL, p->msg->call.key);
            pe_drop_call(p);
        } else {
            ++p->added;
        }
        p->msg = NULL;
        break;
    case PE_SEC_POINT: {
        PePhonePoint *t = NULL;
        if (p->bad) { pe_report(p, p->sec_line, "[phone %s] left out (see the lines above)", p->pt.name); pe_broken(st, p->file, "phone", p->pt.name); break; }
        for (i = 0; i < st->point_count; ++i) if (!strcmp(st->points[i].name, p->pt.name)) t = &st->points[i];
        if (!t || p->replace) {
            if (!t) {
                if (st->point_count >= PE_PHONE_STORE_POINTS) { pe_report(p, p->sec_line, "too many phones: %s left out", p->pt.name); break; }
                t = &st->points[st->point_count++];
            }
            *t = p->pt;
        } else {                                       /* the same phone again: its rooms add up */
            t->rooms = pe_join(p, t->rooms, p->pt.rooms);
            pe_fill(&t->place, p->pt.place);
            pe_fill(&t->game, p->pt.game);
            pe_fill(&t->via, p->pt.via);
            pe_fill(&t->accepts, p->pt.accepts);
            pe_fill(&t->sound, p->pt.sound);
            if (!t->per_save) t->per_save = p->pt.per_save;
        }
        break;
    }
    case PE_SEC_AREA: {
        PePhoneArea *t = NULL;
        if (p->bad) { pe_report(p, p->sec_line, "[area %s] left out (see the lines above)", p->ar.name); pe_broken(st, p->file, "area", p->ar.name); break; }
        for (i = 0; i < st->area_count; ++i) if (!strcmp(st->areas[i].name, p->ar.name)) t = &st->areas[i];
        if (!t || p->replace) {
            if (!t) {
                if (st->area_count >= PE_PHONE_STORE_AREAS) { pe_report(p, p->sec_line, "too many areas: %s left out", p->ar.name); break; }
                t = &st->areas[st->area_count++];
            }
            *t = p->ar;
        } else {
            t->phones = pe_join(p, t->phones, p->ar.phones);
            t->areas = pe_join(p, t->areas, p->ar.areas);
            pe_fill(&t->place, p->ar.place);
        }
        break;
    }
    case PE_SEC_POOL: {
        PePhonePool *t = NULL;
        const uint32_t top_only = PE_OPT_BIT(PE_OPT_PREFER) | PE_OPT_BIT(PE_OPT_BOOST);
        if (!strcmp(p->pl.name, "general")) {              /* the top pool: only how the draw prefers */
            if (p->pl.s.set || p->pl.parent || (p->pl.opts & ~(top_only | PE_OPT_BIT(PE_OPT_REPLACE)))) {
                pe_report(p, p->sec_line, "[pool general] only takes prefer and boost: every call is in it%s", "");
                p->bad = 1;
            }
        } else if (p->pl.opts & top_only) {
            pe_report(p, p->sec_line, "[pool %s]: prefer and boost go in [pool general]", p->pl.name);
            p->bad = 1;
        }
        if (p->bad) { pe_report(p, p->sec_line, "[pool %s] left out (see the lines above)", p->pl.name); pe_broken(st, p->file, "pool", p->pl.name); break; }
        for (i = 0; i < st->pool_count; ++i) if (!strcmp(st->pools[i].name, p->pl.name)) t = &st->pools[i];
        if (!t || p->replace) {
            if (!t) {
                if (st->pool_count >= PE_PHONE_STORE_POOLS) { pe_report(p, p->sec_line, "too many pools: %s left out", p->pl.name); break; }
                t = &st->pools[st->pool_count++];
            }
            *t = p->pl;
        } else {                                       /* adds only what it didn't set before */
            const uint32_t add = p->pl.s.set & ~t->s.set;
            PePhoneSettings keep = t->s;
            if (add) {
                t->s = p->pl.s;
                t->s.set = keep.set | add;
                /* put back what the first definition already set */
                if (keep.set & PE_SET_BIT(PE_SET_TONE)) t->s.tone = keep.tone;
                if (keep.set & PE_SET_BIT(PE_SET_DAY)) { t->s.day_from = keep.day_from; t->s.day_to = keep.day_to; }
                if (keep.set & PE_SET_BIT(PE_SET_STORY)) { t->s.story_from = keep.story_from; t->s.story_to = keep.story_to; }
                if (keep.set & PE_SET_BIT(PE_SET_WEIGHT)) t->s.weight = keep.weight;
                if (keep.set & PE_SET_BIT(PE_SET_ONCE)) t->s.once = keep.once;
                if (keep.set & PE_SET_BIT(PE_SET_PRIORITY)) t->s.priority = keep.priority;
                if (keep.set & PE_SET_BIT(PE_SET_KIND)) t->s.kind = keep.kind;
                if (keep.set & PE_SET_BIT(PE_SET_NEEDS)) t->s.needs = keep.needs;
                if (keep.set & PE_SET_BIT(PE_SET_ROOMS)) t->s.rooms = keep.rooms;
                if (keep.set & PE_SET_BIT(PE_SET_PHONES)) t->s.phones = keep.phones;
                if (keep.set & PE_SET_BIT(PE_SET_AREAS)) t->s.areas = keep.areas;
                if (keep.set & PE_SET_BIT(PE_SET_MEDIUM)) t->s.medium = keep.medium;
                if (keep.set & PE_SET_BIT(PE_SET_GAME)) t->s.game = keep.game;
                if (keep.set & PE_SET_BIT(PE_SET_PROGRESS)) {
                    t->s.progress_name = keep.progress_name;
                    t->s.progress_from = keep.progress_from;
                    t->s.progress_to = keep.progress_to;
                }
                if (keep.set & PE_SET_BIT(PE_SET_DOES)) t->s.does = keep.does;
                if (keep.set & PE_SET_BIT(PE_SET_ASK)) t->s.ask_no = keep.ask_no;
                if (keep.set & PE_SET_BIT(PE_SET_GROUP)) t->s.group = keep.group;
                if (keep.set & PE_SET_BIT(PE_SET_DISC)) t->s.disc = keep.disc;
                if (keep.set & PE_SET_BIT(PE_SET_AFTER)) t->s.after = keep.after;
                if (keep.set & PE_SET_BIT(PE_SET_UNTIL)) t->s.until = keep.until;
            }
            pe_fill(&t->parent, p->pl.parent);
            pe_pool_take(t, &p->pl, p->pl.opts & ~t->opts);
        }
        break;
    }
    case PE_SEC_PACK: {
        PePhonePack *t = NULL;
        if (p->bad) { pe_report(p, p->sec_line, "[pack %s] left out (see the lines above)", p->pk.name); pe_broken(st, p->file, "pack", p->pk.name); break; }
        for (i = 0; i < st->pack_count; ++i) if (!strcmp(st->packs[i].name, p->pk.name)) t = &st->packs[i];
        if (!t) {
            if (st->pack_count >= PE_PHONE_STORE_PACKS) { pe_report(p, p->sec_line, "too many packs: %s left out", p->pk.name); break; }
            t = &st->packs[st->pack_count++];
            *t = p->pk;
        } else {
            pe_fill(&t->title, p->pk.title);
            pe_fill(&t->author, p->pk.author);
            pe_fill(&t->version, p->pk.version);
            pe_fill(&t->language, p->pk.language);
            pe_fill(&t->pool, p->pk.pool);
            t->retired = pe_join(p, t->retired, p->pk.retired);
            if (!p->pk.enabled) t->enabled = 0;
            if (!p->pk.updates) t->updates = 0;
        }
        break;
    }
    case PE_SEC_CALLER:
        if (p->bad) { pe_report(p, p->sec_line, "[caller %s] left out (see the lines above)", p->cl.name); pe_broken(st, p->file, "caller", p->cl.name); break; }
        if (!p->cl.display) { pe_report(p, p->sec_line, "[caller %s] has no name = ...", p->cl.name); break; }
        for (i = 0; i < st->caller_count; ++i)
            if (!strcmp(st->callers[i].name, p->cl.name)) { pe_report(p, p->sec_line, "[caller %s] is already used", p->cl.name); i = -1; break; }
        if (i < 0) break;
        if (st->caller_count >= PE_PHONE_STORE_CALLERS) { pe_report(p, p->sec_line, "too many callers: %s left out", p->cl.name); break; }
        st->callers[st->caller_count++] = p->cl;
        break;
    default:
        break;
    }
    p->sec = 0;
    p->bad = 0;
    p->replace = 0;
}

static void pe_start_call(PeParse *p, int line, char *key) {
    PePhoneStore *st = p->store;
    char full[160];
    int i;
    p->sec = PE_SEC_CALL;
    p->sec_line = line;
    p->msg = NULL;
    if (p->f->pack && !strchr(key, '/')) {                       /* [park_wall] in pe1/ is pe1/park_wall */
        snprintf(full, sizeof full, "%s/%s", p->f->pack, key);
    } else {
        snprintf(full, sizeof full, "%s", key);
        if (p->f->pack) {
            const size_t n = strlen(p->f->pack);
            if (strncmp(full, p->f->pack, n) || full[n] != '/') {
                pe_report(p, line, "[%s]: a call in this pack's folder belongs to its pack (leave the pack out of the key)", key);
                p->bad = 1;
            }
        }
    }
    if (!*key || strchr(full, ' ') || !strchr(full, '/') || !pe_name_ok(full)) {
        pe_report(p, line, "[%s]: a key is pack/name, without spaces, like [mine/pizza2]", key);
        p->bad = 1;
    }
    for (i = 0; i < st->call_count; ++i)
        if (!st->calls[i].dropped && !strcmp(st->calls[i].call.key, full)) { pe_report(p, line, "[%s] is already used by another call", full); p->bad = 1; }
    if (st->call_count >= PE_PHONE_STORE_CALLS) { pe_report(p, line, "too many calls: [%s] and the rest left out", full); p->skip = 1; return; }
    p->lines_at = st->line_count;
    p->rooms_at = st->room_count;
    p->text_at = st->text_used;
    p->msg = &st->calls[st->call_count++];
    memset(p->msg, 0, sizeof *p->msg);
    p->msg->file = p->file;
    p->msg->line = line;
    p->msg->pool = -1;
    p->msg->call.lines = &st->lines[st->line_count];
    if (!(p->msg->call.key = pe_keeps(p, full))) { p->msg->call.key = ""; p->bad = 1; }
}

/* A header: [key], [defaults], or [kind name]. */
static void pe_header(PeParse *p, int line, char *inside) {
    char *space = strchr(inside, ' ');
    unsigned kind;
    int i;
    pe_end(p);
    p->skip = 0;
    if (!space && pe_eq(inside, "defaults")) {
        if (p->sections > 0 || p->f->has_defaults) {
            pe_report(p, line, "[defaults] must be the first section of its file, and there is only one%s", "");
            p->skip = 1;
        } else {
            p->sec = PE_SEC_DEFAULTS;
            p->sec_line = line;
            p->f->has_defaults = 1;
        }
        ++p->sections;
        return;
    }
    ++p->sections;
    if (!space) { pe_start_call(p, line, inside); return; }
    *space = 0;
    kind = pe_phone_section_kind(inside);
    {
        char *name = pe_trim(space + 1);
        const char *kept;
        if (!kind || kind == PE_SEC_DEFAULTS) {
            pe_report(p, line, "[%s ...]: not a kind of section this game knows; the section is skipped", inside);
            p->skip = 1;
            return;
        }
        if (!pe_name_ok(name) || !(kept = pe_keeps(p, name))) {
            pe_report(p, line, "[%s]: a name is letters, digits and . _ - /", name);
            p->skip = 1;
            return;
        }
        p->sec = kind;
        p->sec_line = line;
        switch (kind) {
        case PE_SEC_POINT:
            memset(&p->pt, 0, sizeof p->pt);
            p->pt.name = kept;
            p->pt.via = pe_eq(inside, "phone") ? "phone" : NULL;
            p->pt.file = p->file;
            p->pt.line = line;
            break;
        case PE_SEC_AREA:
            memset(&p->ar, 0, sizeof p->ar);
            p->ar.name = kept;
            p->ar.file = p->file;
            p->ar.line = line;
            break;
        case PE_SEC_POOL:
            memset(&p->pl, 0, sizeof p->pl);
            p->pl.name = kept;
            p->pl.share = 1;
            p->pl.switch_default = 1;
            for (i = 0; i < PE_LEVEL_COUNT; ++i) p->pl.boost[i] = 1;
            p->pl.file = p->file;
            p->pl.line = line;
            break;
        case PE_SEC_PACK:
            memset(&p->pk, 0, sizeof p->pk);
            p->pk.name = kept;
            p->pk.enabled = p->pk.updates = 1;
            p->pk.defaults_file = -1;
            p->pk.file = p->file;
            p->pk.line = line;
            break;
        case PE_SEC_CALLER:
            memset(&p->cl, 0, sizeof p->cl);
            p->cl.name = kept;
            p->cl.file = p->file;
            p->cl.line = line;
            break;
        }
    }
}

static const char *pe_section_word(unsigned sec) {
    switch (sec) {
    case PE_SEC_CALL: return "a call";
    case PE_SEC_DEFAULTS: return "[defaults]";
    case PE_SEC_POINT: return "a [phone]";
    case PE_SEC_AREA: return "an [area]";
    case PE_SEC_POOL: return "a [pool]";
    case PE_SEC_PACK: return "a [pack]";
    case PE_SEC_CALLER: return "a [caller]";
    default: return "this place";
    }
}

/* limit = 2 per day / 1 per visit / 1 per phone / 3 per playthrough, or none. */
static int pe_limit(PeParse *p, int line, const char *value) {
    static const struct { const char *word; int per; } k[] = {
        {"day", PE_LIMIT_DAY}, {"visit", PE_LIMIT_VISIT}, {"phone", PE_LIMIT_PHONE}, {"playthrough", PE_LIMIT_PLAYTHROUGH},
    };
    char per[16], word[16];
    int n = 0, i;
    if (pe_eq(value, "none")) { p->pl.limit_per = PE_LIMIT_NONE; p->pl.limit_count = 0; return 1; }
    if (sscanf(value, "%d %15s %15s", &n, per, word) == 3 && n >= 1 && n <= 99 && pe_eq(per, "per"))
        for (i = 0; i < (int)(sizeof k / sizeof k[0]); ++i)
            if (pe_eq(word, k[i].word)) { p->pl.limit_per = k[i].per; p->pl.limit_count = n; return 1; }
    pe_report(p, line, "limit = %s: like 2 per day, 1 per visit, 1 per phone or 3 per playthrough", value);
    return 0;
}

/* boost = phone 4, area 3, day 2, disc 1, everywhere 1 (levels left out stay 1). */
static int pe_boost(PeParse *p, int line, const char *value) {
    static const char *const k[PE_LEVEL_COUNT] = {"everywhere", "disc", "day", "area", "phone"};
    char buf[160], *at, *tok;
    int i, level = -1;
    for (i = 0; i < PE_LEVEL_COUNT; ++i) p->pl.boost[i] = 1;
    snprintf(buf, sizeof buf, "%s", value);
    for (at = buf; (tok = strtok(at, " ,\t")) != NULL; at = NULL) {
        long n;
        if (level < 0) {
            for (level = 0; level < PE_LEVEL_COUNT && !pe_eq(tok, k[level]); ++level) {}
            if (level == PE_LEVEL_COUNT) { pe_report(p, line, "boost: %s isn't a level (phone, area, day, disc, everywhere)", tok); return 0; }
        } else {
            if (!pe_number(tok, &n) || n < 1 || n > 20) { pe_report(p, line, "boost: %s should be a number from 1 to 20", tok); return 0; }
            p->pl.boost[level] = (int)n;
            level = -1;
        }
    }
    if (level >= 0) { pe_report(p, line, "boost: %s has no number after it", k[level]); return 0; }
    return 1;
}

/* A setting that isn't one of a call's (PE_OPT_*), for the section being read. */
static int pe_option(PeParse *p, int line, int id, const char *name, char *value) {
    long a;
    int yes;
    switch (id) {
    case PE_OPT_PLACE:
        return pe_shown(p, line, "place", value, p->sec == PE_SEC_AREA ? &p->ar.place : &p->pt.place);
    case PE_OPT_VIA:
        return pe_list(p, line, name, value, pe_name_ok, &p->pt.via);
    case PE_OPT_ACCEPTS:
        return pe_list(p, line, name, value, pe_name_ok, &p->pt.accepts);
    case PE_OPT_PER_SAVE:
        if (!pe_number(value, &a) || a < 1 || a > 8) { pe_report(p, line, "per_save = %s: 1 to 8", value); return 0; }
        p->pt.per_save = (int)a;
        return 1;
    case PE_OPT_SOUND:
        if (!pe_eq(value, "none") && (!pe_number(value, &a) || a < 0 || a > 0xFFFF)) { pe_report(p, line, "sound = %s: a sound number like 0x87E, or none", value); return 0; }
        return (p->pt.sound = pe_keeps(p, value)) != NULL;
    case PE_OPT_REPLACE:
        if (!pe_yes_no(value, &yes)) { pe_report(p, line, "replace = %s: yes or no", value); return 0; }
        p->replace = yes;
        return 1;
    case PE_OPT_SHARE:
        if (!pe_number(value, &a) || a < 1 || a > 100) { pe_report(p, line, "share = %s: 1 to 100", value); return 0; }
        p->pl.share = (int)a;
        return 1;
    case PE_OPT_COOLDOWN:
        if (!pe_number(value, &a) || a < 0 || a > 50) { pe_report(p, line, "cooldown = %s: 0 to 50 other calls", value); return 0; }
        p->pl.cooldown = (int)a;
        return 1;
    case PE_OPT_LIMIT:
        return pe_limit(p, line, value);
    case PE_OPT_FALLBACK:
        if (!pe_yes_no(value, &p->pl.fallback)) { pe_report(p, line, "fallback = %s: yes or no", value); return 0; }
        return 1;
    case PE_OPT_SWITCH:      return pe_shown(p, line, "switch", value, &p->pl.switch_label);
    case PE_OPT_SWITCH_HELP: return pe_shown(p, line, "switch_help", value, &p->pl.switch_help);
    case PE_OPT_SWITCH_DEFAULT:
        if (!pe_yes_no(value, &p->pl.switch_default)) { pe_report(p, line, "switch_default = %s: on or off", value); return 0; }
        return 1;
    case PE_OPT_PREFER:
        if (pe_eq(value, "mixed")) p->pl.prefer = PE_PREFER_MIXED;
        else if (pe_eq(value, "nearest")) p->pl.prefer = PE_PREFER_NEAREST;
        else if (pe_eq(value, "boost")) p->pl.prefer = PE_PREFER_BOOST;
        else { pe_report(p, line, "prefer = %s: mixed, nearest or boost", value); return 0; }
        return 1;
    case PE_OPT_BOOST:
        return pe_boost(p, line, value);
    case PE_OPT_PARENT:
        if (!pe_list(p, line, name, value, pe_name_ok, &p->pl.parent)) return 0;
        if (p->pl.parent && strchr(p->pl.parent, ' ')) { pe_report(p, line, "parent: one pool's name%s", ""); return 0; }
        return 1;
    case PE_OPT_TITLE:   return pe_shown(p, line, "title", value, &p->pk.title);
    case PE_OPT_AUTHOR:  return (p->pk.author = pe_keeps(p, value)) != NULL;
    case PE_OPT_VERSION: return (p->pk.version = pe_keeps(p, value)) != NULL;
    case PE_OPT_LANGUAGE:
        return pe_list(p, line, name, value, pe_name_ok, &p->pk.language);
    case PE_OPT_ENABLED:
        if (!pe_yes_no(value, &p->pk.enabled)) { pe_report(p, line, "enabled = %s: yes or no", value); return 0; }
        return 1;
    case PE_OPT_UPDATES:
        if (!pe_yes_no(value, &p->pk.updates)) { pe_report(p, line, "updates = %s: yes or no", value); return 0; }
        return 1;
    case PE_OPT_RETIRED:
        return pe_list(p, line, name, value, pe_name_ok, &p->pk.retired);
    case PE_OPT_NAME:
        return pe_shown(p, line, "name", value, &p->cl.display);
    default:
        pe_report(p, line, "%s: not handled here", name);
        return 0;
    }
}

static void pe_setting(PeParse *p, int line, char *name, char *value) {
    const PePhoneSettingRow *row = pe_phone_setting_find(name);
    const int strict = p->f->format >= 2;
    if (p->sec == 0) {                                           /* before any section: only format */
        if (row && row->id == PE_OPT_FORMAT) {
            long a;
            if (!pe_number(value, &a) || a < 1) { pe_report(p, line, "format = %s: a format number, like 2", value); return; }
            p->f->format = (int)a;
            if (a > PE_PHONE_FORMAT_LATEST) {
                pe_report(p, line, "this file is format %s; this game reads up to format 2, so the file is left out", value);
                p->stop = 1;
                p->f->stopped = 1;
            }
            return;
        }
        pe_report(p, line, "\"%s = ...\" is outside any call: start one with [pack/name]", name);
        return;
    }
    if (!row) {
        if (strict || p->sec != PE_SEC_CALL) { pe_report(p, line, "unknown setting \"%s\"", name); p->bad = 1; }
        else pe_report(p, line, "unknown setting \"%s\" (ignored)", name);
        return;
    }
    if (row->id == PE_OPT_FORMAT) { pe_report(p, line, "format = ... goes before the first section%s", ""); p->bad = 1; return; }
    if (!(row->sections & p->sec)) {
        char what[96];
        snprintf(what, sizeof what, "%s can't be used in %s", row->name, pe_section_word(p->sec));
        pe_report(p, line, "%s", what);
        p->bad = 1;
        return;
    }
    if (row->status != PE_ROW_ACTIVE) {
        pe_report(p, line, "%s: works in a newer version of Phone Calls", row->name);
        p->bad = 1;
        return;
    }
    if (row->id < PE_SET_COUNT) {
        PePhoneSettings *s = p->sec == PE_SEC_CALL ? &p->msg->own
                           : p->sec == PE_SEC_DEFAULTS ? &p->f->defaults
                           : p->sec == PE_SEC_POOL ? &p->pl.s : NULL;
        if (p->sec == PE_SEC_PACK && row->id == PE_SET_POOL) {
            if (!pe_list(p, line, name, value, pe_name_ok, &p->pk.pool)) p->bad = 1;
            return;
        }
        if (p->sec == PE_SEC_POINT || p->sec == PE_SEC_AREA) {   /* a phone's rooms and game, an area's lists */
            PePhoneSettings tmp;
            memset(&tmp, 0, sizeof tmp);
            if (!pe_call_setting(p, line, row->id, name, value, &tmp)) { p->bad = 1; return; }
            if (p->sec == PE_SEC_POINT) {
                if (row->id == PE_SET_ROOMS) p->pt.rooms = pe_join(p, p->pt.rooms, tmp.rooms);
                else if (row->id == PE_SET_GAME) p->pt.game = tmp.game;
            } else {
                if (row->id == PE_SET_PHONES) p->ar.phones = pe_join(p, p->ar.phones, tmp.phones);
                else if (row->id == PE_SET_AREAS) p->ar.areas = pe_join(p, p->ar.areas, tmp.areas);
            }
            return;
        }
        if (!s || !pe_call_setting(p, line, row->id, name, value, s)) p->bad = 1;
        return;
    }
    if (!pe_option(p, line, row->id, name, value)) p->bad = 1;
    else if (p->sec == PE_SEC_POOL) p->pl.opts |= PE_OPT_BIT(row->id);
}

static void pe_say(PeParse *p, int line, int speaker, char *text) {
    PePhoneStore *st = p->store;
    if (!*text) { pe_report(p, line, "an empty line%s", ""); p->bad = 1; return; }
    if (!pe_phone_text_ok(text)) {
        pe_report(p, line, "\"%s\": only letters, digits, spaces, {name} and . , : ! ? ' - + * %% /", text);
        p->bad = 1;
        return;
    }
    if (st->line_count >= PE_PHONE_STORE_LINES) { pe_report(p, line, "too many lines in all the calls%s", ""); p->bad = 1; return; }
    st->lines[st->line_count].speaker = speaker;
    st->lines[st->line_count].text = pe_keeps(p, text);
    if (!st->lines[st->line_count].text) { pe_report(p, line, "out of room for text%s", ""); p->bad = 1; return; }
    ++st->line_count;
    ++p->msg->call.line_count;
}

void pe_phone_store_clear(PePhoneStore *store) {
    store->call_count = store->line_count = store->room_count = store->text_used = 0;
    store->point_count = store->area_count = store->pool_count = store->pack_count = 0;
    store->caller_count = store->file_count = store->broken_count = 0;
    store->room_name_count = 0;
}

static const char *pe_base_name(const char *path) {
    const char *s = path, *b = path;
    for (; *s; ++s) if (*s == '/' || *s == '\\') b = s + 1;
    return b;
}

int pe_phone_parse_file(PePhoneStore *store, const char *file, const char *pack, const char *src, unsigned size,
                        PePhoneProblem problem, void *user) {
    PeParse p;
    unsigned at = 0;
    int line = 0;
    memset(&p, 0, sizeof p);
    p.store = store;
    p.problem = problem;
    p.user = user;
    if (store->file_count >= PE_PHONE_STORE_FILES) {
        if (problem) problem(user, file ? file : "?", 0, "too many call files: this one is left out");
        return 0;
    }
    p.file = store->file_count++;
    p.f = &store->files[p.file];
    memset(p.f, 0, sizeof *p.f);
    p.f->name = pe_keeps(&p, file ? file : "?");
    if (!p.f->name) p.f->name = "?";
    p.f->pack = pack ? pe_keeps(&p, pack) : NULL;
    p.f->format = 1;
    p.f->is_pack_file = pack && pe_eq(pe_base_name(file ? file : ""), "pack.txt");
    if (size >= 3 && (unsigned char)src[0] == 0xEF && (unsigned char)src[1] == 0xBB && (unsigned char)src[2] == 0xBF) at = 3;   /* UTF-8 mark */
    while (at < size && !p.stop) {
        char buf[1024], *s, *colon, *eq;
        unsigned n = 0;
        ++line;
        while (at < size && src[at] != '\n') { if (n < sizeof buf - 1) buf[n++] = src[at]; ++at; }
        ++at;
        buf[n] = 0;
        s = pe_trim(buf);
        if (!*s || *s == '#') continue;
        if (*s == '[') {
            char *end = strchr(s, ']');
            if (!end) { pe_report(&p, line, "%s: a section header ends with ]", s); continue; }
            *end = 0;
            pe_header(&p, line, pe_trim(s + 1));
            continue;
        }
        if (p.skip) continue;
        colon = strchr(s, ':');
        eq = strchr(s, '=');
        if (colon && (!eq || colon < eq)) {
            char *role;
            *colon = 0;
            role = pe_trim(s);
            if (p.sec != PE_SEC_CALL || !p.msg) { pe_report(&p, line, "\"%s:\" is outside any call: start one with [pack/name]", role); continue; }
            if (pe_eq(role, "them")) pe_say(&p, line, PE_CALL_CALLER, pe_trim(colon + 1));
            else if (pe_eq(role, "aya")) pe_say(&p, line, PE_CALL_AYA, pe_trim(colon + 1));
            else if (pe_eq(role, "text") || pe_eq(role, "page")) {
                pe_report(&p, line, "\"%s:\" lines (letters and notes) work in a newer version of Phone Calls", role);
                p.bad = 1;
            } else { pe_report(&p, line, "\"%s:\": a line starts with them: or aya:", role); p.bad = 1; }
        } else if (eq) {
            *eq = 0;
            if (p.sec == PE_SEC_CALL && !p.msg) continue;
            pe_setting(&p, line, pe_trim(s), pe_trim(eq + 1));
        } else {
            pe_report(&p, line, "\"%s\": expected setting = value, them: text or aya: text", s);
            if (p.sec) p.bad = 1;
        }
    }
    if (!p.stop) pe_end(&p);
    else if (p.msg) pe_drop_call(&p);
    return p.stop ? 0 : p.added;
}

int pe_phone_parse_calls(PePhoneStore *store, const char *file, const char *src, unsigned size,
                         PePhoneProblem problem, void *user) {
    (void)pe_phone_parse_file(store, file, NULL, src, size, problem, user);
    return pe_phone_store_resolve(store, problem, user);
}

/* ---- the old loose pe1.txt (before the pe1 folder) ---- */

#define PE_STAMP "# pe1 copy "

static uint32_t pe_fnv(const char *s, unsigned n) {
    uint32_t h = 2166136261u;
    unsigned i;
    for (i = 0; i < n; ++i) { h ^= (uint8_t)s[i]; h *= 16777619u; }
    return h;
}

int pe_phone_copy_stamp(char *out, int cap, const char *builtin, unsigned builtin_size) {
    return snprintf(out, (size_t)cap, PE_STAMP "%08x: the game keeps this file up to date while you leave it "
                    "as it is. Once you change it, it's yours: newer calls go to pe1.txt.new.\n",
                    (unsigned)pe_fnv(builtin, builtin_size));
}

int pe_phone_copy_state(const char *copy, unsigned size, const char *builtin, unsigned builtin_size) {
    const unsigned stamp_len = (unsigned)strlen(PE_STAMP);
    const uint32_t now = pe_fnv(builtin, builtin_size);
    unsigned body = 0;
    char hex[9];
    uint32_t was;
    if (size < stamp_len + 8 || memcmp(copy, PE_STAMP, stamp_len)) {        /* no stamp */
        return size == builtin_size && !memcmp(copy, builtin, size) ? PE_COPY_UPDATE : PE_COPY_EDITED_NEWER;
    }
    memcpy(hex, copy + stamp_len, 8);
    hex[8] = 0;
    was = (uint32_t)strtoul(hex, NULL, 16);
    while (body < size && copy[body] != '\n') ++body;
    if (body < size) ++body;                                               /* past the stamp line */
    if (pe_fnv(copy + body, size - body) == was)                           /* unedited */
        return was == now ? PE_COPY_CURRENT : PE_COPY_UPDATE;
    return was == now ? PE_COPY_EDITED : PE_COPY_EDITED_NEWER;
}

