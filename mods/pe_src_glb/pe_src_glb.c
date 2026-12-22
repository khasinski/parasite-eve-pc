/* Source: the player's own models, one .glb file each (docs/CUSTOM_MODELS.md). The file is the source as
 * a disc is for the games: it stays where the player put it and is read again whenever a costume is
 * built from it. Import mode only: nothing here runs during play, and nothing here knows the host. */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_imp.h"
#include "pe_imp_gltf.h"
#include "pe_imp_person.h"
#include "pe_mod_api.h"

#define GAME "custom"
#define SLUG 24                                  /* what every pack folder keeps of a name (pe_imp_pack_folder) */

/* "Midnight Elegance.glb": the ID player/midnight_elegance, the name "Midnight Elegance". What the ID
 * can't hold of a name is told apart by a number made from the whole name; so is any other spelling of
 * the spaces ("midnight_elegance.glb"), which would be the same ID. */
static void name_it(const char *path, char *id, size_t idn, char *name, size_t nn) {
    const char *base = strrchr(path, '/'), *dot;
    base = base ? base + 1 : path;
    dot = strrchr(base, '.');
    const size_t len = dot && dot != base ? (size_t)(dot - base) : strlen(base);
    char slug[SLUG + 1];
    size_t k = 0, used = 0;
    int lost = 0;
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < len; i++) {
        const unsigned char c = (unsigned char)base[i];
        hash = (hash ^ (uint32_t)tolower(c)) * 16777619u;
        const int word = c < 128 && isalnum(c), space = c == ' ' || c == '_' || c == '-';
        if (!word && !space) { lost = 1; continue; }
        if (!word && (c != ' ' || !k || slug[k - 1] == '_' || i + 1 == len)) lost = 1;
        if (!word && (!k || slug[k - 1] == '_')) continue;
        if (k == SLUG) { lost = 1; continue; }
        slug[k++] = word ? (char)tolower(c) : '_';
    }
    while (k && slug[k - 1] == '_') k--;
    slug[k] = 0;
    if (lost || !k) snprintf(id, idn, "player/%.*s%s%04x", SLUG - 5, slug, k ? "_" : "m", (unsigned)((hash ^ hash >> 16) & 0xffff));
    else snprintf(id, idn, "player/%s", slug);
    for (size_t i = 0; i < len && used + 1 < nn; i++) name[used++] = base[i] == '_' ? ' ' : base[i];
    if (used < len) while (used && ((unsigned char)base[used] & 0xc0) == 0x80) used--;      /* not in the middle of a letter */
    name[used] = 0;
}

/* Converted while scanning too, so that a file that can't be used is refused then, with its reason. */
static int read_glb(const uint8_t *data, uint32_t size, const char *path, PeImpSink *sink, char *why, size_t n) {
    PeImpMesh mesh;
    char id[64], name[PE_IMP_NAME_MAX];
    if (pe_imp_gltf_read(data, size, &mesh, why, n)) return -1;
    PeImpModel *m = calloc(1, sizeof *m);
    const int rc = m ? pe_imp_person_build(&mesh, NULL, m, NULL, why, n) : -1;
    pe_imp_mesh_free(&mesh);
    if (rc) { free(m); return -1; }
    name_it(path, id, sizeof id, name, sizeof name);
    return pe_imp_emit(sink, PE_IMP_MODEL, id, name, m);
}

static const PeImpReader k_reader = {
    .api = {PE_IMP_API_VERSION, sizeof(PeImpReader)}, .game = GAME, .platform = "pc", .format = "glb", .version = 1,
    .produces = PE_IMP_MODEL, .match = "*.glb", .tags = "human player custom", .read = read_glb, .path_key = 1};

/* Built as the model is shaped: its own proportions, and joints that don't open when they bend. */
static const PeImpAuto k_auto = {GAME ":player/*", "skins_own", ""};

static const char k_license[] =
    "These costumes were built on this computer by the game's importer (F1 > Import) from model files the\n"
    "player added. Each model and its textures belong to whoever made them, under the terms they came with.\n"
    "Check those before you share, upload or sell anything in this pack.\n";

static int init(void) {
    const PeImpRig *rig = pe_imp_person_rig();
    if (!rig || pe_imp_add_game(GAME, "Custom models", "Custom") || pe_imp_set_license(GAME, k_license) ||
        pe_imp_add_loose("*.glb") || pe_imp_add_reader(&k_reader) || pe_imp_add_rig(GAME, "player/", rig) || pe_imp_add_auto(&k_auto)) {
        pe_mod_log("pe_src_glb", "the reader was refused by the importer");
        return 1;
    }
    return 0;
}

const PeMod pe_mod_pe_src_glb = {"pe_src_glb", "Import source: custom models (.glb)", "0.1", NULL, init, NULL};
