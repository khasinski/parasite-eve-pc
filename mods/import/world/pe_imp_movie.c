/* PS1 STR movies (pe_imp.h, Movie). A video sector holds a 32-byte header (u16 0x0160, u16 0x8001,
 * u16 chunk, u16 chunks in this frame, u32 frame number, u32 frame bytes, u16 width, u16 height,
 * then 12 more bytes) and 2016 bytes of the frame. A frame is its chunks in order, cut to its byte
 * count. Audio sectors interleaved with them are kept from the XA records. */
#include "../../host/pe_file_io.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_imp.h"
#include "pe_imp_internal.h"
#include "pe_imp_xa.h"

#define CHUNK 2016u
#define MAX_FRAMES 65536u
#define SECTOR_BYTES 2048u
#define NO_SECTOR UINT32_MAX

static uint32_t le16(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8; }
static uint32_t le32(const uint8_t *p) { return le16(p) | le16(p + 2) << 16; }
static void put32(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> 8 * i); }

void pe_imp_movie_free(PeImpMovie *m) {
    if (!m) return;
    free(m->offset), free(m->size), free(m->frame_data), free(m->audio);
    free(m->frame_sector), free(m->audio_sector), free(m->frame_number);
    free(m);
}

static PeImpMovie *movie_from_str(const uint8_t *str, uint32_t size, const uint8_t *xa, uint32_t xa_size, int indexed) {
    if (!str || size < SECTOR_BYTES || size > PE_IMP_FILE_MAX) return NULL;
    PeImpMovie *m = calloc(1, sizeof *m);
    if (!m) return NULL;
    m->sectors = (size + SECTOR_BYTES - 1) / SECTOR_BYTES;
    const uint32_t cap = m->sectors < MAX_FRAMES ? m->sectors : MAX_FRAMES;
    m->offset = malloc((size_t)cap * sizeof *m->offset);
    m->size = malloc((size_t)cap * sizeof *m->size);
    m->frame_sector = malloc((size_t)cap * sizeof *m->frame_sector);
    m->frame_number = malloc((size_t)cap * sizeof *m->frame_number);
    m->frame_data = malloc((size_t)size + 4);
    if (!m->offset || !m->size || !m->frame_sector || !m->frame_number || !m->frame_data) goto fail;
    uint32_t number = 0, chunks = 0, expected = 0, bytes = 0, sector = 0;
    for (uint32_t at = 0; at + SECTOR_BYTES <= size && m->frames < cap; at += SECTOR_BYTES) {
        const uint8_t *s = str + at;
        if (le16(s) != 0x0160 || le16(s + 2) != 0x8001) continue;
        const uint32_t chunk = le16(s + 4), count = le16(s + 6), total = le32(s + 12);
        const uint32_t w = le16(s + 16), h = le16(s + 18);
        if (!count || chunk >= count || !total || total > count * CHUNK ||
            !w || !h || w > 1024 || h > 1024) continue;
        if (!chunk) {
            number = le32(s + 8), chunks = 0, expected = count, bytes = total, sector = at / SECTOR_BYTES;
            if (!m->frames) m->width = w, m->height = h;
        }
        if (chunk != chunks || count != expected || total != bytes || number != le32(s + 8) ||
            w != m->width || h != m->height) {
            expected = 0;
            continue;
        }
        const uint32_t offset = chunk * CHUNK;
        if (offset < bytes) {
            const uint32_t remaining = bytes - offset;
            memcpy(m->frame_data + m->frame_bytes + offset, s + 32, remaining < CHUNK ? remaining : CHUNK);
        }
        if (++chunks == expected) {
            m->offset[m->frames] = m->frame_bytes;
            m->size[m->frames] = bytes;
            m->frame_number[m->frames] = number;
            m->frame_sector[m->frames++] = sector;
            m->frame_bytes += bytes;
            expected = 0;
        }
    }
    if (!m->frames) goto fail;
    if (!xa) return m;
    const uint32_t records = xa_size / PE_IMP_XA_RECORD;
    if (indexed && records != m->sectors) goto fail;
    for (uint32_t i = 0; i < records; i++)
        if (!indexed || (xa[(size_t)i * PE_IMP_XA_RECORD + 2] & 0x24) == 0x24) m->audio_records++;
    if (!m->audio_records) return m;
    m->audio = malloc((size_t)m->audio_records * PE_IMP_XA_RECORD);
    if (indexed) m->audio_sector = malloc((size_t)m->audio_records * sizeof *m->audio_sector);
    if (!m->audio || (indexed && !m->audio_sector)) goto fail;
    uint32_t out = 0;
    for (uint32_t i = 0; i < records; i++) {
        const uint8_t *record = xa + (size_t)i * PE_IMP_XA_RECORD;
        if (indexed && (record[2] & 0x24) != 0x24) continue;
        if (indexed) m->audio_sector[out] = i;
        memcpy(m->audio + (size_t)out++ * PE_IMP_XA_RECORD, record, PE_IMP_XA_RECORD);
    }
    return m;
fail:
    pe_imp_movie_free(m);
    return NULL;
}

PeImpMovie *pe_imp_movie_from_str(const uint8_t *str, uint32_t size, const uint8_t *xa, uint32_t xa_size) {
    return movie_from_str(str, size, xa, xa_size, 0);
}

PeImpMovie *pe_imp_movie_from_indexed_str(const uint8_t *str, uint32_t size, const uint8_t *xa, uint32_t xa_size) {
    return movie_from_str(str, size, xa, xa_size, 1);
}

int pe_imp_movie_clip(const PeImpMovie *m, uint32_t start_sector, uint32_t last_number, PeImpMovieClip *clip) {
    *clip = (PeImpMovieClip){0, m->frames, 0, m->sectors};
    if (!start_sector && !last_number) return m->frames != 0;
    if (!m->frame_number || !m->frame_sector) return 0;

    uint32_t first = 0;
    while (first < m->frames && m->frame_sector[first] < start_sector) first++;
    if (first == m->frames || (last_number && m->frame_number[first] > last_number)) return 0;

    uint32_t last = first;
    /* The original player stops after displaying the threshold frame, even
     * when the source skips that exact number. A wrap also ends the clip. */
    while (last + 1 < m->frames &&
           (!last_number || m->frame_number[last] < last_number) &&
           m->frame_number[last + 1] >= m->frame_number[last]) last++;
    *clip = (PeImpMovieClip){first, last + 1, start_sector,
                            last + 1 < m->frames ? m->frame_sector[last + 1] : m->sectors};
    return 1;
}

int16_t *pe_imp_movie_pcm(const PeImpMovie *m, const PeImpMovieClip *clip, unsigned file, unsigned channel,
                          uint32_t *frames, unsigned *rate, unsigned *channels) {
    *frames = *rate = *channels = 0;
    if (!m->audio_sector || clip->start_sector >= clip->end_sector || clip->end_sector > m->sectors) return NULL;
    int16_t *pcm = NULL;
    unsigned coding = 0;
    int32_t state[2][2] = {{0}};
    uint32_t copied_end = 0;
    for (uint32_t i = 0; i < m->audio_records; i++) {
        const uint8_t *record = m->audio + (size_t)i * PE_IMP_XA_RECORD;
        const uint32_t sector = m->audio_sector[i];
        if (sector < clip->start_sector || sector >= clip->end_sector ||
            record[0] != file || record[1] != channel) continue;
        if (!pcm) {
            coding = record[3] & 0x15;
            *rate = coding & 4 ? 18900 : 37800;
            *channels = coding & 1 ? 2 : 1;
            const uint64_t count = (uint64_t)(clip->end_sector - clip->start_sector) * (*rate / PE_IMP_MOVIE_SECTOR_HZ);
            if (!count || count * *channels * sizeof *pcm > PE_IMP_MOVIE_MAX) return NULL;
            *frames = (uint32_t)count;
            pcm = calloc((size_t)*frames * *channels, sizeof *pcm);
            if (!pcm) return NULL;
        }
        if ((record[3] & 0x15) != coding) {
            free(pcm);
            return NULL;
        }
        const uint32_t first = (sector - clip->start_sector) * (*rate / PE_IMP_MOVIE_SECTOR_HZ);
        int16_t decoded[4032];
        unsigned count = pe_imp_xa_decode(record + 4, coding, state, decoded);
        if (count > *frames - first) count = *frames - first;
        const uint32_t overlap = first < copied_end ? copied_end - first : 0;
        if (overlap < count) {
            memcpy(pcm + (size_t)(first + overlap) * *channels, decoded + overlap * *channels,
                   (count - overlap) * *channels * sizeof *pcm);
            copied_end = first + count;
        }
    }
    return pcm;
}

static FILE *open_movie(const char *folder, const char *mode) {
    char path[PE_IMP_PATH_MAX];
    if (snprintf(path, sizeof path, "%s/movie.bin", folder) >= (int)sizeof path) return NULL;
    return pe_file_open(path, mode);
}

static int bad(char *why, size_t n) {
    if (why && n) snprintf(why, n, "invalid or unreadable movie.bin");
    return -1;
}

static int sectors_ok(const uint32_t *positions, uint32_t count, uint32_t sectors) {
    for (uint32_t i = 0; i < count; i++)
        if (positions[i] >= sectors || (i && positions[i] <= positions[i - 1])) return 0;
    return 1;
}

static int frames_ok(const PeImpMovie *m) {
    if (!m->frames || m->frames > MAX_FRAMES || !m->width || !m->height || m->width > 1024 || m->height > 1024) return 0;
    for (uint32_t i = 0; i < m->frames; i++)
        if (m->offset[i] > m->frame_bytes || m->size[i] > m->frame_bytes - m->offset[i]) return 0;
    if (m->frame_sector && (m->sectors > PE_IMP_FILE_MAX / SECTOR_BYTES ||
        !sectors_ok(m->frame_sector, m->frames, m->sectors))) return 0;
    if (m->audio_sector && !sectors_ok(m->audio_sector, m->audio_records, m->sectors)) return 0;
    return (uint64_t)m->frame_bytes + (uint64_t)m->audio_records * PE_IMP_XA_RECORD <= PE_IMP_MOVIE_MAX;
}

int pe_imp_movie_save(const PeImpMovie *m, const char *folder, char *why, size_t n) {
    if (!frames_ok(m)) return bad(why, n);
    FILE *f = open_movie(folder, "wb");
    if (!f) return bad(why, n);
    const int timed = m->frame_sector != NULL;
    const int numbered = timed && m->frame_number;
    const unsigned version = numbered ? 3 : timed ? 2 : 1;
    uint8_t h[28] = {'M', 'O', 'V', (uint8_t)('0' + version)};
    put32(h + 4, version), put32(h + 8, m->width), put32(h + 12, m->height), put32(h + 16, m->frames);
    put32(h + 20, m->audio_records), put32(h + 24, m->sectors);
    int ok = fwrite(h, timed ? 28 : 24, 1, f) == 1;
    for (uint32_t i = 0; ok && i < m->frames; i++) {
        uint8_t e[16];
        put32(e, m->offset[i]), put32(e + 4, m->size[i]);
        if (timed) put32(e + 8, m->frame_sector[i]);
        if (numbered) put32(e + 12, m->frame_number[i]);
        ok = fwrite(e, numbered ? 16 : timed ? 12 : 8, 1, f) == 1;
    }
    if (timed) for (uint32_t i = 0; ok && i < m->audio_records; i++) {
        uint8_t e[4];
        put32(e, m->audio_sector ? m->audio_sector[i] : NO_SECTOR);
        ok = fwrite(e, sizeof e, 1, f) == 1;
    }
    ok = ok && (!m->frame_bytes || fwrite(m->frame_data, 1, m->frame_bytes, f) == m->frame_bytes);
    size_t audio = (size_t)m->audio_records * PE_IMP_XA_RECORD;
    ok = ok && (!audio || fwrite(m->audio, 1, audio, f) == audio);
    if (fclose(f)) ok = 0;
    return ok ? 0 : bad(why, n);
}

int pe_imp_movie_load(const char *folder, PeImpMovie **out, char *why, size_t n) {
    *out = NULL;
    FILE *f = open_movie(folder, "rb");
    if (!f) return bad(why, n);
    uint8_t h[28];
    PeImpMovie *m = calloc(1, sizeof *m);
    if (!m || fread(h, 24, 1, f) != 1) goto fail;
    const int numbered = !memcmp(h, "MOV3", 4) && le32(h + 4) == 3;
    const int timed = numbered || (!memcmp(h, "MOV2", 4) && le32(h + 4) == 2);
    if (!timed && (memcmp(h, "MOV1", 4) || le32(h + 4) != 1)) goto fail;
    if (timed && fread(h + 24, 4, 1, f) != 1) goto fail;
    const long header = timed ? 28 : 24;
    m->width = le32(h + 8), m->height = le32(h + 12), m->frames = le32(h + 16), m->audio_records = le32(h + 20);
    m->sectors = timed ? le32(h + 24) : 0;
    const unsigned frame_index_size = numbered ? 16 : timed ? 12 : 8;
    const uint64_t index = (uint64_t)m->frames * frame_index_size + (timed ? (uint64_t)m->audio_records * 4 : 0);
    const uint64_t audio = (uint64_t)m->audio_records * PE_IMP_XA_RECORD;
    if (fseek(f, 0, SEEK_END)) goto fail;
    const long end = ftell(f);
    if (end < header || !m->frames || m->frames > MAX_FRAMES || (uint64_t)(end - header) < index + audio ||
        (uint64_t)(end - header) - index > PE_IMP_MOVIE_MAX || fseek(f, header, SEEK_SET)) goto fail;
    m->frame_bytes = (uint32_t)((uint64_t)(end - header) - index - audio);
    m->offset = malloc((size_t)m->frames * sizeof *m->offset);
    m->size = malloc((size_t)m->frames * sizeof *m->size);
    m->frame_data = malloc((size_t)m->frame_bytes + 4);
    m->audio = audio ? malloc((size_t)audio) : NULL;
    if (timed) {
        m->frame_sector = malloc((size_t)m->frames * sizeof *m->frame_sector);
        if (audio) m->audio_sector = malloc((size_t)m->audio_records * sizeof *m->audio_sector);
    }
    if (numbered) m->frame_number = malloc((size_t)m->frames * sizeof *m->frame_number);
    if (!m->offset || !m->size || !m->frame_data || (audio && !m->audio) ||
        (numbered && !m->frame_number) ||
        (timed && (!m->frame_sector || (audio && !m->audio_sector)))) goto fail;
    for (uint32_t i = 0; i < m->frames; i++) {
        uint8_t e[16];
        if (fread(e, frame_index_size, 1, f) != 1) goto fail;
        m->offset[i] = le32(e), m->size[i] = le32(e + 4);
        if (timed) m->frame_sector[i] = le32(e + 8);
        if (numbered) m->frame_number[i] = le32(e + 12);
    }
    if (m->audio_sector) {
        for (uint32_t i = 0; i < m->audio_records; i++) {
            uint8_t e[4];
            if (fread(e, sizeof e, 1, f) != 1) goto fail;
            m->audio_sector[i] = le32(e);
        }
        if (m->audio_sector[0] == NO_SECTOR) {
            for (uint32_t i = 1; i < m->audio_records; i++)
                if (m->audio_sector[i] != NO_SECTOR) goto fail;
            free(m->audio_sector);
            m->audio_sector = NULL;
        }
    }
    if ((m->frame_bytes && fread(m->frame_data, 1, m->frame_bytes, f) != m->frame_bytes) ||
        (audio && fread(m->audio, 1, (size_t)audio, f) != audio) || !frames_ok(m)) goto fail;
    fclose(f);
    *out = m;
    return 0;
fail:
    fclose(f);
    pe_imp_movie_free(m);
    return bad(why, n);
}

/* Emits an STR file as "movie/<name>" (the file's name, lower case). */
int pe_imp_emit_str(PeImpSink *sink, const uint8_t *str, uint32_t size, const uint8_t *xa, uint32_t xa_size,
                    const char *path, char *why, size_t n) {
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    char stem[32] = "", id[48], name[48];
    size_t k = 0;
    for (const char *c = base; *c && *c != '.' && k + 1 < sizeof stem; c++)
        stem[k++] = (char)(*c >= 'A' && *c <= 'Z' ? *c + 32 : *c);
    stem[k] = 0;
    if (!k) return 0;
    PeImpMovie *m = pe_imp_movie_from_indexed_str(str, size, xa, xa_size);
    if (!m) return 0;                                                    /* no video in it */
    snprintf(id, sizeof id, "movie/%s", stem);
    snprintf(name, sizeof name, "Movie %.*s", (int)(strchr(base, '.') ? strchr(base, '.') - base : (long)strlen(base)), base);
    if (pe_imp_emit(sink, PE_IMP_MOVIE, id, name, m)) {
        if (why && n) snprintf(why, n, "couldn't catalog %s", id);
        return -1;
    }
    return 0;
}

/* ---- Incremental sector-by-sector movie stream ---- */

typedef struct {
    uint8_t *data;
    uint32_t size;
    uint32_t sector;
    uint32_t index;
} StreamFrame;

typedef struct {
    uint32_t sector;
    uint8_t record[PE_IMP_XA_RECORD];
} PendingXa;

struct PeImpMovieStream {
    /* Disc-backed streaming mode (when disc != NULL). */
    PeImpDisc *disc;
    PeImpDiscStrInfo disc_info;
    uint32_t start_sector;
    uint32_t last_number;
    unsigned xa_file, xa_channel;
    int clip_bounded;
    uint32_t next_read_sector;
    uint32_t end_sector;
    int clip_ended;

    uint32_t width, height;
    uint32_t first_frame_sector;
    uint32_t frames_emitted;
    uint32_t prev_frame_number;

    uint32_t asm_number, asm_chunks, asm_expected, asm_bytes, asm_sector;
    uint8_t *asm_buf;
    uint32_t asm_cap;

    StreamFrame *fq;
    uint32_t fq_head, fq_count, fq_cap;
    StreamFrame cur_frame;
    int has_cur_frame;

    PendingXa *pxa;
    uint32_t pxa_count, pxa_cap;

    unsigned audio_coding, audio_rate, audio_channels;
    int32_t xa_state[2][2];
    uint32_t audio_written_frames;
    int audio_failed, audio_done;
    int16_t *pcm;
    uint32_t pcm_head, pcm_count, pcm_cap;

    /* Legacy in-memory fallback mode (when legacy != NULL). */
    PeImpMovie *legacy;
    PeImpMovieClip legacy_clip;
    uint32_t legacy_next_frame;
    int16_t *legacy_pcm;
    uint32_t legacy_pcm_frames, legacy_pcm_pos;
};

static int stream_fail(char *why, size_t n, const char *msg) {
    if (why && n) snprintf(why, n, "%s", msg);
    return -1;
}

static int stream_push_frame(PeImpMovieStream *s, const uint8_t *bytes, uint32_t size, uint32_t sector) {
    if (s->fq_head + s->fq_count == s->fq_cap) {
        if (s->fq_head) {
            if (s->fq_count)
                memmove(s->fq, s->fq + s->fq_head, s->fq_count * sizeof *s->fq);
            s->fq_head = 0;
        }
        if (s->fq_count == s->fq_cap) {
            uint32_t ncap = s->fq_cap ? s->fq_cap * 2 : 16;
            StreamFrame *nf = realloc(s->fq, (size_t)ncap * sizeof *nf);
            if (!nf) return -1;
            s->fq = nf;
            s->fq_cap = ncap;
        }
    }
    uint8_t *copy = malloc((size_t)size + 4);
    if (!copy) return -1;
    memcpy(copy, bytes, size);
    memset(copy + size, 0, 4);
    StreamFrame *f = &s->fq[s->fq_head + s->fq_count++];
    f->data = copy;
    f->size = size;
    f->sector = sector;
    f->index = s->frames_emitted++;
    return 0;
}

static int stream_pop_frame_to_cur(PeImpMovieStream *s) {
    if (!s->fq_count) return 0;
    free(s->cur_frame.data);
    s->cur_frame = s->fq[s->fq_head++];
    s->fq_count--;
    if (!s->fq_count) s->fq_head = 0;
    s->has_cur_frame = 1;
    return 1;
}

static int stream_pcm_reserve(PeImpMovieStream *s, uint32_t add_frames) {
    if (!add_frames || !s->audio_channels) return 0;
    if (s->pcm_head + s->pcm_count + add_frames > s->pcm_cap) {
        if (s->pcm_head) {
            if (s->pcm_count)
                memmove(s->pcm, s->pcm + (size_t)s->pcm_head * s->audio_channels,
                        (size_t)s->pcm_count * s->audio_channels * sizeof *s->pcm);
            s->pcm_head = 0;
        }
        if (s->pcm_count + add_frames > s->pcm_cap) {
            uint32_t ncap = s->pcm_cap ? s->pcm_cap * 2 : 16384;
            while (ncap < s->pcm_count + add_frames) ncap *= 2;
            int16_t *np = realloc(s->pcm, (size_t)ncap * s->audio_channels * sizeof *np);
            if (!np) return -1;
            s->pcm = np;
            s->pcm_cap = ncap;
        }
    }
    return 0;
}

static void stream_decode_xa_record(PeImpMovieStream *s, uint32_t sector, const uint8_t record[PE_IMP_XA_RECORD]) {
    if (s->audio_failed || sector < s->start_sector) return;
    if (!s->audio_rate) {
        s->audio_coding = record[3] & 0x15;
        s->audio_rate = (s->audio_coding & 4) ? 18900u : 37800u;
        s->audio_channels = (s->audio_coding & 1) ? 2u : 1u;
    } else if ((record[3] & 0x15) != s->audio_coding) {
        s->audio_failed = 1;
        s->audio_rate = 0;
        s->audio_channels = 0;
        s->pcm_head = s->pcm_count = 0;
        s->audio_done = 1;
        return;
    }
    const uint32_t first = (sector - s->start_sector) * (s->audio_rate / PE_IMP_MOVIE_SECTOR_HZ);
    if (first > s->audio_written_frames) {
        const uint32_t gap = first - s->audio_written_frames;
        if (!stream_pcm_reserve(s, gap)) {
            memset(s->pcm + (size_t)(s->pcm_head + s->pcm_count) * s->audio_channels, 0,
                   (size_t)gap * s->audio_channels * sizeof *s->pcm);
            s->pcm_count += gap;
            s->audio_written_frames = first;
        }
    }
    int16_t decoded[4032];
    unsigned count = pe_imp_xa_decode(record + 4, s->audio_coding, s->xa_state, decoded);
    const uint32_t overlap = first < s->audio_written_frames ? s->audio_written_frames - first : 0;
    if (overlap < count) {
        const uint32_t add = count - overlap;
        if (!stream_pcm_reserve(s, add)) {
            memcpy(s->pcm + (size_t)(s->pcm_head + s->pcm_count) * s->audio_channels,
                   decoded + (size_t)overlap * s->audio_channels,
                   (size_t)add * s->audio_channels * sizeof *s->pcm);
            s->pcm_count += add;
            s->audio_written_frames = first + count;
        }
    }
}

static void stream_flush_pending_xa(PeImpMovieStream *s, uint32_t max_sector_excl) {
    uint32_t kept = 0;
    for (uint32_t i = 0; i < s->pxa_count; i++) {
        if (s->pxa[i].sector < max_sector_excl) {
            stream_decode_xa_record(s, s->pxa[i].sector, s->pxa[i].record);
        } else if (!s->clip_ended) {
            if (kept != i) s->pxa[kept] = s->pxa[i];
            kept++;
        }
    }
    s->pxa_count = kept;
}

static void stream_finalize_audio(PeImpMovieStream *s) {
    if (s->audio_done) return;
    stream_flush_pending_xa(s, s->end_sector);
    if (!s->audio_failed && s->audio_rate && s->audio_channels && s->end_sector > s->start_sector) {
        const uint64_t total64 = (uint64_t)(s->end_sector - s->start_sector) *
                                 (s->audio_rate / PE_IMP_MOVIE_SECTOR_HZ);
        if (total64 * s->audio_channels * sizeof(int16_t) <= PE_IMP_MOVIE_MAX) {
            const uint32_t total = (uint32_t)total64;
            if (s->audio_written_frames > total) {
                const uint32_t excess = s->audio_written_frames - total;
                const uint32_t drop = excess < s->pcm_count ? excess : s->pcm_count;
                s->pcm_count -= drop;
                s->audio_written_frames = total;
            } else if (s->audio_written_frames < total) {
                const uint32_t pad = total - s->audio_written_frames;
                if (!stream_pcm_reserve(s, pad)) {
                    memset(s->pcm + (size_t)(s->pcm_head + s->pcm_count) * s->audio_channels, 0,
                           (size_t)pad * s->audio_channels * sizeof *s->pcm);
                    s->pcm_count += pad;
                    s->audio_written_frames = total;
                }
            }
        }
    }
    s->audio_done = 1;
}

static int stream_step_sector(PeImpMovieStream *s) {
    if (s->clip_ended) return 0;
    if (s->next_read_sector >= s->disc_info.sectors) {
        s->clip_ended = 1;
        s->end_sector = s->disc_info.sectors;
        stream_finalize_audio(s);
        return 0;
    }
    const uint32_t cur = s->next_read_sector++;
    int is_audio = 0;
    uint8_t vsec[SECTOR_BYTES];
    uint8_t xarec[PE_IMP_XA_RECORD];
    if (pe_imp_disc_read_str_sector(s->disc, &s->disc_info, cur, &is_audio, vsec, xarec, NULL, 0)) {
        s->clip_ended = 1;
        s->end_sector = cur;
        stream_finalize_audio(s);
        return 0;
    }
    if (is_audio) {
        if ((s->xa_file || s->xa_channel) && !s->audio_failed &&
            xarec[0] == s->xa_file && xarec[1] == s->xa_channel) {
            if (s->pxa_count == s->pxa_cap) {
                uint32_t ncap = s->pxa_cap ? s->pxa_cap * 2 : 8;
                PendingXa *np = realloc(s->pxa, (size_t)ncap * sizeof *np);
                if (np) { s->pxa = np; s->pxa_cap = ncap; }
            }
            if (s->pxa_count < s->pxa_cap) {
                s->pxa[s->pxa_count].sector = cur;
                memcpy(s->pxa[s->pxa_count].record, xarec, PE_IMP_XA_RECORD);
                s->pxa_count++;
            }
            if (!s->asm_expected) stream_flush_pending_xa(s, UINT32_MAX);
        }
        if (!s->clip_ended && s->next_read_sector >= s->disc_info.sectors) {
            s->clip_ended = 1;
            s->end_sector = s->disc_info.sectors;
            stream_finalize_audio(s);
        }
        return 1;
    }
    if (le16(vsec) != 0x0160 || le16(vsec + 2) != 0x8001) {
        if (!s->clip_ended && s->next_read_sector >= s->disc_info.sectors) {
            s->clip_ended = 1;
            s->end_sector = s->disc_info.sectors;
            stream_finalize_audio(s);
        }
        return 1;
    }
    const uint32_t chunk = le16(vsec + 4), count = le16(vsec + 6), total = le32(vsec + 12);
    const uint32_t w = le16(vsec + 16), h = le16(vsec + 18);
    if (!count || chunk >= count || !total || total > count * CHUNK ||
        !w || !h || w > 1024 || h > 1024) {
        if (!s->clip_ended && s->next_read_sector >= s->disc_info.sectors) {
            s->clip_ended = 1;
            s->end_sector = s->disc_info.sectors;
            stream_finalize_audio(s);
        }
        return 1;
    }
    if (!chunk) {
        if (s->asm_expected) stream_flush_pending_xa(s, cur);
        s->asm_number = le32(vsec + 8);
        s->asm_chunks = 0;
        s->asm_expected = count;
        s->asm_bytes = total;
        s->asm_sector = cur;
        if (!s->frames_emitted) s->width = w, s->height = h;
    }
    if (chunk != s->asm_chunks || count != s->asm_expected || total != s->asm_bytes ||
        s->asm_number != le32(vsec + 8) || w != s->width || h != s->height) {
        s->asm_expected = 0;
        stream_flush_pending_xa(s, UINT32_MAX);
        if (!s->clip_ended && s->next_read_sector >= s->disc_info.sectors) {
            s->clip_ended = 1;
            s->end_sector = s->disc_info.sectors;
            stream_finalize_audio(s);
        }
        return 1;
    }
    if (s->asm_bytes > s->asm_cap) {
        uint8_t *nb = realloc(s->asm_buf, (size_t)s->asm_bytes + 4);
        if (!nb) { s->asm_expected = 0; return 1; }
        s->asm_buf = nb;
        s->asm_cap = s->asm_bytes;
    }
    const uint32_t offset = chunk * CHUNK;
    if (offset < s->asm_bytes) {
        const uint32_t remaining = s->asm_bytes - offset;
        memcpy(s->asm_buf + offset, vsec + 32, remaining < CHUNK ? remaining : CHUNK);
    }
    if (++s->asm_chunks == s->asm_expected) {
        s->asm_expected = 0;
        if (!s->frames_emitted) {
            if (s->clip_bounded && s->last_number && s->asm_number > s->last_number) {
                s->clip_ended = 1;
                s->end_sector = s->start_sector;
                s->pxa_count = 0;
                s->audio_done = 1;
                return 0;
            }
            s->first_frame_sector = s->asm_sector;
            s->prev_frame_number = s->asm_number;
            if (!stream_push_frame(s, s->asm_buf, s->asm_bytes, s->asm_sector))
                stream_flush_pending_xa(s, UINT32_MAX);
        } else {
            const int within = !s->clip_bounded ||
                ((!s->last_number || s->prev_frame_number < s->last_number) &&
                 s->asm_number >= s->prev_frame_number);
            if (!within) {
                s->clip_ended = 1;
                s->end_sector = s->asm_sector;
                stream_finalize_audio(s);
                return 0;
            }
            s->prev_frame_number = s->asm_number;
            if (!stream_push_frame(s, s->asm_buf, s->asm_bytes, s->asm_sector))
                stream_flush_pending_xa(s, UINT32_MAX);
        }
    }
    if (!s->clip_ended && s->next_read_sector >= s->disc_info.sectors) {
        s->clip_ended = 1;
        s->end_sector = s->disc_info.sectors;
        stream_finalize_audio(s);
    }
    return 1;
}

PeImpMovieStream *pe_imp_movie_stream_from_disc(PeImpDisc *disc, const PeImpDiscStrInfo *info,
                                                uint32_t start_sector, uint32_t last_number,
                                                unsigned xa_file, unsigned xa_channel,
                                                char *why, size_t n) {
    if (!disc || !info || start_sector >= info->sectors) {
        stream_fail(why, n, "movie clip start sector is outside the file");
        return NULL;
    }
    PeImpMovieStream *s = calloc(1, sizeof *s);
    if (!s) { stream_fail(why, n, "out of memory"); return NULL; }
    s->disc = disc;
    s->disc_info = *info;
    s->start_sector = start_sector;
    s->last_number = last_number;
    s->xa_file = xa_file;
    s->xa_channel = xa_channel;
    s->clip_bounded = (start_sector != 0 || last_number != 0) ? 1 : 0;
    s->next_read_sector = start_sector;
    s->end_sector = info->sectors;

    /* Read forward until the first complete frame is found. When audio is requested,
     * also probe up to 75 sectors (~0.5 s) so audio format and initial PCM are ready. */
    const uint32_t probe_end = start_sector + 75u < info->sectors ? start_sector + 75u : info->sectors;
    while (!s->clip_ended && !s->frames_emitted)
        stream_step_sector(s);
    if (!s->frames_emitted) {
        s->disc = NULL; /* caller owns disc on NULL return */
        pe_imp_movie_stream_close(s);
        stream_fail(why, n, "movie clip has no matching frames");
        return NULL;
    }
    if (xa_file || xa_channel) {
        while (!s->clip_ended && s->next_read_sector < probe_end)
            stream_step_sector(s);
    }
    return s;
}

PeImpMovieStream *pe_imp_movie_stream_from_movie(PeImpMovie *movie,
                                                 uint32_t start_sector, uint32_t last_number,
                                                 unsigned xa_file, unsigned xa_channel,
                                                 char *why, size_t n) {
    if (!movie) { stream_fail(why, n, "invalid movie"); return NULL; }
    PeImpMovieClip clip;
    const uint32_t eff_last = (!start_sector && !movie->frame_number) ? 0 : last_number;
    if (!pe_imp_movie_clip(movie, start_sector, eff_last, &clip)) {
        stream_fail(why, n, "movie clip unavailable");
        return NULL;
    }
    PeImpMovieStream *s = calloc(1, sizeof *s);
    if (!s) { stream_fail(why, n, "out of memory"); return NULL; }
    s->legacy = movie;
    s->legacy_clip = clip;
    s->width = movie->width;
    s->height = movie->height;
    s->start_sector = clip.start_sector;
    s->end_sector = clip.end_sector;
    s->first_frame_sector = movie->frame_sector ? movie->frame_sector[clip.first_frame] : 0;
    if (xa_file || xa_channel) {
        s->legacy_pcm = pe_imp_movie_pcm(movie, &clip, xa_file, xa_channel,
                                         &s->legacy_pcm_frames, &s->audio_rate, &s->audio_channels);
    }
    s->audio_done = 1;
    return s;
}

void pe_imp_movie_stream_info(const PeImpMovieStream *s, PeImpMovieStreamInfo *info) {
    memset(info, 0, sizeof *info);
    if (!s) return;
    info->width = s->width;
    info->height = s->height;
    info->start_sector = s->start_sector;
    info->first_frame_sector = s->first_frame_sector;
    info->has_sector_timing = s->legacy ? (s->legacy->frame_sector != NULL) : 1;
    info->is_streaming_disc = s->disc != NULL ? 1 : 0;
    info->audio_rate = s->audio_rate;
    info->audio_channels = s->audio_channels;
}

int pe_imp_movie_stream_pump(PeImpMovieStream *s, uint32_t target_sector, uint32_t lookahead_sectors) {
    if (!s) return 0;
    if (s->legacy) {
        if (!s->legacy->frame_sector) return 1;
        return target_sector < (s->legacy_clip.end_sector - s->legacy_clip.start_sector);
    }
    const uint64_t source64 = (uint64_t)s->start_sector + target_sector;
    uint64_t want64 = source64 + lookahead_sectors + 1u;
    if (want64 > s->disc_info.sectors) want64 = s->disc_info.sectors;
    while (!s->clip_ended && s->next_read_sector < (uint32_t)want64)
        stream_step_sector(s);
    if (s->clip_ended && source64 >= s->end_sector) return 0;
    return 1;
}

int pe_imp_movie_stream_frame_at(PeImpMovieStream *s, uint32_t target_sector,
                                 const uint8_t **data, uint32_t *size, uint32_t *frame_index) {
    *data = NULL;
    *size = 0;
    *frame_index = 0;
    if (!s) return 0;
    if (s->legacy) {
        const PeImpMovie *m = s->legacy;
        const PeImpMovieClip *c = &s->legacy_clip;
        if (!m->frame_sector) return 0;
        const uint64_t source64 = (uint64_t)c->start_sector + target_sector;
        if (source64 < m->frame_sector[c->first_frame]) return 0;
        uint32_t f = c->first_frame;
        while (f + 1 < c->end_frame && m->frame_sector[f + 1] <= source64) f++;
        *data = m->frame_data + m->offset[f];
        *size = m->size[f];
        *frame_index = f - c->first_frame;
        return 1;
    }
    const uint64_t source64 = (uint64_t)s->start_sector + target_sector;
    while (!s->clip_ended && s->next_read_sector <= source64)
        stream_step_sector(s);
    while (s->fq_count && s->fq[s->fq_head].sector <= source64)
        stream_pop_frame_to_cur(s);
    if (!s->has_cur_frame || s->cur_frame.sector > source64) return 0;
    *data = s->cur_frame.data;
    *size = s->cur_frame.size;
    *frame_index = s->cur_frame.index;
    return 1;
}

int pe_imp_movie_stream_next_frame(PeImpMovieStream *s, const uint8_t **data, uint32_t *size,
                                   uint32_t *frame_index) {
    *data = NULL;
    *size = 0;
    *frame_index = 0;
    if (!s) return 0;
    if (s->legacy) {
        const PeImpMovie *m = s->legacy;
        const PeImpMovieClip *c = &s->legacy_clip;
        const uint32_t f = c->first_frame + s->legacy_next_frame;
        if (f >= c->end_frame) return 0;
        *data = m->frame_data + m->offset[f];
        *size = m->size[f];
        *frame_index = s->legacy_next_frame++;
        return 1;
    }
    while (!s->fq_count && !s->clip_ended)
        stream_step_sector(s);
    if (!stream_pop_frame_to_cur(s)) return 0;
    *data = s->cur_frame.data;
    *size = s->cur_frame.size;
    *frame_index = s->cur_frame.index;
    return 1;
}

uint32_t pe_imp_movie_stream_read_audio(PeImpMovieStream *s, int16_t *out, uint32_t max_frames, int *eof) {
    if (eof) *eof = 1;
    if (!s || !out || !max_frames || !s->audio_channels) return 0;
    if (s->legacy) {
        if (!s->legacy_pcm || s->legacy_pcm_pos >= s->legacy_pcm_frames) {
            if (eof) *eof = 1;
            return 0;
        }
        uint32_t avail = s->legacy_pcm_frames - s->legacy_pcm_pos;
        uint32_t take = avail < max_frames ? avail : max_frames;
        memcpy(out, s->legacy_pcm + (size_t)s->legacy_pcm_pos * s->audio_channels,
               (size_t)take * s->audio_channels * sizeof *out);
        s->legacy_pcm_pos += take;
        if (eof) *eof = s->legacy_pcm_pos >= s->legacy_pcm_frames ? 1 : 0;
        return take;
    }
    uint32_t safe = s->pcm_count;
    if (!s->audio_done && s->audio_rate) {
        const uint32_t confirmed_sector = s->clip_ended ? s->end_sector
            : (s->asm_expected ? s->asm_sector : s->next_read_sector);
        const uint64_t confirmed_frames = confirmed_sector > s->start_sector
            ? (uint64_t)(confirmed_sector - s->start_sector) * (s->audio_rate / PE_IMP_MOVIE_SECTOR_HZ)
            : 0u;
        const uint32_t read_cursor = s->audio_written_frames >= s->pcm_count
            ? s->audio_written_frames - s->pcm_count : 0u;
        safe = confirmed_frames > read_cursor ? (uint32_t)(confirmed_frames - read_cursor) : 0u;
        if (safe > s->pcm_count) safe = s->pcm_count;
    }
    uint32_t take = safe < max_frames ? safe : max_frames;
    if (take) {
        memcpy(out, s->pcm + (size_t)s->pcm_head * s->audio_channels,
               (size_t)take * s->audio_channels * sizeof *out);
        s->pcm_head += take;
        s->pcm_count -= take;
        if (!s->pcm_count) s->pcm_head = 0;
    }
    if (eof) *eof = (s->audio_done && !s->pcm_count) ? 1 : 0;
    return take;
}

void pe_imp_movie_stream_close(PeImpMovieStream *s) {
    if (!s) return;
    if (s->disc) pe_imp_disc_close(s->disc);
    free(s->asm_buf);
    free(s->cur_frame.data);
    for (uint32_t i = 0; i < s->fq_count; i++) free(s->fq[s->fq_head + i].data);
    free(s->fq);
    free(s->pxa);
    free(s->pcm);
    pe_imp_movie_free(s->legacy);
    free(s->legacy_pcm);
    free(s);
}
