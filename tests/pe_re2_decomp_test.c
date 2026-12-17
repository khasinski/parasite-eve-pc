/* RE-Play's RE2 script tables against the RE2 decompilation (mods/pe_re_play/pe_re2_decomp.h, generated
 * by tools/re2_decomp_tables.py; docs/RE2_SCRIPT_COMMANDS.md). No disc and no decompilation needed: the
 * generated header carries what was taken from it.
 *
 *   - the record sizes RE-Play's reader steps (pe_imp_rdt.c k_re2_sizes) agree with every size a
 *     decompiled handler states;
 *   - every RE-Play opcode in pe_re_scd.c is one of the decompilation's;
 *   - every case in pe_re_scd.c names, in its comment, the decompiled file and function of each
 *     opcode it handles ("FILE.C Name");
 *   - every entry of pe_re_sce.c's Sce_jmp_tbl runs the decompiled function named for its opcode, and
 *     pe_re_scd.c has no case of its own for it;
 *   - every opcode RE-Play handles is marked in tools/re2_command_status.tsv: decompiled (RE2's own
 *     function runs, Sce_jmp_tbl), matched or approximate (RE-Play's own case).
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
static const char *const k_files[] = PE_RE2_OP_FILES;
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

static unsigned char handled[PE_RE2_OP_COUNT];   /* 1: a case in pe_re_scd.c, 2: Sce_jmp_tbl in pe_re_sce.c */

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
    /* every "case OP_X:" line names, for each opcode on it, the decompiled file and function in its
     * comment ("FILE.C Name", the name as a whole word) */
    unsigned lines = 0;
    for (const char *line = s; line && *line; ) {
        const char *eol = strchr(line, '\n');
        const size_t len = eol ? (size_t)(eol - line) : strlen(line);
        const char *cm = NULL;
        for (const char *q = line; q + 1 < line + len; q++)
            if (q[0] == '/' && q[1] == '*') { cm = q; break; }
        const size_t cml = cm ? (size_t)(line + len - cm) : 0;
        int any = 0;
        for (const char *c = line; (c = strstr(c, "case OP_")) && c < line + len; c += 8) {
            if (cm && c > cm) break;
            const size_t n = ident(c + 5);
            int op = -1;
            for (int i = 0; i < nops; i++)
                if (ops[i].len == n && !memcmp(ops[i].name, c + 5, n)) op = ops[i].op;
            CHECK(op >= 0, "pe_re_scd.c: case %.*s isn't one of RE-Play's opcodes", (int)n, c + 5);
            if (op < 0) continue;
            any = 1, handled[op] = 1;
            const char *name = k_names[op], *file = k_files[op];
            int named = 0, filed = 0;
            const size_t nl = strlen(name), fl = strlen(file);
            for (size_t i = 0; cm && i + nl <= cml; i++)
                if (!memcmp(cm + i, name, nl) && !(isalnum((unsigned char)cm[i - 1]) || cm[i - 1] == '_') &&
                    !(i + nl < cml && (isalnum((unsigned char)cm[i + nl]) || cm[i + nl] == '_'))) named = 1;
            for (size_t i = 0; cm && i + fl <= cml; i++)
                if (!memcmp(cm + i, file, fl)) filed = 1;
            CHECK(named && filed, "pe_re_scd.c: case %.*s doesn't name its decompiled function (%s %s)",
                  (int)n, c + 5, file, name);
        }
        lines += any;
        line = eol ? eol + 1 : NULL;
    }
    printf("RE-Play opcodes: %d; case lines, each naming its decompiled function: %u\n", nops, lines);
    free(s);
}

/* pe_re_sce.c's Sce_jmp_tbl: "[PE_RE2_OP_X] = Function," for RE2's function of opcode X, defined there */
static void table(const char *root) {
    char *s = slurp(root, "mods/pe_re_play/pe_re_sce.c");
    const char *p = strstr(s, "static SCE_JMP_FUNC Sce_jmp_tbl[PE_RE2_OP_COUNT] =");
    CHECK(p, "pe_re_sce.c: Sce_jmp_tbl not found");
    if (p) p = strchr(p, '{');
    unsigned entries = 0;
    for (const char *end = p ? strstr(p, "};") : NULL; p && end && (p = strstr(p, "[PE_RE2_OP_")) && p < end; ) {
        const char *nm = p + 1;
        const size_t n = ident(nm);
        const int op = op_of(nm, n);
        const char *f = p + 1 + n;
        while (*f == ']' || *f == ' ' || *f == '=') f++;
        const size_t fl = ident(f);
        p = f + fl;
        CHECK(op >= 0, "pe_re_sce.c: Sce_jmp_tbl names %.*s, not a decompiled opcode", (int)n, nm);
        if (op < 0) continue;
        CHECK(strlen(k_names[op]) == fl && !memcmp(f, k_names[op], fl),
              "pe_re_sce.c: Sce_jmp_tbl[0x%02X] is %.*s, the decompilation's is %s", op, (int)fl, f, k_names[op]);
        char def[96];
        snprintf(def, sizeof def, "ULONG %s(", k_names[op]);
        CHECK(strstr(s, def), "pe_re_sce.c: %s isn't defined there", k_names[op]);
        CHECK(handled[op] != 1, "0x%02X %s: both Sce_jmp_tbl and a case in pe_re_scd.c handle it", op, k_names[op]);
        CHECK(handled[op] != 2, "pe_re_sce.c: Sce_jmp_tbl[0x%02X] given twice", op);
        handled[op] = 2, entries++;
    }
    CHECK(entries > 0, "pe_re_sce.c: Sce_jmp_tbl is empty");
    printf("RE2's own functions run (pe_re_sce.c Sce_jmp_tbl): %u\n", entries);
    free(s);
}

/* tools/re2_command_status.tsv: every command RE-Play handles is marked: decompiled when RE2's own
 * function runs it, else matched or approximate */
static void statuses(const char *root) {
    char *s = slurp(root, "tools/re2_command_status.tsv");
    unsigned char seen[PE_RE2_OP_COUNT] = {0};
    unsigned matched = 0, approximate = 0, decompiled = 0;
    for (char *line = s; line && *line; ) {
        char *eol = strchr(line, '\n');
        if (eol) *eol = 0;
        if (*line && *line != '#') {
            char *tab = strchr(line, '\t');
            const unsigned long op = strtoul(line, NULL, 0);
            const char *st = tab ? tab + 1 : "";
            const size_t sl = strcspn(st, "\t");
            const int dec = sl == 10 && !strncmp(st, "decompiled", 10);
            const int ok = dec || (sl == 7 && !strncmp(st, "matched", 7)) || (sl == 11 && !strncmp(st, "approximate", 11));
            CHECK(op < PE_RE2_OP_COUNT && ok, "re2_command_status.tsv: bad row \"%s\"", line);
            if (op < PE_RE2_OP_COUNT && ok) {
                CHECK(!seen[op], "re2_command_status.tsv: 0x%02lX listed twice", op);
                CHECK(handled[op], "re2_command_status.tsv: 0x%02lX %s isn't handled by RE-Play", op, k_names[op]);
                CHECK(!handled[op] || !dec || handled[op] == 2,
                      "re2_command_status.tsv: 0x%02lX %s is marked decompiled but isn't in Sce_jmp_tbl", op, k_names[op]);
                CHECK(!handled[op] || dec || handled[op] != 2,
                      "re2_command_status.tsv: 0x%02lX %s runs RE2's own function: mark it decompiled", op, k_names[op]);
                seen[op] = 1, matched += sl == 7, approximate += sl == 11, decompiled += dec;
            }
        }
        line = eol ? eol + 1 : NULL;
    }
    for (unsigned op = 0; op < PE_RE2_OP_COUNT; op++)
        CHECK(!handled[op] || seen[op], "re2_command_status.tsv: 0x%02X %s is handled but has no status",
              op, k_names[op]);
    printf("commands handled: %u by RE2's own function, %u matched with it, %u approximate\n", decompiled, matched,
           approximate);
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
    table(root);
    statuses(root);
    printf(s_failed ? "pe_re2_decomp_test: FAILED\n" : "pe_re2_decomp_test: all tests passed\n");
    return s_failed;
}
