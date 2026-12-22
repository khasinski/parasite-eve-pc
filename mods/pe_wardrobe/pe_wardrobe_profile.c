/* The Wardrobe's profile: costumes owned and worn per (character, slot), kept across games.
 *
 * Game-agnostic: supports multi-character and multi-slot worn entries:
 *   worn <key>                       (legacy shorthand for <default_character> body <key>)
 *   worn <character> <slot> <key>    (e.g. worn leon body re2/leon_rpd; worn aya armor pe2/vest)
 * Entries for characters, slots, or packs that aren't loaded in the current session are kept as read.
 * Legacy game-specific profile import (such as PE1's pe_collection.dat) runs via host->legacy_import(). */
#include "../host/pe_file_io.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pe_profile_io.h"

#include "pe_mod_host.h"
#include "pe_wardrobe.h"
#include "pe_services.h"

#define PE_FILE         "pe_wardrobe.ini"
#define PE_LEGACY_FILE  "pe_collection.ini"   /* the Collection's, before the split */
#define PE_MAX          512
#define PE_KEY_MAX      PE_WARD_KEY_MAX
#define PE_WORN_MAX     32
#define PE_TAG_MAX      24
#define PE_FORMAT       1                     /* the first line, "format 1" */

typedef struct PeWornSlot {
    char character[PE_TAG_MAX];
    char slot[PE_TAG_MAX];
    char key[PE_KEY_MAX];
} PeWornSlot;

static char s_owned[PE_MAX][PE_KEY_MAX];
static int s_count, s_dirty;
static unsigned s_retry_frames;
static PeWornSlot s_worn[PE_WORN_MAX];
static int s_worn_count;
static char s_imported[24];            /* where the records first came from */
static char s_staged_key[PE_KEY_MAX], s_temporary[1200];
static unsigned s_revision, s_stage_revision;
static int s_staged;
static int s_newer;                    /* written by a newer format: read, never overwritten */

static const char *pe_norm_char(const char *character) {
    const char *d;
    if (character && *character) return character;
    d = pe_wardrobe_host()->default_character;
    return d && *d ? d : "default";
}

static const char *pe_norm_slot(const char *slot) { return slot && *slot ? slot : "body"; }

static int pe_index(const char *key) {
    int i;
    if (!key || !*key) return -1;
    for (i = 0; i < s_count; ++i) if (strcmp(s_owned[i], key) == 0) return i;
    return -1;
}

static int pe_worn_index(const char *character, const char *slot) {
    const char *ch = pe_norm_char(character), *sl = pe_norm_slot(slot);
    int i;
    for (i = 0; i < s_worn_count; ++i)
        if (strcmp(s_worn[i].character, ch) == 0 && strcmp(s_worn[i].slot, sl) == 0) return i;
    return -1;
}

int pe_ward_profile_owned(const char *key) {
    const PeProfileTransactionsApi *t = pe_service_get("profile_transactions", 1);
    return pe_index(key) >= 0 || (t && t->struct_size >= sizeof *t && t->pending("pe_wardrobe/ownership", key));
}

void pe_ward_profile_own(const char *key) {
    if (!key || !*key || pe_index(key) >= 0 || s_count == PE_MAX || strlen(key) >= PE_KEY_MAX) return;
    snprintf(s_owned[s_count++], PE_KEY_MAX, "%s", key);
    s_dirty = 1;
    ++s_revision;
}

int pe_ward_profile_forget(const char *key) {
    const int at = pe_index(key);
    if (at < 0) return 0;
    memmove(s_owned[at], s_owned[at + 1], (size_t)(s_count - at - 1) * sizeof s_owned[0]);
    --s_count;
    s_dirty = 1;
    ++s_revision;
    return 1;
}

const char *pe_ward_profile_worn_for(const char *character, const char *slot) {
    const int at = pe_worn_index(character, slot);
    return at >= 0 ? s_worn[at].key : "";
}

void pe_ward_profile_set_worn_for(const char *character, const char *slot, const char *key) {
    const char *ch = pe_norm_char(character), *sl = pe_norm_slot(slot);
    const int at = pe_worn_index(ch, sl);
    if (!key || !*key) {
        if (at >= 0) {
            memmove(&s_worn[at], &s_worn[at + 1], (size_t)(s_worn_count - at - 1) * sizeof s_worn[0]);
            --s_worn_count;
        }
        s_dirty = 1;
        ++s_revision;
        return;
    }
    if (at >= 0) {
        snprintf(s_worn[at].key, sizeof s_worn[at].key, "%s", key);
    } else if (s_worn_count < PE_WORN_MAX) {
        snprintf(s_worn[s_worn_count].character, sizeof s_worn[0].character, "%s", ch);
        snprintf(s_worn[s_worn_count].slot, sizeof s_worn[0].slot, "%s", sl);
        snprintf(s_worn[s_worn_count].key, sizeof s_worn[0].key, "%s", key);
        ++s_worn_count;
    }
    s_dirty = 1;
    ++s_revision;
}

const char *pe_ward_profile_worn(void) {
    return pe_ward_profile_worn_for(pe_wardrobe_host()->active_character(), "body");
}

void pe_ward_profile_set_worn(const char *key) {
    pe_ward_profile_set_worn_for(pe_wardrobe_host()->active_character(), "body", key);
}

void pe_ward_profile_clear(void) { s_count = 0; s_worn_count = 0; s_dirty = 1; ++s_revision; }

void pe_ward_profile_tick(void) {
    if (s_retry_frames) { --s_retry_frames; return; }
    if (s_dirty && !s_newer && !s_staged) (void)pe_ward_profile_save();
}

/* Preparation is private to the acquisition owner. A failed stage never truncates the profile. */
int pe_ward_profile_prepare_owned(const char *key) {
    char path[1100];
    const char *def_char = pe_norm_char(NULL);
    FILE *f;
    int i, ok;
    if (s_staged || s_newer || (key && (!*key || strlen(key) >= PE_KEY_MAX ||
        (pe_index(key) < 0 && s_count == PE_MAX)))) return 0;
    if (pe_mod_path(path, sizeof path, PE_FILE) != 0 || !pe_profile_target_ok(path)) return 0;
    if (snprintf(s_temporary, sizeof s_temporary, "%s.tmp.%lu", path, pe_profile_process()) >= (int)sizeof s_temporary) return 0;
    if (!(f = pe_file_open(s_temporary, "w"))) return 0;
    fprintf(f, "format %d\n", PE_FORMAT);
    fprintf(f, "# Wardrobe profile: costumes kept across every game.\n"
               "# imported <source>; costume <key> = owned; worn <key> or worn <character> <slot> <key>\n");
    fprintf(f, "imported %s\n", s_imported[0] ? s_imported : "none");
    for (i = 0; i < s_worn_count; ++i) {
        if (!s_worn[i].key[0]) continue;
        if (strcmp(s_worn[i].character, def_char) == 0 && strcmp(s_worn[i].slot, "body") == 0)
            fprintf(f, "worn %s\n", s_worn[i].key);
        else
            fprintf(f, "worn %s %s %s\n", s_worn[i].character, s_worn[i].slot, s_worn[i].key);
    }
    for (i = 0; i < s_count; ++i) fprintf(f, "costume %s\n", s_owned[i]);
    if (key && pe_index(key) < 0) fprintf(f, "costume %s\n", key);
    ok = pe_profile_flush(f);
    if (fclose(f)) ok = 0;
    if (!ok) { pe_file_remove(s_temporary); return 0; }
    snprintf(s_staged_key, sizeof s_staged_key, "%s", key ? key : "");
    s_stage_revision = s_revision;
    s_staged = 1;
    return 1;
}

void pe_ward_profile_cancel_owned(void) {
    if (s_staged) pe_file_remove(s_temporary);
    s_staged = 0;
}

int pe_ward_profile_commit_owned(void) {
    char path[1100];
    if (!s_staged) return 0;
    if (s_revision != s_stage_revision || pe_mod_path(path, sizeof path, PE_FILE) != 0 ||
        !pe_profile_replace(s_temporary, path)) { pe_ward_profile_cancel_owned(); return 0; }
    if (*s_staged_key) pe_ward_profile_own(s_staged_key);
    s_staged = 0;
    s_dirty = 0;
    return 1;
}

int pe_ward_profile_save(void) {
    int ok = pe_ward_profile_prepare_owned(NULL) && pe_ward_profile_commit_owned();
    /* Retain changes, but do not hammer a failing disk/permissions path every game frame. */
    s_retry_frames = ok ? 0 : 60;
    return ok;
}

/* Read `file`'s costume, worn and imported lines: -1 if it isn't there, else how many costume and
 * worn lines it had. */
static int pe_read(const char *file) {
    char path[1100], line[256], type[16], a[PE_KEY_MAX], b[PE_TAG_MAX], c[PE_KEY_MAX];
    FILE *f;
    int n = 0;
    if (pe_mod_path(path, sizeof path, file) != 0 || !(f = pe_file_open(path, "r"))) return -1;
    while (fgets(line, sizeof line, f)) {
        int fields;
        if (line[0] == '#') continue;
        fields = sscanf(line, "%15s %63s %23s %63s", type, a, b, c);
        if (fields < 2) continue;
        if (strcmp(type, "worn") == 0) {
            if (fields >= 4) pe_ward_profile_set_worn_for(a, b, c), ++n;
            else pe_ward_profile_set_worn_for(NULL, "body", a), ++n;
        } else if (strcmp(type, "costume") == 0) {
            pe_ward_profile_own(a), ++n;
        } else if (strcmp(type, "imported") == 0) {
            snprintf(s_imported, sizeof s_imported, "%s", a);
        } else if (strcmp(type, "format") == 0 && atoi(a) > PE_FORMAT) {
            s_newer = 1;
        }
    }
    fclose(f);
    return n;
}

void pe_ward_profile_load(void) {
    pe_ward_profile_cancel_owned();
    ++s_revision;
    s_retry_frames = 0;
    s_count = 0;
    s_worn_count = 0;
    s_imported[0] = 0;
    s_newer = 0;
    if (pe_read(PE_FILE) >= 0) {
        if (!s_imported[0]) snprintf(s_imported, sizeof s_imported, "none");
        if (s_newer) pe_mod_log("pe_wardrobe", "%s is from a newer Wardrobe: read only, never rewritten", PE_FILE);
        s_dirty = 0;
        return;
    }
    if (pe_read(PE_LEGACY_FILE) > 0) snprintf(s_imported, sizeof s_imported, "%s", PE_LEGACY_FILE);
    else if (pe_wardrobe_host()->legacy_import(s_imported, sizeof s_imported)) {
        if (!s_imported[0]) snprintf(s_imported, sizeof s_imported, "legacy");
    }
    else snprintf(s_imported, sizeof s_imported, "none");
    pe_mod_log("pe_wardrobe", "new %s: imported %s (%d costumes%s)", PE_FILE, s_imported, s_count,
               s_worn_count ? ", worn kept" : "");
    pe_ward_profile_save();
}

static int pe_transaction_admit(const char *key, unsigned bits) {
    return bits == 1 && !s_newer && key && *key && strlen(key) < PE_KEY_MAX && (pe_index(key) >= 0 || s_count < PE_MAX);
}
static unsigned pe_transaction_owned(const char *key) { return pe_index(key) >= 0; }
static int pe_transaction_promote(const char *key, unsigned bits) {
    if (!pe_transaction_admit(key, bits)) return 0;
    pe_ward_profile_own(key);
    return pe_ward_profile_save();
}
void pe_ward_profile_transactions_init(void) {
    static const PeProfileTransactionAdapter a = {sizeof a, "pe_wardrobe/ownership", 1, pe_transaction_admit, pe_transaction_owned, pe_transaction_promote};
    const PeProfileTransactionsApi *t = pe_service_get("profile_transactions", 1);
    if (t && t->struct_size >= sizeof *t && !t->add(&a)) pe_mod_log("pe_wardrobe", "profile transaction adapter unavailable");
}
