/* The settings table: every setting and section kind the call files know.
 *
 * One row per setting: its name, where it may appear, the format that added it, and whether it
 * works yet. The parser checks every setting against this table, so a new setting is one row here
 * plus what it does. "Reserved" rows are known names for later phases: a file using one is told it
 * needs a newer game, never that the setting is unknown, and the file format doesn't change when
 * the feature arrives. Pure: no game state. */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_phone_core.h"

#define CALLISH (PE_SEC_CALL | PE_SEC_DEFAULTS | PE_SEC_POOL)
#define A PE_ROW_ACTIVE
#define R PE_ROW_RESERVED

static const PePhoneSettingRow k_rows[] = {
    /* a call's own settings (also in [defaults], and in [pool] as a gate or a default) */
    {"caller",   PE_SET_CALLER,   PE_SEC_CALL | PE_SEC_DEFAULTS, 1, A, "who Aya called: a [caller] name, or the name as it should show"},
    {"tone",     PE_SET_TONE,     CALLISH, 1, A, "serious or funny (F1 > Call tone picks which can come up)"},
    {"day",      PE_SET_DAY,      CALLISH, 1, A, "the story day it can play on: 1 to 6, a range 2-5, or any"},
    {"days",     PE_SET_DAY,      CALLISH, 1, A, "the same as day"},
    {"story",    PE_SET_STORY,    CALLISH, 1, A, "finer than day: the story value range, like 0x80-0xE8"},
    {"weight",   PE_SET_WEIGHT,   CALLISH, 1, A, "how often it comes up in the random draw [1]"},
    {"once",     PE_SET_ONCE,     CALLISH, 1, A, "yes: at most once per playthrough [no]"},
    {"priority", PE_SET_PRIORITY, CALLISH, 1, A, "orders calls of the same kind: higher plays first [0]"},
    {"after",    PE_SET_AFTER,    CALLISH, 1, A, "only once this call has been heard"},
    {"until",    PE_SET_UNTIL,    CALLISH, 2, A, "no longer once this call has been heard"},
    {"needs",    PE_SET_NEEDS,    CALLISH, 1, A, "conditions that must hold; !name must not hold"},
    {"rooms",    PE_SET_ROOMS,    CALLISH | PE_SEC_POINT, 1, A, "room numbers (for phones, the rooms where it is)"},
    {"room",     PE_SET_ROOMS,    CALLISH, 1, A, "the same as rooms"},
    {"phones",   PE_SET_PHONES,   CALLISH | PE_SEC_AREA, 2, A, "only at these phones (by name)"},
    {"points",   PE_SET_PHONES,   CALLISH | PE_SEC_AREA, 2, A, "the same as phones"},
    {"areas",    PE_SET_AREAS,    CALLISH | PE_SEC_AREA, 2, A, "only at phones in these areas (by name)"},
    {"pool",     PE_SET_POOL,     PE_SEC_CALL | PE_SEC_DEFAULTS | PE_SEC_PACK, 2, A, "the pool it belongs to [general]"},
    {"kind",     PE_SET_KIND,     CALLISH, 2, A, "gameplay, story or chatter"},
    {"medium",   PE_SET_MEDIUM,   CALLISH, 2, A, "call, radio, letter or note [call]"},
    {"game",     PE_SET_GAME,     CALLISH | PE_SEC_POINT, 2, A, "which game it belongs to (pe1, re2...), or any for every game [pe1]"},
    {"progress", PE_SET_PROGRESS, CALLISH, 2, A, "a game's named progress value and range, like pe1.story 0x80-0xE8"},
    {"does",     PE_SET_DOES,     CALLISH, 2, A, "actions to run when the call finishes, comma-separated (name arg, ...)"},
    {"ask",      PE_SET_ASK,      CALLISH, 2, A, "no: a gameplay call plays without Stay on the line? [yes]"},
    {"group",    PE_SET_GROUP,    CALLISH, 2, A, "at most one call of the group per playthrough"},
    {"disc",     PE_SET_DISC,     CALLISH, 2, A, "only on this disc: 1, 2, or any"},

    /* the file */
    {"format",   PE_OPT_FORMAT,   PE_SEC_FILE | PE_SEC_PACK, 2, A, "the file's format: 2 (a file without it is format 1)"},

    /* phones, points and areas */
    {"place",    PE_OPT_PLACE,    PE_SEC_POINT | PE_SEC_AREA, 2, A, "the name shown for it in F1 pages and reports"},
    {"via",      PE_OPT_VIA,      PE_SEC_POINT, 2, A, "what Aya uses there: phone, typewriter, radio [phone]"},
    {"accepts",  PE_OPT_ACCEPTS,  PE_SEC_POINT, 2, A, "the kinds of message that can arrive there, in order [call]"},
    {"per_save", PE_OPT_PER_SAVE, PE_SEC_POINT, 2, A, "at most this many messages after one save [1]"},
    {"sound",    PE_OPT_SOUND,    PE_SEC_POINT, 2, A, "the dial sound (hex), or none"},
    {"replace",  PE_OPT_REPLACE,  PE_SEC_POINT | PE_SEC_AREA | PE_SEC_POOL, 2, A, "yes: replaces an earlier one of the same name"},

    /* pools */
    {"parent",   PE_OPT_PARENT,   PE_SEC_POOL, 2, A, "the pool it sits in [general]"},
    {"share",    PE_OPT_SHARE,    PE_SEC_POOL, 2, A, "how often it is chosen against its sibling pools [1]"},
    {"limit",    PE_OPT_LIMIT,    PE_SEC_POOL, 2, A, "like 2 per day, 1 per visit, 1 per phone or 3 per playthrough"},
    {"cooldown", PE_OPT_COOLDOWN, PE_SEC_POOL, 2, A, "at least N other calls between two of its calls"},
    {"switch",   PE_OPT_SWITCH,   PE_SEC_POOL, 2, A, "makes an F1 on/off row with this label"},
    {"switch_default", PE_OPT_SWITCH_DEFAULT, PE_SEC_POOL, 2, A, "on or off"},
    {"switch_help", PE_OPT_SWITCH_HELP, PE_SEC_POOL, 2, A, "the F1 row's help line"},
    {"fallback", PE_OPT_FALLBACK, PE_SEC_POOL, 2, A, "yes: only when nothing else fits"},
    {"prefer",   PE_OPT_PREFER,   PE_SEC_POOL, 2, A, "mixed, nearest or boost ([pool general] only)"},
    {"boost",    PE_OPT_BOOST,    PE_SEC_POOL, 2, A, "phone 4, area 3, day 2... ([pool general] only)"},

    /* packs and callers */
    {"title",    PE_OPT_TITLE,    PE_SEC_PACK, 2, A, "the pack's title"},
    {"author",   PE_OPT_AUTHOR,   PE_SEC_PACK, 2, A, "who wrote it"},
    {"version",  PE_OPT_VERSION,  PE_SEC_PACK, 2, A, "its version"},
    {"language", PE_OPT_LANGUAGE, PE_SEC_PACK, 2, A, "the language it is written in [en]"},
    {"enabled",  PE_OPT_ENABLED,  PE_SEC_PACK, 2, A, "no: the whole pack is left out"},
    {"updates",  PE_OPT_UPDATES,  PE_SEC_PACK, 2, A, "no: the game never updates this pack's files"},
    {"retired",  PE_OPT_RETIRED,  PE_SEC_PACK, 2, A, "keys removed for good; they can't be used again"},
    {"name",     PE_OPT_NAME,     PE_SEC_CALLER, 2, A, "how the character's name shows"},

    /* later phases */
    {"deliver",  PE_OPT_DELIVER,  CALLISH, 2, R, "now or keep"},
    {"was",      PE_OPT_WAS,      PE_SEC_CALL, 2, R, "the key it had before it was renamed"},
    {"from",     PE_OPT_FROM,     PE_SEC_CALL | PE_SEC_DEFAULTS, 2, R, "a letter's sender (a [caller] name)"},
    {"pose",     PE_OPT_POSE,     PE_SEC_POINT, 2, R, "Aya's pose at this phone"},
};

static int pe_same(const char *a, const char *b) {
    for (; *a && *b; ++a, ++b) if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
    return !*a && !*b;
}

const PePhoneSettingRow *pe_phone_setting_find(const char *name) {
    unsigned i;
    for (i = 0; name && i < sizeof k_rows / sizeof k_rows[0]; ++i)
        if (pe_same(k_rows[i].name, name)) return &k_rows[i];
    return NULL;
}

const PePhoneSettingRow *pe_phone_setting_at(int index) {
    return index >= 0 && (unsigned)index < sizeof k_rows / sizeof k_rows[0] ? &k_rows[index] : NULL;
}

/* ---- README.txt, made from the table so it can't drift from what the game reads ---- */

typedef struct PeText { char *s; unsigned n, cap; } PeText;

static void pe_add(PeText *t, const char *s) {
    const unsigned n = (unsigned)strlen(s);
    if (!t->s && t->cap) return;                              /* out of memory before */
    if (t->n + n + 1 > t->cap) {
        unsigned cap = t->cap ? t->cap : 8192;
        char *more;
        while (t->n + n + 1 > cap) cap *= 2;
        if (!(more = (char *)realloc(t->s, cap))) { free(t->s); t->s = NULL; t->cap = 1; return; }
        t->s = more;
        t->cap = cap;
    }
    memcpy(t->s + t->n, s, n + 1);
    t->n += n;
}

static void pe_rows(PeText *t, unsigned section, int status) {
    char line[256];
    unsigned i;
    for (i = 0; i < sizeof k_rows / sizeof k_rows[0]; ++i) {
        if (!(k_rows[i].sections & section) || k_rows[i].status != status) continue;
        snprintf(line, sizeof line, "#   %-15s %s\n", k_rows[i].name, k_rows[i].help);
        pe_add(t, line);
    }
}

char *pe_phone_readme(unsigned *size) {
    static const struct { unsigned section; const char *title; } k_parts[] = {
        {PE_SEC_CALL, "A call: [pack/name], or [name] inside a pack's folder"},
        {PE_SEC_DEFAULTS, "[defaults]: the first section of a file, for every call in it (a call's own setting wins)"},
        {PE_SEC_POINT, "[phone name]: where calls can reach Aya"},
        {PE_SEC_AREA, "[area name]: phones, and other areas, under one name"},
        {PE_SEC_POOL, "[pool name]: calls that share settings, a share of the random draw, limits and a switch"},
        {PE_SEC_PACK, "[pack name]: in a pack folder's pack.txt"},
        {PE_SEC_CALLER, "[caller name]: a character's name, written once"},
        {PE_SEC_FILE, "Before the first section"},
    };
    PeText t = {0, 0, 0};
    unsigned i;
    pe_add(&t,
        "# Phone Calls: how call files are written\n"
        "#\n"
        "# The game writes this file at every start, from the settings it reads, so it is always\n"
        "# up to date. Editing it changes nothing.\n"
        "#\n"
        "# Each folder here is a pack (pe1 is the game's own); a .txt file directly in this folder is read\n"
        "# too. Start a file with \"format = 2\". A file without it is read as the first format, as before.\n"
        "#\n"
        "# A call:\n"
        "#   [park_wall]                  its key: saves remember calls by key, so keep it once it has played\n"
        "#   caller = cathy               a [caller] name, or the name as it should show\n"
        "#   phones = central_park        where (phones, areas or rooms); left out: any phone\n"
        "#   them: Hello?                 a line the person Aya called says\n"
        "#   aya: It's me.                a line Aya says\n"
        "#\n"
        "# Which value a call gets, strongest first: its own setting, its file's [defaults], its pack's\n"
        "# [defaults] (in pack.txt), its pool, the game's default (in [brackets] below).\n"
        "#\n"
        "# Text: letters, digits, spaces and . , : ! ? ' - + * % / only. {name} is Aya's name.\n"
        "# Mistakes are listed in pe_mods.log with the file and line; that call is left out, the rest load.\n"
        "# If you break one of the game's own calls, the game's version plays until you fix yours.\n");
    for (i = 0; i < sizeof k_parts / sizeof k_parts[0]; ++i) {
        pe_add(&t, "#\n# ---- ");
        pe_add(&t, k_parts[i].title);
        pe_add(&t, " ----\n");
        pe_rows(&t, k_parts[i].section, PE_ROW_ACTIVE);
    }
    pe_add(&t, "#\n# ---- Coming in a later version (known now, so files using them are told so) ----\n");
    pe_rows(&t, ~0u, PE_ROW_RESERVED);
    if (size) *size = t.s ? t.n : 0;
    return t.s;
}

unsigned pe_phone_section_kind(const char *word) {
    static const struct { const char *word; unsigned kind; } k[] = {
        {"phone", PE_SEC_POINT}, {"point", PE_SEC_POINT}, {"area", PE_SEC_AREA}, {"pool", PE_SEC_POOL},
        {"pack", PE_SEC_PACK}, {"caller", PE_SEC_CALLER}, {"defaults", PE_SEC_DEFAULTS},
    };
    unsigned i;
    for (i = 0; word && i < sizeof k / sizeof k[0]; ++i) if (pe_same(k[i].word, word)) return k[i].kind;
    return 0;
}
