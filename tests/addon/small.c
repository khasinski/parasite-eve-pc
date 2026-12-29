/* A made-up add-on for tests/pe_mod_addon_test.c: one game, six readers. No libc. Rebuild after a change:
 *   zig cc -target wasm32-freestanding -mcpu=mvp -Oz -s -nostdlib -Wl,--no-entry -Wl,-z,stack-size=16384 \
 *       tests/addon/small.c -o tests/addon/small.pemod
 *   ... -DASKS_FOR_MORE -o tests/addon/asks.pemod      (asks for a function the game doesn't offer) */
typedef unsigned char u8;
typedef unsigned int u32;
#define IMPORT(name) __attribute__((import_module("pe"), import_name(name)))
#define EXPORT(name) __attribute__((export_name(name)))
IMPORT("emit") int emit(u32 type, const char *id, const char *name, const void *data, u32 size);
IMPORT("emit_alias") int emit_alias(const char *id, const char *name);
IMPORT("emit_record") int emit_record(const char *id, const char *name, const char *schema, u32 version, const void *data, u32 size);
IMPORT("disc_files") int disc_files(void);
#ifdef ASKS_FOR_MORE
__attribute__((import_module("env"), import_name("system"))) int host_system(const char *s);
#endif

static u8 s_heap[1 << 18];
static u32 s_used;
static const char *s_why = "";

EXPORT("pe_addon_abi") int abi(void) { return 1; }
EXPORT("pe_addon_manifest") const char *manifest(void) {
#ifdef ASKS_FOR_MORE
    host_system("");
#endif
#define READER(n, format, pair) "{\"is\":\"reader\",\"n\":" n ",\"game\":\"mock\",\"platform\":\"ps1\",\"format\":\"" format \
    "\",\"version\":3,\"produces\":1,\"match\":\"" format "/*.BIN\",\"tags\":\"human\",\"companion\":null,\"pair\":" pair ",\"find\":" pair ",\"path_key\":0}"
    return "[{\"is\":\"addon\",\"name\":\"Mock\",\"version\":\"1.2\",\"notices\":\"\"},"
           "{\"is\":\"game\",\"game\":\"mock\",\"title\":\"Mock Game\",\"group\":\"Mock\"},"
           "{\"is\":\"naming\",\"game\":\"mock\",\"names\":\"{\\\"player/a\\\":{\\\"id\\\":\\\"player/ann\\\",\\\"name\\\":\\\"Ann\\\"}}\"},"
           READER("0", "good", "0") "," READER("1", "odd", "1") "," READER("2", "spin", "0") "," READER("3", "wild", "0") ","
           "{\"is\":\"reader\",\"n\":4,\"game\":\"mock\",\"platform\":\"ps1\",\"format\":\"snd\",\"version\":1,\"produces\":8,"
           "\"match\":\"S/*.BIN\",\"tags\":\"\",\"companion\":null,\"pair\":0,\"find\":0,\"path_key\":0},"
           "{\"is\":\"reader\",\"n\":5,\"game\":\"mock\",\"platform\":\"ps1\",\"format\":\"rec\",\"version\":1,\"produces\":2048,"
           "\"match\":\"R/*.BIN\",\"tags\":\"\",\"companion\":null,\"pair\":0,\"find\":0,\"path_key\":0},"
           "{\"is\":\"weapons\",\"n\":0,\"game\":\"mock\"},"
           "{\"is\":\"enemy_kind\",\"game\":\"mock\",\"kind\":5,\"id\":\"enemy/e5\"},"
           "{\"is\":\"enemy_moves\",\"game\":\"mock\",\"kind\":5,\"moves\":[1,2,3,-2,10,0,0]},"
           "{\"is\":\"enemy_kind\",\"game\":\"mock\",\"kind\":6,\"id\":\"enemy/e6\"},"
           "{\"is\":\"enemy_moves\",\"game\":\"mock\",\"kind\":6,\"moves\":[1,2,3,4,0,0,0],\"more\":[7,0,0,9,8,2],"
           "\"named\":[{\"name\":\"leap\",\"clip\":[11,2,3,5]}],\"windows\":[1,4,6,0,0,0,0,0,0,0,0,0],\"touch\":[3,0,0,0],"
           "\"bank\":\"sub0\"},"
           "{\"is\":\"enemy_start\",\"game\":\"mock\",\"kind\":5,\"name\":\"lying\",\"mask\":3,\"value\":1,\"move\":4,\"wake\":-1},"
           "{\"is\":\"enemy_start\",\"game\":\"mock\",\"kind\":5,\"name\":\"down\",\"mask\":3,\"value\":2,\"move\":5,\"wake\":6}]";
}
EXPORT("pe_addon_alloc") void *alloc(u32 n) {
    if (n > sizeof s_heap - s_used) return 0;
    void *p = s_heap + s_used;
    s_used += (n + 7) & ~7u;
    return p;
}
EXPORT("pe_addon_free") void release(void *p) { (void)p; s_used = 0; }      /* the game frees all it gave at once */
EXPORT("pe_addon_why") const char *why(void) { return s_why; }
EXPORT("pe_addon_companion") int companion(int r, const char *path) { (void)path; return r == 1 ? disc_files() + 7 : -1; }

/* one bone, one part, one triangle, one palette row, a 4x4 picture */
static u8 s_model[4 + 2 + 12 + 12 + 4 + 12 + 256 + 4 + 512 + 8 + 16];
static u32 put32(u32 at, u32 v) {
    for (int i = 0; i < 4; i++) s_model[at + i] = (u8)(v >> 8 * i);
    return at + 4;
}
static u32 build(u32 tri_size, u32 tris, u32 w) {
    u32 at = 0;
#define W32(v) at = put32(at, v)
    for (u32 i = 0; i < sizeof s_model; i++) s_model[i] = 0;
    W32(1), s_model[at] = s_model[at + 1] = 255, at += 2 + 24;
    W32(1), W32(tris), W32(0), W32(0), at += tri_size, W32(1), at += 512, W32(w), W32(4), at += 16;
    return at;
}
/* d[0]: what to do; d[1]: the size of a triangle in the game */
EXPORT("pe_addon_read") int read(int r, const u8 *d, u32 n, const u8 *c, u32 cn, const char *path) {
    (void)c, (void)path;
    if (r == 2) for (volatile u32 i = 0;; i++) { }
    if (r == 3) return *(volatile int *)0x7ffffff0;
    if (n < 2) { s_why = "too short"; return -1; }
    if (r == 1 && cn) return -1;
    if (r == 4) {                                            /* two samples at 22050 Hz; d[0]: how many it claims */
        put32(0, 22050), put32(4, d[0]), put32(8, 0x00020001);
        return emit(8, "sound/a", "a", s_model, 12);
    }
    if (r == 5) {                                            /* records; d[0]: which */
        static const u8 bytes[5] = {'r', 'o', 'o', 'm', 7};
        switch (d[0]) {
        case 0: return emit_record("room/r1", "Room 1", "mock.room", 3, bytes, sizeof bytes);
        case 1: return emit_record("room/r1", "Room 1", "Mock Room", 3, bytes, sizeof bytes);   /* not a schema name */
        case 2: return emit(2048, "room/r1", "Room 1", bytes, sizeof bytes);                    /* records don't come by emit */
        }
        return -1;
    }
    if (d[0] == 6) return emit_record("room/r1", "Room 1", "mock.room", 1, s_model, 4);    /* from a model reader */
    switch (d[0]) {
    case 0: return emit(1, "player/a", "a", s_model, build(d[1], 1, 4)) || emit_alias("player/b", "b");
    case 1: return emit(1, "player/a", "a", s_model, build(d[1], 0x40000000, 4));       /* faces that aren't there */
    case 2: return emit(1, "player/a", "a", s_model, build(d[1], 1, 0x40000000));       /* nor is the picture */
    case 3: return emit(1, "../../a", "a", s_model, build(d[1], 1, 4));                 /* an id that is a way out */
    case 4: return emit(1, "player/a", "a", s_model, 0xfffffff0u);                      /* memory it doesn't have */
    case 5: return emit(64, "player/a", "a", s_model, 4);                               /* a type add-ons don't make */
    }
    s_why = "nothing in it";
    return -1;
}
EXPORT("pe_addon_weapon") int weapon(int s, const char *id, int out[9]) {
    if (s || id[0] != 'w') return -1;
    for (int i = 0; i < 9; i++) out[i] = i + 1;
    out[2] = 0, out[3] = id[1] == 'x' ? 9 : 2;               /* 9 hands: refused */
    return 0;
}
