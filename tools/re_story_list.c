/* re-story-list: everything in an imported Resident Evil game a story pack can name (docs/RE_STORY_PACKS.md, R0).
 *   re-story-list <store root> <game> [--lengths]
 * Room by room and player by player: the people and creatures the scripts place, the messages, the voice lines the
 * scripts play; then the notes, then voices no script plays. --lengths also gives each voice line's seconds
 * (slower: it decodes them). Names are written as a pack writes them. Read-only. Its output holds the game's own
 * text, so it stays on the player's computer: never commit it. Exit 0, or 2 if the store can't be read. */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_bytes.h"
#include "pe_imp.h"
#include "pe_imp_logic.h"
#include "pe_imp_rdt.h"
#include "pe_imp_world.h"
#include "pe_re2_room_names.h"
#include "pe_re_docs.h"
#include "pe_re_rules.h"
#include "pe_src_re1.h"
#include "pe_src_re2.h"
#include "pe_src_re3.h"

const void *re_host(void) { return NULL; }

typedef struct {
    const char *game;
    int imp;                                       /* PE_IMP_RE1.. */
    int kind_at;                                   /* where a placement's instruction keeps what it places */
    const char *model[4];                          /* the model ids a placed kind can have (printf, kind) */
    const char *players[2];
    int voice_op, message_op;                      /* -1: not known for this game */
    const char *(*room_name)(unsigned stage, unsigned room);
    const PeImpReader *readers[4];
    const char *naming;
} Game;

static const Game k_games[] = {
    {"re1", PE_IMP_RE1, 1, {"player/em10%02x", "enemy/em10%02x", "player/em11%02x", "enemy/em11%02x"}, {"chris", "jill"},
     -1, -1, NULL, {&g_re1_logic_ps1, &g_re1_items_ps1, &g_re1_files_ps1}, g_re1_naming},
    {"re2", PE_IMP_RE2, 3, {"enemy/em%02x"}, {"leon", "claire"},
     0x59, 0x2b, pe_re2_room_name, {&g_re2_logic_ps1, &g_re2_items_ps1, &g_re2_files_ps1, &g_re2_voice_ps1}, g_re2_naming},
    {"re3", PE_IMP_RE3, 3, {"enemy/em%02x"}, {"jill", "carlos"},
     -1, -1, NULL, {&g_re3_logic_ps1, &g_re3_items_ps1, &g_re3_files_ps1}, g_re3_naming},
};

enum { VOICES = 256 };
typedef struct {
    const Game *g;
    unsigned player, stage;
    struct { uint32_t proc; unsigned mode, track; int message; } voice[VOICES];   /* message: shown with it, or -1 */
    int voices;
} Scan;

static void visit(void *ctx, uint32_t proc, uint32_t at, const uint8_t *ins, uint32_t size) {
    Scan *s = ctx;
    (void)at;
    if (ins[0] == s->g->voice_op && size >= 4 && s->voices < VOICES) {
        s->voice[s->voices].proc = proc;
        s->voice[s->voices].mode = ins[1];
        s->voice[s->voices].message = -1;
        s->voice[s->voices++].track = pe_le16(ins + 2);
    } else if (ins[0] == s->g->message_op && size >= 3 && s->voices && s->voice[s->voices - 1].proc == proc &&
               s->voice[s->voices - 1].message < 0)
        s->voice[s->voices - 1].message = ins[2];         /* the first message after a line, in the same script, is its subtitle */
}

static const char *asset_name(const PeImpAsset *a, int n, const char *id, int *index) {
    for (int i = 0; i < n; i++)
        if (!strcmp(a[i].id, id)) {
            if (index) *index = i;
            return a[i].name;
        }
    return NULL;
}

/* "Barry (NPC)" -> "barry_npc" */
static void slug(const char *name, char *out, size_t n) {
    size_t w = 0;
    for (; *name && w + 1 < n; name++)
        if (isalnum((unsigned char)*name)) out[w++] = (char)tolower((unsigned char)*name);
        else if (w && out[w - 1] != '_') out[w++] = '_';
    while (w && out[w - 1] == '_') w--;
    out[w] = 0;
}

/* An XA line's length: 4032 samples a sector (2016 a side in stereo), 37800 or 18900 a second. */
static double xa_seconds(const PeImpSong *song) {
    if (song->format != PE_IMP_SONG_PSX_XA || song->seq_size[0] < 5) return 0;
    const unsigned coding = song->payload[4];
    return song->sample_size / 2304u * (coding & 1 ? 2016.0 : 4032.0) / (coding & 4 ? 18900.0 : 37800.0);
}

int main(int argc, char **argv) {
    const int lengths = argc == 4 && !strcmp(argv[3], "--lengths");
    if (argc != 3 && !lengths) return fprintf(stderr, "usage: %s <store root> <game> [--lengths]\n", argv[0]), 2;
    const char *store = argv[1];
    const Game *g = NULL;
    for (size_t i = 0; i < sizeof k_games / sizeof *k_games; i++) if (!strcmp(k_games[i].game, argv[2])) g = &k_games[i];
    if (!g) return fprintf(stderr, "no such game here: %s\n", argv[2]), 2;
    int bad = pe_imp_world_types_register() || pe_imp_set_naming(g->game, g->naming);
    for (size_t i = 0; i < sizeof g->readers / sizeof *g->readers; i++) if (g->readers[i]) bad |= pe_imp_add_reader(g->readers[i]);
    PeImpAsset *a = NULL;
    const int n = bad ? -1 : pe_imp_catalog_assets(store, g->game, &a);
    if (n <= 0) return fprintf(stderr, "can't read %s under %s\n", g->game, store), 2;
    uint8_t *played = calloc((size_t)n, 1);
    if (!played) return 2;
    unsigned rooms = 0, unread = 0, people = 0, texts = 0, voices = 0, no_asset = 0, slots = 0, blanks = 0, voiced = 0, long_text = 0;
    char prefix[32], why[160];
    const size_t plen = (size_t)snprintf(prefix, sizeof prefix, "%s:logic/", g->game);
    for (int i = 0; i < n; i++) {
        PeImpRoomLogic *l = NULL;
        if (strncmp(a[i].id, prefix, plen)) continue;
        if (pe_imp_catalog_roomlogic(store, a[i].id, &l, why, sizeof why)) {
            printf("# %s: %s\n", a[i].id, why), unread++;
            continue;
        }
        rooms++;
        const char *name = g->room_name ? g->room_name(l->stage, l->room) : NULL;
        const char *player = l->player < 2 ? g->players[l->player] : "?";
        printf("\n==== room %X-%02X%s%s, %s\n", (unsigned)l->stage + 1, (unsigned)l->room, name ? " " : "", name ? name : "", player);
        uint32_t count = 0, bytes = 0;
        const uint8_t *e = pe_imp_logic_section(l, PE_IMP_LOGIC_ENEM, &count, &bytes);
        uint8_t seen[256] = {0};
        for (uint32_t k = 0; e && k < count; k++) seen[e[k * PE_IMP_LOGIC_ENEM_BYTES + (uint32_t)g->kind_at]]++;
        for (unsigned kind = 0; kind < 256; kind++) {
            if (!seen[kind]) continue;
            const char *who = NULL;
            char id[PE_IMP_ID_MAX] = "", s[64] = "";
            for (int m = 0; m < 4 && !who; m++)
                if (g->model[m]) {
                    char mid[64];
                    snprintf(mid, sizeof mid, g->model[m], kind);
                    snprintf(id, sizeof id, "%s:%s", g->game, mid);
                    who = asset_name(a, n, id, NULL);
                }
            if (who) slug(who, s, sizeof s);
            printf("[person %s]  ; %s, %s, placed %u time%s\n", who ? s : "?", who ? who : "no model of its own", id,
                   seen[kind], seen[kind] == 1 ? "" : "s");
            people++;
        }
        pe_imp_logic_section(l, PE_IMP_LOGIC_TEXT, &count, &bytes);
        for (uint32_t k = 0; k < count; k++) {
            char text[1024];
            if (pe_re_message(l, k, text, sizeof text)) continue;
            const int question = pe_re_message_choice(l, k);
            printf("[text %X-%02X/%u]  ; %s%s\n", (unsigned)l->stage + 1, (unsigned)l->room, (unsigned)k, question >= 0 ? "(question) " : "", text);
            texts++;
            long_text += strlen(text) > 199;
        }
        Scan scan = {.g = g, .player = l->player, .stage = l->stage};
        const uint8_t *rdt = pe_imp_logic_section(l, PE_IMP_LOGIC_RDT0, &count, &bytes);
        uint32_t stopped = 0;
        if (rdt && g->voice_op >= 0) pe_imp_scd_walk((unsigned)g->imp, rdt, bytes, visit, &scan, &stopped);
        if (stopped) printf("# %u spots in this room's scripts weren't read\n", stopped);
        for (int v = 0; v < scan.voices; v++) {
            int again = 0;
            for (int w = 0; w < v; w++) again |= scan.voice[w].mode == scan.voice[v].mode && scan.voice[w].track == scan.voice[v].track;
            if (again) continue;
            int at = -1;
            const int message = scan.voice[v].message;
            char words[1024];
            const int blank = message >= 0 && pe_re_message(l, (uint32_t)message, words, sizeof words) != 0;
            char id[PE_IMP_ID_MAX];
            const unsigned stage = scan.voice[v].mode ? 0 : l->stage + 1;      /* as pe_re_music.c forms it */
            snprintf(id, sizeof id, "%s:voice/%u/%u/%u", g->game, (unsigned)l->player, stage, scan.voice[v].track);
            asset_name(a, n, id, &at);
            if (at >= 0) played[at] = 1; else no_asset++;
            printf("[voice %s/%u/%u]  ; script %u%s", player, stage, scan.voice[v].track, scan.voice[v].proc,
                   at < 0 ? ", NOT IMPORTED" : "");
            if (message >= 0) printf(", subtitle [text %X-%02X/%d]%s", (unsigned)l->stage + 1, (unsigned)l->room, message, blank ? " (blank on this disc)" : "");
            else printf(", no subtitle");
            PeImpSong *song = NULL;
            if (lengths && at >= 0 && !pe_imp_catalog_song(store, id, &song, why, sizeof why) && song)
                printf(", %.1f s", xa_seconds(song));
            free(song);
            printf("\n");
            voices++, slots += message >= 0, blanks += (unsigned)blank;
        }
        voiced += scan.voices != 0;
        free(l);
    }
    PeReDocs docs;
    PeImpRoomLogic *items = NULL;
    char id[PE_IMP_ID_MAX];
    snprintf(id, sizeof id, "%s:items/all", g->game);
    if (pe_imp_catalog_itemtable(store, id, &items, why, sizeof why)) items = NULL;
    const int notes = pe_re_docs_read(&docs, store, g->game);
    printf("\n==== notes\n");
    for (int k = 0; k < notes; k++) {
        char name[48], s[48];
        pe_re_item_name(items, docs.doc[k].item, name, sizeof name);
        slug(name, s, sizeof s);
        printf("[note %s]  ; %s, item %u, %u page%s\n", s, name, docs.doc[k].item, docs.doc[k].pages, docs.doc[k].pages == 1 ? "" : "s");
    }
    unsigned unplayed = 0;
    printf("\n==== voices no room script plays\n");
    snprintf(prefix, sizeof prefix, "%s:voice/", g->game);
    for (int i = 0; i < n; i++)
        if (!strncmp(a[i].id, prefix, strlen(prefix)) && !played[i]) printf("# %s\n", a[i].id), unplayed++;
    printf("\n==== %s: %u room records (%u unread), %u people or creatures, %u messages (%u over 199 letters), %d notes; "
           "%u voice lines in %u rooms, %u with a place for a subtitle (%u of those blank on this disc), %u not imported, %u never played\n",
           g->game, rooms, unread, people, texts, long_text, notes, voices, voiced, slots, blanks, no_asset, unplayed);
    free(items), free(played), free(a);
    return 0;
}
