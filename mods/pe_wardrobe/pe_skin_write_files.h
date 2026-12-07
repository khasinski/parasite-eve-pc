#ifndef PE_SKIN_WRITE_FILES_H
#define PE_SKIN_WRITE_FILES_H
/* Shared by native costumes and imported skins. Stage every file and preserve the previous
 * bytes before publishing anything. A failed publish rolls back all earlier replacements.
 * Backups are retained if rollback itself fails. All callers run on the game thread. */
#include <errno.h>
#include <stdlib.h>
#include <string.h>
/* PsyQ and Win32 both define RECT; keep the platform header private, as boot/main.c does. */
#ifdef _WIN32
#define RECT PeSkinWinRect
#endif
#include "../host/pe_file_io.h"
#ifdef _WIN32
#undef RECT
#endif

typedef struct {
    char path[PE_IMP_PATH_MAX], staged[PE_IMP_PATH_MAX], backup[PE_IMP_PATH_MAX];
    int existed, staged_owned, backup_owned;
} PeSkinWriteFile;

static int pe_skin_write_blob(const char *path, const PeImpBuf *b, int *owned) {
    FILE *f = pe_file_open(path, "wbx");
    if (!f) return 0;
    *owned = 1;
    int ok = (!b->n || fwrite(b->b, 1, b->n, f) == b->n) && pe_profile_flush(f);
    if (fclose(f)) ok = 0; /* fclose closes the stream even when flushing fails. */
    return ok;
}

static int pe_skin_backup(const char *path, const char *backup, int *existed, int *owned) {
    FILE *in = pe_file_open(path, "rb"), *out;
    unsigned char block[16384];
    size_t n;
    *existed = 0;
    if (!in) return errno == ENOENT;
    *existed = 1;
    out = pe_file_open(backup, "wbx");
    if (!out) { fclose(in); return 0; }
    *owned = 1;
    int ok = 1;
    while ((n = fread(block, 1, sizeof block, in)))
        if (fwrite(block, 1, n, out) != n) { ok = 0; break; }
    if (ferror(in)) ok = 0;
    if (fclose(in)) ok = 0;
    if (!pe_profile_flush(out)) ok = 0;
    if (fclose(out)) ok = 0;
    return ok;
}

static unsigned pe_skin_write_sequence;

static int pe_skin_write_files(const PeSkinOut *skin, const char *folder, char *why, size_t size) {
    static const char *names[12] = {"texture.bin", "rooms.bin", "meta.bin", "day1.bin", "day2.bin", "day3.bin",
        "day4.bin", "day5.bin", "day6.bin", "day7.bin", "day8.bin", "model.bin"};
    const PeImpBuf *bufs[12] = {&skin->texture, &skin->rooms, &skin->meta, &skin->day[0], &skin->day[1],
        &skin->day[2], &skin->day[3], &skin->day[4], &skin->day[5], &skin->day[6], &skin->day[7], &skin->model};
    PeSkinWriteFile *files = calloc(12, sizeof *files);
    unsigned id = ++pe_skin_write_sequence;
    int ok = 0, recovery = 0;
    if (!files) goto done;
    for (int i = 0; i < 12; ++i) {
        PeSkinWriteFile *f = &files[i];
        int a = snprintf(f->path, sizeof f->path, "%s/%s", folder, names[i]);
        int b = snprintf(f->staged, sizeof f->staged, "%s/.skin-%lu-%u-%d.new", folder, pe_profile_process(), id, i);
        int c = snprintf(f->backup, sizeof f->backup, "%s/.skin-%lu-%u-%d.old", folder, pe_profile_process(), id, i);
        if (a < 0 || (size_t)a >= sizeof f->path || b < 0 || (size_t)b >= sizeof f->staged || c < 0 || (size_t)c >= sizeof f->backup)
            goto done;
        if (!pe_profile_target_ok(f->path) || !pe_skin_backup(f->path, f->backup, &f->existed, &f->backup_owned) ||
            !pe_skin_write_blob(f->staged, bufs[i], &f->staged_owned)) goto done;
    }
    for (int i = 0; i < 12; ++i) {
        if (!pe_profile_replace(files[i].staged, files[i].path)) {
            for (int j = i - 1; j >= 0; --j) {
                PeSkinWriteFile *f = &files[j];
                if (f->existed ? !pe_profile_replace(f->backup, f->path) : pe_file_remove(f->path) != 0) recovery = 1;
            }
            goto done;
        }
    }
    ok = 1;
done:
    if (files) for (int i = 0; i < 12; ++i) {
        if (files[i].staged_owned) pe_file_remove(files[i].staged);
        if (!recovery && files[i].backup_owned) pe_file_remove(files[i].backup);
    }
    if (!ok && why && size) snprintf(why, size, "%s", recovery ?
        "Could not restore the previous costume; its backup files were retained." : "Could not write the costume; the previous files were preserved.");
    free(files);
    return ok ? 0 : -1;
}
#endif
