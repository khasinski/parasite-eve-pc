#ifndef PE_PHONE_CORE_H
#define PE_PHONE_CORE_H

/* Phone Calls' pure core: no game state, no host calls, so tests link it alone
 * (tests/pe_mod_phone_test.c).
 *
 *   pe_phone_text.c    ASCII to the game's glyphs, a call laid out as dialogue pages (wrapped with
 *                      whatever glyph widths the caller gives), spotting the phone's save question
 *   pe_phone_record.c  the per-save record of calls heard
 *   pe_phone_pick.c    which call plays: set calls first, then a weighted random one */

#include <stdint.h>

#include "pe_services.h"

/* ---- text and pages (pe_phone_text.c) ---- */

#define PE_PHONE_GLYPH_NAME  0xFAu   /* the player's name, as the game's own text writes it */
#define PE_PHONE_GLYPH_SPACE 0x0Fu
#define PE_PHONE_MAX_PAGES   48
#define PE_PHONE_PAGE_BYTES  240
#define PE_PHONE_MAX_LINES   3       /* lines per box */
#define PE_PHONE_TEXT_MAX_W  272     /* widest line in pixels (the game's own run to about 275) */

enum { PE_PHONE_BAND = 0, PE_PHONE_WINDOW = 1 };   /* the game's dialogue band / a window */

typedef struct PePhonePage {
    uint8_t text[PE_PHONE_PAGE_BYTES];   /* glyphs, F7 between lines, FF at the end */
    uint8_t style;                       /* PE_PHONE_BAND (Aya, ring, click) or PE_PHONE_WINDOW (caller) */
    uint8_t lines;
    uint16_t width;                      /* widest line in pixels, the window's margins included */
} PePhonePage;

typedef struct PePhoneScript {
    PePhonePage pages[PE_PHONE_MAX_PAGES];
    int count;
    int click;                           /* the "*click*" page: the last one */
} PePhoneScript;

/* Pixels a glyph moves the cursor on; PE_PHONE_GLYPH_NAME is the whole name. */
typedef int (*PePhoneAdvance)(uint8_t glyph);
/* Encodes UTF-8 (with "{name}") into game glyphs; returns bytes written. */
typedef int (*PePhoneEncode)(uint8_t *out, int cap, const char *utf8);

/* Pluggable text codec for the active game's glyph table (pe_phone_text.c).
 * When unset, pe_phone_text.c uses a portable ASCII codec so the core compiles and tests cleanly
 * without any game-specific charset headers. */
typedef struct PePhoneTextCodec {
    uint8_t (*encode_char)(char c);
    uint8_t space;
    uint8_t newline;
    uint8_t end;
    uint8_t name;
    uint8_t colon;
} PePhoneTextCodec;
void pe_phone_text_set_codec(const PePhoneTextCodec *codec);   /* NULL resets to portable ASCII */
const PePhoneTextCodec *pe_phone_text_codec(void);

/* Active game identity and named progress rules (pe_phone_resolve.c).
 * Defaults to "pe1" with pe1.story / pe1.day unless overridden by a game adapter. */
enum { PE_PROGRESS_GENERIC = 0, PE_PROGRESS_STORY = 1, PE_PROGRESS_DAY = 2 };
const char *pe_phone_default_game(void);
void pe_phone_set_default_game(const char *id);               /* NULL resets to "pe1" */
void pe_phone_progress_clear(void);
void pe_phone_progress_register(const char *name, unsigned min_v, unsigned max_v, int kind);
int pe_phone_progress_kind(const char *name);                 /* PE_PROGRESS_GENERIC / STORY / DAY */

/* Only characters the game's font has: letters, digits, space, . , : ! ? ' - + * % / and "{name}". */
int pe_phone_text_ok(const char *ascii);
/* ASCII (with "{name}") to glyphs; returns how many were written. */
int pe_phone_encode(uint8_t *out, int cap, const char *ascii);
/* The pages of a call: "*dial... ring... ring...*", each line ("{name}: ..." in the band, "Caller:
 * ..." in a window) wrapped to PE_PHONE_TEXT_MAX_W, at most PE_PHONE_MAX_LINES lines a box (a
 * longer line runs on into another box with the speaker's name again), then "*click*". NULL: nobody
 * answers. */
void pe_phone_script_build(PePhoneScript *script, const PePhoneCall *call, PePhoneAdvance advance);
void pe_phone_script_build_ex(PePhoneScript *script, const PePhoneCall *call, PePhoneAdvance advance, PePhoneEncode encode);
/* After building `call`: boxes wider than the screen allows, lines that ran on into a second box.
 * Returns 1 when either is non-zero. */
int pe_phone_script_problems(const PePhoneScript *script, const PePhoneCall *call, int *too_wide, int *ran_on);
/* A dialogue page's text: 1 the phone's save question ("Will you save your progress?" with a
 * choice of two), 2 the story save (the same, starting with Aya's name), 0 anything else. */
int pe_phone_save_question(const uint8_t *message);
/* A choice offering "Use the phone" (the Day 1 sewer's emergency phone, whose "Use the phone" opens
 * the save screen without the usual question): that option's index, else -1. */
int pe_phone_use_option(const uint8_t *message);

/* ---- the heard record (pe_phone_record.c) ---- */

#define PE_PHONE_LAST  5
#define PE_PHONE_HEARD 16

/* Saved as "pe_phone.heard" v1: keys as 16-bit hashes, so packs can come and go. */
typedef struct PePhoneRecord {
    uint16_t last[PE_PHONE_LAST];     /* newest first */
    uint16_t heard[PE_PHONE_HEARD];   /* once calls heard, oldest first */
    uint8_t last_count, heard_count;
    uint8_t pad[4];
} PePhoneRecord;
_Static_assert(sizeof(PePhoneRecord) == 48, "pe_phone.heard v1 layout");

uint16_t pe_phone_key_hash(const char *key);
int pe_phone_record_valid(const PePhoneRecord *record);
int pe_phone_record_recent(const PePhoneRecord *record, const char *key);   /* 1 = played last, 0 = not in the last five */
int pe_phone_record_once(const PePhoneRecord *record, const char *key);     /* a once call heard */
int pe_phone_record_heard(const PePhoneRecord *record, const char *key);    /* either */
void pe_phone_record_played(PePhoneRecord *record, const PePhoneCall *call);

/* ---- what the v1 record can't hold (pe_phone_kept.c; the design's section 8) ----
 *
 * Saved as the companion section "pe_phone/kept" v1, beside the save (the save's own mod room is
 * nearly full). Tagged 8-byte entries, so a later feature adds an entry type, not a layout; an
 * entry type this build doesn't know is kept as it is. Keys are pe_phone_key_hash32 (permanent).
 * When it's full the least needed entry goes: the oldest log entry first, then pool counters,
 * then the rest; finished gameplay calls and actions that ran go last. Little-endian, as written. */
#define PE_KEPT_ENTRIES 48
#define PE_KEPT_LOG     16             /* the call log keeps the last 16 calls */
enum {
    PE_KEPT_FREE = 0,
    PE_KEPT_FINISHED = 1,              /* a gameplay call heard to its last box */
    PE_KEPT_ACTIONS = 2,               /* a call's actions ran (phase 2) */
    PE_KEPT_GROUP = 3,                 /* a group had its call (phase 2) */
    PE_KEPT_POOL = 4,                  /* a pool's counters: see pe_phone_kept_pool_* */
    PE_KEPT_LOG_ENTRY = 5,             /* a call heard; b: its order (newest highest) */
    PE_KEPT_MESSAGE = 6                /* a message kept to read later (deliver = keep, later) */
};
typedef struct PePhoneKeptEntry {
    uint8_t type, a;
    uint16_t b;
    uint32_t key;
} PePhoneKeptEntry;
typedef struct PePhoneKept {
    uint8_t magic[2];                  /* 'P' 'K'; zeros: nothing kept yet */
    uint8_t version, count;
    uint16_t log_serial, reserved16;
    uint8_t reserved[8];
    PePhoneKeptEntry entry[PE_KEPT_ENTRIES];
} PePhoneKept;
_Static_assert(sizeof(PePhoneKeptEntry) == 8, "pe_phone/kept entry");
_Static_assert(sizeof(PePhoneKept) == 16 + 8 * PE_KEPT_ENTRIES, "pe_phone/kept v1 layout");

void pe_phone_kept_clear(PePhoneKept *kept);           /* empty, with its magic */
int pe_phone_kept_valid(const PePhoneKept *kept);      /* all zeros (none yet) counts as valid */
int pe_phone_kept_find(const PePhoneKept *kept, int type, uint32_t key);   /* index, -1 none */
/* Sets the entry of this type and key (a new one if none), making room if full. Index, -1 refused. */
int pe_phone_kept_put(PePhoneKept *kept, int type, uint32_t key, uint8_t a, uint16_t b);
void pe_phone_kept_drop(PePhoneKept *kept, int type, uint32_t key);
void pe_phone_kept_drop_type(PePhoneKept *kept, int type);
/* The call log: a call heard goes to the front; at most PE_KEPT_LOG. */
void pe_phone_kept_log(PePhoneKept *kept, uint32_t key);
int pe_phone_kept_log_list(const PePhoneKept *kept, uint32_t *keys, int cap);   /* newest first */

/* ---- call files (pe_phone_settings.c, pe_phone_file.c, pe_phone_resolve.c) ----
 *
 * Calls are written as text (the generated pe_calls/README.txt explains the format). Format 2 adds
 * sections beside the calls ([phone], [point], [area], [pool], [pack], [caller], [defaults]); a
 * file without "format = 2" is read with format 1's rules, as before. Reading is two steps:
 * parse every file (pe_phone_parse_file), then resolve names across all of them
 * (pe_phone_store_resolve). A call or section with a mistake is left out and reported. */
#define PE_PHONE_FORMAT_LATEST 2

#define PE_PHONE_STORE_CALLS   512
#define PE_PHONE_STORE_LINES   6144
#define PE_PHONE_STORE_ROOMS   2048
#define PE_PHONE_STORE_TEXT    (256 * 1024)
#define PE_PHONE_STORE_POINTS  64
#define PE_PHONE_STORE_AREAS   32
#define PE_PHONE_STORE_POOLS   64
#define PE_PHONE_STORE_PACKS   32
#define PE_PHONE_STORE_CALLERS 64
#define PE_PHONE_STORE_FILES   96
#define PE_PHONE_STORE_BROKEN  128

/* One bit per setting a call, a [defaults] block or a pool can give (PePhoneSettings.set). */
enum {
    PE_SET_CALLER, PE_SET_TONE, PE_SET_DAY, PE_SET_STORY, PE_SET_WEIGHT, PE_SET_ONCE, PE_SET_PRIORITY,
    PE_SET_AFTER, PE_SET_UNTIL, PE_SET_NEEDS, PE_SET_ROOMS, PE_SET_PHONES, PE_SET_AREAS, PE_SET_POOL,
    PE_SET_KIND, PE_SET_MEDIUM, PE_SET_GAME, PE_SET_PROGRESS, PE_SET_DOES, PE_SET_ASK, PE_SET_GROUP,
    PE_SET_DISC, PE_SET_COUNT
};
#define PE_SET_BIT(id) (1u << (id))
/* Settings a pool applies to its calls as a gate (both must fit); the rest are its calls' defaults. */
#define PE_SET_SCOPE (PE_SET_BIT(PE_SET_TONE) | PE_SET_BIT(PE_SET_DAY) | PE_SET_BIT(PE_SET_STORY) | \
                      PE_SET_BIT(PE_SET_NEEDS) | PE_SET_BIT(PE_SET_ROOMS) | PE_SET_BIT(PE_SET_PHONES) | \
                      PE_SET_BIT(PE_SET_AREAS) | PE_SET_BIT(PE_SET_GAME) | PE_SET_BIT(PE_SET_PROGRESS) | \
                      PE_SET_BIT(PE_SET_DISC))

typedef struct PePhoneSettings {
    uint32_t set;                      /* PE_SET_BIT(id): given here; the rest come from defaults */
    const char *caller;                /* a [caller] name, or the name as written */
    int tone;
    int day_from, day_to;              /* 0 0 = any */
    unsigned story_from, story_to;     /* 0 0 = any */
    int weight, once, priority, kind;
    /* lists as written, space-separated: */
    const char *after, *until, *needs, *rooms, *phones, *areas;
    const char *pool, *medium, *game;
    const char *progress_name;         /* named game progress counter, or NULL */
    unsigned progress_from, progress_to;
    const char *does, *group;          /* comma-separated actions; one-per-playthrough group */
    int ask_no;                        /* 1: ask = no */
    int disc;                          /* 1 or 2; 0 = any */
} PePhoneSettings;

/* A call as read: the v1 view the rest of the mod uses (first, so a PePhoneMsg* is a PePhoneCall*),
 * what the call itself said, and where it came from. */
typedef struct PePhoneMsg {
    PePhoneCall call;
    PePhoneSettings own;
    int file, line;                    /* PePhoneStore.files index; the line its [key] is on */
    int pool;                          /* PePhoneStore.pools index, -1 = the general pool */
    uint32_t fingerprint;              /* its speakers and lines (pe_phone_fingerprint) */
    uint8_t resolved, dropped;
    uint8_t level;                     /* PE_LEVEL_*: the narrowest place or time it says itself */
    uint8_t translated, stale;         /* phase 3: translated overlay active; English changed since translated */
} PePhoneMsg;

/* [phone name] / [point name]: where messages can reach Aya. */
typedef struct PePhonePoint {
    const char *name, *place, *game, *rooms, *via, *accepts, *sound;
    int per_save, file, line;
} PePhonePoint;

/* [area name]: phones, and other areas, grouped under one name. */
typedef struct PePhoneArea {
    const char *name, *place, *phones, *areas;
    int file, line;
} PePhoneArea;

/* How narrow a call or pool is, for prefer = nearest or boost (the design's 5.3). */
enum { PE_LEVEL_EVERYWHERE, PE_LEVEL_DISC, PE_LEVEL_DAY, PE_LEVEL_AREA, PE_LEVEL_PHONE, PE_LEVEL_COUNT };
/* A pool's limit: at most N of its calls per day, per visit (until a room change), at the same
 * phone (until a call at another phone) or per playthrough. */
enum { PE_LIMIT_NONE, PE_LIMIT_DAY, PE_LIMIT_VISIT, PE_LIMIT_PHONE, PE_LIMIT_PLAYTHROUGH };
enum { PE_PREFER_MIXED, PE_PREFER_NEAREST, PE_PREFER_BOOST };

/* [pool name]: calls that share a gate, defaults, a share of the random draw, limits and a switch.
 * [pool general] is the top pool every other sits in: it only takes prefer and boost. */
typedef struct PePhonePool {
    const char *name, *parent;
    PePhoneSettings s;                 /* PE_SET_SCOPE bits gate its calls, the others are defaults */
    uint32_t opts;                     /* PE_OPT_BIT(id): the pool options given (share, limit...) */
    int share, cooldown, fallback;
    int limit_per, limit_count;        /* PE_LIMIT_*; PE_LIMIT_NONE: no limit */
    int prefer;                        /* PE_PREFER_* ([pool general] only) */
    int boost[PE_LEVEL_COUNT];         /* by PE_LEVEL_* ([pool general] only) */
    const char *switch_label, *switch_help;
    int switch_default;
    int file, line;
} PePhonePool;

/* [pack name], usually in a pack folder's pack.txt. */
typedef struct PePhonePack {
    const char *name, *title, *author, *version, *language, *pool, *retired;
    int enabled, updates;
    int defaults_file;                 /* the file whose [defaults] apply to the whole pack, -1 none */
    int file, line;
} PePhonePack;

/* [caller name]: a character's name, written once. */
typedef struct PePhoneCaller {
    const char *name, *display;
    int file, line;
} PePhoneCaller;

typedef struct PePhoneFile {
    const char *name;                  /* as reported in mistakes */
    const char *pack;                  /* the pack folder it is in, NULL for a loose file */
    int format;                        /* 1 without a marker */
    int is_pack_file;                  /* pack.txt in a pack folder: its [defaults] cover the pack */
    int has_defaults;
    int stopped;                       /* left out as a whole (a newer format) */
    PePhoneSettings defaults;
} PePhoneFile;

/* Something left out for a mistake: a call's key ("pe1/park_wall") or a section's kind and name
 * ("phone central_park"), and the file it was in. The game puts its own version in its place
 * when it has one (pe_phone_packs.c). */
typedef struct PePhoneBroken {
    char what[96];
    int file;
} PePhoneBroken;

/* Other games' rooms are named as each game names them ("1-03"); they get ids from
 * PE_PHONE_ROOM_NAMED up, so the rest of the mod handles every game's rooms as numbers. */
#define PE_PHONE_STORE_ROOM_NAMES 128
#define PE_PHONE_ROOM_NAME        32
#define PE_PHONE_ROOM_NAMED       1000
typedef struct PePhoneStore {
    PePhoneMsg calls[PE_PHONE_STORE_CALLS];
    PePhoneLine lines[PE_PHONE_STORE_LINES];
    short rooms[PE_PHONE_STORE_ROOMS];
    char text[PE_PHONE_STORE_TEXT];
    PePhonePoint points[PE_PHONE_STORE_POINTS];
    PePhoneArea areas[PE_PHONE_STORE_AREAS];
    PePhonePool pools[PE_PHONE_STORE_POOLS];
    PePhonePack packs[PE_PHONE_STORE_PACKS];
    PePhoneCaller callers[PE_PHONE_STORE_CALLERS];
    PePhoneFile files[PE_PHONE_STORE_FILES];
    PePhoneBroken broken[PE_PHONE_STORE_BROKEN];
    int broken_count;
    char room_names[PE_PHONE_STORE_ROOM_NAMES][PE_PHONE_ROOM_NAME];   /* "game:room", id 1000 + index */
    int room_name_count;
    int call_count, line_count, room_count, text_used;
    int point_count, area_count, pool_count, pack_count, caller_count, file_count;
} PePhoneStore;

/* ---- the settings table (pe_phone_settings.c) ----
 * Every setting and section kind the files know, the format that added it and whether it works yet.
 * The parser, Check calls and README.txt all come from this one table. */
enum { PE_SEC_FILE = 1, PE_SEC_CALL = 2, PE_SEC_DEFAULTS = 4, PE_SEC_POINT = 8, PE_SEC_AREA = 16,
       PE_SEC_POOL = 32, PE_SEC_PACK = 64, PE_SEC_CALLER = 128 };
enum { PE_ROW_ACTIVE, PE_ROW_RESERVED, PE_ROW_RETIRED };
typedef struct PePhoneSettingRow {
    const char *name;
    int id;                            /* PE_SET_* for call settings, else PE_OPT_* */
    unsigned sections;                 /* PE_SEC_* where it may appear */
    int since;                         /* the format that added it */
    int status;                        /* PE_ROW_*: reserved = known, works in a newer game */
    const char *help;                  /* one line for README.txt and mistakes */
} PePhoneSettingRow;
/* Settings that aren't per-call (sections other than calls). */
enum {
    PE_OPT_FORMAT = 100, PE_OPT_PLACE, PE_OPT_VIA, PE_OPT_ACCEPTS, PE_OPT_PER_SAVE, PE_OPT_SOUND,
    PE_OPT_REPLACE, PE_OPT_PARENT, PE_OPT_SHARE, PE_OPT_LIMIT, PE_OPT_COOLDOWN, PE_OPT_SWITCH,
    PE_OPT_SWITCH_DEFAULT, PE_OPT_SWITCH_HELP, PE_OPT_FALLBACK, PE_OPT_PREFER, PE_OPT_BOOST,
    PE_OPT_TITLE, PE_OPT_AUTHOR, PE_OPT_VERSION, PE_OPT_LANGUAGE, PE_OPT_ENABLED, PE_OPT_UPDATES,
    PE_OPT_RETIRED, PE_OPT_NAME,
    /* reserved for later phases: known now, so a file using one is told it needs a newer game */
    PE_OPT_DISC, PE_OPT_DOES, PE_OPT_DELIVER, PE_OPT_ASK, PE_OPT_WAS, PE_OPT_FROM, PE_OPT_GROUP,
    PE_OPT_PROGRESS, PE_OPT_POSE
};
#define PE_OPT_BIT(id) (1u << ((id) - PE_OPT_FORMAT))
const PePhoneSettingRow *pe_phone_setting_find(const char *name);
const PePhoneSettingRow *pe_phone_setting_at(int index);   /* NULL past the end */
/* README.txt for the pe_calls folder, from the table: what each section and setting does. malloc'd. */
char *pe_phone_readme(unsigned *size);
/* Section kinds by their header word ("phone", "pool"...), PE_SEC_* or 0 if unknown. */
unsigned pe_phone_section_kind(const char *word);

/* Hashes and fingerprints (pe_phone_record.c). The 32-bit key hash is permanent: saves keep it. */
uint32_t pe_phone_key_hash32(const char *key);
/* A call's speakers and lines, spaces collapsed: changes when the words change, not the spacing. */
uint32_t pe_phone_fingerprint(const PePhoneCall *call);

/* A mistake: the file's name, its line (1-based) and what is wrong. */
typedef void (*PePhoneProblem)(void *user, const char *file, int line, const char *what);

/* The player's old loose pe_calls/pe1.txt, from before the pe1 folder. Those builds wrote it with a stamp line first,
 * "# pe1 copy XXXXXXXX ...", the built-in calls' hash: the bytes after that line still hashing to
 * it means nobody edited the file, so the game may bring it up to date. */
enum {
    PE_COPY_CURRENT,        /* unedited and up to date: nothing to do */
    PE_COPY_UPDATE,         /* unedited (or the same calls without a stamp): write the built-in again */
    PE_COPY_EDITED,         /* edited, made from the current calls: keep it */
    PE_COPY_EDITED_NEWER    /* edited (or no stamp), and the game's calls may be newer: keep it, offer pe1.txt.new */
};
int pe_phone_copy_state(const char *copy, unsigned size, const char *builtin, unsigned builtin_size);
/* The stamp line for `builtin`, with its newline; returns its length. */
int pe_phone_copy_stamp(char *out, int cap, const char *builtin, unsigned builtin_size);

void pe_phone_store_clear(PePhoneStore *store);
/* The id a room of `game` has in the store's calls: Parasite Eve's map number, another game's
 * PE_PHONE_ROOM_NAMED + n for a room some file names; -1 when no file names it. */
int pe_phone_store_room_id(const PePhoneStore *store, const char *game, const char *room);
/* Parses one file into the store. `pack` is the pack folder it is in (keys may leave the pack out
 * there), NULL for a loose file. Returns the calls read; they still need pe_phone_store_resolve. */
int pe_phone_parse_file(PePhoneStore *store, const char *file, const char *pack, const char *src, unsigned size,
                        PePhoneProblem problem, void *user);
/* Matches names across every file read: defaults, callers, pools, phones and areas to rooms. Calls
 * resolved before are left alone, so it can run after each file. Returns the calls that resolved
 * now; one that can't is reported and left out (dropped). */
int pe_phone_store_resolve(PePhoneStore *store, PePhoneProblem problem, void *user);
/* Parse then resolve: one file on its own (tests, and v1 callers). Returns the calls added. */
int pe_phone_parse_calls(PePhoneStore *store, const char *file, const char *src, unsigned size,
                         PePhoneProblem problem, void *user);
/* The i-th call that loaded (resolved and not dropped), or NULL. */
const PePhoneCall *pe_phone_store_call(const PePhoneStore *store, int index);
int pe_phone_store_call_count(const PePhoneStore *store);   /* how many index can reach */
/* Sections by name, NULL if none. */
const PePhonePoint *pe_phone_store_point(const PePhoneStore *store, const char *name);
const PePhoneArea *pe_phone_store_area(const PePhoneStore *store, const char *name);
const PePhonePool *pe_phone_store_pool(const PePhoneStore *store, const char *name);
const PePhonePack *pe_phone_store_pack(const PePhoneStore *store, const char *name);
const PePhoneCaller *pe_phone_store_caller(const PePhoneStore *store, const char *name);

/* The rooms of each phone and area (pe_phone_resolve.c), for the upgrade below. */
#define PE_PHONE_ROOM_SET 64
typedef struct PePhoneRoomSet {
    const char *name;
    int area;                          /* 0 a phone, 1 an area */
    short rooms[PE_PHONE_ROOM_SET];
    int count;
} PePhoneRoomSet;
int pe_phone_store_room_sets(PePhoneStore *store, PePhoneRoomSet *out, int cap);

/* ---- upgrading call files (pe_phone_upgrade.c; the design's 12.4) ---- */

/* A format 1 file as format 2, meaning the same (rooms lists that are a phone or area named so).
 * malloc'd; NULL when it is already format 2 or later (nothing to do) or out of memory. `report`
 * (malloc'd, may be NULL): one line per change. */
char *pe_phone_upgrade(const char *text, unsigned size, const PePhoneRoomSet *sets, int set_count,
                       char **report, unsigned *out_size);
/* A call block made to mean the same in a file whose [defaults] (`defaults`, that block's text) set
 * things the call left out: each gets format 1's meaning back ("day = any"). malloc'd. */
char *pe_phone_upgrade_fit(const char *block, unsigned size, const char *defaults, unsigned dsize, unsigned *out_size);

/* ---- release updates (pe_phone_update.c; the design's 4.11) ---- */

/* A file's name (inside its pack folder) and text. */
typedef struct PePhoneText {
    const char *name;
    const char *text;
    unsigned size;
} PePhoneText;

enum { PE_UPDATE_SAME, PE_UPDATE_WRITE, PE_UPDATE_REMOVE };
typedef struct PePhoneUpdateFile {
    char name[64];
    int action;                        /* PE_UPDATE_*: what to do with the player's copy */
    char *text;                        /* PE_UPDATE_WRITE: its new text */
    unsigned size;
    char *conflicts;                   /* the release's version of blocks the player changed too, for
                                          <name>.new; NULL when none */
    unsigned conflicts_size;
} PePhoneUpdateFile;
typedef struct PePhoneUpdate {
    PePhoneUpdateFile files[PE_PHONE_STORE_FILES];
    int file_count;
    int updated, added, removed, moved, kept, conflicts;   /* calls (conflicts: any block) */
    char *report;                      /* one line a block: what happened and where */
    unsigned report_size, report_cap;
} PePhoneUpdate;

/* Brings the player's copy of a pack (`mine`) up to the new release, keeping what they changed:
 * `base` is the release their copy was last updated to (none: every difference counts as theirs).
 * `pack` names the folder, so [park_wall] there is pe1/park_wall. 0: out of memory. Free `u` with
 * pe_phone_update_free. */
int pe_phone_update(const PePhoneText *base, int base_count, const PePhoneText *mine, int mine_count,
                    const PePhoneText *release, int release_count, const char *pack, PePhoneUpdate *u);
void pe_phone_update_free(PePhoneUpdate *u);
/* A file's blocks in order: the header first (id ""), then each section's (with the comments
 * just above it). Returns how many, -1 out of memory. */
typedef struct PePhoneBlock {
    char id[96];                       /* a call's full key, or "defaults", "phone central_park"... */
    unsigned at, size;                 /* where its text is in the file */
} PePhoneBlock;
int pe_phone_blocks(const char *text, unsigned size, const char *pack, PePhoneBlock *out, int cap);
/* One block of a file read on its own: the file's header and [defaults], then the block named
 * `what` (a call's key, or "phone central_park"). malloc'd; NULL when the file hasn't it. */
char *pe_phone_block_alone(const char *text, unsigned size, const char *pack, const char *what, unsigned *out_size);

/* ---- picking (pe_phone_pick.c) ---- */

/* Whether a named condition holds (the service asks the mod that offered it). */
typedef int (*PePhoneHolds)(const char *name);

/* A condition's name: letters, digits, . _ - /, 1 to PE_PHONE_CONDITION_NAME - 1 characters. */
#define PE_PHONE_CONDITION_NAME 64
int pe_phone_condition_name_ok(const char *name);
/* Every space-separated name in `needs` holds. Empty or NULL needs: 1; NULL holds: 0 unless empty. */
int pe_phone_needs_hold(const char *needs, PePhoneHolds holds);
/* Every comma-separated action name in `does` is offered. Empty or NULL does: 1. */
int pe_phone_does_known(const char *does, PePhoneHolds action_known);

/* Does `call` fit here: tone, story day and range, phone room, `after` heard, a once call not heard,
 * its needs held (`holds` NULL: a call with needs never fits). */
int pe_phone_fits(const PePhoneCall *call, const PePhoneContext *context, const PePhoneRecord *record,
                  PePhoneHolds holds);
/* Among `calls`: the highest-priority set call not heard yet; else a weighted random call from the
 * rest, leaving out the last five played (failing that all but the last one, failing that any).
 * `roll` is a random number. NULL when nothing fits. Every call in the general pool. */
const PePhoneCall *pe_phone_pick(const PePhoneCall *const *calls, int count, const PePhoneContext *context,
                                 const PePhoneRecord *record, PePhoneHolds holds, uint32_t roll);

/* ---- pools in picking (pe_phone_pick.c; the design's section 5) ---- */

/* A pool as the picker sees it. */
typedef struct PePhonePickPool {
    int parent;                        /* index; -1: in the general pool */
    int share;                         /* against its sibling pools, >= 1 */
    int level;                         /* PE_LEVEL_*: the narrowest it or a parent sets */
    int fallback;                      /* only when nothing else fits */
    int limit_per, limit_count, cooldown;
    int on;                            /* its switch (no switch: 1); a parent's switch counts too */
} PePhonePickPool;

/* A pool's counters while the game runs. Day, playthrough and cooldown counts are kept in the save
 * (pe_phone_kept_pool_*); per visit and per phone start again on a load. */
typedef struct PePhonePoolCount {
    int day, day_count;                /* calls on story day `day` */
    int room, phone_count;             /* calls at the phone in room `room` since the last at another */
    int visit_count;                   /* calls since the last room change */
    int total;                         /* this playthrough */
    int since, ever;                   /* calls of any pool since its last one; it has played */
} PePhonePoolCount;

/* A pool's saved counters, in one entry (a: day; b: day count 0-15, since 0-63, total 0-63; more
 * counts as the most). key: pe_phone_key_hash32 of the pool's name. */
void pe_phone_kept_pool_save(PePhoneKept *kept, uint32_t key, const PePhonePoolCount *count);
int pe_phone_kept_pool_load(const PePhoneKept *kept, uint32_t key, PePhonePoolCount *count);   /* 0: none kept */

/* Reads a named game progress counter (1 known and written to *value, 0 unknown). */
typedef int (*PePhoneProgress)(const char *name, unsigned *value);

typedef struct PePhonePickSetup {
    const PePhonePickPool *pools;
    int pool_count;
    const int *pool_of;                /* per call: its pool, -1 the general pool; NULL: all general */
    const uint8_t *level_of;           /* per call: PE_LEVEL_* it says itself; NULL: pe_phone_call_level */
    PePhonePoolCount *counts;          /* per pool; NULL: no limits or cooldowns */
    int prefer;                        /* PE_PREFER_* */
    int boost[PE_LEVEL_COUNT];
    const char *game;                  /* the game being played (NULL: "pe1"); calls of other games don't fit */
    const PePhoneKept *kept;           /* finished gameplay calls count as heard; NULL: none */
    const char *accepts;               /* space-separated mediums this point accepts in order (NULL: "call") */
    PePhoneProgress progress;          /* named game progress counter reader (NULL: pe1.story / pe1.day only) */
    PePhoneHolds action_known;         /* whether a `does` action is offered (NULL: calls with `does` don't fit) */
    int disc;                          /* active disc (1 or 2); 0 derives from day (1..3 = 1, 4..6 = 2) */
} PePhonePickSetup;

/* A call's level from its rooms and days, for calls that didn't come from a file. */
int pe_phone_call_level(const PePhoneCall *call);
/* The pool and every parent are switched on and under their limits. -1: the general pool (open). */
int pe_phone_pool_open(const PePhonePickSetup *setup, int pool, const PePhoneContext *context);
/* pe_phone_pick with pools (setup NULL: as pe_phone_pick). Gameplay, then story calls, then a
 * chatter call drawn through the pools: share at each level, prefer and boost, cooldowns, and a
 * fallback pool only when nothing else fits. Returns the call's index, -1 when nothing fits. */
int pe_phone_pick_at(const PePhoneCall *const *calls, int count, const PePhonePickSetup *setup,
                     const PePhoneContext *context, const PePhoneRecord *record, PePhoneHolds holds, uint32_t roll);
/* A call of `pool` played: counts for it and its parents, cooldowns for the rest. */
void pe_phone_pools_played(const PePhonePickSetup *setup, int pool, const PePhoneContext *context);
void pe_phone_pools_new_visit(const PePhonePickSetup *setup);   /* a room change */
/* The store's pools for the picker (same indexes), every switch on; prefer and boost from
 * [pool general]. Returns how many. */
int pe_phone_store_pick_pools(const PePhoneStore *store, PePhonePickPool *out, int cap, int *prefer, int *boost);

/* ---- calls report & extended checks (pe_phone_report.c; phase 2) ---- */
/* Day-by-day, phone-by-phone report with set calls and chatter percentages. malloc'd. */
char *pe_phone_report_build(const PePhoneStore *store, unsigned *out_size);
/* Checks unknown conditions/actions, unreachable after/until chains, and non-phone save rooms. */
int pe_phone_check_store(const PePhoneStore *store, PePhoneHolds cond_known, PePhoneHolds action_known,
                         PePhoneProblem problem, void *user);

/* ---- language translation overlays (pe_phone_lang.c; phase 3) ---- */
#define PE_PHONE_LANG_TEXT (256 * 1024)
typedef struct PePhoneLangCall {
    const char *key;
    const char *caller;
    const PePhoneLine *lines;
    int line_count;
    uint32_t english_fp;
    int line;
} PePhoneLangCall;
typedef struct PePhoneLangPlace {
    const char *name, *place;
    uint8_t is_area;
} PePhoneLangPlace;
typedef struct PePhoneLangPool {
    const char *name, *switch_label, *switch_help;
} PePhoneLangPool;
typedef struct PePhoneLangOverlay {
    PePhoneLangCall calls[PE_PHONE_STORE_CALLS];
    PePhoneLine lines[PE_PHONE_STORE_LINES];
    PePhoneCaller callers[PE_PHONE_STORE_CALLERS];
    PePhoneLangPlace places[PE_PHONE_STORE_POINTS + PE_PHONE_STORE_AREAS];
    PePhoneLangPool pools[PE_PHONE_STORE_POOLS];
    char text[PE_PHONE_LANG_TEXT];
    int call_count, line_count, caller_count, place_count, pool_count, text_used;
} PePhoneLangOverlay;
void pe_phone_lang_clear(PePhoneLangOverlay *ov);
int pe_phone_lang_parse(PePhoneLangOverlay *ov, const char *file, const char *pack, const char *src, unsigned size,
                        PePhoneProblem problem, void *user);
int pe_phone_lang_apply(PePhoneStore *store, const PePhoneLangOverlay *ov, PePhoneProblem problem, void *user);

#endif
