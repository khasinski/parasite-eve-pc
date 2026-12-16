/* RE-Play's RE2 script tables against the RE2 decompilation (mods/pe_re_play/pe_re2_decomp.h, generated
 * by tools/re2_decomp_tables.py; docs/RE2_SCRIPT_COMMANDS.md). No disc and no decompilation needed: the
 * generated header carries what was taken from it.
 *
 *   - the record sizes RE-Play's reader steps (pe_imp_rdt.c k_re2_sizes) agree with every size a
 *     decompiled handler states;
 *   - every RE-Play opcode in pe_re_scd.c is one of the decompilation's;
 *   - a case in pe_re_scd.c that names its decompiled function ("FILE.C Name") names the right one.
 *
 * Usage: test-re2-decomp <source root> */
#undef NDEBUG
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_re2_decomp.h"

static const char *const k_names[] = PE_RE2_OP_NAMES;
static const unsigned k_sizes[] = PE_RE2_OP_SIZES;
static int s_failed;

#define CHECK(c, ...) do { if (!(c)) { s_failed = 1; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

static char *slurp(const char *root, const char *rel) {
    char path[1024];
    snprintf(path, sizeof path, "%s/%s", root, rel);
    FILE *f = fopen(path, "rb");
    if (!f) { printf("FAIL: can't read %s\n", path); exit(1); }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *s = malloc((size_t)n + 1);
    if (!s || fread(s, 1, (size_t)n, f) != (size_t)n) exit(1);
    s[n] = 0;
    fclose(f);
    return s;
}

/* the generated enum name of opcode `op` (PE_RE2_OP_ + the function, upper case; _XX when shared) */
static int enum_name_is(unsigned op, const char *name, size_t len) {
    char want[80];
    int shared = 0;
    for (unsigned i = 0; i < PE_RE2_OP_COUNT; i++) shared += i != op && !strcmp(k_names[i], k_names[op]);
    int n = snprintf(want, sizeof want, "PE_RE2_OP_");
    for (const char *c = k_names[op]; *c && n < 70; c++) want[n++] = (char)toupper((unsigned char)*c);
    want[n] = 0;
    if (shared) snprintf(want + n, sizeof want - (size_t)n, "_%02X", op);
    return strlen(want) == len && !memcmp(want, name, len);
}

static int op_of(const char *name, size_t len) {
    for (unsigned op = 0; op < PE_RE2_OP_COUNT; op++)
        if (enum_name_is(op, name, len)) return (int)op;
    return -1;
}

static size_t ident(const char *s) {
    size_t n = 0;
    while (isalnum((unsigned char)s[n]) || s[n] == '_') n++;
    return n;
}

static void sizes(const char *root) {
    char *s = slurp(root, "mods/import/world/pe_imp_rdt.c");
    const char *p = strstr(s, "k_re2_sizes[] = {");
    CHECK(p, "pe_imp_rdt.c: k_re2_sizes not found");
    if (!p) { free(s); return; }
    p = strchr(p, '{') + 1;
    unsigned op = 0, known = 0;
    while (*p && *p != '}' && op < PE_RE2_OP_COUNT) {
        char *end;
        unsigned long v = strtoul(p, &end, 10);
        if (end == p) { p++; continue; }
        if (k_sizes[op]) {
            known++;
            CHECK(v == k_sizes[op], "opcode 0x%02X %s: RE-Play steps %lu bytes, the decompiled handler %u",
                  op, k_names[op], v, k_sizes[op]);
        }
        op++, p = end;
    }
    CHECK(op == PE_RE2_OP_COUNT, "k_re2_sizes has %u entries, the decompilation %d", op, PE_RE2_OP_COUNT);
    printf("record sizes: %u stated by the decompilation, all checked\n", known);
    free(s);
}

static void cases(const char *root) {
    char *s = slurp(root, "mods/pe_re_play/pe_re_scd.c");
    /* RE-Play's opcode names: OP_X = PE_RE2_OP_Y */
    enum { MAX = 256 };
    struct { const char *name; size_t len; int op; } ops[MAX];
    int nops = 0;
    for (const char *p = strstr(s, "OP_NOP ="); p && *p && *p != '}'; ) {
        if (!strncmp(p, "OP_", 3) && (p == s || (!isalnum((unsigned char)p[-1]) && p[-1] != '_'))) {
            const size_t n = ident(p);
            const char *q = p + n;
            while (*q == ' ') q++;
            if (*q == '=') {
                q++;
                while (*q == ' ') q++;
                const int op = op_of(q, ident(q));
                CHECK(op >= 0, "pe_re_scd.c: %.*s isn't a decompiled opcode", (int)n, p);
                if (nops < MAX) ops[nops].name = p, ops[nops].len = n, ops[nops++].op = op;
            }
            p += n;
        } else p++;
    }
    CHECK(nops > 100, "pe_re_scd.c: only %d opcodes found", nops);
    /* "case OP_X: ... FILE.C Name" on a line with one case */
    unsigned cited = 0, single = 0;
    for (const char *line = s; line && *line; ) {
        const char *eol = strchr(line, '\n');
        const size_t len = eol ? (size_t)(eol - line) : strlen(line);
        const char *c = strstr(line, "case OP_");
        if (c && c < line + len) {
            const char *again = strstr(c + 5, "case OP_");
            if (!again || again >= line + len) {
                const size_t n = ident(c + 5);
                int op = -1;
                for (int i = 0; i < nops; i++)
                    if (ops[i].len == n && !memcmp(ops[i].name, c + 5, n)) op = ops[i].op;
                const char *cm = strstr(c, "/*");
                if (op >= 0) single++;
                if (op >= 0 && cm && cm < line + len) {
                    const char *w = cm + 2;
                    while (*w == ' ') w++;
                    const size_t f = ident(w);
                    if (!strncmp(w + f, ".C ", 3)) {
                        const char *fn = w + f + 3;
                        const size_t fl = ident(fn);
                        cited++;
                        CHECK(strlen(k_names[op]) == fl && !memcmp(fn, k_names[op], fl),
                              "pe_re_scd.c: case %.*s names %.*s, the decompiled handler is %s",
                              (int)n, c + 5, (int)fl, fn, k_names[op]);
                    }
                }
            }
        }
        line = eol ? eol + 1 : NULL;
    }
    printf("RE-Play opcodes: %d; one-case lines naming their decompiled function: %u of %u\n", nops, cited, single);
    free(s);
}

int main(int argc, char **argv) {
    const char *root = argc > 1 ? argv[1] : PE_SOURCE_ROOT;
    CHECK(PE_RE2_OP_COUNT == sizeof k_names / sizeof k_names[0], "names: %d", (int)(sizeof k_names / sizeof *k_names));
    CHECK(PE_RE2_OP_COUNT == sizeof k_sizes / sizeof k_sizes[0], "sizes");
    CHECK(PE_RE2_PARTS_BE_FLAG0 == 2 && PE_RE2_PARTS_CDIR_X == 4 && PE_RE2_MEMBER_POS_X == 11,
          "SCENARIO.H constants");
    sizes(root);
    cases(root);
    printf(s_failed ? "pe_re2_decomp_test: FAILED\n" : "pe_re2_decomp_test: all tests passed\n");
    return s_failed;
}
