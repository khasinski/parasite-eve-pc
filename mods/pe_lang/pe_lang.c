/* Language packs: F1 > Language picks a .pelang pack, publishes "translations" and
 * "interface_text" services, and delegates game-specific text/font hooks to PeLangHost.
 * Game-agnostic core: zero pe1/ or pe_game.h includes. */
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_lang_adapter.h"
#include "pe_lang_pack.h"
#include "pe_lang_bundle.h"
#include "pe_lang_selection.h"
#include "pe_lang_text.h"
#include "pe_services.h"
#include "pe_translate.h"
#include "pe_mod_host.h"
#include "pe_mod_menu.h"

#if !defined(PE_PS5) && !defined(PE_PS5_PLUGINS)
#include <psyz/overlay_sdl3.h>
#define PE_LANG_PICKER 1
#else
#define PE_LANG_PICKER 0
#endif

#define MOD_ID "pe_lang"
#define MAX_PACKS 64

static PeLangPack s_packs[MAX_PACKS];
static unsigned s_pack_count;
static char s_labels[MAX_PACKS][64];
static const char *s_names[MAX_PACKS + 1];
static int s_choice;
static int s_next;
static int s_ask;
static void ask_language(void);

static const PeLangPack *active_pack(void) {
    return s_choice > 0 && (unsigned)s_choice <= s_pack_count ? &s_packs[s_choice - 1] : NULL;
}

void pe_lang_maybe_ask(void) { ask_language(); }

const PeLangPack *pe_lang_packs(unsigned *count) {
    if (count) *count = s_pack_count;
    return s_packs;
}

const char *pe_lang_pack_label(const PeLangPack *pack) {
    if (!pack || pack < s_packs || (unsigned)(pack - s_packs) >= s_pack_count) return pack ? pack->name : "";
    return s_labels[pack - s_packs];
}

static int by_name(const void *a, const void *b) {
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}

/* Put a loaded pack in the list: a pack with the same identity (language code and name) is
 * replaced, so a user-folder copy wins over the one beside the game and a picked update wins over
 * the old one. Returns its slot, or -1 (the pack freed) when the list is full. */
static int add_pack(PeLangPack *loaded, const char *path) {
    if (!pe_lang_pack_matches_game(loaded, pe_lang_default_game())) {
        pe_mod_log(MOD_ID, "skipped %s: pack targets %s (this game is %s)", path,
                   loaded->target_game[0] ? loaded->target_game : "pe1", pe_lang_default_game());
        pe_lang_pack_free(loaded);
        return -1;
    }
    PeLangSelection id;
    memcpy(id.lang, loaded->lang, sizeof id.lang);
    memcpy(id.name, loaded->name, sizeof id.name);
    int existing = pe_lang_selection_find(&id, s_packs, s_pack_count);
    unsigned slot = existing ? (unsigned)existing - 1 : s_pack_count;
    if (slot == MAX_PACKS) {
        pe_mod_log(MOD_ID, "skipped %s: pack limit reached", path);
        pe_lang_pack_free(loaded);
        return -1;
    }
    if (existing) pe_lang_pack_free(&s_packs[slot]);
    s_packs[slot] = *loaded;
    snprintf(s_labels[slot], sizeof s_labels[0], "%s (%s)", loaded->name, loaded->lang);
    s_names[slot + 1] = s_labels[slot];
    pe_mod_log(MOD_ID, "%s: %s, %u entries, %u picture pieces", path, s_labels[slot], loaded->count,
               loaded->pictures.count);
    if (!existing) ++s_pack_count;
    return (int)slot;
}

/* Load the .pelang files in `dir` (ending in a separator), in file-name order. */
static void load_dir(const char *dir) {
    int count = 0;
    char **files = SDL_GlobDirectory(dir, "*.pelang", 0, &count);
    if (!files) return;
    qsort(files, (size_t)count, sizeof *files, by_name);
    for (int i = 0; i < count; ++i) {
        char path[4096];
        PeLangPack loaded;
        PeLangOpen result;
        snprintf(path, sizeof path, "%s%s", dir, files[i]);
        if ((result = pe_lang_bundle_load(&loaded, path)) != PE_LANG_OPEN_OK) {
            pe_mod_log(MOD_ID, "skipped %s: %s", path, pe_lang_bundle_error(result));
            continue;
        }
        add_pack(&loaded, path);
    }
    SDL_free(files);
}

static const char *choice_name(int choice) {
    return choice > 0 && (unsigned)choice <= s_pack_count ? s_packs[choice - 1].name : "English";
}

static void active_text(char *out, unsigned size) {
    const PeLangPack *pack = active_pack();
    if (pe_lang_host()->native_region_locked())
        snprintf(out, size, "Japanese (the Japanese discs' own text; packs are for the USA discs)");
    else if (s_next != s_choice)
        snprintf(out, size, "%s now, %s after a restart", choice_name(s_choice), choice_name(s_next));
    else if (pack) snprintf(out, size, "%s, %u entries", pack->name, pack->count);
    else snprintf(out, size, s_pack_count ? "English" : "no packs found");
}

/* Save `choice` as the language for the next start; the one in use stays. Returns non-zero when
 * it is saved. */
static int save_choice(int choice) {
    char path[4096];
    PeLangSelection id = {0};
    if (choice < 0 || (unsigned)choice > s_pack_count) return 0;
    if (choice) {
        memcpy(id.lang, s_packs[choice - 1].lang, sizeof id.lang);
        memcpy(id.name, s_packs[choice - 1].name, sizeof id.name);
    }
    if (pe_mod_path(path, sizeof path, "pe_lang_selection.dat") || pe_lang_selection_save(path, &id)) {
        pe_mod_log(MOD_ID, "could not save language selection");
        return 0;
    }
    s_next = choice;
    pe_mod_log(MOD_ID, "language for the next start: %s", choice ? s_labels[choice - 1] : "the game's own text");
    return 1;
}

static int language_get(void) { return s_next; }

static int language_set(int choice) {
    if (choice < 0 || (unsigned)choice > s_pack_count) return 0;
    if (!save_choice(choice)) {
        pe_toast("Could not save the language. Nothing changed.");
        return 0;
    }
    pe_toast(s_next == s_choice ? "The language stays as it is." : "Restart the game to change the language.");
    return 1;
}

/* The first start with packs in lang/ and no language chosen yet: ask, once, as soon as the game
 * is up (its first disc read; the font page's upload comes later), before anything that depends on
 * the language is loaded. The answer is saved, so the question doesn't come back; F1 > Language
 * changes it from then on. Unanswered (the window closed on it), it is asked at the next start. */
static void ask_language(void) {
    if (!s_ask || pe_lang_host()->native_region_locked()) return;
    s_ask = 0;
    int picked = pe_menu_choose("Language", "Pick the language for the game's text. To change it later: "
                                "F1 > Language, then restart the game.", s_names, s_pack_count + 1, 0);
    if (picked < 0 || !save_choice(picked)) return;
    s_choice = picked;
    pe_mod_log(MOD_ID, "language: %s (picked at the first start)", s_choice ? s_labels[s_choice - 1] : "the game's own text");
}

#if PE_LANG_PICKER
/* ---- F1 > Language > Add a translation: a file picker for .pelang files ----
 * The file is checked first, then copied into lang/ in the user folder (so it is there at the next
 * start) and saved as the language for that start. The panel is modal and the game paused, so the
 * picker is waited on here, as the disc picker is at start. */
typedef struct Picked {
    SDL_AtomicInt done;
    char path[4096];
    int failed;
} Picked;

static void SDLCALL on_picked(void *user, const char *const *files, int filter) {
    Picked *picked = user;
    (void)filter;
    if (!files || (files[0] && strlen(files[0]) >= sizeof picked->path)) picked->failed = 1;
    else if (files[0]) snprintf(picked->path, sizeof picked->path, "%s", files[0]);
    SDL_SetAtomicInt(&picked->done, 1);
}

static const char *file_name(const char *path) {
    const char *name = path;
    for (const char *p = path; *p; ++p)
        if (*p == '/' || *p == '\\') name = p + 1;
    return name;
}

static int hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* The name a picked file is copied under. Android's picker hands back a content:// URI whose last
 * segment is an escaped document ID ("primary%3ADocs%2FFrench.pelang", "msf%3A1234"), so unescape
 * it and keep what follows the last '/' or ':'. Empty, unsafe or dot-only results are left empty. */
static void picked_name(char *out, size_t size, const char *path) {
    size_t n = 0;
    const char *name;
    out[0] = 0;
    if (SDL_strncasecmp(path, "content://", 10)) {
        snprintf(out, size, "%s", file_name(path));
        return;
    }
    for (const char *p = file_name(path); *p && n + 1 < size; ++p) {
        int hi, lo;
        char c = *p;
        if (c == '%' && (hi = hex_digit(p[1])) >= 0 && (lo = hex_digit(p[2])) >= 0) {
            c = (char)(hi * 16 + lo);
            p += 2;
        }
        out[n++] = c;
    }
    out[n] = 0;
    name = out;
    for (const char *p = out; *p; ++p)
        if (*p == '/' || *p == '\\' || *p == ':') name = p + 1;
    memmove(out, name, strlen(name) + 1);
    for (char *p = out; *p; ++p)
        if ((unsigned char)*p < 0x20 || strchr("<>\"|?*", *p)) *p = '_';
    if (!strcmp(out, ".") || !strcmp(out, "..")) out[0] = 0;
}

/* Reads the whole file through SDL, which also opens Android content:// URIs that fopen() can't. */
static PeLangOpen load_picked(PeLangPack *pack, const char *path, void **bytes, size_t *size) {
    SDL_IOStream *io = SDL_IOFromFile(path, "rb");
    Sint64 length = io ? SDL_GetIOSize(io) : -1;
    *bytes = NULL;
    *size = 0;
    memset(pack, 0, sizeof *pack);
    if (!io) return PE_LANG_OPEN_UNREADABLE;
    if (length <= 0 || (Uint64)length > PE_LANG_BUNDLE_MAX) {
        SDL_CloseIO(io);
        return PE_LANG_OPEN_UNREADABLE;
    }
    *bytes = SDL_LoadFile_IO(io, size, true);
    if (!*bytes) return PE_LANG_OPEN_UNREADABLE;
    return pe_lang_bundle_parse(pack, *bytes, *size);
}

static int same_file(const char *a, const char *b) {
#ifdef _WIN32
    for (; *a && *b; ++a, ++b) {
        char x = *a == '\\' ? '/' : (char)SDL_tolower((unsigned char)*a);
        char y = *b == '\\' ? '/' : (char)SDL_tolower((unsigned char)*b);
        if (x != y) return 0;
    }
    return !*a && !*b;
#else
    return !strcmp(a, b);
#endif
}

static void add_translation(const char *path) {
    char dir[4096], dest[4096], toast[160], name[256];
    size_t len;
    void *bytes;
    size_t size;
    PeLangPack loaded;
    PeLangOpen result = load_picked(&loaded, path, &bytes, &size);
    if (result != PE_LANG_OPEN_OK) {
        SDL_free(bytes);
        pe_mod_log(MOD_ID, "could not add %s: %s", path, pe_lang_bundle_error(result));
        snprintf(toast, sizeof toast, "Not added: %s.", pe_lang_bundle_error(result));
        pe_toast(toast);
        return;
    }
    /* Copied under its own name, given the .pelang ending if it lacks it, so the folder scan finds it.
     * A picked document with no usable name (an Android "msf:1234" ID) is named after the pack. */
    picked_name(name, sizeof name, path);
    len = strlen(name);
    int has_ending = len >= 7 && !SDL_strcasecmp(name + len - 7, ".pelang");
    if (!has_ending && !SDL_strncasecmp(path, "content://", 10)) {
        snprintf(name, sizeof name, "%s-%s", loaded.lang[0] ? loaded.lang : "pack", loaded.name);
        for (char *p = name; *p; ++p)
            if (!SDL_isalnum((unsigned char)*p) && *p != '-' && *p != '_') *p = '_';
    }
    int copied = !pe_mod_path(dir, sizeof dir, "lang/") && SDL_CreateDirectory(dir);
    if (copied) {
        int n = snprintf(dest, sizeof dest, "%s%s%s", dir, name, has_ending ? "" : ".pelang");
        copied = n > 0 && (size_t)n < sizeof dest;
    }
    /* Written from the bytes already read: the picked file may be a URI only SDL can open. */
    if (copied && !same_file(path, dest)) copied = SDL_SaveFile(dest, bytes, size);
    SDL_free(bytes);
    if (copied) pe_mod_log(MOD_ID, "added %s as %s", path, dest);
    else pe_mod_log(MOD_ID, "could not copy %s into the user folder: %s", path, SDL_GetError());

    if (!copied) {                                   /* not in lang/: it would be gone at the next start */
        pe_lang_pack_free(&loaded);
        pe_toast("Not added: the file could not be copied.");
        return;
    }
    /* A new copy of the pack in use: the game keeps drawing from the one it started with, and
     * the new file is read at the next start. Any other pack goes in the list now. */
    PeLangSelection id;
    memcpy(id.lang, loaded.lang, sizeof id.lang);
    memcpy(id.name, loaded.name, sizeof id.name);
    int existing = pe_lang_selection_find(&id, s_packs, s_pack_count);
    int slot;
    if (existing && existing == s_choice) {
        pe_lang_pack_free(&loaded);
        slot = existing - 1;
    } else {
        slot = add_pack(&loaded, dest);
    }
    if (slot < 0) {
        pe_toast("Not added: the language list is full.");
        return;
    }
    pe_menu_live_choice_resize(s_names, s_pack_count + 1);
    if (!save_choice(slot + 1))
        snprintf(toast, sizeof toast, "Added %s, but the choice could not be saved.", s_labels[slot]);
    else
        snprintf(toast, sizeof toast, "Added %s. Restart the game to use it.", s_labels[slot]);
    pe_toast(toast);
}

static void pick_translation(void) {
    static const SDL_DialogFileFilter filters[] = {{"Parasite Eve translation (*.pelang)", "pelang"}};
    Picked picked;
    memset(&picked, 0, sizeof picked);
    SDL_PropertiesID props = SDL_CreateProperties();
    if (!props) return;
    SDL_SetPointerProperty(props, SDL_PROP_FILE_DIALOG_FILTERS_POINTER, (void *)filters);
    SDL_SetNumberProperty(props, SDL_PROP_FILE_DIALOG_NFILTERS_NUMBER, 1);
    SDL_SetBooleanProperty(props, SDL_PROP_FILE_DIALOG_MANY_BOOLEAN, false);
    SDL_SetStringProperty(props, SDL_PROP_FILE_DIALOG_TITLE_STRING, "Add a translation");
    SDL_SetPointerProperty(props, SDL_PROP_FILE_DIALOG_WINDOW_POINTER, Psyz_GetWindow_SDL3());
    SDL_ShowFileDialogWithProperties(SDL_FILEDIALOG_OPENFILE, on_picked, &picked, props);
    while (!SDL_GetAtomicInt(&picked.done)) {
        SDL_PumpEvents();
        SDL_Delay(10);
    }
    SDL_DestroyProperties(props);
    /* Keys pressed in the picker must not reach the panel. */
    SDL_FlushEvents(SDL_EVENT_KEY_DOWN, SDL_EVENT_TEXT_INPUT);
    SDL_ResetKeyboard();
    if (picked.failed) {
        pe_mod_log(MOD_ID, "file picker failed: %s", SDL_GetError());
        pe_toast("The file picker could not open.");
    } else if (picked.path[0]) {
        add_translation(picked.path);
    }
}
#endif

/* The host hides this service while pe_lang or All mods is off. Resolve the active pack
 * per lookup, so a missing pack uses each caller's fallback. */
static const unsigned char *mod_text(const char *key) {
    return key && !strncmp(key, "mod/", 4) ? pe_lang_pack_find(active_pack(), key) : NULL;
}
static const PeTranslationsApi s_translations = {mod_text};
static const char *interface_text(const char *source) {
    char key[40];
    snprintf(key,sizeof key,"mod/ui/%08x",pe_lang_hash(source));
    return pe_lang_text_utf8((PeLangPack *)active_pack(),key);
}
static unsigned interface_encode(unsigned char *out,unsigned size,const char *text) {
    return pe_lang_text_encode(active_pack(),out,size,text);
}
static const char *interface_item(unsigned id) {
    char key[32];
    if (!id || id>255) return NULL;
    snprintf(key,sizeof key,"item/%03u",id-1);
    return pe_lang_text_utf8((PeLangPack *)active_pack(),key);
}
static const PeInterfaceTextApi s_interface_text = {interface_text,interface_encode,interface_item};
static const char *lang_code(void) {
    const PeLangPack *p = active_pack();
    return p && p->lang[0] ? p->lang : NULL;
}
static const PeLanguageApi s_language = {lang_code};

static int lang_init(void) {
    char dir[4096];
    pe_lang_game_register_builtin();
    pe_service_publish("translations", 1, &s_translations, MOD_ID);
    pe_service_publish("interface_text", 1, &s_interface_text, MOD_ID);
    pe_service_publish("language", 1, &s_language, MOD_ID);
    const char *base = SDL_GetBasePath();
    if (base) {
        snprintf(dir, sizeof dir, "%slang/", base);
        load_dir(dir);
    }
    if (!pe_mod_path(dir, sizeof dir, "lang/")) load_dir(dir);

    PeLangSelection selected;
    int saved = !pe_mod_path(dir, sizeof dir, "pe_lang_selection.dat") && !pe_lang_selection_load(dir, &selected);
    s_choice = s_next = saved ? pe_lang_selection_find(&selected, s_packs, s_pack_count) : 0;
    s_ask = pe_lang_selection_ask(saved, s_pack_count, pe_mod_interactive() && pe_mod_requested(MOD_ID));
    pe_mod_log(MOD_ID, "language: %s%s", s_choice ? s_labels[s_choice - 1] : "the game's own text",
               s_ask ? " (to be asked)" : "");
    s_names[0] = "English";
    pe_lang_host()->init(MOD_ID, active_pack);

    pe_menu_begin("Language");
    pe_menu_top_page("Language", "Play with the game's text from a language pack.", 0);
    pe_menu_register_live_choice(0, "Language",
                            "The language the game starts in. A change takes effect after a restart.",
                            s_names, s_pack_count + 1, language_get, language_set);
    pe_menu_register_info(0, "In use", "Untranslated text stays as the game has it.", active_text);
#if PE_LANG_PICKER
    pe_menu_register_action(0, "Add a translation",
                            "Pick a .pelang file: it is checked and copied to lang/ in the user folder. Restart to use it.",
                            pick_translation);
#endif
    pe_menu_begin(0);
    return 0;
}

static void lang_shutdown(void) {
    for (unsigned i = 0; i < s_pack_count; ++i) pe_lang_pack_free(&s_packs[i]);
    s_pack_count = 0;
    s_choice = s_next = s_ask = 0;
    pe_lang_host()->shutdown();
}

const PeMod pe_mod_pe_lang = {MOD_ID, "Language packs", "0.1", NULL, lang_init, lang_shutdown};
