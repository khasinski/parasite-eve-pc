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
static FILE *closed_stream;
static FILE *test_open(const char *p, const char *mode) {
    if (strchr(mode, 'w') && ++opens == fail_open) { errno = ENOSPC; return NULL; }
    FILE *f = fopen(p, mode);
    if (f == closed_stream) closed_stream = NULL;
    return f;
}
static size_t test_write(const void *p,size_t a,size_t b,FILE *f) {
    if (++writes == fail_write) { errno=ENOSPC;return 0; }
    return fwrite(p,a,b,f);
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
    return pe_profile_replace(a, b);
}
#define pe_file_open test_open
#define fclose test_close
#define fwrite test_write
#define pe_profile_replace test_replace
#include "../mods/pe_wardrobe/pe_skin_write_files.h"
#undef pe_file_open
#undef fclose
#undef fwrite
#undef pe_profile_replace
static const char *names[12] = {"texture.bin","rooms.bin","meta.bin","day1.bin","day2.bin","day3.bin",
    "day4.bin","day5.bin","day6.bin","day7.bin","day8.bin","model.bin"};
static void reset_faults(void) {
    fail_open = fail_write = fail_close = fail_replace = opens = writes = closes = replaces = 0;
    closed_stream = NULL;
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
    assert(argc==2);const char *dir=argv[1];char why[200],path[4096];
    PeImpBuf b={(uint8_t*)"NEW",3};PeSkinOut s={0};s.model=s.texture=s.rooms=s.meta=b;
    for(int i=0;i<8;i++)s.day[i]=b;
    /* Every staging/backup open and every close can fail without changing installed bytes. */
    for(int i=1;i<=24;i++) { seed(dir);reset_faults();fail_open=i;assert(pe_skin_write_files(&s,dir,why,sizeof why));check(dir,"OLD"); }
    for(int i=1;i<=24;i++) { seed(dir);reset_faults();fail_write=i;assert(pe_skin_write_files(&s,dir,why,sizeof why));check(dir,"OLD"); }
    for(int i=1;i<=36;i++) { seed(dir);reset_faults();fail_close=i;assert(pe_skin_write_files(&s,dir,why,sizeof why));check(dir,"OLD"); }
    for(int i=1;i<=12;i++) { seed(dir);reset_faults();fail_replace=i;assert(pe_skin_write_files(&s,dir,why,sizeof why));check(dir,"OLD"); }
    for(int i=0;i<12;i++) { snprintf(path,sizeof path,"%s/%s",dir,names[i]);assert(!remove(path)); }
    for(int i=1;i<=12;i++) {
        reset_faults();fail_replace=i;assert(pe_skin_write_files(&s,dir,why,sizeof why));
        for(int j=0;j<12;j++) { snprintf(path,sizeof path,"%s/%s",dir,names[j]);FILE *f=fopen(path,"rb");assert(!f); }
    }
    reset_faults();assert(!pe_skin_write_files(&s,dir,why,sizeof why));check(dir,"NEW");
    /* Files not owned by this transaction must not be overwritten or removed. */
    snprintf(path,sizeof path,"%s/.skin-%lu-%u-0.old",dir,pe_profile_process(),pe_skin_write_sequence+1);
    FILE *f=fopen(path,"wb");assert(f);assert(fwrite("KEEP",1,4,f)==4);assert(!fclose(f));
    reset_faults();assert(pe_skin_write_files(&s,dir,why,sizeof why));check(dir,"NEW");
    f=fopen(path,"rb");assert(f);char keep[5]={0};assert(fread(keep,1,4,f)==4);assert(!strcmp(keep,"KEEP"));fclose(f);remove(path);
    puts("Skin write: staging, close errors, replacement rollback, success and collision safety passed.");
    return 0;
}
