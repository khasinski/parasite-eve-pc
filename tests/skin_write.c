/* Exercise the exact shared production writer, injecting I/O failures. No retail data needed. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include "../mods/host/pe_file_io.h"
#define PE_IMP_PATH_MAX 4096
typedef struct { uint8_t *b; uint32_t n; } PeImpBuf;
typedef struct { PeImpBuf model, texture, day[8], rooms, meta; } PeSkinOut;
static int fail_open, fail_write, fail_close, fail_replace, opens, writes, closes, replaces;
static int fail_flush, fail_remove, flushes, removes;
static FILE *closed_stream;
static int crash_publish, crash_write, crash_remove;
static FILE *test_open(const char *p, const char *mode) {
    if (++opens == fail_open) { errno = ENOSPC; return NULL; }
    FILE *f = fopen(p, mode);
    if (f == closed_stream) closed_stream = NULL;
    return f;
}
static size_t test_write(const void *p,size_t a,size_t b,FILE *f) {
    if (++writes == fail_write) {
        size_t partial = a * b / 2;
        (void)fwrite(p, 1, partial, f);
        errno=ENOSPC;
        return a ? partial / a : 0;
    }
    size_t result = fwrite(p,a,b,f);
    if (crash_write && writes == crash_write) _Exit(77);
    return result;
}
static int test_close(FILE *f) {
    assert(f != closed_stream); /* No second close, including after a flush error. */
    int rc = fclose(f);
    closed_stream = f;
    if (++closes == fail_close) { errno = ENOSPC; return EOF; }
    return rc;
}
static int test_replace(const char *a, const char *b) {
    if (++replaces == fail_replace) { errno = EACCES; return 0; }
    int ok = pe_profile_replace(a, b);
    if (ok && crash_publish && replaces == crash_publish) _Exit(77);
    return ok;
}
static int test_flush(FILE *f) {
    if (++flushes == fail_flush) { errno=ENOSPC; return 0; }
    return pe_profile_flush(f);
}
static int test_remove(const char *p) {
    if (++removes == fail_remove) { errno=EACCES; return -1; }
    int result = pe_file_remove(p);
    if (crash_remove && removes == crash_remove) _Exit(77);
    return result;
}
#define pe_profile_flush test_flush
#define pe_file_remove test_remove
#define pe_file_open test_open
#define fclose test_close
#define fwrite test_write
#define pe_profile_replace test_replace
#include "../mods/pe_wardrobe/pe_skin_write_files.h"
#undef pe_file_open
#undef fclose
#undef fwrite
#undef pe_profile_replace
#undef pe_profile_flush
#undef pe_file_remove
static const char *names[12] = {"texture.bin","rooms.bin","meta.bin","day1.bin","day2.bin","day3.bin",
    "day4.bin","day5.bin","day6.bin","day7.bin","day8.bin","model.bin"};
static void reset_faults(void) {
    fail_open = fail_write = fail_close = fail_replace = opens = writes = closes = replaces = 0;
    closed_stream = NULL;
    fail_flush = fail_remove = flushes = removes = 0;
}
static void seed(const char *dir) {
    char path[4096];
    for(int i=0;i<12;i++) {
        snprintf(path,sizeof path,"%s/%s",dir,names[i]);FILE *f=fopen(path,"wb");assert(f);
        assert(fwrite("OLD",1,3,f)==3);assert(!fclose(f));
    }
}
static void check(const char *dir, const char *expected) {
    char path[4096],got[4];
    for(int i=0;i<12;i++) {
        snprintf(path,sizeof path,"%s/%s",dir,names[i]);FILE *f=fopen(path,"rb");assert(f);
        memset(got,0,sizeof got);assert(fread(got,1,3,f)==3);assert(!strcmp(got,expected));assert(!fclose(f));
    }
}
int main(int argc,char **argv) {
    assert(argc>=2);const char *dir=argv[1];char why[200],path[4096];
    PeImpBuf b={(uint8_t*)"NEW",3};PeSkinOut skin={0};skin.model=skin.texture=skin.rooms=skin.meta=b;
    for(int i=0;i<8;i++)skin.day[i]=b;
    if (argc > 2) {
        if (!strcmp(argv[2], "--hold-lock")) {
            FILE *lock = pe_skin_read_begin(dir); assert(lock);
            puts("LOCKED"); fflush(stdout); getchar(); fclose(lock); return 0;
        }
        if (argc > 3) {
            if (!strcmp(argv[2], "--write-crash")) crash_write = atoi(argv[3]);
            else if (!strcmp(argv[2], "--remove-crash")) crash_remove = atoi(argv[3]);
            else crash_publish = atoi(argv[3]);
        }
        if (!strcmp(argv[2], "--recover") || !strcmp(argv[2], "--recover-crash")) {
            FILE *lock = pe_skin_read_begin(dir);
            if (!lock) return 1;
            fclose(lock); return 0;
        }
        return pe_skin_write_files(&skin,dir,why,sizeof why) ? 1 : 0;
    }
    seed(dir); reset_faults();
    assert(!pe_skin_write_files(&skin,dir,why,sizeof why)); check(dir,"NEW");
    const int limits[6] = {opens,writes,closes,replaces,flushes,removes};
    for (int kind=0;kind<6;++kind) for (int fault=1;fault<=limits[kind];++fault) {
        seed(dir); reset_faults();
        int *settings[6] = {&fail_open,&fail_write,&fail_close,&fail_replace,&fail_flush,&fail_remove};
        *settings[kind]=fault;
        int rc=pe_skin_write_files(&skin,dir,why,sizeof why);
        reset_faults();
        FILE *lock=pe_skin_read_begin(dir); assert(lock); fclose(lock);
        check(dir,rc ? "OLD" : "NEW");
    }
    /* An unrelated pre-existing directory is never interpreted as a journal. */
    snprintf(path,sizeof path,"%s/.pe-skin.txn",dir); assert(!pe_file_mkdir(path));
    char keep[4096];snprintf(keep,sizeof keep,"%s/KEEP",path);
    FILE *f=pe_file_open(keep,"wb");assert(f);assert(fwrite("KEEP",1,4,f)==4);fclose(f);
    assert(pe_skin_write_files(&skin,dir,why,sizeof why));
    f=pe_file_open(keep,"rb");assert(f);fclose(f);
    assert(!pe_file_remove(keep));assert(!pe_file_rmdir(path));
    puts("Skin write: exhaustive observed open/write/close/replace faults and foreign-directory preservation passed");
    return 0;
}
