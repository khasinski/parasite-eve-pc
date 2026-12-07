#ifndef PE_SKIN_WRITE_FILES_H
#define PE_SKIN_WRITE_FILES_H
#include "pe_skin_transaction.h"

static int pe_skin_write_blob(const char *path, const PeImpBuf *b) {
    FILE *f = pe_file_open(path, "wbx");
    if (!f) return 0;
    int wrote = !b->n || fwrite(b->b, 1, b->n, f) == b->n;
    int flushed = pe_profile_flush(f), closed = fclose(f);
    return wrote && flushed && !closed;
}
static int pe_skin_write_files(const PeSkinOut *skin, const char *folder, char *why, size_t size) {
    const PeImpBuf *bufs[12] = {&skin->texture, &skin->rooms, &skin->meta, &skin->day[0], &skin->day[1],
        &skin->day[2], &skin->day[3], &skin->day[4], &skin->day[5], &skin->day[6], &skin->day[7], &skin->model};
    FILE *lock = pe_skin_read_begin(folder);
    char dir[PE_SKIN_PATH_MAX], target[PE_SKIN_PATH_MAX], temp[PE_SKIN_PATH_MAX], name[64];
    unsigned mask = 0;
    int ok = 0, owned = 0, recovered = lock != NULL;
    if (!lock || !pe_skin_path(dir, folder, ".pe-skin.txn") || pe_file_private_mkdir(dir)) goto done;
    owned = 1;
    if (!pe_skin_marker(dir, "prepare", pe_skin_journal_magic)) goto done;
    for (int i = 0; i < 12; ++i) {
        if (!pe_skin_path(target, folder, pe_skin_files[i]) || !pe_profile_target_ok(target)) goto done;
        FILE *old = pe_file_open(target, "rb");
        if (old) {
            if (fclose(old)) goto done;
            snprintf(name, sizeof name, "%d.old", i);
            if (!pe_skin_path(temp, dir, name) || !pe_skin_copy(target, temp)) goto done;
            mask |= 1u << i;
        } else if (errno != ENOENT) goto done;
        snprintf(name, sizeof name, "%d.new", i);
        if (!pe_skin_path(temp, dir, name) || !pe_skin_write_blob(temp, bufs[i])) goto done;
    }
    snprintf(name, sizeof name, "PE-SKIN-READY-1 %x %08x\n", mask, pe_skin_mask_crc(mask));
    if (!pe_skin_marker(dir, "ready.new", name) || !pe_skin_path(temp, dir, "ready.new") ||
        !pe_skin_path(target, dir, "ready") || !pe_profile_replace(temp, target)) goto done;
    for (int i = 0; i < 12; ++i) {
        snprintf(name, sizeof name, "%d.new", i);
        if (!pe_skin_path(temp, dir, name) || !pe_skin_path(target, folder, pe_skin_files[i]) ||
            !pe_profile_replace(temp, target)) goto done;
    }
    if (!pe_skin_marker(dir, "commit.new", "PE-SKIN-COMMIT-1\n") ||
        !pe_skin_path(temp, dir, "commit.new") || !pe_skin_path(target, dir, "commit") ||
        !pe_profile_replace(temp, target)) goto done;
    ok = 1;
done:
    if (owned) {
        /* Before READY, targets are untouched; a failed/partial prepare marker
         * can be cleaned because this call created the directory. */
        if (ok) pe_skin_clean(dir);
        else {
            char text[64];
            int ready = pe_skin_marker_read(dir, "ready", text);
            recovered = ready == 0 ? pe_skin_clean(dir) : pe_skin_recover_locked(folder);
        }
    }
    if (lock) fclose(lock);
    if (!ok && why && size) snprintf(why, size, "%s", recovered ?
        "Could not write the costume; the previous files were preserved." :
        "Costume recovery is pending; its journal and backups were retained.");
    return ok ? 0 : -1;
}
#endif
