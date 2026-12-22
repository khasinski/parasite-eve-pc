/* RE2/RE3 room logic (mods/import/core/pe_imp_rdt.c).
 *   made-up   a room with one script holding a door, a four-point door, an item, a trigger zone and
 *             an enemy, plus two camera switch zones, reads back field for field; a cut-short or
 *             scrambled room is read without leaving its bounds
 *   disc      PE_TEST_RE2_DISC / PE_TEST_RE3_DISC: every room's scripts walked; prints procedures,
 *             doors, zones, items, camera zones; RE2 must read with no unreadable spots */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "re_encounter_rooms.h"
#include "pe_imp.h"
#include "pe_imp_world.h"
#include "pe_imp_internal.h"
#include "pe_imp_logic.h"
#include "pe_imp_rdt.h"
#include "pe_imp_mdec.h"
#include "pe_imp_pictures.h"

extern const PeImpReader g_re2_logic_ps1, g_re1_door_ps1, g_re2_door_ps1, g_re3_door_ps1;
extern const PeImpReader g_re1_items_ps1, g_re2_items_ps1, g_re3_items_ps1, g_re3_logic_ps1, g_re1_logic_ps1;
extern const PeImpReader g_re1_item_icons_ps1, g_re2_item_pictures_ps1, g_re3_item_pictures_ps1;
void MdecDiag_ExpandDecoderTable(void *buffer);   /* the game's, linked in */
extern const PeImpReader g_re2_objects_ps1, g_re3_objects_ps1, g_re1_objects_ps1, g_re1_file_text_ps1, g_re1_door_models_ps1,
    g_re2_door_models_ps1, g_re3_door_models_ps1, g_re1_room_anims_ps1, g_re1_maps_ps1;
extern const PeImpReader g_re2_core_bank_ps1, g_re2_core_palette_ps1;
extern const PeImpReader g_re2_core_effects_ps1, g_re2_effects_ps1, g_re3_effects_ps1, g_re3_core_effects_ps1, g_re1_core_effects_ps1, g_re1_room_effects_ps1;
extern const PeImpReader g_re3_emd_ps1, g_re3_room_anims_ps1, g_re2_emd_ps1, g_re1_monsters_ps1, g_re1_person_moves_ps1, g_re1_weapon_moves_ps1, g_re1_weapons_ps1, g_re2_player_moves_ps1, g_re2_weapons_ps1, g_re3_player_moves_ps1, g_re3_weapons_ps1;
extern const PeImpReader g_re1_files_ps1, g_re2_files_ps1, g_re3_files_ps1, g_re2_maps_ps1, g_re3_maps_ps1;

/* RE2's room objects as one-bone Models; one loads back with faces and a texture */
extern const PeImpReader g_re2_rbj_ps1;

/* RE2's room animations (RBJ) as Animations; one loads back with moves and frames */
static void scan_room_anims(const char *cue, const char *game, const PeImpReader *reader, int want) {
    PeImpScan sc;
    pe_imp_registry_reset();
    assert(!pe_imp_add_reader(reader));
    assert(!pe_imp_scan("pe-rdt-test/anims", cue, game, &sc));
    PeImpAsset *a;
    int n = pe_imp_catalog_assets("pe-rdt-test/anims", game, &a), anims = 0;
    char first[PE_IMP_ID_MAX] = "";
    for (int i = 0; i < n; i++)
        if (!strcmp(a[i].type, "Animation") && !anims++) snprintf(first, sizeof first, "%s", a[i].id);
    free(a);
    char why[200];
    PeImpAnimation an;
    assert(anims && !pe_imp_catalog_animation("pe-rdt-test/anims", first, &an, why, sizeof why));
    uint32_t frames = 0;
    for (uint32_t m = 0; m < an.moves; m++) frames += an.move[m].frames;
    printf("%s room animations: %d from %u room files; %s has %u bones, %u moves, %u frames%s%s\n", game, anims, sc.files_read,
           first, an.bones, an.moves, frames, sc.refused ? ", refused: " : "", sc.refused ? sc.last_error : "");
    assert(!sc.refused && anims >= want && frames > 0);
    if (!strcmp(game, "re2"))                              /* RE2's moves carry their travel (Spd_get) */
        for (uint32_t m = 0; m < an.moves; m++) assert(!an.move[m].frames || an.move[m].speed);
    pe_imp_animation_free(&an);
}


/* a disc's room text (TEXT in each RoomLogic): `want` messages with text at least, and `phrase` in one */
static void scan_text(const char *label, const char *cue, const char *game, const PeImpReader *reader, int want, const char *phrase) {
    PeImpScan sc;
    pe_imp_registry_reset();
    assert(!pe_imp_add_reader(reader));
    assert(!pe_imp_scan("pe-rdt-test/text", cue, game, &sc));
    PeImpAsset *a;
    int n = pe_imp_catalog_assets("pe-rdt-test/text", game, &a), texts = 0, found = 0;
    for (int i = 0; i < n; i++) {
        if (strcmp(a[i].type, "RoomLogic")) continue;
        char why[200];
        PeImpRoomLogic *l;
        if (pe_imp_catalog_roomlogic("pe-rdt-test/text", a[i].id, &l, why, sizeof why)) continue;
        uint32_t count = 0, bytes = 0;
        const uint8_t *t = pe_imp_logic_section(l, PE_IMP_LOGIC_TEXT, &count, &bytes);
        for (uint32_t k = 0, at = 0; t && k < count && at < bytes; k++) {
            const char *str = (const char *)t + at;
            size_t sl = strnlen(str, bytes - at);
            assert(at + sl < bytes);                                        /* NUL-terminated */
            assert(!strstr(str, "Ã¢Â"));                  /* no double-encoded quotes */
            if (sl) texts++;
            if (phrase && strstr(str, phrase) && !found++) printf("  %s text: \"%s\"\n", label, str);
            at += (uint32_t)sl + 1;
        }
        free(l);
    }
    free(a);
    printf("%s text: %d messages with text%s%s\n", label, texts, sc.refused ? ", refused: " : "", sc.refused ? sc.last_error : "");
    assert(texts >= want && (!phrase || found));
}


/* a model the last scan (into pe-rdt-test/objects) cataloged, with `bones` bones */
static void expect_model(const char *id, uint32_t bones) {
    char why[200];
    PeImpModel m;
    if (pe_imp_catalog_model("pe-rdt-test/objects", id, &m, why, sizeof why)) { printf("  %s: %s\n", id, why); assert(0); }
    printf("  %s: %u bones\n", id, m.bones);
    assert(m.bones == bones);
    pe_imp_model_free(&m);
}


/* the extra archive's version (disc 1: cdemd2, disc 2: cdemd3) */
static void expect_either(const char *a, const char *b, uint32_t bones) {
    char why[200];
    PeImpModel m;
    const char *id = !pe_imp_catalog_model("pe-rdt-test/objects", a, &m, why, sizeof why) ? a : b;
    if (id == a) pe_imp_model_free(&m);
    expect_model(id, bones);
}

static void scan_objects(const char *cue, const char *game, const PeImpReader *reader, int want) {
    PeImpScan sc;
    pe_imp_registry_reset();
    assert(!pe_imp_add_reader(reader));
    assert(!pe_imp_scan("pe-rdt-test/objects", cue, game, &sc));
    PeImpAsset *a;
    int n = pe_imp_catalog_assets("pe-rdt-test/objects", game, &a), objects = 0;
    char first[PE_IMP_ID_MAX] = "";
    for (int i = 0; i < n; i++)
        if (!strcmp(a[i].type, "Model") && (strstr(a[i].id, ":object/") || strstr(a[i].id, ":item/") || strstr(a[i].id, ":doormodel/") || strstr(a[i].id, ":enemy/") || strstr(a[i].id, ":weapon/")) && !objects++) snprintf(first, sizeof first, "%s", a[i].id);
    free(a);
    char why[200];
    PeImpModel m;
    assert(objects && !pe_imp_catalog_model("pe-rdt-test/objects", first, &m, why, sizeof why));
    uint32_t faces = 0;
    for (uint32_t p = 0; p < m.parts; p++) faces += m.part[p].tris + m.part[p].quads;
    printf("%s objects: %d models from %u room files; %s has %u faces, a %ux%u texture%s%s\n", game, objects,
           sc.files_read, first, faces, m.w, m.h, sc.refused ? ", refused: " : "", sc.refused ? sc.last_error : "");
    assert(!sc.refused && objects >= want && m.bones >= 1 && faces > 0);
    pe_imp_model_free(&m);
}

/* a disc's file pictures: every TIM kept decodes; `want` pictures at least
 * (PE_TEST_MOVIE_PPM=<folder> also writes the first 8-bit one as <label>_file.ppm) */
static void scan_files(const char *label, const char *cue, const char *game, const PeImpReader *reader,
                       unsigned want, unsigned want_docs) {
    PeImpScan sc;
    pe_imp_registry_reset();
    assert(!pe_imp_add_reader(reader));
    assert(!pe_imp_scan("pe-rdt-test/files", cue, game, &sc));
    PeImpAsset *a;
    int n = pe_imp_catalog_assets("pe-rdt-test/files", game, &a);
    unsigned records = 0, pictures = 0, decoded = 0, written = 0, docs = 0, doc_pages = 0;
    for (int i = 0; i < n; i++) {
        if (strcmp(a[i].type, "Pictures")) continue;
        char why[200];
        PeImpRoomLogic *l;
        assert(!pe_imp_catalog_pictures("pe-rdt-test/files", a[i].id, &l, why, sizeof why));
        records++;
        uint32_t count = 0, dn = 0, db = 0;
        pe_imp_logic_section(l, PE_IMP_PICTURE_TIMS, &count, NULL);
        const uint8_t *d = pe_imp_logic_section(l, PE_IMP_PICTURE_DOCS, &dn, &db);
        uint32_t in_docs = 0;                                               /* this record's pictures in documents */
        for (uint32_t k = 0; d && k < dn; k++) {
            uint32_t first = d[8 * k] | (uint32_t)d[8 * k + 1] << 8, pages = d[8 * k + 2] | (uint32_t)d[8 * k + 3] << 8;
            uint32_t item = d[8 * k + 4] | (uint32_t)d[8 * k + 5] << 8;
            assert(first == in_docs && pages >= 1 && db == 8 * dn);         /* back to back, each at least its background */
            if (!strcmp(game, "re2")) assert(item == 0x68 + k);           /* Chris's diary first */
            in_docs += pages, doc_pages += pages, docs++;
        }
        assert(!d || in_docs == count);
        uint32_t pn = 0, grey = pe_imp_logic_section(l, PE_IMP_PICTURE_GREY, NULL, NULL) != NULL;
        pe_imp_logic_section(l, PE_IMP_PICTURE_PALS, &pn, NULL);
        if (!strcmp(label, "RE2 map") && strstr(a[i].id, ":maps/all")) assert(!grey && pn == 38);   /* coloured from TEX.TIM */
        for (uint32_t k = 0; k < count; k++) {
            uint32_t size;
            const uint8_t *tim = pe_imp_picture_tim(l, k, &size);
            unsigned w, h;
            uint8_t *rgba = tim ? pe_imp_tim_decode(tim, size, &w, &h) : NULL;
            pictures++, decoded += rgba != NULL;
            const char *dir = getenv("PE_TEST_MOVIE_PPM");
            if (rgba && !written && dir && *dir && ((tim[4] & 3) == 1 || strstr(label, "map"))) {
                char out[400];
                snprintf(out, sizeof out, "%s/%s_file.ppm", dir, label);
                FILE *o = fopen(out, "wb");
                if (o) {
                    fprintf(o, "P6\n%u %u\n255\n", w, h);
                    for (unsigned p = 0; p < w * h; p++) fwrite(rgba + p * 4, 1, 3, o);
                    fclose(o);
                }
                written = 1;
            }
            free(rgba);
        }
        free(l);
    }
    free(a);
    printf("%s files: %u records, %u pictures, %u decoded, %u documents (scan: %d files read, %d items, %d refused %s)\n", label,
           records, pictures, decoded, docs, sc.files_read, sc.items, sc.refused, sc.last_error);
    assert(!sc.refused && pictures >= want && decoded == pictures && (want_docs ? docs >= want_docs : !docs));
}

static void test_movie_timeline(void) {
    enum { sectors = 12, stride = 2048, frames_per_sector = 252 };
    uint8_t str[sectors * stride] = {0};
    uint8_t xa[sectors * PE_IMP_XA_RECORD] = {0};
    const uint8_t fr[] = {0x60, 1, 1, 0x80, 0, 0, 1, 0, 0, 0, 0, 0, 12, 0, 0, 0, 16, 0, 16, 0};
    memcpy(str, fr, sizeof fr);
    memcpy(str + 10 * stride, fr, sizeof fr);
    str[10 * stride + 8] = 2;   /* the source skipped frame number 1 */
    const uint8_t stereo[] = {1, 1, 0x24, 1};
    const uint8_t other[] = {1, 2, 0x24, 1};
    memcpy(xa + PE_IMP_XA_RECORD, stereo, sizeof stereo);
    memset(xa + PE_IMP_XA_RECORD + 4 + 16, 0x11, 112);
    memcpy(xa + 3 * PE_IMP_XA_RECORD, other, sizeof other);
    memset(xa + 3 * PE_IMP_XA_RECORD + 4 + 16, 0x77, 112);
    memcpy(xa + 11 * PE_IMP_XA_RECORD, stereo, sizeof stereo);
    memset(xa + 11 * PE_IMP_XA_RECORD + 4 + 16, 0x22, 112);
    PeImpMovie *movie = pe_imp_movie_from_indexed_str(str, sizeof str, xa, sizeof xa);
    assert(movie && movie->frames == 2 && movie->sectors == sectors);
    assert(movie->frame_sector[0] == 0 && movie->frame_sector[1] == 10);
    assert(movie->audio_records == 3 && movie->audio_sector[0] == 1 && movie->audio_sector[2] == 11);

    const char *folder = "pe-rdt-test/movie-timeline";
    assert(!pe_imp_mkdirs(folder));
    assert(!pe_imp_movie_save(movie, folder, NULL, 0));
    PeImpMovie *back;
    assert(!pe_imp_movie_load(folder, &back, NULL, 0));
    assert(back->frame_sector[1] == 10 && back->audio_sector[1] == 3);
    assert(back->frame_number[0] == 0 && back->frame_number[1] == 2);
    PeImpMovieClip clip;
    assert(pe_imp_movie_clip(back, 0, 0, &clip));
    uint32_t frames;
    unsigned rate, channels;
    int16_t *pcm = pe_imp_movie_pcm(back, &clip, 1, 1, &frames, &rate, &channels);
    assert(pcm && frames == sectors * frames_per_sector && rate == 37800 && channels == 2);
    assert(pcm[0] == 0 && pcm[frames_per_sector * 2] == 4096 && pcm[frames_per_sector * 2 + 1] == 4096);
    assert(pcm[3 * frames_per_sector * 2] == 0 && pcm[10 * frames_per_sector * 2] == 0);
    assert(pcm[11 * frames_per_sector * 2] == 8192);
    free(pcm);

    /* Seek past the first frame and XA packet, preserving the initial gap. */
    assert(pe_imp_movie_clip(back, 8, 2, &clip));
    assert(clip.first_frame == 1 && clip.end_frame == 2 && clip.start_sector == 8 && clip.end_sector == 12);
    pcm = pe_imp_movie_pcm(back, &clip, 1, 1, &frames, &rate, &channels);
    assert(pcm && frames == 4 * frames_per_sector && pcm[0] == 0 && pcm[3 * frames_per_sector * 2] == 8192);
    free(pcm);
    assert(pe_imp_movie_clip(back, 0, 1, &clip));
    assert(clip.end_frame == 2);  /* threshold frame 1 was skipped, so play frame 2 */
    assert(!pe_imp_movie_clip(back, 11, 2, &clip));
    assert(!pe_imp_movie_clip(back, 8, 1, &clip));

    back->frame_number[0] = 4;  /* a second sequence starts in the same stream */
    assert(pe_imp_movie_clip(back, 0, 8, &clip));
    assert(clip.end_frame == 1 && clip.end_sector == 10);
    pcm = pe_imp_movie_pcm(back, &clip, 1, 1, &frames, &rate, &channels);
    assert(pcm && frames == 10 * frames_per_sector && pcm[frames_per_sector * 2] == 4096);
    free(pcm);
    pe_imp_movie_free(back);

    /* MOV2 has whole-movie timing but lacks the frame numbers needed for excerpts. */
    PeImpMovie legacy = *movie;
    legacy.frame_number = NULL;
    assert(!pe_imp_movie_save(&legacy, folder, NULL, 0));
    assert(!pe_imp_movie_load(folder, &back, NULL, 0));
    assert(!back->frame_number && pe_imp_movie_clip(back, 0, 0, &clip));
    assert(!pe_imp_movie_clip(back, 8, 2, &clip));
    pe_imp_movie_free(back);

    /* MOV1 stays readable and its compacted audio has no timeline. */
    legacy.frame_sector = legacy.audio_sector = NULL;
    assert(!pe_imp_movie_save(&legacy, folder, NULL, 0));
    assert(!pe_imp_movie_load(folder, &back, NULL, 0));
    assert(back->frames == 2 && back->audio_records == 3 && !back->frame_sector && !back->audio_sector);
    assert(pe_imp_movie_clip(back, 0, 0, &clip));
    assert(!pe_imp_movie_pcm(back, &clip, 1, 1, &frames, &rate, &channels));
    pe_imp_movie_free(back);
    /* The older disc source sorts first. Prefer the copy that supports excerpts. */
    const char *store = "pe-rdt-test/mixed-movie-store";
    char sha[65], source[180];
    memset(sha, 'a', 64);
    sha[64] = 0;
    snprintf(source, sizeof source, "%s/re2/%s/0", store, sha);
    assert(!pe_imp_mkdirs(source));
    assert(!pe_imp_movie_save(&legacy, source, NULL, 0));
    snprintf(source, sizeof source, "%s/re2/%s/1", store, sha);
    assert(!pe_imp_mkdirs(source));
    assert(!pe_imp_movie_save(movie, source, NULL, 0));
    FILE *catalog = fopen("pe-rdt-test/mixed-movie-store/re2/catalog.json", "wb");
    assert(catalog);
    assert(fprintf(catalog, "{\"re2:movie/mixed\":{\"type\":\"Movie\",\"sources\":["
                   "{\"sha256\":\"%s\",\"item\":\"0\",\"image\":\"Disc 1\"},"
                   "{\"sha256\":\"%s\",\"item\":\"1\",\"image\":\"Disc 2\"}]},"
                   "\"re2:movie/legacy\":{\"type\":\"Movie\",\"sources\":["
                   "{\"sha256\":\"%s\",\"item\":\"0\"}]}}", sha, sha, sha) > 0);
    assert(!fclose(catalog));
    assert(!pe_imp_catalog_movie(store, "re2:movie/mixed", &back, NULL, 0));
    assert(back->frame_number && pe_imp_movie_clip(back, 8, 2, &clip));
    pe_imp_movie_free(back);
    assert(!pe_imp_catalog_movie(store, "re2:movie/legacy", &back, NULL, 0));
    assert(!back->frame_number && pe_imp_movie_clip(back, 0, 0, &clip));
    pe_imp_movie_free(back);
    pe_imp_movie_free(movie);
}

static void str_dir_record(uint8_t *rec, const char *name, unsigned lba, unsigned size, int directory, int xa) {
    const unsigned len = (unsigned)strlen(name);
    const unsigned system_use = 33 + len + !(len & 1);
    rec[0] = (uint8_t)(system_use + (xa ? 14 : 0));
    rec[2] = (uint8_t)lba;
    rec[10] = (uint8_t)size;
    rec[11] = (uint8_t)(size >> 8);
    rec[25] = directory ? 2 : 0;
    rec[32] = (uint8_t)len;
    memcpy(rec + 33, name, len);
    if (xa) {
        rec[system_use + 4] = 0x3d;
        rec[system_use + 5] = 0x55;
        memcpy(rec + system_use + 6, "XA", 2);
    }
}

static void test_raw_movie_extents(void) {
    enum { raw = 2352, cooked = 2048, xa_extent = 2336, data = 24, count = 24 };
    uint8_t image[count][raw] = {{0}};
    for (unsigned i = 0; i < count; i++) {
        memset(image[i] + 1, 0xff, 10);
        image[i][15] = 2;
    }
    memcpy(image[16] + data, "\1CD001\1", 7);
    str_dir_record(image[16] + data + 156, ".", 18, cooked, 1, 0);
    str_dir_record(image[18] + data, "ZMOVIE", 19, cooked, 1, 0);
    uint8_t *dir = image[19] + data;
    /* The first clip uses XA extent units even though it starts with Form 1. */
    str_dir_record(dir, "FIRST.STR;1", 20, 2 * xa_extent, 0, 1);
    dir += dir[0];
    str_dir_record(dir, "SECOND.STR;1", 22, 2 * cooked, 0, 0);

    const uint8_t frame[] = {0x60, 1, 1, 0x80, 0, 0, 1, 0, 0, 0, 0, 0, 12, 0, 0, 0, 16, 0, 16, 0};
    const uint8_t audio[] = {1, 1, 0x64, 1};
    memcpy(image[20] + data, frame, sizeof frame);
    memcpy(image[22] + data, frame, sizeof frame);
    image[22][18] = 0x62;  /* Form 2 even though this extent uses cooked units. */
    image[22][data + 8] = 7;
    memcpy(image[21] + 16, audio, sizeof audio);
    memcpy(image[23] + 16, audio, sizeof audio);

    const char *path = "pe-rdt-test/adjacent-movies.bin";
    const char *store = "pe-rdt-test/adjacent-movie-store";
    assert(!pe_imp_mkdirs("pe-rdt-test"));
    FILE *disc = fopen(path, "wb");
    assert(disc);
    assert(fwrite(image, sizeof image, 1, disc) == 1);
    assert(!fclose(disc));

    extern const PeImpReader g_re2_movies_ps1;
    pe_imp_registry_reset();
    assert(!pe_imp_add_reader(&g_re2_movies_ps1));
    PeImpScan scan;
    assert(!pe_imp_scan(store, path, "re2", &scan) && !scan.refused);
    /* Disc-backed movie indexing: discs.json exists, and no extracted <sha>/0/movie.bin is written. */
    {
        FILE *df = fopen("pe-rdt-test/adjacent-movie-store/re2/discs.json", "rb");
        assert(df != NULL);
        fclose(df);
        PeImpAsset *list = NULL;
        int n = pe_imp_catalog_assets(store, "re2", &list);
        assert(n == 2);
        for (int k = 0; k < n; k++) {
            char mpath[256];
            snprintf(mpath, sizeof mpath, "%s/re2/%s/0/movie.bin", store, list[k].sha256);
            FILE *mf = fopen(mpath, "rb");
            assert(mf == NULL);
        }
        free(list);
    }
    PeImpMovie *first, *second;
    assert(!pe_imp_catalog_movie(store, "re2:movie/first", &first, NULL, 0));
    assert(!pe_imp_catalog_movie(store, "re2:movie/second", &second, NULL, 0));
    assert(first->sectors == 2 && first->frames == 1 && first->frame_number[0] == 0);
    assert(second->sectors == 2 && second->frames == 1 && second->frame_number[0] == 7);
    assert(first->audio_records == 1 && first->audio_sector[0] == 1);
    assert(second->audio_records == 1 && second->audio_sector[0] == 1);
    pe_imp_movie_free(first);
    pe_imp_movie_free(second);
}

static void check_stream_clip_matches(const char *store, const char *asset_id,
                                      const PeImpMovie *ref,
                                      uint32_t start_sector, uint32_t last_number,
                                      int expect_streaming_disc) {
    PeImpMovieClip ref_clip;
    assert(pe_imp_movie_clip(ref, start_sector, last_number, &ref_clip));
    uint32_t ref_pcm_frames = 0;
    unsigned ref_rate = 0, ref_ch = 0;
    int16_t *ref_pcm = pe_imp_movie_pcm(ref, &ref_clip, 1, 1, &ref_pcm_frames, &ref_rate, &ref_ch);

    PeImpMovieStream *stream = NULL;
    char why[160] = "";
    assert(!pe_imp_catalog_movie_open(store, asset_id, start_sector, last_number, 1, 1,
                                      &stream, why, sizeof why));
    assert(stream != NULL);
    PeImpMovieStreamInfo info;
    pe_imp_movie_stream_info(stream, &info);
    assert(info.width == ref->width && info.height == ref->height);
    assert(info.is_streaming_disc == expect_streaming_disc);
    assert(info.has_sector_timing == 1);
    assert(info.start_sector == ref_clip.start_sector);
    assert(info.first_frame_sector == ref->frame_sector[ref_clip.first_frame]);
    assert(info.audio_rate == ref_rate && info.audio_channels == ref_ch);

    int16_t *got_pcm = ref_pcm_frames && ref_ch
        ? calloc((size_t)ref_pcm_frames * ref_ch, sizeof *got_pcm) : NULL;
    uint32_t got_pcm_frames = 0;
    int audio_eof = 0;

    const uint32_t clip_len = ref_clip.end_sector - ref_clip.start_sector;
    for (uint32_t rel = 0; rel < clip_len; rel++) {
        assert(pe_imp_movie_stream_pump(stream, rel, 75) == 1);
        const uint8_t *fdata = NULL;
        uint32_t fsize = 0, fidx = 0;
        const int have = pe_imp_movie_stream_frame_at(stream, rel, &fdata, &fsize, &fidx);
        const uint32_t abs_sec = ref_clip.start_sector + rel;
        if (abs_sec < ref->frame_sector[ref_clip.first_frame]) {
            assert(!have);
        } else {
            uint32_t expected_f = ref_clip.first_frame;
            while (expected_f + 1 < ref_clip.end_frame &&
                   ref->frame_sector[expected_f + 1] <= abs_sec) expected_f++;
            assert(have == 1);
            assert(fidx == expected_f - ref_clip.first_frame);
            assert(fsize == ref->size[expected_f]);
            assert(memcmp(fdata, ref->frame_data + ref->offset[expected_f], fsize) == 0);
        }
        if (got_pcm && !audio_eof) {
            for (;;) {
                int16_t chunk[256];
                uint32_t cap = (uint32_t)(sizeof chunk / (ref_ch * sizeof chunk[0]));
                uint32_t n = pe_imp_movie_stream_read_audio(stream, chunk, cap, &audio_eof);
                if (n) {
                    assert(got_pcm_frames + n <= ref_pcm_frames);
                    memcpy(got_pcm + (size_t)got_pcm_frames * ref_ch, chunk,
                           (size_t)n * ref_ch * sizeof *got_pcm);
                    got_pcm_frames += n;
                }
                if (audio_eof || n < cap) break;
            }
        }
    }
    assert(pe_imp_movie_stream_pump(stream, clip_len, 75) == 0);
    if (got_pcm) {
        while (!audio_eof) {
            int16_t chunk[256];
            uint32_t cap = (uint32_t)(sizeof chunk / (ref_ch * sizeof chunk[0]));
            uint32_t n = pe_imp_movie_stream_read_audio(stream, chunk, cap, &audio_eof);
            if (n) {
                assert(got_pcm_frames + n <= ref_pcm_frames);
                memcpy(got_pcm + (size_t)got_pcm_frames * ref_ch, chunk,
                       (size_t)n * ref_ch * sizeof *got_pcm);
                got_pcm_frames += n;
            }
            if (!n && !audio_eof) break;
        }
        assert(audio_eof == 1);
        assert(got_pcm_frames == ref_pcm_frames);
        assert(memcmp(got_pcm, ref_pcm, (size_t)ref_pcm_frames * ref_ch * sizeof *got_pcm) == 0);
    }
    free(got_pcm);
    free(ref_pcm);
    pe_imp_movie_stream_close(stream);
}

static void test_movie_stream(void) {
    enum { raw = 2352, cooked = 2048, data = 24, sectors = 16, total_sectors = 20 + sectors };
    uint8_t image[total_sectors][raw];
    memset(image, 0, sizeof image);
    for (unsigned i = 0; i < total_sectors; i++) {
        memset(image[i] + 1, 0xff, 10);
        image[i][15] = 2;
    }
    memcpy(image[16] + data, "\1CD001\1", 7);
    str_dir_record(image[16] + data + 156, ".", 18, cooked, 1, 0);
    str_dir_record(image[18] + data, "ZMOVIE", 19, cooked, 1, 0);
    str_dir_record(image[19] + data, "STREAM.STR;1", 20, sectors * cooked, 0, 0);

    /* Four 2-chunk frames with interleaved XA audio (37800 Hz stereo, file 1, ch 1):
     * Clip A: sec 0..1 (num 0), sec 3 (XA), sec 4..5 (num 1), sec 7 (XA)
     * Clip B: sec 8..9 (num 0, wrap), sec 11 (XA), sec 12..13 (num 2), sec 15 (XA) */
    const unsigned frame_secs[4] = {0, 4, 8, 12};
    const unsigned frame_nums[4] = {0, 1, 0, 2};
    for (unsigned f = 0; f < 4; f++) {
        for (unsigned c = 0; c < 2; c++) {
            uint8_t *s = image[20 + frame_secs[f] + c] + data;
            const uint8_t hdr[20] = {
                0x60, 0x01, 0x01, 0x80,
                (uint8_t)c, 0, 2, 0,
                (uint8_t)frame_nums[f], 0, 0, 0,
                (uint8_t)(2040 & 0xff), (uint8_t)(2040 >> 8), 0, 0,
                16, 0, 16, 0
            };
            memcpy(s, hdr, sizeof hdr);
            for (unsigned b = 0; b < 2016; b++)
                s[32 + b] = (uint8_t)((f * 37 + c * 11 + b) & 0xff);
        }
    }
    const unsigned xa_secs[4] = {3, 7, 11, 15};
    for (unsigned a = 0; a < 4; a++) {
        uint8_t *sec = image[20 + xa_secs[a]];
        sec[16] = 1;    /* file */
        sec[17] = 1;    /* channel */
        sec[18] = 0x64; /* Mode 2 Form 2 audio */
        sec[19] = 0x01; /* 37800 Hz, stereo, 4-bit */
        for (unsigned b = 0; b < 2304; b++)
            sec[24 + b] = (uint8_t)((a * 19 + b * 3) & 0x7f);
    }

    const char *path = "pe-rdt-test/stream-movie.bin";
    const char *store = "pe-rdt-test/stream-movie-store";
    assert(!pe_imp_mkdirs("pe-rdt-test"));
    FILE *disc = fopen(path, "wb");
    assert(disc && fwrite(image, sizeof image, 1, disc) == 1 && !fclose(disc));

    extern const PeImpReader g_re2_movies_ps1;
    pe_imp_registry_reset();
    assert(!pe_imp_add_reader(&g_re2_movies_ps1));
    PeImpScan scan;
    assert(!pe_imp_scan(store, path, "re2", &scan) && !scan.refused);

    PeImpMovie *ref = NULL;
    assert(!pe_imp_catalog_movie(store, "re2:movie/stream", &ref, NULL, 0));
    assert(ref && ref->frames == 4 && ref->audio_records == 4);

    /* Full movie, Clip A (stop at last_number=1), Clip B (mid-file seek + last_number=2),
     * and wrap-terminated Clip A (start=0, last_number=99 stops at wrap sec 8). */
    check_stream_clip_matches(store, "re2:movie/stream", ref, 0, 0, 1);
    check_stream_clip_matches(store, "re2:movie/stream", ref, 0, 1, 1);
    check_stream_clip_matches(store, "re2:movie/stream", ref, 8, 2, 1);
    check_stream_clip_matches(store, "re2:movie/stream", ref, 0, 99, 1);

    /* Invalid clip bounds must fail cleanly. */
    PeImpMovieStream *bad = NULL;
    assert(pe_imp_catalog_movie_open(store, "re2:movie/stream", 12, 1, 1, 1, &bad, NULL, 0) == -1 && !bad);
    assert(pe_imp_catalog_movie_open(store, "re2:movie/stream", 20, 0, 1, 1, &bad, NULL, 0) == -1 && !bad);

    /* Silent keyframe grab via next_frame (reads only the first frame, no audio). */
    PeImpMovieStream *kf = NULL;
    assert(!pe_imp_catalog_movie_open(store, "re2:movie/stream", 0, 0, 0, 0, &kf, NULL, 0));
    PeImpMovieStreamInfo kf_info;
    pe_imp_movie_stream_info(kf, &kf_info);
    assert(kf_info.is_streaming_disc == 1 && kf_info.audio_rate == 0 && kf_info.audio_channels == 0);
    const uint8_t *fdata = NULL;
    uint32_t fsize = 0, fidx = 0;
    assert(pe_imp_movie_stream_next_frame(kf, &fdata, &fsize, &fidx) == 1 && fidx == 0);
    assert(fsize == ref->size[0] && memcmp(fdata, ref->frame_data + ref->offset[0], fsize) == 0);
    pe_imp_movie_stream_close(kf);

    /* Legacy extracted store fallback (from test_movie_timeline's mixed store without discs.json). */
    PeImpMovie *legacy_ref = NULL;
    assert(!pe_imp_catalog_movie("pe-rdt-test/mixed-movie-store", "re2:movie/mixed", &legacy_ref, NULL, 0));
    check_stream_clip_matches("pe-rdt-test/mixed-movie-store", "re2:movie/mixed", legacy_ref, 8, 2, 0);
    pe_imp_movie_free(legacy_ref);

    pe_imp_movie_free(ref);
}

/* one movie: read from the disc, saved and loaded, a frame from its middle decoded
 * (PE_TEST_MOVIE_PPM=<folder> writes that frame as <name>.ppm) */
static void movie(const char *label, const char *cue, const char *path) {
    char why[200];
    PeImpDisc *d = pe_imp_disc_open(cue, why, sizeof why);
    assert(d);
    int i = pe_imp_disc_find(d, path);
    assert(i >= 0);
    uint8_t *str, *xa = NULL;
    uint32_t size, xa_size = 0;
    assert(!pe_imp_disc_str(d, i, &str, &size, &xa, &xa_size, why, sizeof why));
    pe_imp_disc_close(d);
    PeImpMovie *m = pe_imp_movie_from_indexed_str(str, size, xa, xa_size);
    free(str), free(xa);
    assert(m);
    pe_imp_mkdirs("pe-rdt-test/movie");
    assert(!pe_imp_movie_save(m, "pe-rdt-test/movie", why, sizeof why));
    PeImpMovie *back;
    assert(!pe_imp_movie_load("pe-rdt-test/movie", &back, why, sizeof why));
    assert(back->frames == m->frames && back->frame_bytes == m->frame_bytes && back->audio_records == m->audio_records);
    assert(!memcmp(back->frame_data, m->frame_data, m->frame_bytes));
    uint32_t f = back->frames / 2;
    uint8_t *rgb = malloc((size_t)back->width * back->height * 3);
    pe_imp_mdec_set_table(MdecDiag_ExpandDecoderTable);
    int rc = pe_imp_mdec_decode(back->frame_data + back->offset[f], back->size[f], back->width, back->height, rgb, why, sizeof why);
    if (rc) printf("  frame %u: %s\n", f, why);
    long sum = 0, sum2 = 0, px = (long)back->width * back->height * 3;
    for (long k = 0; k < px; k++) sum += rgb[k], sum2 += (long)rgb[k] * rgb[k];
    double mean = (double)sum / px, var = (double)sum2 / px - mean * mean;
    const char *dir = getenv("PE_TEST_MOVIE_PPM");
    if (dir && *dir) {
        char out[400];
        snprintf(out, sizeof out, "%s/%s.ppm", dir, label);
        FILE *o = fopen(out, "wb");
        if (o) { fprintf(o, "P6\n%u %u\n255\n", back->width, back->height); fwrite(rgb, 1, (size_t)px, o); fclose(o); }
    }
    printf("%s movie %s: %u x %u, %u frames (%u KB), %u sound sectors; frame %u variance %.0f\n", label, path, back->width,
           back->height, back->frames, back->frame_bytes / 1024, back->audio_records, f, var);
    assert(!rc && var > 50 && back->frames > 30 && back->audio_records > 10);
    free(rgb);
    pe_imp_movie_free(m), pe_imp_movie_free(back);
    /* damaged: a cut file is refused */
    FILE *c = fopen("pe-rdt-test/movie/movie.bin", "rb+");
    fseek(c, 16, SEEK_SET), fputc(0xff, c), fputc(0xff, c), fputc(0xff, c), fputc(0x0f, c);
    fclose(c);
    assert(pe_imp_movie_load("pe-rdt-test/movie", &back, why, sizeof why) == -1);
}

/* a disc's item table: names by item number, icons kept; `want` is one item number and its name */
static void scan_items(const char *label, const char *cue, const char *game, const PeImpReader *reader,
                       unsigned want, const char *want_name, unsigned want_icons) {
    PeImpScan sc;
    pe_imp_registry_reset();
    assert(!pe_imp_add_reader(reader));
    assert(!pe_imp_scan("pe-rdt-test/items", cue, game, &sc));
    char why[200], id[32];
    snprintf(id, sizeof id, "%s:items/all", game);
    PeImpRoomLogic *l;
    if (pe_imp_catalog_itemtable("pe-rdt-test/items", id, &l, why, sizeof why)) { printf("  %s\n", why); assert(0); }
    uint32_t names, icons;
    pe_imp_logic_section(l, PE_IMP_ITEM_NAME, &names, NULL);
    pe_imp_logic_section(l, PE_IMP_ITEM_ICN8, &icons, NULL);
    int found = 0, with_icon = 0;
    for (uint32_t i = 0; i < names; i++) {
        PeImpItemName it;
        assert(!pe_imp_item_name(l, i, &it) && it.name[0]);
        with_icon += it.icon != 0xFFFF;
        if (it.item == want) found = !strcmp(it.name, want_name);
    }
    printf("%s items: %u named, %u icons (%d matched to items); item %u is \"%s\"\n", label, names, icons, with_icon,
           want, found ? want_name : "?");
    assert(!sc.refused && found && icons == want_icons && names > 60);
    free(l);
}

/* a disc's door files scanned into a store: DoorScenes (and RE2's door sounds) */
static void scan_doors(const char *label, const char *cue, const char *game, const PeImpReader *reader,
                       int want_sound) {
    PeImpScan sc;
    pe_imp_registry_reset();
    assert(!pe_imp_add_reader(reader));
    assert(!pe_imp_scan("pe-rdt-test/doors", cue, game, &sc));
    if (sc.refused) printf("  refused: %s\n", sc.last_error);
    PeImpAsset *a;
    int n = pe_imp_catalog_assets("pe-rdt-test/doors", game, &a), doors = 0, sounds = 0;
    char first[PE_IMP_ID_MAX] = "";
    for (int i = 0; i < n; i++) {
        if (!strcmp(a[i].type, "DoorScene")) { if (!doors++) snprintf(first, sizeof first, "%s", a[i].id); }
        else if (!strcmp(a[i].type, "Sound") && strstr(a[i].id, "door")) sounds++;
    }
    free(a);
    char why[200];
    PeImpRoomLogic *l;
    assert(doors && !pe_imp_catalog_doorscene("pe-rdt-test/doors", first, &l, why, sizeof why));
    uint32_t scene = 0, vab = 0;
    assert(pe_imp_logic_section(l, PE_IMP_DOOR_SCN0, NULL, &scene) && scene > 1000);
    pe_imp_logic_section(l, PE_IMP_DOOR_VAB0, NULL, &vab);
    printf("%s doors: %d DoorScenes from %u files, %d door sounds; %s: scene %u bytes, sound bank %u bytes\n",
           label, doors, sc.files_read, sounds, first, scene, vab);
    assert(!sc.refused && doors > 10 && (!want_sound || (sounds > doors && vab > 1000)));
    free(l);
}

static void put16(uint8_t *p, int v) { p[0] = (uint8_t)v, p[1] = (uint8_t)((unsigned)v >> 8); }
static void put32(uint8_t *p, uint32_t v) { put16(p, (int)(v & 0xffff)), put16(p + 2, (int)(v >> 16)); }

static uint32_t made_up_room(uint8_t *b, uint32_t cap) {
    memset(b, 0, cap);
    uint32_t rvd = 0x100, scd = 0x200, end = 0x300;
    put32(b + 8 + 8 * 4, rvd);
    put32(b + 8 + 16 * 4, scd);
    put32(b + 8 + 18 * 4, end);                       /* a later section bounds the script */
    /* camera zones: 0 -> 1, 1 -> 0, terminator */
    uint8_t *z = b + rvd;
    put16(z, 0xff01), z[2] = 0, z[3] = 1;
    for (int i = 0; i < 4; i++) put16(z + 4 + 4 * i, 100 * i), put16(z + 6 + 4 * i, -100 * i);
    z += 20;
    put16(z, 0xff01), z[2] = 1, z[3] = 0;
    put16(z + 20, 0xffff);
    /* script: one procedure */
    put16(b + scd, 2);
    uint8_t *p = b + scd + 2;
    p[0] = 0x3B, p[1] = 7, p[2] = 1, p[3] = 0x1, p[4] = 0, p[5] = 0;            /* door_aot_se */
    put16(p + 6, -1000), put16(p + 8, 2000), put16(p + 10, 1500), put16(p + 12, 1800);
    put16(p + 14, 300), put16(p + 16, 0), put16(p + 18, -400), put16(p + 20, 1024);
    p[22] = 0, p[23] = 6, p[24] = 3, p[25] = 0, p[26] = 2, p[27] = 5, p[28] = 9, p[29] = 138, p[30] = 1, p[31] = 0;
    p += 32;
    p[0] = 0x68, p[1] = 8;                                                     /* door_aot_set_4p */
    for (int i = 0; i < 4; i++) put16(p + 6 + 4 * i, 10 * i), put16(p + 8 + 4 * i, 20 * i);
    p[30] = 1, p[31] = 2;                                                       /* stage 1 room 2 */
    p += 40;
    p[0] = 0x4E, p[1] = 3;                                                     /* item_aot_set */
    put16(p + 6, 50), put16(p + 8, 60), put16(p + 10, 70), put16(p + 12, 80);
    put16(p + 14, 0x2D), put16(p + 16, 1), put16(p + 18, 12), p[20] = 4, p[21] = 1;
    p += 22;
    p[0] = 0x2C, p[1] = 4, p[2] = 5;                                           /* aot_set (typewriter kind) */
    p[14] = 0xAA;
    p += 20;
    p[0] = 0x44;                                                               /* sce_em_set */
    p += 22;
    p[0] = 1;                                                                  /* evt_end */
    return cap;
}

/* the made-up RE2 room as a stored RoomLogic: saved, loaded, every record read back; names parsed;
 * damaged stored files refused */
static void made_up_logic(const uint8_t *b, uint32_t size) {
    char why[200];
    PeImpRoomLogic *l = pe_imp_rdt_logic(PE_IMP_RE2, 1, 0, 5, b, size, why, sizeof why);
    assert(l && l->game == PE_IMP_RE2 && l->player == 1 && l->room == 5);
    pe_imp_mkdirs("pe-rdt-test/logic");
    assert(!pe_imp_logic_save(l, "pe-rdt-test/logic", why, sizeof why));
    PeImpRoomLogic *back;
    assert(!pe_imp_logic_load("pe-rdt-test/logic", &back, why, sizeof why));
    assert(back->size == l->size && !memcmp(back->payload, l->payload, l->size) && back->player == 1);
    uint32_t records, bytes;
    assert(pe_imp_logic_section(back, PE_IMP_LOGIC_DOOR, &records, &bytes) && records == 2 && bytes == 80);
    assert(pe_imp_logic_section(back, PE_IMP_LOGIC_ENEM, &records, NULL) && records == 1);
    assert(pe_imp_logic_section(back, PE_IMP_LOGIC_SCD0, NULL, &bytes) && bytes == 0x100);   /* the script, as is */
    assert(!pe_imp_logic_section(back, PE_IMP_LOGIC_TAG('N', 'O', 'N', 'E'), NULL, NULL));
    PeImpDoor d;
    assert(!pe_imp_logic_door(back, 0, &d) && d.room == 6 && d.lock_id == 138 && d.zone.x[1] == 500 && d.next_z == -400);
    assert(!pe_imp_logic_door(back, 1, &d) && d.zone.corners == 4 && d.zone.z[3] == 60);
    assert(pe_imp_logic_door(back, 2, &d) == -1);
    PeImpPickup k;
    PeImpTrigger t;
    PeImpCameraZone c;
    assert(!pe_imp_logic_pickup(back, 0, &k) && k.item == 0x2D && k.flag == 12);
    assert(!pe_imp_logic_trigger(back, 0, &t) && t.zone.sce == 5 && t.data[0] == 0xAA);
    assert(!pe_imp_logic_camera_zone(back, 1, &c) && c.from == 1 && c.to == 0);
    free(back);
    /* a damaged file: every cut and a scrambled section table are refused or read in bounds */
    FILE *f = fopen("pe-rdt-test/logic/roomlogic.bin", "rb+");
    assert(f);
    fseek(f, 28 + 8, SEEK_SET);
    fputc(0xff, f), fputc(0xff, f), fputc(0xff, f), fputc(0x7f, f);    /* first section's length: huge */
    fclose(f);
    assert(pe_imp_logic_load("pe-rdt-test/logic", &back, why, sizeof why) == -1);
    free(l);

    uint32_t st, rm, pl;
    assert(!pe_imp_re_room_name(PE_IMP_RE1, "PSXUSA/STAGE1/ROOM1061.RDT", &st, &rm, &pl) && st == 0 && rm == 6 && pl == 1);
    assert(!pe_imp_re_room_name(PE_IMP_RE2, "PL1/RDT/ROOM20A1.RDT", &st, &rm, &pl) && st == 1 && rm == 0x0A && pl == 1);
    assert(!pe_imp_re_room_name(PE_IMP_RE3, "CD_DATA/STAGE1/R10C.ARD", &st, &rm, &pl) && st == 0 && rm == 0x0C && pl == 0);
    assert(pe_imp_re_room_name(PE_IMP_RE2, "PL0/RDT/ROOMXYZ0.RDT", &st, &rm, &pl) == -1);
    assert(pe_imp_re_room_name(PE_IMP_RE3, "CD_DATA/STAGE1/R10.ARD", &st, &rm, &pl) == -1);
    printf("made-up RoomLogic: saved, loaded and read back; damaged file refused; room names parsed\n");
}

/* a real scan of RE2's room files into a store: the runtime's view, through the catalog */
static void scan_re2(const char *cue) {
    PeImpScan sc;
    pe_imp_registry_reset();
    assert(!pe_imp_add_reader(&g_re2_logic_ps1));
    assert(!pe_imp_scan("pe-rdt-test/store", cue, "re2", &sc));
    PeImpAsset *a;
    int n = pe_imp_catalog_assets("pe-rdt-test/store", "re2", &a), rooms = 0, sounds = 0;
    for (int i = 0; i < n; i++) {
        rooms += !strcmp(a[i].type, "RoomLogic");
        sounds += !strcmp(a[i].type, "Sound") && strstr(a[i].id, "room");
    }
    free(a);
    char why[200], id[32];
    PeImpRoomLogic *l = NULL;
    for (int p = 0; p < 2 && !l; p++) {                  /* disc 1 is Leon's (player 0), disc 2 Claire's */
        snprintf(id, sizeof id, "re2:logic/105-%d", p);
        pe_imp_catalog_roomlogic("pe-rdt-test/store", id, &l, why, sizeof why);
    }
    assert(l);
    uint32_t doors;
    pe_imp_logic_section(l, PE_IMP_LOGIC_DOOR, &doors, NULL);
    int to_106 = 0;
    for (uint32_t k = 0; k < doors; k++) {
        PeImpDoor d;
        assert(!pe_imp_logic_door(l, k, &d));
        to_106 |= d.stage == 0 && d.room == 6;
    }
    uint32_t whole = 0;
    assert(pe_imp_logic_section(l, PE_IMP_LOGIC_RDT0, NULL, &whole) && whole > 10000);
    printf("RE2 scan: %d RoomLogic entries and %d room sounds from %u files; %s has %u doors%s, whole room %u bytes\n",
           rooms, sounds, sc.files_read, id, doors, to_106 ? ", one to room 106" : "", whole);
    assert(rooms > 100 && !sc.refused && doors >= 2 && to_106 && sounds > rooms);
    free(l);
}

/* RE3: the room archive's sound entries are kept with the room */
static void scan_re3(const char *cue) {
    PeImpScan sc;
    pe_imp_registry_reset();
    assert(!pe_imp_add_reader(&g_re3_logic_ps1));
    assert(!pe_imp_scan("pe-rdt-test/store", cue, "re3", &sc));
    char why[200];
    PeImpRoomLogic *l;
    if (pe_imp_catalog_roomlogic("pe-rdt-test/store", "re3:logic/100", &l, why, sizeof why)) { printf("  %s\n", why); assert(0); }
    uint32_t entries = 0, bytes = 0, whole = 0;
    assert(pe_imp_logic_section(l, PE_IMP_LOGIC_ARDS, &entries, &bytes) && entries >= 1);
    assert(pe_imp_logic_section(l, PE_IMP_LOGIC_RDT0, NULL, &whole) && whole > 10000);
    PeImpAsset *a;
    int count = pe_imp_catalog_assets("pe-rdt-test/store", "re3", &a), sounds = 0, banks = 0;
    char last[24] = "";
    for (int i = 0; i < count; i++) {
        if (strcmp(a[i].type, "Sound") || !strstr(a[i].id, ":sound/room")) continue;
        sounds++;
        const char *slash = strrchr(a[i].id, '/');                  /* re3:sound/room100/wave01: bank up to it */
        if (slash && strncmp(last, a[i].id, (size_t)(slash - a[i].id)))
            snprintf(last, sizeof last, "%.*s", (int)(slash - a[i].id), a[i].id), banks++;
    }
    free(a);
    printf("RE3 scan: logic/100 keeps %u archive entries (%u bytes) and its whole room (%u bytes); %d room sounds in %d banks%s%s\n",
           entries, bytes, whole, sounds, banks, sc.refused ? ", refused: " : "", sc.refused ? sc.last_error : "");
    assert(!sc.refused && sounds > 100 && banks > 50);
    free(l);
}

/* an RE1 room: camera zones (one the camera's own area), one script procedure with a door to
 * stage 2 room 5 and an item, then the end of the chain */
static void made_up_re1(PeImpRdt *r) {
    static uint8_t b[0x400];
    memset(b, 0, sizeof b);
    uint32_t rvd = 0x100, init = 0x200, main_scd = 0x300;
    put32(b + 0x48 + 0 * 4, rvd);
    put32(b + 0x48 + 6 * 4, init);
    put32(b + 0x48 + 7 * 4, main_scd);
    put16(b + rvd, 9), put16(b + rvd + 2, 0);                       /* camera 0's own area */
    put16(b + rvd + 20, 1), put16(b + rvd + 22, 0);                 /* 0 -> 1 */
    put16(b + rvd + 40, 0xffff);
    uint8_t *p = b + init;
    put16(p, 2 + 26 + 26);
    p += 2;
    p[0] = 0x0C, p[1] = 3;
    put16(p + 2, 100), put16(p + 4, 200), put16(p + 6, 300), put16(p + 8, 400);
    p[12] = 7, p[14] = 11, p[15] = (uint8_t)(3 << 5 | 5);
    put16(p + 16, 1000), put16(p + 22, 2048), p[24] = 2;
    p += 26;
    p[0] = 0x18, p[1] = 4, p[10] = 0x2A, p[11] = 15;
    char why[100];
    assert(!pe_imp_rdt_read(PE_IMP_RE1, b, sizeof b, r, why, sizeof why));
    assert(r->procedures == 1 && r->unreadable == 0 && r->doors == 1 && r->items == 1 && r->cuts == 2);
    const PeImpRdtDoor *d = &r->door[0];
    assert(d->zone.id == 3 && d->zone.x[1] == 400 && d->zone.z[2] == 600 && d->animation == 7 && d->lock_id == 11);
    assert(d->stage == 2 && d->room == 5 && d->next_x == 1000 && d->next_dir == 2048 && d->lock_type == 2);
    assert(r->item[0].item == 0x2A && r->item[0].count == 15);
    assert(r->cut[0].flag == 1 && r->cut[1].flag == 0 && r->cut[1].from == 0 && r->cut[1].to == 1);
    for (int round = 0; round < 2000; round++) {                   /* scrambled: stays in bounds */
        static uint8_t c[0x400];
        memcpy(c, b, sizeof c);
        for (int k = 0; k < 8; k++) c[rand() % (int)sizeof c] = (uint8_t)rand();
        pe_imp_rdt_read(PE_IMP_RE1, c, sizeof c, r, why, sizeof why);
    }
}

static void made_up(void) {
    static uint8_t b[0x400];
    uint32_t size = made_up_room(b, sizeof b);
    static PeImpRdt r;
    char why[100];
    assert(!pe_imp_rdt_read(PE_IMP_RE2, b, size, &r, why, sizeof why));
    assert(r.procedures == 1 && r.unreadable == 0 && r.instructions == 6);
    assert(r.doors == 2 && r.items == 1 && r.aots == 1 && r.enemies == 1 && r.cuts == 2);
    const PeImpRdtDoor *d = &r.door[0];
    assert(d->zone.id == 7 && d->zone.corners == 0 && d->zone.x[0] == -1000 && d->zone.x[1] == 500 && d->zone.z[2] == 3800);
    assert(d->next_x == 300 && d->next_z == -400 && d->next_dir == 1024 && d->stage == 0 && d->room == 6);
    assert(d->camera == 3 && d->animation == 5 && d->sound == 9 && d->lock_id == 138 && d->lock_type == 1);
    assert(r.door[1].zone.corners == 4 && r.door[1].zone.z[3] == 60 && r.door[1].stage == 1 && r.door[1].room == 2);
    assert(r.item[0].item == 0x2D && r.item[0].count == 1 && r.item[0].flag == 12 && r.item[0].zone.x[0] == 50);
    assert(r.aot[0].zone.sce == 5 && r.aot[0].data[0] == 0xAA);
    assert(r.cut[0].from == 0 && r.cut[0].to == 1 && r.cut[0].x[3] == 300 && r.cut[1].from == 1);

    /* not a room */
    assert(pe_imp_rdt_read(PE_IMP_RE2, b, 40, &r, why, sizeof why) == -1);
    assert(pe_imp_rdt_read(9, b, size, &r, why, sizeof why) == -1);
    /* cut short anywhere, and scrambled: read within bounds (fails or returns), never past them */
    for (uint32_t cut = 0; cut < size; cut += 7) {
        uint8_t *c = malloc(cut ? cut : 1);
        memcpy(c, b, cut);
        pe_imp_rdt_read(PE_IMP_RE2, c, cut, &r, why, sizeof why);
        free(c);
    }
    srand(7);
    for (int round = 0; round < 2000; round++) {
        static uint8_t c[0x400];
        memcpy(c, b, sizeof c);
        for (int k = 0; k < 8; k++) c[rand() % (int)sizeof c] = (uint8_t)rand();
        pe_imp_rdt_read(round & 1 ? PE_IMP_RE3 : PE_IMP_RE2, c, sizeof c, &r, why, sizeof why);
    }
    made_up_re1(&r);
    printf("made-up room: doors, item, zone, enemy and camera zones read; damaged rooms stay in bounds\n");
    made_up_logic(b, size);
}

/* offsets and sizes near 4 GiB, which come straight from the file: offset + length wraps to a small
 * number, so each must be compared without the sum */
PeImpAnimation *re2_moves(const uint8_t *data, uint32_t size, uint32_t emr, uint32_t edd, uint32_t edd_end, uint32_t kf_end);

static void wrapped_offsets(void) {
    char why[200] = "";
    enum { SIZE = 0x2000 };
    uint8_t *b = calloc(1, SIZE);
    assert(b);
    /* RE1 room effects: the ids' offset */
    put32(b + 0x48 + 4 * 13, 0xFFFFFFF8u), put32(b + 0x48 + 4 * 15, 0x100);
    assert(g_re1_room_effects_ps1.read(b, SIZE, "PSXUSA/STAGE1/ROOM1060.RDT", NULL, why, sizeof why) == 0);
    /* an RE2 player file: the section table's offset */
    put32(b, 0xFFFFFFF0u);
    assert(g_re2_player_moves_ps1.read(b, SIZE, "PL0/PLD/PL00.PLD", NULL, why, sizeof why) == 0);
    /* RE2 moves: key frames, then the move table */
    assert(!re2_moves(b, SIZE, 0xFFFFFFFCu, 0x100, 0x200, 0x200) && !re2_moves(b, SIZE, 0, 0xFFFFFFFDu, 0x200, 0x200));
    /* an RE2 door: the sound bank's size */
    memset(b, 0, SIZE);
    memcpy(b + 16, "pBAV", 4);
    put32(b + 16 + 12, 0xFFFFFFFCu), put16(b + 16 + 18, 1), put16(b + 16 + 22, 1);
    assert(g_re2_door_ps1.read(b, SIZE, "COMMON/DOOR/DOOR00.DO2", NULL, why, sizeof why) == -1 && strstr(why, "damaged sound bank"));
    free(b);
    /* a Pictures record whose first picture's padding ends past the section */
    static const uint8_t cut[] = {1, 0, 0, 0, 0xAA};
    PeImpLogicBuilder *lb = pe_imp_logic_begin(PE_IMP_RE1, 0, 0, 0);
    pe_imp_logic_add(lb, PE_IMP_PICTURE_TIMS, 2, cut, sizeof cut);
    PeImpRoomLogic *l = pe_imp_logic_finish(lb);
    uint32_t n = 0;
    assert(l && pe_imp_picture_tim(l, 0, &n) && n == 1 && !pe_imp_picture_tim(l, 1, &n));
    free(l);
    /* RE2 messages that all cover the same 60 KB: the text stops growing instead of reaching GBs */
    uint32_t size = 0x100 + 0xF000 + 0x100, text = 0x100;
    b = calloc(1, size);
    assert(b);
    put32(b + 8 + 14 * 4, text), put32(b + 8 + 15 * 4, text + 0xF000);
    memset(b + text, 1, 0xF000);
    for (int i = 0; i < 0x400; i++) put16(b + text + 2 * i, i & 1 ? 0xEFFF : 0x800);
    l = pe_imp_rdt_logic(PE_IMP_RE2, 0, 0, 1, b, size, why, sizeof why);
    uint32_t bytes = 0, lines = 0;
    assert(l && pe_imp_logic_section(l, PE_IMP_LOGIC_TEXT, &lines, &bytes) && lines && lines < 0x400 && bytes < 2u << 20);
    free(l), free(b);
    printf("offsets and sizes near 4 GiB refused; overlapping messages bounded\n");
}

static void disc(const char *label, const char *cue, unsigned game) {
    char why[200];
    PeImpDisc *d = pe_imp_disc_open(cue, why, sizeof why);
    assert(d);
    static PeImpRdt r;
    uint32_t rooms = 0, procs = 0, bad = 0, doors = 0, aots = 0, items = 0, cuts = 0, enemies = 0, over = 0;
    uint64_t logic_bytes = 0;
    uint32_t no_collision = 0;
    for (int i = 0; i < pe_imp_disc_files(d); i++) {
        const char *name = pe_imp_disc_name(d, i);
        int is_room = game == PE_IMP_RE1   ? pe_imp_match("*/STAGE?/ROOM*.RDT", name)
                      : game == PE_IMP_RE2 ? pe_imp_match("PL?/RDT/ROOM*.RDT", name)
                                           : pe_imp_match("CD_DATA/STAGE?/R*.ARD", name);
        if (!is_room) continue;
        uint8_t *data;
        uint32_t size;
        if (pe_imp_disc_read(d, i, &data, &size, why, sizeof why) || !size) continue;
        const uint8_t *rdt = data;
        uint32_t rdt_size = size;
        if (game == PE_IMP_RE3 && pe_imp_re3_ard_rdt(data, size, &rdt, &rdt_size)) { free(data); continue; }
        if (!pe_imp_rdt_read(game, rdt, rdt_size, &r, why, sizeof why)) {
            rooms++, procs += r.procedures, bad += r.unreadable, doors += r.doors, aots += r.aots;
            items += r.items, cuts += r.cuts, enemies += r.enemies;
            if (r.doors > PE_IMP_RDT_DOORS || r.aots > PE_IMP_RDT_AOTS || r.items > PE_IMP_RDT_ITEMS || r.cuts > PE_IMP_RDT_CUTS) over++;
            const char *show = getenv("PE_TEST_RDT_ROOM");          /* e.g. ROOM1060: print its doors */
            if (show && *show && strstr(name, show))
                for (uint32_t k = 0; k < r.doors && k < PE_IMP_RDT_DOORS; k++) {
                    const PeImpRdtDoor *dr = &r.door[k];
                    printf("  %s door %u -> stage %d room %02X at (%d, %d, %d) facing %d, camera %u, animation %u, lock %u/%u\n",
                           name, k, dr->stage == 0xFF ? -1 : dr->stage + 1, dr->room, dr->next_x, dr->next_y, dr->next_z,
                           dr->next_dir, dr->camera, dr->animation, dr->lock_id, dr->lock_type);
                }
            PeImpRoomLogic *l = pe_imp_rdt_logic(game, 0, 0, 0, rdt, rdt_size, why, sizeof why);
            uint32_t ld = 0;
            assert(l);
            no_collision += !pe_imp_logic_section(l, PE_IMP_LOGIC_COLL, NULL, NULL);
            pe_imp_logic_section(l, PE_IMP_LOGIC_DOOR, &ld, NULL);
            assert(ld == r.doors);
            logic_bytes += l->size;
            free(l);
            for (uint32_t k = 0; k < r.doors && k < PE_IMP_RDT_DOORS; k++)
                assert(r.door[k].stage < 8 || (game == PE_IMP_RE1 && r.door[k].stage == 0xFF));  /* a stage */
        }
        free(data);
    }
    pe_imp_disc_close(d);
    printf("%s: %u rooms, %u procedures, %u unreadable spots, %u doors, %u zones, %u items, %u enemy placements, %u camera zones, %u rooms over the caps\n",
           label, rooms, procs, bad, doors, aots, items, enemies, cuts, over);
    printf("%s: RoomLogic records %llu KB in all; %u rooms without collision\n", label,
           (unsigned long long)(logic_bytes / 1024), no_collision);
    assert(no_collision * 10 < rooms);
    assert(rooms > 100 && doors > 200 && cuts > 500 && !over);
    if (game != PE_IMP_RE3) assert(!bad);
    else assert(bad * 100 < procs);
}

static void check_room_effects(void) {
    uint8_t rdt[202] = {0};
    put32(rdt + 8 + 18 * 4, 100);
    put32(rdt + 8 + 19 * 4, 144);
    put32(rdt + 8 + 20 * 4, 148);
    put32(rdt + 8 + 21 * 4, 202);
    memset(rdt + 100, 0xff, 8);
    rdt[100] = 0x0d;
    put16(rdt + 108, 2);
    put16(rdt + 110, 1);
    rdt[117] = 1, rdt[118] = 3, rdt[119] = 24;
    put16(rdt + 120, -12);
    rdt[125] = 1, rdt[126] = 0xff;
    rdt[132] = 16, rdt[133] = 24, rdt[134] = 244, rdt[135] = 248;
    put32(rdt + 144, 8);
    put32(rdt + 148, 0x10);
    put32(rdt + 152, 2);
    put32(rdt + 156, 14);
    put16(rdt + 164, 1);
    put16(rdt + 166, 1);

    PeImpRe2RoomEffect effect;
    PeImpRe2EffectFrame frame;
    PeImpRe2EffectSprite sprite;
    assert(!pe_imp_re2_room_effect(rdt, sizeof rdt, 0x0d, &effect));
    assert(effect.frame_count == 2 && effect.sprite_count == 1 && effect.tim_size == 22);
    assert(!pe_imp_re2_effect_frame(&effect, 0, &frame));
    assert(frame.time == 3 && frame.size == 24 && frame.origin_x == -12);
    assert(!pe_imp_re2_effect_frame(&effect, 1, &frame) && frame.time == 0xff);
    assert(pe_imp_re2_effect_frame(&effect, 2, &frame) == -1);
    assert(!pe_imp_re2_effect_sprite(&effect, 0, &sprite));
    assert(sprite.u == 16 && sprite.v == 24 && sprite.x == -12 && sprite.y == -8);
    rdt[117] = 2;
    assert(pe_imp_re2_effect_frame(&effect, 0, &frame) == -1);
    assert(pe_imp_re2_room_effect(rdt, sizeof rdt, 0x0e, &effect) == -1);
    assert(pe_imp_re2_room_effect(rdt, 190, 0x0d, &effect) == -1);
    put32(rdt + 144, 0x7fffffff);
    assert(pe_imp_re2_room_effect(rdt, sizeof rdt, 0x0d, &effect) == -1);
}

static void check_opening_effects(const char *store) {
    const char *const rooms[] = {"re2:logic/100-0", "re2:logic/100-1"};
    const unsigned effects[] = {0x0d, 0x0e};
    for (unsigned i = 0; i < 2; i++) {
        PeImpRoomLogic *room = NULL;
        char why[200];
        assert(!pe_imp_catalog_roomlogic(store, rooms[i], &room, why, sizeof why));
        uint32_t size;
        const uint8_t *rdt = pe_imp_logic_section(room, PE_IMP_LOGIC_RDT0, NULL, &size);
        for (unsigned j = 0; j < 2; j++) {
            PeImpRe2RoomEffect effect;
            assert(!pe_imp_re2_room_effect(rdt, size, effects[j], &effect));
            unsigned width, height, drawable = 0;
            uint8_t *rgba = pe_imp_tim_decode(effect.tim, effect.tim_size, &width, &height);
            assert(rgba && width && height);
            for (unsigned k = 0; k < effect.frame_count; k++) {
                PeImpRe2EffectFrame frame;
                assert(!pe_imp_re2_effect_frame(&effect, k, &frame));
                if (!frame.time || frame.time == 0xff) continue;
                drawable++;
                for (unsigned n = 0; n < frame.sprite_count; n++) {
                    PeImpRe2EffectSprite sprite;
                    assert(!pe_imp_re2_effect_sprite(&effect, frame.first_sprite + n, &sprite));
                    assert(sprite.u < width && sprite.v < height);
                }
            }
            assert(drawable > 1);
            printf("%s effect %02x: %u drawable frames, %ux%u TIM\n", rooms[i], effects[j], drawable, width, height);
            free(rgba);
        }
        free(room);
    }
}

typedef struct {
    const uint8_t *rdt;
    uint32_t size;
    const char *room;
    unsigned *counts;
} EffectAudit;

static void audit_effect(void *ctx, uint32_t proc, uint32_t at, const uint8_t *ins, uint32_t size) {
    (void)proc;
    (void)size;
    EffectAudit *audit = ctx;
    const unsigned opcode = ins[0];
    const char *gap = NULL;
    switch (opcode) {
    case 0x3a: case 0x64: {
        PeImpRe2RoomEffect effect;
        if (ins[4] > 4) gap = "attachment matrix";
        else if (pe_imp_re2_room_effect(audit->rdt, audit->size, ins[2], &effect)) gap = "no local effect data";
        else if (effect.tim[4] != 8) gap = "texture format";
        else if (ins[3] & 7) gap = "effect-specific behavior";
        break;
    }
    case 0x4c: case 0x65: break;
    case 0x52: gap = "effect control"; break;
    case 0x54: case 0x75: gap = "two-point 3D effect"; break;
    case 0x82: gap = "effect task"; break;
    default: return;
    }
    audit->counts[opcode]++;
    if (gap) printf("%s +0x%x opcode %02x: %s\n", audit->room, at, opcode, gap);
}

static void audit_room_effects(const char *store) {
    PeImpAsset *assets = NULL;
    const int n = pe_imp_catalog_assets(store, "re2", &assets);
    assert(n > 0);
    unsigned counts[256] = {0}, rooms = 0;
    for (int i = 0; i < n; i++) {
        if (strncmp(assets[i].id, "re2:logic/", 10)) continue;
        PeImpRoomLogic *room = NULL;
        char why[200];
        if (pe_imp_catalog_roomlogic(store, assets[i].id, &room, why, sizeof why)) {
            printf("%s: %s\n", assets[i].id, why);
            continue;
        }
        EffectAudit audit = {.room = assets[i].id, .counts = counts};
        audit.rdt = pe_imp_logic_section(room, PE_IMP_LOGIC_RDT0, NULL, &audit.size);
        uint32_t unreadable = 0;
        if (pe_imp_scd_walk(PE_IMP_RE2, audit.rdt, audit.size, audit_effect, &audit, &unreadable) < 0 || unreadable)
            printf("%s: incomplete script scan\n", assets[i].id);
        rooms++;
        free(room);
    }
    free(assets);
    printf("Room-effect audit: %u imported room scripts\n", rooms);
    for (unsigned op = 0; op < 256; op++)
        if (counts[op]) printf("  opcode %02x: %u cues\n", op, counts[op]);
    assert(rooms);
}

typedef struct {
    unsigned placements[256][64], commands[256];
    uint32_t proc;
    int enemy_selected;
} EnemyAudit;

static void audit_enemy_placement(void *ctx, uint32_t proc, uint32_t at, const uint8_t *ins, uint32_t size) {
    (void)at;
    EnemyAudit *audit = ctx;
    if (proc != audit->proc) {
        audit->proc = proc;
        audit->enemy_selected = 0;
    }
    const unsigned opcode = ins[0];
    if (opcode == 0x44 && size == 22) audit->placements[ins[3]][ins[4] & 0x3f]++;
    if (opcode == 0x2e && size >= 3) audit->enemy_selected = ins[1] == 3;
    /* Actor commands under a local WORK_SET, plus dedicated enemy commands.
     * Static scan only. It does not follow branches or inherited work from callers. */
    if (((opcode == 0x3f || opcode == 0x41 || opcode == 0x43) && audit->enemy_selected) ||
        opcode == 0x85 || opcode == 0x8e) audit->commands[opcode]++;
}

static void audit_room_enemies(const char *store) {
    static EnemyAudit audit;
    PeImpAsset *assets = NULL;
    const int n = pe_imp_catalog_assets(store, "re2", &assets);
    assert(n > 0);
    unsigned rooms = 0, total = 0, missing = 0;
    for (int i = 0; i < n; i++) {
        if (strncmp(assets[i].id, "re2:logic/", 10)) continue;
        PeImpRoomLogic *room = NULL;
        char why[200];
        if (pe_imp_catalog_roomlogic(store, assets[i].id, &room, why, sizeof why)) {
            printf("%s: %s\n", assets[i].id, why);
            continue;
        }
        uint32_t size = 0, unreadable = 0;
        const uint8_t *rdt = pe_imp_logic_section(room, PE_IMP_LOGIC_RDT0, NULL, &size);
        audit.proc = UINT32_MAX;
        if (pe_imp_scd_walk(PE_IMP_RE2, rdt, size, audit_enemy_placement, &audit, &unreadable) < 0 || unreadable)
            printf("%s: incomplete script scan\n", assets[i].id);
        rooms++;
        free(room);
    }
    free(assets);
    for (unsigned kind = 0; kind < 256; kind++) {
        const int pursuit_family = pe_re2_ground_pursuit_kind(kind);
        for (unsigned type = 0; type < 64; type++) {
            const unsigned count = audit.placements[kind][type];
            if (!count) continue;
            total += count;
            if (!pursuit_family) missing += count;
            printf("EM%02X type %02X: %u placements%s\n", kind, type, count,
                   pursuit_family ? "" : " (no field pursuit handler)");
        }
    }
    printf("Enemy audit: %u imported room scripts, %u placement cues, %u outside pursuit families\n",
           rooms, total, missing);
    for (unsigned opcode = 0; opcode < 256; opcode++)
        if (audit.commands[opcode]) printf("  unhandled enemy opcode %02X: %u static cues\n", opcode, audit.commands[opcode]);
    assert(rooms && total);
}

static void check_core_effects(const char *cue) {
    static const char *const paths[] = {
        "COMMON/DATA/CORE00.ESP", "COMMON/DATA/CORE01.TIM", "COMMON/DATA/TEX.TIM"
    };
    char why[160];
    PeImpDisc *disc = pe_imp_disc_open(cue, why, sizeof why);
    assert(disc != NULL);
    if (!disc) return;
    uint8_t *data[3] = {0};
    uint32_t bytes[3] = {0};
    for (int i = 0; i < 3; i++) {
        const int index = pe_imp_disc_find(disc, paths[i]);
        assert(index >= 0 && !pe_imp_disc_read(disc, index, &data[i], &bytes[i], why, sizeof why));
    }
    static const char store[] = "pe-rdt-test/core-effects";
    PeImpScan scan;
    PeImpRoomLogic *bank = NULL, *palettes = NULL;
    pe_imp_registry_reset();
    assert(!pe_imp_add_reader(&g_re2_core_bank_ps1));
    assert(!pe_imp_add_reader(&g_re2_core_palette_ps1));
    assert(!pe_imp_scan(store, cue, "re2", &scan) && !scan.refused);
    assert(!pe_imp_catalog_pictures(store, "re2:effects/core-bank", &bank, why, sizeof why));
    assert(!pe_imp_catalog_pictures(store, "re2:effects/core-palette", &palettes, why, sizeof why));

    for (unsigned id = 0; id < 8; id++) {
        PeImpRe2CoreEffect effect, stored;
        assert(!pe_imp_re2_core_effect(data[0], bytes[0], data[1], bytes[1], data[2], bytes[2], id, 0, &effect));
        assert(!pe_imp_re2_core_bank_effect(bank, palettes, id, 0, &stored));
        assert(stored.sequence.frame_count == effect.sequence.frame_count);
        assert(!memcmp(stored.palette, effect.palette, 32));
        assert(!memcmp(stored.page, effect.page, 128));
        PeImpRe2EffectFrame frame;
        PeImpRe2EffectSprite sprite;
        assert(!pe_imp_re2_effect_frame(&effect.sequence, 0, &frame) && frame.time > 0);
        assert(!pe_imp_re2_effect_sprite(&effect.sequence, 0, &sprite));
        assert(effect.page == data[1] || effect.page == data[1] + 128);
        int has_colour = 0;
        for (int i = 0; i < 32; i++) has_colour |= effect.palette[i];
        assert(has_colour);
    }
    PeImpRe2CoreEffect missing;
    assert(pe_imp_re2_core_effect(data[0], bytes[0], data[1], bytes[1], data[2], bytes[2], 8, 0, &missing) < 0);
    free(bank);
    free(palettes);
    for (int i = 0; i < 3; i++) free(data[i]);
    pe_imp_disc_close(disc);
}

int main(void) {
    pe_imp_world_types_register();   /* the room types a scan stores (pe_imp_world.h) */
    test_movie_timeline();
    test_raw_movie_extents();
    test_movie_stream();
    setvbuf(stdout, NULL, _IONBF, 0);
    made_up();
    wrapped_offsets();
    check_room_effects();
    const char *store = getenv("PE_TEST_RE2_STORE");
    if (store && *store) {
        check_opening_effects(store);
        if (getenv("PE_TEST_RE2_EFFECT_AUDIT")) audit_room_effects(store);
        if (getenv("PE_TEST_RE2_ENEMY_AUDIT")) audit_room_enemies(store);
    }
    const char *re1 = getenv("PE_TEST_RE1_DISC"), *re2 = getenv("PE_TEST_RE2_DISC"), *re3 = getenv("PE_TEST_RE3_DISC");
    if (re2 && *re2) check_core_effects(re2);
    if (re1 && *re1) disc("RE1", re1, PE_IMP_RE1), scan_doors("RE1", re1, "re1", &g_re1_door_ps1, 0),
                     scan_items("RE1", re1, "re1", &g_re1_items_ps1, 2, "Beretta", 76),
                     movie("RE1", re1, "PSXUSA/ZMOVIE/OJ.STR"),
                     scan_files("RE1", re1, "re1", &g_re1_files_ps1, 19, 0),
                     scan_objects(re1, "re1", &g_re1_objects_ps1, 500),
                     scan_files("RE1 text map", re1, "re1", &g_re1_file_text_ps1, 40, 0),
                     scan_files("RE1 icon", re1, "re1", &g_re1_item_icons_ps1, 76, 0),
                     scan_files("RE1 map", re1, "re1", &g_re1_maps_ps1, 15, 0), scan_files("RE1 effect", re1, "re1", &g_re1_core_effects_ps1, 8, 0), scan_files("RE1 room effect", re1, "re1", &g_re1_room_effects_ps1, 200, 0),
                     scan_objects(re1, "re1", &g_re1_door_models_ps1, 15), scan_room_anims(re1, "re1", &g_re1_room_anims_ps1, 300), scan_text("RE1", re1, "re1", &g_re1_logic_ps1, 300, "S.T.A.R.S. Bravo team...!"), scan_objects(re1, "re1", &g_re1_monsters_ps1, 40), scan_room_anims(re1, "re1", &g_re1_monsters_ps1, 40), scan_room_anims(re1, "re1", &g_re1_person_moves_ps1, 15), scan_room_anims(re1, "re1", &g_re1_weapon_moves_ps1, 25), scan_objects(re1, "re1", &g_re1_weapons_ps1, 25);
    else printf("PE_TEST_RE1_DISC not set: RE1 rooms skipped\n");
    if (re2 && *re2) disc("RE2", re2, PE_IMP_RE2), scan_re2(re2), scan_doors("RE2", re2, "re2", &g_re2_door_ps1, 1),
                     scan_items("RE2", re2, "re2", &g_re2_items_ps1, 7, "Shotgun", 106),
                     movie("RE2", re2, "ZMOVIE/R200.STR"),
                     scan_files("RE2", re2, "re2", &g_re2_files_ps1, 216, 25),
                     scan_files("RE2 map", re2, "re2", &g_re2_maps_ps1, 20, 0),
                     scan_files("RE2 item", re2, "re2", &g_re2_item_pictures_ps1, 100, 0), scan_files("RE2 effect", re2, "re2", &g_re2_effects_ps1, 300, 0), scan_files("RE2 core effect", re2, "re2", &g_re2_core_effects_ps1, 2, 0), scan_objects(re2, "re2", &g_re2_objects_ps1, 400), scan_objects(re2, "re2", &g_re2_door_models_ps1, 50), scan_room_anims(re2, "re2", &g_re2_rbj_ps1, 20), scan_text("RE2", re2, "re2", &g_re2_logic_ps1, 300, "locked"), scan_objects(re2, "re2", &g_re2_emd_ps1, 50), expect_model("re2:enemy/em10", 15), expect_model("re2:enemy/em22", 22), expect_model("re2:enemy/em20", 17), expect_either("re2:enemy/em25-cdemd2", "re2:enemy/em25-cdemd3", 20), scan_room_anims(re2, "re2", &g_re2_emd_ps1, 40), scan_room_anims(re2, "re2", &g_re2_player_moves_ps1, 5), scan_room_anims(re2, "re2", &g_re2_weapons_ps1, 20), scan_objects(re2, "re2", &g_re2_weapons_ps1, 20);
    else printf("PE_TEST_RE2_DISC not set: RE2 rooms skipped\n");
    if (re3 && *re3) disc("RE3", re3, PE_IMP_RE3), scan_doors("RE3", re3, "re3", &g_re3_door_ps1, 0),
                     scan_items("RE3", re3, "re3", &g_re3_items_ps1, 1, "Combat Knife", 228), scan_re3(re3), scan_objects(re3, "re3", &g_re3_objects_ps1, 600), scan_objects(re3, "re3", &g_re3_door_models_ps1, 60), scan_objects(re3, "re3", &g_re3_emd_ps1, 80), scan_room_anims(re3, "re3", &g_re3_room_anims_ps1, 100), scan_text("RE3", re3, "re3", &g_re3_logic_ps1, 300, "forklift"), scan_room_anims(re3, "re3", &g_re3_player_moves_ps1, 5), scan_room_anims(re3, "re3", &g_re3_weapons_ps1, 20), scan_objects(re3, "re3", &g_re3_weapons_ps1, 20), movie("RE3", re3, "CD_DATA/ZMOVIE/INS05.STR"),
                     scan_files("RE3", re3, "re3", &g_re3_files_ps1, 183, 31),
                     scan_files("RE3 map", re3, "re3", &g_re3_maps_ps1, 18, 0),
                     scan_files("RE3 item", re3, "re3", &g_re3_item_pictures_ps1, 134, 0), scan_files("RE3 effect", re3, "re3", &g_re3_effects_ps1, 200, 0), scan_files("RE3 core effect", re3, "re3", &g_re3_core_effects_ps1, 1, 0);
    else printf("PE_TEST_RE3_DISC not set: RE3 rooms skipped\n");
    printf("RDT passed\n");
    return 0;
}
