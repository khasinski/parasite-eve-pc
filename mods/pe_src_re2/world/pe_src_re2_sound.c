#include <stdio.h>
#include <string.h>
#include "pe_imp_spu.h"
#include "pe_imp_logic.h"
#include "pe_imp_room.h"                          /* PE_IMP_RE2 */
#include "pe_bytes.h"

/* ENEMSE stores each sound set as sector-aligned EDT/VAB header and sample blocks.
 * Consulted bio2-ds SND.C for the section layout and checked it against both US discs. */
/* A bank's EDT table and VAB header (programs and tones, no samples) as soundtable/<bank>, sections EDT0
 * and VAB0 (pe_imp_logic.h), as read_bank keeps the core and weapon banks', so a sound effect's number
 * turns into its waves as the game does */
static int enemy_table(PeImpSink *sink, const char *bank, const uint8_t *edt, unsigned edt_len,
                       const uint8_t *vh, unsigned vh_len, char *why, size_t n) {
    char id[48], label[48];
    PeImpLogicBuilder *b = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
    pe_imp_logic_add(b, PE_IMP_SOUND_EDT0, edt_len / 4, edt, edt_len);
    pe_imp_logic_add(b, PE_IMP_SOUND_VAB0, 0, vh, vh_len);
    PeImpRoomLogic *l = pe_imp_logic_finish(b);
    if (!l) return 0;
    snprintf(id, sizeof id, "soundtable/%s", bank);
    snprintf(label, sizeof label, "Sound table %s", bank);
    for (char *c = label + 12; *c; ++c) if (*c >= 'a' && *c <= 'z') *c = (char)(*c - 32);
    if (pe_imp_emit(sink, PE_IMP_ROOMLOGIC, id, label, l)) {
        snprintf(why, n, "couldn't catalog %s", id);
        return -1;
    }
    return 0;
}

static int read_enemy_banks(const uint8_t *data, uint32_t size, const char *path, PeImpSink *sink,
                            char *why, size_t n) {
    (void)path;
    enum { SECTOR = 2048, EDT = 128, VAB_FIXED = 32 + 2048 };
    unsigned bank = 0;
    for (uint32_t at = 0; at < size; bank++) {
        if (size - at < EDT + VAB_FIXED) break;
        const uint8_t *header = data + at + EDT;
        if (memcmp(header, "pBAV", 4)) break;
        const unsigned programs = pe_le16(header + 18), waves = pe_le16(header + 22);
        if (!programs || programs > 128 || !waves || waves > 254) break;
        const unsigned table = VAB_FIXED + programs * 512, length = table + 512;
        const unsigned body = (EDT + length + SECTOR - 1) & ~(SECTOR - 1u);
        if (body > size - at) break;
        unsigned samples = 0;
        for (unsigned i = 1; i <= waves; ++i) samples += 8u * pe_le16(header + table + 2 * i);
        if (!samples || samples > size - at - body) break;
        const unsigned next = body + ((samples + SECTOR - 1) & ~(SECTOR - 1u));
        if (next > size - at) break;
        char name[24];
        snprintf(name, sizeof name, "enemy%02u", bank);
        if (pe_imp_vab_read(sink, name, header, length, data + at + body, samples, why, n)) return -1;
        if (enemy_table(sink, name, data + at, EDT, header, length, why, n)) return -1;
        at += next;
        if (at == size) return 0;
    }
    snprintf(why, n, "invalid RE2 enemy sound bank %u", bank);
    return -1;
}

/* COMMON/SOUND/*.EDH: the bank's EDT table, then its VAB header (SND.C Snd_sys_core_set: pEdt_adr[4] is
 * the file's start, pVh_tbl[4] the header). Besides the waves, the table and the header (programs and
 * tones, no samples) are kept as soundtable/<bank>, sections EDT0 and VAB0 (pe_imp_logic.h), so a sound
 * effect's number can be turned into its waves as the game does. */
static int read_bank(const uint8_t *header, uint32_t header_size, const uint8_t *body, uint32_t body_size,
                     const char *path, PeImpSink *sink, char *why, size_t n) {
    if (pe_imp_vab_pair(header, header_size, body, body_size, path, sink, why, n)) return -1;
    static const unsigned offsets[] = {8, 64, 128, 192};
    char bank[24], id[48], label[48];
    if (pe_imp_sound_bank_name(path, bank)) return 0;
    for (unsigned i = 0; i < sizeof offsets / sizeof offsets[0]; ++i) {
        const unsigned at = offsets[i];
        if (header_size < at + 32 || memcmp(header + at, "pBAV", 4)) continue;
        const unsigned programs = pe_le16(header + at + 18);
        uint32_t vh = 32 + 2048 + programs * 512 + 512;
        if (programs > 128) return 0;
        if (vh > header_size - at) vh = header_size - at;
        PeImpLogicBuilder *b = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
        pe_imp_logic_add(b, PE_IMP_SOUND_EDT0, at / 4, header, at);
        pe_imp_logic_add(b, PE_IMP_SOUND_VAB0, 0, header + at, vh);
        PeImpRoomLogic *l = pe_imp_logic_finish(b);
        if (!l) return 0;
        snprintf(id, sizeof id, "soundtable/%s", bank);
        snprintf(label, sizeof label, "Sound table %s", bank);
        for (char *c = label + 12; *c; ++c) if (*c >= 'a' && *c <= 'z') *c = (char)(*c - 32);
        if (pe_imp_emit(sink, PE_IMP_ROOMLOGIC, id, label, l)) {
            snprintf(why, n, "couldn't catalog %s", id);
            return -1;
        }
        return 0;
    }
    return 0;
}

const PeImpReader g_re2_sound_ps1 = {
    .api = {PE_IMP_API_VERSION, sizeof(PeImpReader)},
    .game = "re2", .platform = "ps1", .format = "vab",
    .version = 2, .produces = PE_IMP_SOUND | PE_IMP_ROOMLOGIC, .match = "COMMON/SOUND/*.EDH",
    .tags = "sound sample", .companion = ".VB", .read_pair = read_bank
};

const PeImpReader g_re2_enemy_sound_ps1 = {
    .api = {PE_IMP_API_VERSION, sizeof(PeImpReader)}, .game = "re2", .platform = "ps1",
    .format = "enemy-vbs", .version = 2, .produces = PE_IMP_SOUND | PE_IMP_ROOMLOGIC, .match = "COMMON/SOUND/ENEMSE.VBS",
    .tags = "enemy sound", .read = read_enemy_banks
};

typedef struct { uint16_t channel, start, count; } XaCue;
typedef struct { const XaCue *cue; unsigned count; } XaBank;
#include "pe_re2_voice_tables.inc"

static int read_voice(const uint8_t *data, uint32_t size, const char *path, PeImpSink *sink,
                      char *why, size_t n)
{
    const unsigned player = (unsigned)(path[2] - '0');
    const char *name = strrchr(path, '/');
    if (!name || player >= 2 || name[6] != path[2] || name[7] < '0' || name[7] > '7') return 0;
    const unsigned stage = (unsigned)(name[7] - '0');
    const XaBank *bank = &k_voice[player][stage];
    const unsigned sectors = size / PE_IMP_XA_RECORD;
    for (unsigned i = 0; i < bank->count; ++i) {
        const XaCue *cue = &bank->cue[i];
        unsigned first = (unsigned)cue->start * 16 + cue->channel;
        if (cue->channel >= 16 || first >= sectors || !cue->count) continue;
        unsigned count = 0;
        uint8_t coding = 0;
        for (unsigned k = 0; k < cue->count && first + k * 16 < sectors; ++k) {
            const uint8_t *record = data + (size_t)(first + k * 16) * PE_IMP_XA_RECORD;
            if (record[0] != 1 || record[1] != cue->channel || (record[2] & 0x24) != 0x24) break;
            if (k && record[3] != coding) break;
            coding = record[3];
            ++count;
        }
        if (!count) continue;
        char id[32];
        snprintf(id, sizeof id, "voice/%u/%u/%u", player, stage, i);
        if (pe_imp_sink_indexing(sink)) {
            if (pe_imp_emit(sink, PE_IMP_SONG, id, id, NULL)) return -1;
            continue;
        }
        PeImpSong *song = pe_imp_song_alloc(PE_IMP_SONG_PSX_XA, 16, 0, 0, count * 2304u);
        if (!song) { snprintf(why, n, "XA cue exceeds asset budget"); return -1; }
        memcpy(song->payload, "XAS1", 4);
        song->payload[4] = coding;
        song->payload[5] = 1;
        song->payload[6] = (uint8_t)cue->channel;
        song->payload[8] = (uint8_t)count;
        song->payload[9] = (uint8_t)(count >> 8);
        for (unsigned k = 0; k < count; ++k)
            memcpy(song->payload + 16 + 2304u * k,
                   data + (size_t)(first + k * 16) * PE_IMP_XA_RECORD + 4, 2304);
        if (pe_imp_emit(sink, PE_IMP_SONG, id, id, song)) return -1;
    }
    return 0;
}

const PeImpReader g_re2_voice_ps1 = {
    .api = {PE_IMP_API_VERSION, sizeof(PeImpReader)}, .game = "re2", .platform = "ps1",
    .format = "xa-voice", .version = 1, .produces = PE_IMP_SONG,
    .match = "PL?/VOICE/VOICE??.XAS", .tags = "dialogue", .read = read_voice, .xa = PE_IMP_XA_INDEXED
};
