#ifndef PE_SKIN_TRANSACTION_H
#define PE_SKIN_TRANSACTION_H
/* A fixed, private journal directory makes publication recoverable after process
 * termination. READY means roll back; COMMIT means keep the new generation.
 * Backups are copied (not consumed) during recovery, so interrupted recovery is
 * idempotent. Readers hold the same lock for the entire multi-file read. */
#include "../host/pe_file_io.h"
#define PE_SKIN_PATH_MAX 4096
static const char *const pe_skin_files[12] = {
    "texture.bin", "rooms.bin", "meta.bin", "day1.bin", "day2.bin", "day3.bin",
    "day4.bin", "day5.bin", "day6.bin", "day7.bin", "day8.bin", "model.bin"
};
static const char pe_skin_journal_magic[] = "PE-SKIN-TRANSACTION-1\n";
/* Detect a damaged existence mask before it can delete a formerly present file. */
static inline unsigned pe_skin_mask_crc(unsigned mask) {
    unsigned crc = 0xFFFFFFFFu;
    for (unsigned byte = 0; byte < 4; ++byte) {
        crc ^= (mask >> (byte * 8)) & 255u;
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ ((0u - (crc & 1u)) & 0xEDB88320u);
    }
    return crc ^ 0xFFFFFFFFu;
}
static inline int pe_skin_path(char *out, const char *folder, const char *name) {
    int n = snprintf(out, PE_SKIN_PATH_MAX, "%s/%s", folder, name);
    return n >= 0 && n < PE_SKIN_PATH_MAX;
}
static inline int pe_skin_copy(const char *from, const char *to) {
    FILE *in = pe_file_open(from, "rb");
    if (!in) return 0;
    FILE *out = pe_file_open(to, "wbx");
    if (!out) { fclose(in); return 0; }
    unsigned char block[16384];
    size_t n;
    int ok = 1;
    while ((n = fread(block, 1, sizeof block, in)))
        if (fwrite(block, 1, n, out) != n) { ok = 0; break; }
    if (ferror(in)) ok = 0;
    if (fclose(in)) ok = 0;
    int flushed = pe_profile_flush(out), closed = fclose(out);
    return ok && flushed && !closed;
}
static inline int pe_skin_remove(const char *path) {
    return !pe_file_remove(path) || errno == ENOENT;
}
static inline int pe_skin_marker(const char *dir, const char *name, const char *text) {
    char path[PE_SKIN_PATH_MAX];
    if (!pe_skin_path(path, dir, name)) return 0;
    FILE *f = pe_file_open(path, "wbx");
    if (!f) return 0;
    size_t n = strlen(text);
    int wrote = fwrite(text, 1, n, f) == n;
    int flushed = pe_profile_flush(f), closed = fclose(f);
    return wrote && flushed && !closed;
}
/* 0 absent, 1 present (NUL terminated), -1 unreadable/oversized. */
static inline int pe_skin_marker_read(const char *dir, const char *name, char text[64]) {
    char path[PE_SKIN_PATH_MAX];
    if (!pe_skin_path(path, dir, name)) return -1;
    FILE *f = pe_file_open(path, "rb");
    if (!f) return errno == ENOENT ? 0 : -1;
    size_t n = fread(text, 1, 63, f);
    int ok = !ferror(f) && feof(f);
    if (fclose(f)) ok = 0;
    text[n] = 0;
    return ok ? 1 : -1;
}
static inline int pe_skin_clean(const char *dir) {
    char path[PE_SKIN_PATH_MAX], name[32];
    int ok = 1;
    for (int i = 0; i < 12; ++i) {
        const char *suffix[] = {"old", "new", "restore"};
        for (int j = 0; j < 3; ++j) {
            snprintf(name, sizeof name, "%d.%s", i, suffix[j]);
            if (!pe_skin_path(path, dir, name) || !pe_skin_remove(path)) ok = 0;
        }
    }
    /* Remove markers only after payload cleanup; COMMIT keeps cleanup restartable. */
    if (!ok) return 0;
    const char *markers[] = {"ready.new", "commit.new", "ready", "commit", "prepare"};
    for (int i = 0; i < 5; ++i)
        if (!pe_skin_path(path, dir, markers[i]) || !pe_skin_remove(path)) return 0;
    return !pe_file_rmdir(dir) || errno == ENOENT;
}
/* Caller owns the directory lock. A malformed journal is never guessed at. */
static inline int pe_skin_recover_locked(const char *folder) {
    char dir[PE_SKIN_PATH_MAX], text[64];
    if (!pe_skin_path(dir, folder, ".pe-skin.txn")) return 0;
    int prepared = pe_skin_marker_read(dir, "prepare", text);
    if (prepared < 0) return 0;
    if (!prepared) {
        /* Crash between mkdir and prepare: only an empty directory is ours. */
        return !pe_file_rmdir(dir) || errno == ENOENT;
    }
    size_t n = strlen(text);
    if (n > strlen(pe_skin_journal_magic) || memcmp(text, pe_skin_journal_magic, n)) return 0;
    int ready = pe_skin_marker_read(dir, "ready", text);
    unsigned mask = 0;
    if (ready < 0) return 0;
    if (ready) {
        int used = 0;
        unsigned crc = 0;
        if (sscanf(text, "PE-SKIN-READY-1 %x %x\n%n", &mask, &crc, &used) != 2 ||
            !used || text[used - 1] != '\n' || text[used] || mask > 0xFFFu ||
            crc != pe_skin_mask_crc(mask)) return 0;
    }
    int committed = pe_skin_marker_read(dir, "commit", text);
    if (committed < 0 || (committed && strcmp(text, "PE-SKIN-COMMIT-1\n"))) return 0;
    if (ready && !committed) {
        for (int i = 0; i < 12; ++i) {
            char target[PE_SKIN_PATH_MAX], backup[PE_SKIN_PATH_MAX], restore[PE_SKIN_PATH_MAX], name[32];
            if (!pe_skin_path(target, folder, pe_skin_files[i])) return 0;
            if (mask & (1u << i)) {
                snprintf(name, sizeof name, "%d.old", i);
                if (!pe_skin_path(backup, dir, name)) return 0;
                snprintf(name, sizeof name, "%d.restore", i);
                if (!pe_skin_path(restore, dir, name) || !pe_skin_remove(restore) ||
                    !pe_skin_copy(backup, restore) || !pe_profile_replace(restore, target)) return 0;
            } else if (!pe_skin_remove(target)) return 0;
        }
        /* Once restored, cleanup must not require backups on a subsequent retry. */
        char path[PE_SKIN_PATH_MAX];
        if (!pe_skin_path(path, dir, "ready") || !pe_skin_remove(path)) return 0;
    }
    return pe_skin_clean(dir);
}
static inline FILE *pe_skin_lock(const char *folder) {
    char path[PE_SKIN_PATH_MAX];
    if (!pe_skin_path(path, folder, ".pe-skin.lock")) return NULL;
    FILE *lock = pe_file_open(path, "a+b");
    if (lock && !pe_file_lock_stream(lock)) { fclose(lock); lock = NULL; }
    return lock;
}
static inline FILE *pe_skin_read_begin(const char *folder) {
    FILE *lock = pe_skin_lock(folder);
    if (lock && !pe_skin_recover_locked(folder)) { fclose(lock); lock = NULL; }
    return lock;
}
#endif
