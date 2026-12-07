/* Language translation overlays for Phone Calls (Phase 3, design section 9).
 *
 * A translation file uses the same readable text format as call files, under pe_calls/lang/<code>/.
 * Translations match by call key and replace the call's caller and dialogue lines as a whole:
 * content, speaker order, and line count may adapt freely when a literal translation does not make
 * sense in the target language. `english = <hex8>` records the English fingerprint when translated
 * as a staleness hint for Check calls; a mismatch never blocks the translation from playing.
 * Pure: no game state, so tests link it alone. */
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_phone_core.h"

static void pe_lrep(PePhoneProblem fn, void *user, const char *file, int line, const char *fmt, ...) {
    char buf[240];
    va_list ap;
    if (!fn) return;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    fn(user, file, line, buf);
}

static char *pe_ltrim(char *s) {
    char *e;
    while (*s == ' ' || *s == '\t') ++s;
    e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r')) *--e = 0;
    return s;
}

static int pe_leq(const char *a, const char *b) {
    for (; *a && *b; ++a, ++b) if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
    return !*a && !*b;
}

static const char *pe_lkeep(PePhoneLangOverlay *ov, const char *s) {
    const int n = (int)strlen(s);
    char *out;
    if (ov->text_used + n + 1 > PE_PHONE_LANG_TEXT) return NULL;
    out = ov->text + ov->text_used;
    memcpy(out, s, (size_t)n + 1);
    ov->text_used += n + 1;
    return out;
}

/* Basic UTF-8 sanity check (no control bytes other than tab/space, valid continuation bytes). */
static int pe_utf8_ok(const char *s) {
    const unsigned char *p = (const unsigned char *)s;
    if (!s || !*s) return 0;
    while (*p) {
        if (*p < 0x20) {
            if (*p != '\t') return 0;
            ++p;
        } else if (*p < 0x80) {
            ++p;
        } else if ((*p & 0xE0) == 0xC0) {
            if ((p[1] & 0xC0) != 0x80) return 0;
            p += 2;
        } else if ((*p & 0xF0) == 0xE0) {
            if ((p[1] & 0xC0) != 0x80 || (p[2] & 0xC0) != 0x80) return 0;
            p += 3;
        } else if ((*p & 0xF8) == 0xF0) {
            if ((p[1] & 0xC0) != 0x80 || (p[2] & 0xC0) != 0x80 || (p[3] & 0xC0) != 0x80) return 0;
            p += 4;
        } else {
            return 0;
        }
    }
    return 1;
}

void pe_phone_lang_clear(PePhoneLangOverlay *ov) {
    if (ov) memset(ov, 0, sizeof *ov);
}

int pe_phone_lang_parse(PePhoneLangOverlay *ov, const char *file, const char *pack, const char *src, unsigned size,
                        PePhoneProblem problem, void *user) {
    enum { L_NONE, L_CALL, L_CALLER, L_POINT, L_AREA, L_POOL };
    int sec = L_NONE, bad = 0, sec_line = 0, added = 0;
    int call_idx = -1, lines_at = 0, text_at = 0;
    char cur_name[96];
    const char *cur_val1 = NULL, *cur_val2 = NULL;
    unsigned at = 0;
    int line_no = 0;

    if (!ov || !src) return 0;
    if (size >= 3 && (unsigned char)src[0] == 0xEF && (unsigned char)src[1] == 0xBB && (unsigned char)src[2] == 0xBF)
        at = 3;

    cur_name[0] = 0;
    while (at <= size) {
        char buf[1024], *s, *eq;
        unsigned end = at, len;
        int eof = (at == size);

        if (!eof) {
            while (end < size && src[end] != '\n') ++end;
            len = end - at < sizeof buf - 1 ? end - at : (unsigned)sizeof buf - 1;
            memcpy(buf, src + at, len);
            buf[len] = 0;
            at = end + 1;
            ++line_no;
            s = pe_ltrim(buf);
            if (!*s || *s == '#') continue;
        } else {
            s = NULL;
        }

        if (eof || *s == '[') {
            /* finish previous section */
            if (sec == L_CALL && call_idx >= 0) {
                PePhoneLangCall *c = &ov->calls[call_idx];
                if (!bad && c->line_count == 0) {
                    pe_lrep(problem, user, file, sec_line, "translation %s has no lines (keeping English)", c->key);
                    bad = 1;
                }
                if (bad) {
                    ov->line_count = lines_at;
                    ov->text_used = text_at;
                    --ov->call_count;
                } else {
                    ++added;
                }
            } else if (!bad && sec == L_CALLER && cur_val1 && ov->caller_count < PE_PHONE_STORE_CALLERS) {
                ov->callers[ov->caller_count].name = pe_lkeep(ov, cur_name);
                ov->callers[ov->caller_count].display = cur_val1;
                if (ov->callers[ov->caller_count].name) ++ov->caller_count;
            } else if (!bad && (sec == L_POINT || sec == L_AREA) && cur_val1 && ov->place_count < PE_PHONE_STORE_POINTS + PE_PHONE_STORE_AREAS) {
                ov->places[ov->place_count].name = pe_lkeep(ov, cur_name);
                ov->places[ov->place_count].place = cur_val1;
                ov->places[ov->place_count].is_area = (uint8_t)(sec == L_AREA);
                if (ov->places[ov->place_count].name) ++ov->place_count;
            } else if (!bad && sec == L_POOL && (cur_val1 || cur_val2) && ov->pool_count < PE_PHONE_STORE_POOLS) {
                ov->pools[ov->pool_count].name = pe_lkeep(ov, cur_name);
                ov->pools[ov->pool_count].switch_label = cur_val1;
                ov->pools[ov->pool_count].switch_help = cur_val2;
                if (ov->pools[ov->pool_count].name) ++ov->pool_count;
            }

            if (eof) break;

            /* start new section */
            sec = L_NONE;
            bad = 0;
            call_idx = -1;
            cur_name[0] = 0;
            cur_val1 = cur_val2 = NULL;
            sec_line = line_no;
            {
                char *rb = strchr(s, ']');
                char *inside, *sp;
                if (!rb || *pe_ltrim(rb + 1)) {
                    pe_lrep(problem, user, file, line_no, "section header missing ']'");
                    continue;
                }
                *rb = 0;
                inside = pe_ltrim(s + 1);
                sp = inside;
                while (*sp && *sp != ' ' && *sp != '\t') ++sp;
                if (*sp) {
                    char *arg;
                    *sp++ = 0;
                    arg = pe_ltrim(sp);
                    snprintf(cur_name, sizeof cur_name, "%s", arg);
                    if (pe_leq(inside, "caller")) sec = L_CALLER;
                    else if (pe_leq(inside, "phone") || pe_leq(inside, "point")) sec = L_POINT;
                    else if (pe_leq(inside, "area")) sec = L_AREA;
                    else if (pe_leq(inside, "pool")) sec = L_POOL;
                    else pe_lrep(problem, user, file, line_no, "unknown translation section [%s %s]", inside, arg);
                } else {
                    char full[160];
                    if (pack && *pack && !strchr(inside, '/')) snprintf(full, sizeof full, "%s/%s", pack, inside);
                    else snprintf(full, sizeof full, "%s", inside);
                    if (ov->call_count >= PE_PHONE_STORE_CALLS) {
                        pe_lrep(problem, user, file, line_no, "too many translated calls: %s left out", full);
                        continue;
                    }
                    lines_at = ov->line_count;
                    text_at = ov->text_used;
                    call_idx = ov->call_count++;
                    memset(&ov->calls[call_idx], 0, sizeof ov->calls[call_idx]);
                    ov->calls[call_idx].key = pe_lkeep(ov, full);
                    ov->calls[call_idx].lines = &ov->lines[ov->line_count];
                    ov->calls[call_idx].line = line_no;
                    sec = L_CALL;
                    if (!ov->calls[call_idx].key) { bad = 1; }
                }
            }
            continue;
        }

        if (sec == L_NONE || bad) continue;

        /* dialogue line: them: ... / aya: ... */
        if (sec == L_CALL && ((!strncmp(s, "them:", 5) || !strncmp(s, "THEM:", 5)) ||
                              (!strncmp(s, "aya:", 4) || !strncmp(s, "AYA:", 4)))) {
            const int aya = (tolower((unsigned char)s[0]) == 'a');
            const char *txt = pe_ltrim(s + (aya ? 4 : 5));
            const char *kept;
            if (!pe_utf8_ok(txt)) {
                pe_lrep(problem, user, file, line_no, "invalid UTF-8 or empty dialogue line");
                bad = 1;
                continue;
            }
            if (ov->line_count >= PE_PHONE_STORE_LINES) {
                pe_lrep(problem, user, file, line_no, "too many translated lines");
                bad = 1;
                continue;
            }
            kept = pe_lkeep(ov, txt);
            if (!kept) { pe_lrep(problem, user, file, line_no, "out of room for translated text"); bad = 1; continue; }
            ov->lines[ov->line_count].speaker = aya ? PE_CALL_AYA : PE_CALL_CALLER;
            ov->lines[ov->line_count].text = kept;
            ++ov->line_count;
            ++ov->calls[call_idx].line_count;
            continue;
        }

        /* key = value */
        eq = strchr(s, '=');
        if (!eq) {
            pe_lrep(problem, user, file, line_no, "expected setting = value or them:/aya:");
            bad = 1;
            continue;
        }
        *eq = 0;
        {
            char *k = pe_ltrim(s), *v = pe_ltrim(eq + 1);
            if (sec == L_CALL) {
                if (pe_leq(k, "english")) {
                    char *endp = NULL;
                    unsigned long fp = strtoul(v, &endp, 16);
                    if (!*v || (endp && *pe_ltrim(endp))) {
                        pe_lrep(problem, user, file, line_no, "english = %s: expected 8-digit hex fingerprint", v);
                        bad = 1;
                    } else {
                        ov->calls[call_idx].english_fp = (uint32_t)fp;
                    }
                } else if (pe_leq(k, "caller")) {
                    if (!pe_utf8_ok(v) || !(ov->calls[call_idx].caller = pe_lkeep(ov, v))) bad = 1;
                } else if (pe_leq(k, "format")) {
                    /* optional header/marker, ignored */
                } else {
                    /* ignore non-text settings cleanly so translations can't alter game rules */
                }
            } else if (sec == L_CALLER && pe_leq(k, "name")) {
                if (!pe_utf8_ok(v) || !(cur_val1 = pe_lkeep(ov, v))) bad = 1;
            } else if ((sec == L_POINT || sec == L_AREA) && pe_leq(k, "place")) {
                if (!pe_utf8_ok(v) || !(cur_val1 = pe_lkeep(ov, v))) bad = 1;
            } else if (sec == L_POOL && pe_leq(k, "switch")) {
                if (!pe_utf8_ok(v) || !(cur_val1 = pe_lkeep(ov, v))) bad = 1;
            } else if (sec == L_POOL && pe_leq(k, "switch_help")) {
                if (!pe_utf8_ok(v) || !(cur_val2 = pe_lkeep(ov, v))) bad = 1;
            }
        }
    }
    return added;
}

static const char *pe_lang_caller(const PePhoneLangOverlay *ov, const char *name) {
    int i;
    for (i = 0; name && i < ov->caller_count; ++i)
        if (pe_leq(ov->callers[i].name, name)) return ov->callers[i].display;
    return NULL;
}

int pe_phone_lang_apply(PePhoneStore *st, const PePhoneLangOverlay *ov, PePhoneProblem problem, void *user) {
    int i, j, applied = 0;
    if (!st || !ov) return 0;

    /* translated [caller] names */
    for (i = 0; i < st->caller_count; ++i) {
        const char *tr = pe_lang_caller(ov, st->callers[i].name);
        if (tr) st->callers[i].display = tr;
    }
    /* update calls whose caller came from a translated [caller] even if the call itself isn't translated yet */
    for (i = 0; i < st->call_count; ++i) {
        PePhoneMsg *m = &st->calls[i];
        if (!m->resolved || m->dropped) continue;
        if (m->own.caller) {
            const char *tr = pe_lang_caller(ov, m->own.caller);
            if (tr) m->call.caller = tr;
        }
    }
    /* translated places (phones and areas) */
    for (i = 0; i < ov->place_count; ++i) {
        if (!ov->places[i].is_area) {
            for (j = 0; j < st->point_count; ++j)
                if (!strcmp(st->points[j].name, ov->places[i].name)) st->points[j].place = ov->places[i].place;
        } else {
            for (j = 0; j < st->area_count; ++j)
                if (!strcmp(st->areas[j].name, ov->places[i].name)) st->areas[j].place = ov->places[i].place;
        }
    }
    /* translated pool switch labels */
    for (i = 0; i < ov->pool_count; ++i) {
        for (j = 0; j < st->pool_count; ++j) {
            if (!strcmp(st->pools[j].name, ov->pools[i].name)) {
                if (ov->pools[i].switch_label) st->pools[j].switch_label = ov->pools[i].switch_label;
                if (ov->pools[i].switch_help) st->pools[j].switch_help = ov->pools[i].switch_help;
            }
        }
    }
    /* translated calls: whole-call replacement (line count and speaker order may freely adapt) */
    for (i = 0; i < ov->call_count; ++i) {
        const PePhoneLangCall *tr = &ov->calls[i];
        PePhoneMsg *m = NULL;
        for (j = 0; j < st->call_count; ++j) {
            if (st->calls[j].resolved && !st->calls[j].dropped && !strcmp(st->calls[j].call.key, tr->key)) {
                m = &st->calls[j];
                break;
            }
        }
        if (!m) continue;
        if (tr->caller) {
            const char *cd = pe_lang_caller(ov, tr->caller);
            m->call.caller = cd ? cd : tr->caller;
        }
        m->call.lines = tr->lines;
        m->call.line_count = tr->line_count;
        m->translated = 1;
        m->stale = (uint8_t)(tr->english_fp != 0 && tr->english_fp != m->fingerprint);
        if (m->stale && problem) {
            char msg[160];
            snprintf(msg, sizeof msg, "call %s: English changed since translated (still using translation)", m->call.key);
            problem(user, st->files[m->file].name, tr->line, msg);
        }
        ++applied;
    }
    return applied;
}
