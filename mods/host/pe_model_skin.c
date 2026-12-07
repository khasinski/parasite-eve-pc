/* Wardrobe preview assets. Private copies only: no gameplay skin loader, live rows or GPU writes. */
#include "pe_file_io.h"
#include "../pe_wardrobe/pe_skin_transaction.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pe_model.h"
#include "pe_disc_assets.h"
#include "pe_mod_host.h"

static PeSkinReader s_reader;   /* "@" folders: a character pack's (pe_wardrobe) */

void pe_model_skin_set_reader(PeSkinReader read) { s_reader = read; }

static int pe_read(const char *folder, const char *name, uint8_t **data, uint32_t *size) {
    char rel[240], path[1200];
    FILE *f;
    long n;
    if (folder[0] == '@') {
        unsigned got = 0;
        *data = NULL;
        *size = 0;
        if (!s_reader || !s_reader(folder, name, data, &got, 0x400000) || got < 8) { free(*data); *data = NULL; return 0; }
        *size = got;
        return 1;
    }
    if (snprintf(rel, sizeof rel, "pe_skins/%s/%s", folder, name) >= (int)sizeof rel ||
        pe_mod_path(path, sizeof path, rel) != 0 || !(f = pe_file_open(path, "rb"))) return 0;
    if (fseek(f, 0, SEEK_END) || (n = ftell(f)) < 8 || n > 0x400000 || fseek(f, 0, SEEK_SET)) { fclose(f); return 0; }
    *data = malloc((size_t)n);
    if (!*data) { fclose(f); return 0; }
    *size = (uint32_t)n;
    if (fread(*data, 1, (size_t)n, f) != (size_t)n) { free(*data); *data = NULL; *size = 0; fclose(f); return 0; }
    fclose(f);
    return 1;
}

int pe_model_skin_load(const PeModelSource *src, PeModel *out) {
    PeRoomBlobs assets = {0};
    int ok;
    memset(out, 0, sizeof *out);
    FILE *lock = NULL;
    if (src->folder && *src->folder && src->folder[0] != '@') {
        char rel[240], folder[PE_SKIN_PATH_MAX];
        if (snprintf(rel, sizeof rel, "pe_skins/%s", src->folder) >= (int)sizeof rel ||
            pe_mod_path(folder, sizeof folder, rel) || !(lock = pe_skin_read_begin(folder))) return 0;
    }
    if (src->folder && *src->folder) {
        ok = pe_read(src->folder, "model.bin", &assets.data, &assets.data_size) &&
             pe_read(src->folder, "texture.bin", &assets.texture, &assets.texture_size);
    } else ok = pe_disc_player(src->map, &assets);
    if (lock) fclose(lock);
    if (ok) ok = pe_model_decode_player(&assets, out);
    pe_disc_room_free(&assets);
    if (!ok) pe_mod_log(NULL, "wardrobe: preview unavailable for %s (bank %u)", src->folder ? src->folder : "Aya", src->map);
    return ok;
}
