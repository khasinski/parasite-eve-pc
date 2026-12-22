/* PS1 disc images: a .cue (its first data track), a raw .bin (2352-byte sectors, mode 1 or mode 2
 * form 1) or a cooked .iso (2048). Files come from the ISO 9660 file system, any depth, with
 * limits on depth, count and directory size so a broken or hostile image can't loop or exhaust
 * memory. stdio only (PC and PS5). */
#include "../../host/pe_file_io.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_imp.h"
#include "pe_imp_ff8_img.h"
#include "pe_imp_internal.h"
#include "pe_imp_rofs.h"

#define RAW 2352u
#define COOKED 2048u
#define XA_EXTENT_UNIT (RAW - 16u)
#define MAX_DEPTH 32
#define MAX_FILES 65536
#define MAX_DIRS 8192
#define MAX_DIR_BYTES (1u << 20)
#define NAME_MAX_LEN 128

static const unsigned char k_sync[12] = {0, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0};

typedef struct { char name[NAME_MAX_LEN]; uint32_t lba, size; int arch; unsigned xa_attributes; } File;

#define ROFS_MAX 32                                   /* rofs1.dat .. rofs32.dat */
struct PeImpDisc {
    FILE *f;
    uint32_t sector, count;
    File *file;
    int files, cap;
    char label[256];
    /* a PC game folder (pe_imp_rofs.c): archives instead of sectors; lba = the entry's offset */
    int rofs;
    char *arch[ROFS_MAX];
    /* a loose file (pe_imp_add_loose): the one file, read whole from its own path */
    char *loose;
};

static int fail(char *why, size_t n, const char *fmt, const char *a) {
    if (why && n) snprintf(why, n, fmt, a ? a : "");
    return -1;
}

static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

static const char *base_name(const char *p) {
    const char *s = strrchr(p, '/'), *b = strrchr(p, '\\');
    if (b && (!s || b > s)) s = b;
    return s ? s + 1 : p;
}

static int ends_with(const char *s, const char *tail) {
    size_t a = strlen(s), b = strlen(tail);
    if (a < b) return 0;
    for (size_t i = 0; i < b; i++)
        if (tolower((unsigned char)s[a - b + i]) != tolower((unsigned char)tail[i])) return 0;
    return 1;
}

/* The .bin of the cue's first data track, beside the cue. Scan workers open the same cue at once,
 * so its lines are split here and not with strtok, whose place is shared between threads. */
static int cue_bin(const char *cue, char *out, size_t size, char *why, size_t n) {
    FILE *f = pe_file_open(cue, "rb");
    if (!f) return fail(why, n, "can't open %s", base_name(cue));
    char text[65536];
    size_t len = fread(text, 1, sizeof text - 1, f);
    fclose(f);
    text[len] = 0;
    char file[512] = "";
    for (char *line = text, *next; line; line = next) {
        next = strpbrk(line, "\r\n");
        if (next) *next++ = 0;
        while (*line == ' ' || *line == '\t') line++;
        if (!strncmp(line, "FILE ", 5) || !strncmp(line, "file ", 5)) {
            const char *s = line + 5;
            while (*s == ' ') s++;
            size_t k = 0;
            if (*s == '"') {
                s++;
                while (*s && *s != '"' && k + 1 < sizeof file) file[k++] = *s++;
            } else {
                while (*s && *s != ' ' && k + 1 < sizeof file) file[k++] = *s++;
            }
            file[k] = 0;
        } else if ((!strncmp(line, "TRACK ", 6) || !strncmp(line, "track ", 6)) && file[0]) {
            const char *mode = strchr(line + 6, ' ');
            while (mode && *mode == ' ') mode++;
            if (mode && (!strncmp(mode, "MODE", 4) || !strncmp(mode, "mode", 4))) {
                if (strstr(file, "..") || strchr(file, ':') || file[0] == '/' || file[0] == '\\')
                    return fail(why, n, "%s names a file outside its folder", base_name(cue));
                size_t dir = (size_t)(base_name(cue) - cue);
                if (dir + strlen(file) + 1 > size) return fail(why, n, "path too long", NULL);
                memcpy(out, cue, dir);
                strcpy(out + dir, file);
                return 0;
            }
        }
    }
    return fail(why, n, "%s has no data track", base_name(cue));
}

static int sectors(PeImpDisc *d, uint32_t lba, uint32_t count, uint8_t *out, char *why, size_t n) {
    if (lba > d->count || count > d->count - lba) return fail(why, n, "%s", "sectors outside the image");
    uint8_t s[RAW];
    for (uint32_t i = 0; i < count; i++) {
        if (fseek(d->f, (long)((lba + i) * (long long)d->sector), SEEK_SET) ||
            fread(s, 1, d->sector, d->f) != d->sector)
            return fail(why, n, "%s", "read error in the image");
        if (d->sector == COOKED) {
            memcpy(out + (size_t)i * COOKED, s, COOKED);
            continue;
        }
        if (memcmp(s, k_sync, 12)) return fail(why, n, "%s", "a sector has no sync pattern");
        memcpy(out + (size_t)i * COOKED, s + (s[15] == 2 ? 24 : 16), COOKED);
    }
    return 0;
}

void pe_imp_disc_close(PeImpDisc *d);
static int add_file(PeImpDisc *d, const char *name, uint32_t lba, uint32_t size) {
    if (d->files >= MAX_FILES) return -1;
    if (d->files == d->cap) {
        int cap = d->cap ? d->cap * 2 : 256;
        File *f = realloc(d->file, (size_t)cap * sizeof *f);
        if (!f) return -1;
        d->file = f, d->cap = cap;
    }
    File *f = &d->file[d->files++];
    snprintf(f->name, sizeof f->name, "%s", name);
    f->lba = lba, f->size = size;
    f->xa_attributes = 0;
    return 0;
}

typedef struct { char path[NAME_MAX_LEN]; uint32_t lba, size; int depth; } Dir;

static int walk(PeImpDisc *d, char *why, size_t n) {
    uint8_t pvd[COOKED];
    if (sectors(d, 16, 1, pvd, why, n)) return -1;
    if (memcmp(pvd + 1, "CD001", 5)) return fail(why, n, "%s has no ISO 9660 file system", d->label);
    Dir *todo = malloc(MAX_DIRS * sizeof *todo);
    uint32_t *seen = malloc(MAX_DIRS * sizeof *seen);
    uint8_t *buf = malloc(MAX_DIR_BYTES);
    int ntodo = 0, nseen = 0, rc = 0;
    if (!todo || !seen || !buf) { rc = fail(why, n, "%s", "out of memory"); goto done; }
    todo[ntodo++] = (Dir){"", le32(pvd + 156 + 2), le32(pvd + 156 + 10), 0};
    while (ntodo && !rc) {
        Dir dir = todo[--ntodo];
        int dup = 0;
        for (int i = 0; i < nseen; i++) dup |= seen[i] == dir.lba;
        if (dup || dir.depth > MAX_DEPTH) continue;
        if (nseen >= MAX_DIRS) { rc = fail(why, n, "%s has too many folders", d->label); break; }
        seen[nseen++] = dir.lba;
        if (dir.size > MAX_DIR_BYTES) { rc = fail(why, n, "%s has an oversized folder", d->label); break; }
        uint32_t secs = (dir.size + COOKED - 1) / COOKED;
        if (sectors(d, dir.lba, secs, buf, why, n)) { rc = -1; break; }
        uint32_t at = 0, end = secs * COOKED;
        while (at < end) {
            uint32_t len = buf[at];
            if (!len) { at = (at / COOKED + 1) * COOKED; continue; }
            if (len < 34 || at + len > end || 33u + buf[at + 32] > len) {
                rc = fail(why, n, "%s has a broken folder record", d->label);
                break;
            }
            const uint8_t *rec = buf + at;
            at += len;
            uint32_t elba = le32(rec + 2), esize = le32(rec + 10);
            unsigned flags = rec[25], nl = rec[32];
            if (nl == 1 && (rec[33] == 0 || rec[33] == 1)) continue;          /* . and .. */
            char name[NAME_MAX_LEN], full[NAME_MAX_LEN];
            unsigned k = 0;
            for (unsigned i = 0; i < nl && k + 1 < sizeof name; i++) {
                unsigned char c = rec[33 + i];
                if (c == ';') break;
                name[k++] = (char)(c > 32 && c < 127 && c != '/' && c != '\\' ? toupper(c) : '_');
            }
            name[k] = 0;
            if (!k || snprintf(full, sizeof full, "%s%s%s", dir.path, dir.path[0] ? "/" : "", name) >= (int)sizeof full)
                continue;
            if (flags & 2) {
                if (ntodo >= MAX_DIRS) { rc = fail(why, n, "%s has too many folders", d->label); break; }
                todo[ntodo] = (Dir){"", elba, esize, dir.depth + 1};
                snprintf(todo[ntodo].path, sizeof todo[ntodo].path, "%s", full);
                ntodo++;
            } else if (add_file(d, full, elba, esize)) {
                rc = fail(why, n, "%s has too many files", d->label);
                break;
            } else {
                const unsigned system_use = 33 + nl + !(nl & 1);
                if (len >= system_use + 14 && !memcmp(rec + system_use + 6, "XA", 2))
                    d->file[d->files - 1].xa_attributes = rec[system_use + 4] << 8 | rec[system_use + 5];
            }
        }
    }
done:
    free(todo), free(seen), free(buf);
    return rc;
}

static PeImpDisc *pe_imp_rofs_open(const char *path, char *why, size_t n);
static PeImpDisc *loose_open(const char *path, char *why, size_t n);

PeImpDisc *pe_imp_disc_open(const char *path, char *why, size_t n) {
    char bin[PE_IMP_PATH_MAX];
    if (pe_imp_rofs_path(path)) return pe_imp_rofs_open(path, why, n);
    if (pe_imp_is_loose(path)) return loose_open(path, why, n);
    if (ends_with(path, ".cue")) {
        if (cue_bin(path, bin, sizeof bin, why, n)) return NULL;
    } else if (snprintf(bin, sizeof bin, "%s", path) >= (int)sizeof bin) {
        fail(why, n, "%s", "path too long");
        return NULL;
    }
    PeImpDisc *d = calloc(1, sizeof *d);
    if (!d) return NULL;
    snprintf(d->label, sizeof d->label, "%s", base_name(path));
    d->f = pe_file_open(bin, "rb");
    if (!d->f) {
        fail(why, n, "can't open %s", base_name(bin));
        free(d);
        return NULL;
    }
    unsigned char head[12] = {0};
    size_t got = fread(head, 1, 12, d->f);
    d->sector = got == 12 && !memcmp(head, k_sync, 12) ? RAW : COOKED;
    if (fseek(d->f, 0, SEEK_END)) goto bad;
    long long size = ftell(d->f);
    if (size <= 0 || size % d->sector || size / d->sector > 0x7fffffffLL / RAW) {
        fail(why, n, "%s is not whole sectors", d->label);
        goto bad;
    }
    d->count = (uint32_t)(size / d->sector);
    if (walk(d, why, n)) goto bad;
    if (pe_imp_ff8_img_expand(d, add_file)) {
        fail(why, n, "%s has too many files", d->label);
        goto bad;
    }
    return d;
bad:
    pe_imp_disc_close(d);
    return NULL;
}

/* A PC game's folder of rofs<N>.dat archives (RE3 PC 1999), named by any one of them: each archive
 * is one folder ("DATA/SOUND"), its files listed as "DATA/SOUND/E_34.VH" like a disc's. */
static PeImpDisc *pe_imp_rofs_open(const char *path, char *why, size_t n) {
    PeImpDisc *d = calloc(1, sizeof *d);
    if (!d) return NULL;
    size_t dir = (size_t)(base_name(path) - path);
    char folder[256] = "PC";
    if (dir > 1) {                                   /* the folder's own name labels the source */
        char tmp[PE_IMP_PATH_MAX];
        snprintf(tmp, sizeof tmp, "%.*s", (int)(dir - 1), path);
        snprintf(folder, sizeof folder, "%s", base_name(tmp));
    }
    snprintf(d->label, sizeof d->label, "%s (PC)", folder);
    d->rofs = 1;
    for (int a = 0; a < ROFS_MAX; a++) {
        char arch[PE_IMP_PATH_MAX], names[2][32];
        PeImpRofsEntry *e = NULL;
        int count = 0;
        if (dir + 16 >= sizeof arch) break;
        snprintf(arch, sizeof arch, "%.*srofs%d.dat", (int)dir, path, a + 1);
        if (pe_imp_rofs_list(arch, names, &e, &count, NULL, 0)) continue;   /* gaps are fine */
        if (!(d->arch[a] = malloc(strlen(arch) + 1))) { free(e); goto bad; }
        strcpy(d->arch[a], arch);
        for (int i = 0; i < count; i++) {
            char full[NAME_MAX_LEN];
            snprintf(full, sizeof full, "%s/%s/%s", names[0], names[1], e[i].name);
            for (char *c = full; *c; c++) *c = (char)toupper((unsigned char)*c);
            if (add_file(d, full, e[i].offset, e[i].size)) { free(e); fail(why, n, "%s has too many files", d->label); goto bad; }
            d->file[d->files - 1].arch = a;
        }
        free(e);
    }
    if (!d->files) { fail(why, n, "%s: no readable rofs archives", d->label); goto bad; }
    return d;
bad:
    pe_imp_disc_close(d);
    return NULL;
}

/* A loose file as an image of one file, its name kept as it is (a model's name is read from it). */
static PeImpDisc *loose_open(const char *path, char *why, size_t n) {
    const char *name = base_name(path);
    if (strlen(name) >= NAME_MAX_LEN) { fail(why, n, "%.60s...: the file's name is too long", name); return NULL; }
    FILE *f = pe_file_open(path, "rb");
    if (!f) { fail(why, n, "can't open %s", name); return NULL; }
    const long long size = fseek(f, 0, SEEK_END) ? -1 : (long long)ftell(f);
    fclose(f);
    if (size <= 0) { fail(why, n, "%s is empty", name); return NULL; }
    if (size > (long long)PE_IMP_FILE_MAX) { fail(why, n, "%s is too large", name); return NULL; }
    PeImpDisc *d = calloc(1, sizeof *d);
    if (!d) return NULL;
    snprintf(d->label, sizeof d->label, "%s", name);
    d->loose = malloc(strlen(path) + 1);
    if (!d->loose || add_file(d, name, 0, (uint32_t)size)) { pe_imp_disc_close(d); return NULL; }
    strcpy(d->loose, path);
    return d;
}

static int loose_read(const PeImpDisc *d, const File *file, uint8_t **data, uint32_t *size, char *why, size_t n) {
    FILE *f = pe_file_open(d->loose, "rb");
    uint8_t *buf = f ? malloc((size_t)file->size + 1) : NULL;
    const size_t got = buf ? fread(buf, 1, (size_t)file->size + 1, f) : 0;      /* one more: it grew */
    if (f) fclose(f);
    if (got != file->size) { free(buf); return fail(why, n, "%s changed or could not be read", file->name); }
    *data = buf, *size = file->size;
    return 0;
}

void pe_imp_disc_close(PeImpDisc *d) {
    if (!d) return;
    free(d->loose);
    if (d->f) fclose(d->f);
    for (int a = 0; a < ROFS_MAX; a++) free(d->arch[a]);
    free(d->file);
    free(d);
}

int pe_imp_disc_files(const PeImpDisc *d) { return d->files; }
const char *pe_imp_disc_name(const PeImpDisc *d, int i) { return i >= 0 && i < d->files ? d->file[i].name : ""; }
uint32_t pe_imp_disc_size(const PeImpDisc *d, int i) { return i >= 0 && i < d->files ? d->file[i].size : 0; }
const char *pe_imp_disc_label(const PeImpDisc *d) { return d->label; }
uint32_t pe_imp_disc_lba(const PeImpDisc *d, int i) { return i >= 0 && i < d->files ? d->file[i].lba : 0; }
uint32_t pe_imp_disc_count(const PeImpDisc *d) { return d->count; }
int pe_imp_disc_sectors(PeImpDisc *d, uint32_t lba, uint32_t count, uint8_t *out, char *why, size_t n) {
    if (d->rofs || d->loose) return fail(why, n, "%s", "a PC file has no sectors");
    return sectors(d, lba, count, out, why, n);
}

int pe_imp_disc_find(const PeImpDisc *d, const char *path) {
    for (int i = 0; i < d->files; i++) {
        const char *a = d->file[i].name, *b = path;
        while (*a && *b && toupper((unsigned char)*a) == toupper((unsigned char)(*b == '\\' ? '/' : *b))) a++, b++;
        if (!*a && !*b) return i;
    }
    return -1;
}

int pe_imp_disc_read(PeImpDisc *d, int i, uint8_t **data, uint32_t *size, char *why, size_t n) {
    *data = NULL, *size = 0;
    if (i < 0 || i >= d->files) return fail(why, n, "%s", "no such file");
    File *f = &d->file[i];
    if (f->size > PE_IMP_FILE_MAX) return fail(why, n, "%s is too large", f->name);
    if (d->rofs) return pe_imp_rofs_read(d->arch[f->arch], f->lba, f->size, data, size, why, n);
    if (d->loose) return loose_read(d, f, data, size, why, n);
    uint32_t secs = (f->size + COOKED - 1) / COOKED;
    uint8_t *buf = malloc((size_t)secs * COOKED + 1);
    if (!buf) return fail(why, n, "%s", "out of memory");
    if (sectors(d, f->lba, secs, buf, why, n)) { free(buf); return -1; }
    *data = buf, *size = f->size;
    return 0;
}

int pe_imp_disc_str(PeImpDisc *d, int i, uint8_t **video, uint32_t *size,
                    uint8_t **xa, uint32_t *xa_size, char *why, size_t n) {
    *video = *xa = NULL;
    *size = *xa_size = 0;
    if (d->rofs || d->loose || d->sector != RAW) return pe_imp_disc_read(d, i, video, size, why, n);
    if (i < 0 || i >= d->files) return fail(why, n, "%s", "no such file");
    const File *f = &d->file[i];
    if (f->size > PE_IMP_FILE_MAX) return fail(why, n, "%s is too large", f->name);
    if (!f->size) return 0;
    if (f->lba >= d->count) return fail(why, n, "%s", "sectors outside the image");

    uint8_t sector[RAW];
    if (fseek(d->f, (long)(f->lba * (long long)RAW), SEEK_SET) ||
        fread(sector, 1, RAW, d->f) != RAW)
        return fail(why, n, "%s", "read error in the image");
    /* Raw XA movie extents can count the 2336 bytes after the sync and
     * address. Ordinary 2048-byte ISO extents still use cooked units. */
    const int form2 = (f->xa_attributes & 0x1000) || (sector[15] == 2 && (sector[18] & 0x20));
    const unsigned unit = form2 && f->size % XA_EXTENT_UNIT == 0 ? XA_EXTENT_UNIT : COOKED;
    const uint32_t count = (f->size + unit - 1) / unit;
    if (count > d->count - f->lba) return fail(why, n, "%s", "sectors outside the image");
    if ((uint64_t)count * PE_IMP_XA_RECORD > PE_IMP_FILE_MAX)
        return fail(why, n, "%s is too large", f->name);
    uint8_t *pictures = calloc(count, COOKED);
    uint8_t *audio = calloc(count, PE_IMP_XA_RECORD);
    const char *error = "out of memory";
    if (!pictures || !audio) goto bad;
    for (uint32_t k = 0; k < count; k++) {
        if (k && fread(sector, 1, RAW, d->f) != RAW) {
            error = "read error in the image";
            goto bad;
        }
        if (memcmp(sector, k_sync, sizeof k_sync)) {
            error = "a sector has no sync pattern";
            goto bad;
        }
        if (sector[15] == 2 && (sector[18] & 0x24) == 0x24) {
            uint8_t *record = audio + (size_t)k * PE_IMP_XA_RECORD;
            memcpy(record, sector + 16, 4);
            memcpy(record + 4, sector + 24, 2304);
        } else {
            memcpy(pictures + (size_t)k * COOKED, sector + (sector[15] == 2 ? 24 : 16), COOKED);
        }
    }
    *video = pictures;
    *size = count * COOKED;
    *xa = audio;
    *xa_size = count * PE_IMP_XA_RECORD;
    return 0;
bad:
    free(pictures);
    free(audio);
    return fail(why, n, "%s", error);
}

static int disc_xa(PeImpDisc *d, int i, uint8_t **data, uint32_t *size, char *why, size_t n, int indexed) {
    *data = NULL, *size = 0;
    if (i < 0 || i >= d->files) return fail(why, n, "%s", "no such file");
    if (d->rofs || d->loose) return fail(why, n, "%s", "a PC file has no streamed CD audio");
    if (d->sector != RAW) return fail(why, n, "%s", "streamed audio needs a raw .bin image, not a .iso");
    File *f = &d->file[i];
    uint32_t secs = (f->size + COOKED - 1) / COOKED;
    if (f->lba > d->count || secs > d->count - f->lba) return fail(why, n, "%s", "sectors outside the image");
    if ((uint64_t)secs * PE_IMP_XA_RECORD > PE_IMP_FILE_MAX) return fail(why, n, "%s is too large", f->name);
    uint8_t *buf = malloc((size_t)(secs ? secs : 1) * PE_IMP_XA_RECORD), s[RAW];
    if (!buf) return fail(why, n, "%s", "out of memory");
    uint32_t used = 0;
    for (uint32_t k = 0; k < secs; k++) {
        if (fseek(d->f, (long)((f->lba + k) * (long long)RAW), SEEK_SET) || fread(s, 1, RAW, d->f) != RAW) {
            free(buf);
            return fail(why, n, "%s", "read error in the image");
        }
        if (memcmp(s, k_sync, 12)) { free(buf); return fail(why, n, "%s", "a sector has no sync pattern"); }
        /* mode 2, form 2 (submode bit 5), audio (bit 2) */
        if (s[15] != 2 || (s[18] & 0x24) != 0x24) {
            if (indexed) {
                memset(buf + used, 0, PE_IMP_XA_RECORD);
                used += PE_IMP_XA_RECORD;
            }
            continue;
        }
        memcpy(buf + used, s + 16, 4);
        memcpy(buf + used + 4, s + 24, 2304);
        used += PE_IMP_XA_RECORD;
    }
    *data = buf, *size = used;
    return 0;
}

int pe_imp_disc_xa(PeImpDisc *d, int i, uint8_t **data, uint32_t *size, char *why, size_t n)
{
    return disc_xa(d, i, data, size, why, n, 0);
}

int pe_imp_disc_xa_indexed(PeImpDisc *d, int i, uint8_t **data, uint32_t *size, char *why, size_t n)
{
    return disc_xa(d, i, data, size, why, n, 1);
}

static uint32_t str_le16(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8; }
static uint32_t str_le32(const uint8_t *p) { return str_le16(p) | str_le16(p + 2) << 16; }

int pe_imp_disc_probe_str(PeImpDisc *d, int i, int *has_video, char sha_out[65], char *why, size_t n) {
    enum { PROBE_SECTORS = 64 };
    *has_video = 0;
    if (sha_out) sha_out[0] = 0;
    if (i < 0 || i >= d->files) return fail(why, n, "%s", "no such file");
    const File *f = &d->file[i];
    if (f->size > PE_IMP_FILE_MAX) return fail(why, n, "%s is too large", f->name);
    if (!f->size) return 0;

    uint32_t count = 0;
    uint8_t sample[PROBE_SECTORS * 32 + 160];
    size_t sample_len = 0;
    uint32_t probe = 0;

    if (d->rofs) {
        uint8_t *buf = NULL;
        uint32_t sz = 0;
        if (pe_imp_rofs_read(d->arch[f->arch], f->lba, f->size, &buf, &sz, why, n)) return -1;
        count = sz / COOKED;
        probe = count < PROBE_SECTORS ? count : PROBE_SECTORS;
        for (uint32_t k = 0; k < probe; k++) {
            const uint8_t *s = buf + (size_t)k * COOKED;
            if (str_le16(s) == 0x0160 && str_le16(s + 2) == 0x8001) {
                uint32_t chunks = str_le16(s + 6), bytes = str_le32(s + 12);
                uint32_t w = str_le16(s + 16), h = str_le16(s + 18);
                if (chunks && bytes && bytes <= chunks * 2016u && w && h && w <= 1024 && h <= 1024) *has_video = 1;
            }
            memcpy(sample + sample_len, s, 32);
            sample_len += 32;
        }
        free(buf);
    } else if (d->sector == RAW) {
        uint8_t sector[RAW];
        if (f->lba >= d->count) return fail(why, n, "%s", "sectors outside the image");
        if (fseek(d->f, (long)(f->lba * (long long)RAW), SEEK_SET) || fread(sector, 1, RAW, d->f) != RAW)
            return fail(why, n, "%s", "read error in the image");
        const int form2 = (f->xa_attributes & 0x1000) || (sector[15] == 2 && (sector[18] & 0x20));
        const unsigned unit = form2 && f->size % XA_EXTENT_UNIT == 0 ? XA_EXTENT_UNIT : COOKED;
        count = (f->size + unit - 1) / unit;
        if (count > d->count - f->lba) return fail(why, n, "%s", "sectors outside the image");
        if ((uint64_t)count * PE_IMP_XA_RECORD > PE_IMP_FILE_MAX)
            return fail(why, n, "%s is too large", f->name);
        probe = count < PROBE_SECTORS ? count : PROBE_SECTORS;
        for (uint32_t k = 0; k < probe; k++) {
            if (k && fread(sector, 1, RAW, d->f) != RAW) return fail(why, n, "%s", "read error in the image");
            if (memcmp(sector, k_sync, sizeof k_sync)) return fail(why, n, "%s", "a sector has no sync pattern");
            const uint8_t *body = sector + (sector[15] == 2 ? 24 : 16);
            if (!(sector[15] == 2 && (sector[18] & 0x24) == 0x24) &&
                str_le16(body) == 0x0160 && str_le16(body + 2) == 0x8001) {
                uint32_t chunks = str_le16(body + 6), bytes = str_le32(body + 12);
                uint32_t w = str_le16(body + 16), h = str_le16(body + 18);
                if (chunks && bytes && bytes <= chunks * 2016u && w && h && w <= 1024 && h <= 1024) *has_video = 1;
            }
            memcpy(sample + sample_len, body, 32);
            sample_len += 32;
        }
    } else {
        count = (f->size + COOKED - 1) / COOKED;
        if (f->lba > d->count || count > d->count - f->lba)
            return fail(why, n, "%s", "sectors outside the image");
        probe = count < PROBE_SECTORS ? count : PROBE_SECTORS;
        uint8_t sec[COOKED];
        for (uint32_t k = 0; k < probe; k++) {
            if (sectors(d, f->lba + k, 1, sec, why, n)) return -1;
            if (str_le16(sec) == 0x0160 && str_le16(sec + 2) == 0x8001) {
                uint32_t chunks = str_le16(sec + 6), bytes = str_le32(sec + 12);
                uint32_t w = str_le16(sec + 16), h = str_le16(sec + 18);
                if (chunks && bytes && bytes <= chunks * 2016u && w && h && w <= 1024 && h <= 1024) *has_video = 1;
            }
            memcpy(sample + sample_len, sec, 32);
            sample_len += 32;
        }
    }
    if (sha_out) {
        int meta = snprintf((char *)sample + sample_len, sizeof sample - sample_len,
                            "|%u|%u|%s", f->size, count, f->name);
        if (meta > 0 && (size_t)meta < sizeof sample - sample_len) sample_len += (size_t)meta;
        pe_imp_sha256_hex(sample, sample_len, sha_out);
    }
    return 0;
}

int pe_imp_disc_fingerprint(PeImpDisc *d, int i, int xa_mode, char sha_out[65], char *why, size_t n) {
    enum { FAST_MIN_BYTES = 256u * 1024u, WIN_SECTORS = 16u, SAMPLE_BYTES = 64u };
    if (sha_out) sha_out[0] = 0;
    if (!d || i < 0 || i >= d->files) return fail(why, n, "%s", "no such file");
    if (d->rofs || d->loose) return 0;
    const File *f = &d->file[i];
    if (f->size <= FAST_MIN_BYTES) return 0;
    if (f->size > PE_IMP_FILE_MAX) return fail(why, n, "%s is too large", f->name);
    if ((xa_mode == 1 || xa_mode == PE_IMP_XA_INDEXED) && d->sector != RAW) return 0;

    uint32_t count = 0;
    if (d->sector == RAW) {
        uint8_t first[RAW];
        if (f->lba >= d->count) return fail(why, n, "%s", "sectors outside the image");
        if (fseek(d->f, (long)(f->lba * (long long)RAW), SEEK_SET) || fread(first, 1, RAW, d->f) != RAW)
            return fail(why, n, "%s", "read error in the image");
        const int form2 = (f->xa_attributes & 0x1000) || (first[15] == 2 && (first[18] & 0x20));
        const unsigned unit = form2 && f->size % XA_EXTENT_UNIT == 0 ? XA_EXTENT_UNIT : COOKED;
        count = (f->size + unit - 1) / unit;
    } else {
        count = (f->size + COOKED - 1) / COOKED;
    }
    if (!count || f->lba > d->count || count > d->count - f->lba)
        return fail(why, n, "%s", "sectors outside the image");

    uint32_t starts[3];
    starts[0] = 0;
    starts[1] = count > WIN_SECTORS ? (count - WIN_SECTORS) / 2u : 0u;
    starts[2] = count > WIN_SECTORS ? count - WIN_SECTORS : 0u;

    uint8_t sample[3 * WIN_SECTORS * SAMPLE_BYTES + 160];
    size_t sample_len = 0;
    for (unsigned w = 0; w < 3; w++) {
        const uint32_t s0 = starts[w];
        const uint32_t nsec = count - s0 < WIN_SECTORS ? count - s0 : WIN_SECTORS;
        for (uint32_t k = 0; k < nsec; k++) {
            if (d->sector == RAW) {
                uint8_t sec[RAW];
                if (fseek(d->f, (long)((f->lba + s0 + k) * (long long)RAW), SEEK_SET) ||
                    fread(sec, 1, RAW, d->f) != RAW)
                    return fail(why, n, "%s", "read error in the image");
                if (memcmp(sec, k_sync, sizeof k_sync))
                    return fail(why, n, "%s", "a sector has no sync pattern");
                const uint8_t *body = sec + (sec[15] == 2 ? 16 : 16);
                memcpy(sample + sample_len, body, SAMPLE_BYTES);
            } else {
                uint8_t sec[COOKED];
                if (sectors(d, f->lba + s0 + k, 1, sec, why, n)) return -1;
                memcpy(sample + sample_len, sec, SAMPLE_BYTES);
            }
            sample_len += SAMPLE_BYTES;
        }
    }
    int meta = snprintf((char *)sample + sample_len, sizeof sample - sample_len,
                        "|fp1|%u|%u|%d|%u", f->size, count, xa_mode, f->lba);
    if (meta > 0 && (size_t)meta < sizeof sample - sample_len) sample_len += (size_t)meta;
    if (sha_out) pe_imp_sha256_hex(sample, sample_len, sha_out);
    return 1;
}

int pe_imp_disc_str_info(PeImpDisc *d, int i, PeImpDiscStrInfo *out, char *why, size_t n) {
    memset(out, 0, sizeof *out);
    if (!d || i < 0 || i >= d->files) return fail(why, n, "%s", "no such file");
    if (d->rofs || d->loose) return fail(why, n, "%s", "PC files do not support sector streaming");
    const File *f = &d->file[i];
    if (f->size > PE_IMP_FILE_MAX) return fail(why, n, "%s is too large", f->name);
    if (!f->size) return fail(why, n, "%s", "empty movie file");
    if (f->lba >= d->count) return fail(why, n, "%s", "sectors outside the image");

    uint32_t count = 0;
    if (d->sector == RAW) {
        uint8_t sector[RAW];
        if (fseek(d->f, (long)(f->lba * (long long)RAW), SEEK_SET) ||
            fread(sector, 1, RAW, d->f) != RAW)
            return fail(why, n, "%s", "read error in the image");
        const int form2 = (f->xa_attributes & 0x1000) || (sector[15] == 2 && (sector[18] & 0x20));
        const unsigned unit = form2 && f->size % XA_EXTENT_UNIT == 0 ? XA_EXTENT_UNIT : COOKED;
        count = (f->size + unit - 1) / unit;
        if ((uint64_t)count * PE_IMP_XA_RECORD > PE_IMP_FILE_MAX)
            return fail(why, n, "%s is too large", f->name);
    } else {
        count = (f->size + COOKED - 1) / COOKED;
    }
    if (!count || count > d->count - f->lba)
        return fail(why, n, "%s", "sectors outside the image");
    out->lba = f->lba;
    out->sectors = count;
    out->is_raw = d->sector == RAW ? 1 : 0;
    return 0;
}

int pe_imp_disc_read_str_sector(PeImpDisc *d, const PeImpDiscStrInfo *info, uint32_t rel_sector,
                                int *is_audio, uint8_t video_sector[2048],
                                uint8_t xa_record[PE_IMP_XA_RECORD], char *why, size_t n) {
    *is_audio = 0;
    if (!d || !info || rel_sector >= info->sectors)
        return fail(why, n, "%s", "sector out of range");
    const uint32_t lba = info->lba + rel_sector;
    if (info->is_raw) {
        uint8_t sector[RAW];
        if (fseek(d->f, (long)((long long)lba * RAW), SEEK_SET) ||
            fread(sector, 1, RAW, d->f) != RAW)
            return fail(why, n, "%s", "read error in the image");
        if (memcmp(sector, k_sync, sizeof k_sync))
            return fail(why, n, "%s", "a sector has no sync pattern");
        if (sector[15] == 2 && (sector[18] & 0x24) == 0x24) {
            *is_audio = 1;
            memcpy(xa_record, sector + 16, 4);
            memcpy(xa_record + 4, sector + 24, 2304);
        } else {
            memcpy(video_sector, sector + (sector[15] == 2 ? 24 : 16), COOKED);
        }
        return 0;
    }
    return sectors(d, lba, 1, video_sector, why, n);
}
