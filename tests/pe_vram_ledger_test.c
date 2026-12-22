/* The game texture memory ledger (mods/host/pe_vram_ledger.c): claims, the game's images, each clash told
 * once, scopes, and the map of what the game loaded in a battle. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "pe_vram_ledger.h"

static int s_told;
static char s_kind[8], s_owner[32], s_other[32];
static PeVramRect s_game;

static void tell(void *user, const char *kind, const PeVramRect *game, const char *owner, const char *tag,
                 const PeVramRect *claim, const char *other) {
    (void)user; (void)tag; (void)claim;
    ++s_told;
    snprintf(s_other, sizeof s_other, "%s", other ? other : "");
    snprintf(s_kind, sizeof s_kind, "%s", kind);
    snprintf(s_owner, sizeof s_owner, "%s", owner);
    s_game = *game;
}

static PeVramRect R(int x, int y, int w, int h) { return (PeVramRect){x, y, w, h}; }

static void test_overlap(void) {
    assert(pe_vram_overlap(&(PeVramRect){0, 0, 10, 10}, &(PeVramRect){9, 9, 1, 1}));
    assert(!pe_vram_overlap(&(PeVramRect){0, 0, 10, 10}, &(PeVramRect){10, 0, 5, 5}));   /* edges touch only */
    assert(!pe_vram_overlap(&(PeVramRect){0, 0, 0, 10}, &(PeVramRect){0, 0, 5, 5}));     /* empty */
}

static void test_claims(void) {
    PeVramLedger l;
    pe_vram_ledger_init(&l, tell, NULL);
    s_told = 0;
    assert(!pe_vram_ledger_claim(&l, "m", "t", R(0, 0, 0, 4), PE_TEX_SCOPE_ROOM));         /* empty */
    assert(!pe_vram_ledger_claim(&l, "m", "t", R(1000, 0, 64, 4), PE_TEX_SCOPE_ROOM));     /* off the page */
    assert(!pe_vram_ledger_claim(&l, "m", "t", R(0, 500, 4, 64), PE_TEX_SCOPE_ROOM));
    const uint32_t pic = pe_vram_ledger_claim(&l, "re_play", "room picture", R(320, 256, 320, 240), PE_TEX_SCOPE_ROOM);
    assert(pic);
    /* the game loads beside it: nothing told */
    assert(pe_vram_ledger_game_upload(&l, R(640, 256, 64, 256)) == 0 && s_told == 0);
    /* onto it: told once, however often it loads there */
    assert(pe_vram_ledger_game_upload(&l, R(512, 300, 16, 16)) == 1 && s_told == 1);
    assert(!strcmp(s_kind, "over") && !strcmp(s_owner, "re_play") && s_game.x == 512);
    for (int i = 0; i < 5; i++) assert(pe_vram_ledger_game_upload(&l, R(512, 300, 16, 16)) == 1);
    assert(s_told == 1 && l.clashes == 6);
    /* another place: told */
    pe_vram_ledger_game_upload(&l, R(320, 256, 4, 4));
    assert(s_told == 2);
    /* released: no more */
    pe_vram_ledger_release(&l, pic);
    pe_vram_ledger_release(&l, pic);
    pe_vram_ledger_release(&l, 0);
    assert(pe_vram_ledger_game_upload(&l, R(512, 300, 16, 16)) == 0 && s_told == 2);
    /* full */
    uint32_t h[PE_VRAM_CLAIMS];
    for (int i = 0; i < PE_VRAM_CLAIMS; i++) assert((h[i] = pe_vram_ledger_claim(&l, "m", "", R(i * 8, 0, 8, 8), PE_TEX_SCOPE_ROOM)));
    assert(!pe_vram_ledger_claim(&l, "m", "", R(0, 100, 8, 8), PE_TEX_SCOPE_ROOM));
    for (int i = 0; i < PE_VRAM_CLAIMS; i++)
        for (int j = 0; j < i; j++) assert(h[i] != h[j]);
}

static void test_scopes(void) {
    PeVramLedger l;
    pe_vram_ledger_init(&l, tell, NULL);
    const uint32_t b = pe_vram_ledger_claim(&l, "m", "b", R(0, 0, 8, 8), PE_TEX_SCOPE_BATTLE);
    const uint32_t r = pe_vram_ledger_claim(&l, "m", "r", R(8, 0, 8, 8), PE_TEX_SCOPE_ROOM);
    const uint32_t s = pe_vram_ledger_claim(&l, "m", "s", R(16, 0, 8, 8), PE_TEX_SCOPE_SESSION);
    assert(b && r && s);
    pe_vram_ledger_battle(&l, 1);
    pe_vram_ledger_battle(&l, 0);                                  /* the battle's claim goes */
    s_told = 0;
    assert(pe_vram_ledger_game_upload(&l, R(0, 0, 24, 8)) == 2);
    pe_vram_ledger_end(&l, PE_TEX_SCOPE_ROOM);                     /* the room's goes */
    assert(pe_vram_ledger_game_upload(&l, R(0, 0, 24, 1)) == 1);
    pe_vram_ledger_end(&l, PE_TEX_SCOPE_SESSION);
    assert(pe_vram_ledger_game_upload(&l, R(0, 0, 24, 2)) == 0);
}

static void test_battle_map(void) {
    PeVramLedger l;
    const PeVramRect *map;
    pe_vram_ledger_init(&l, tell, NULL);
    pe_vram_ledger_game_upload(&l, R(320, 256, 64, 64));          /* before the battle: not on its map */
    pe_vram_ledger_battle(&l, 1);
    assert(pe_vram_ledger_map(&l, &map) == 0);
    pe_vram_ledger_game_upload(&l, R(512, 0, 64, 128));
    pe_vram_ledger_game_upload(&l, R(512, 128, 64, 128));          /* below it, same width: one */
    pe_vram_ledger_game_upload(&l, R(520, 10, 8, 8));              /* inside: nothing new */
    pe_vram_ledger_game_upload(&l, R(0, 480, 256, 1));             /* a colour row elsewhere */
    assert(pe_vram_ledger_map(&l, &map) == 2);
    assert(map[0].x == 512 && map[0].y == 0 && map[0].w == 64 && map[0].h == 256);
    /* a claim over the battle's own image: "covers", told once */
    s_told = 0;
    const uint32_t c = pe_vram_ledger_claim(&l, "re_play", "room picture", R(320, 200, 320, 100), PE_TEX_SCOPE_BATTLE);
    assert(c && s_told == 1 && !strcmp(s_kind, "covers") && s_game.x == 512);
    /* a claim over what was loaded before the battle: nothing */
    pe_vram_ledger_release(&l, c);
    s_told = 0;
    assert(pe_vram_ledger_claim(&l, "re_play", "room picture", R(320, 256, 64, 64), PE_TEX_SCOPE_BATTLE) && !s_told);
    /* the map stays after the battle, starts again with the next */
    pe_vram_ledger_battle(&l, 0);
    assert(pe_vram_ledger_map(&l, &map) == 2);
    pe_vram_ledger_battle(&l, 1);
    assert(pe_vram_ledger_map(&l, &map) == 0);
    /* full: counted as dropped */
    for (int i = 0; i < PE_VRAM_MAP + 3; i++) pe_vram_ledger_game_upload(&l, R((i % 60) * 16, (i / 60) * 32, 8, 8));
    assert(pe_vram_ledger_map(&l, &map) == PE_VRAM_MAP && l.dropped == 3);
}

static void test_told_cap(void) {
    PeVramLedger l;
    pe_vram_ledger_init(&l, tell, NULL);
    s_told = 0;
    assert(pe_vram_ledger_claim(&l, "m", "", R(0, 0, 1024, 512), PE_TEX_SCOPE_ROOM));
    for (int i = 0; i < PE_VRAM_TOLD + 10; i++) pe_vram_ledger_game_upload(&l, R(i, 0, 1, 1));
    assert(s_told == PE_VRAM_TOLD && l.clashes == PE_VRAM_TOLD + 10);   /* the rest counted, not told */
}

/* T0-12: a patch (a mod editing the game's own image in place) is no clash when the game loads it;
 * two mods' claims that meet are told once; one owner's own may meet; a claim's scope ending is seen. */
static void test_kinds(void) {
    PeVramLedger l;
    pe_vram_ledger_init(&l, tell, NULL);
    s_told = 0;
    const uint32_t font = pe_vram_ledger_claim_as(&l, "fonts", "font page", R(0x140, 0, 64, 256), PE_TEX_SCOPE_SESSION, PE_VRAM_PATCH);
    assert(font && pe_vram_ledger_live(&l, font));
    assert(pe_vram_ledger_game_upload(&l, R(0x140, 0, 64, 256)) == 0 && s_told == 0 && l.patched == 1);
    assert(!pe_vram_ledger_claim_as(&l, "m", "", R(0, 0, 8, 8), PE_TEX_SCOPE_ROOM, 7));   /* no such kind */
    /* another mod on the same page: "meets", told once, naming both */
    const uint32_t lang = pe_vram_ledger_claim_as(&l, "lang", "glyphs", R(0x140, 0, 63, 24), PE_TEX_SCOPE_SESSION, PE_VRAM_PATCH);
    assert(lang && s_told == 1 && !strcmp(s_kind, "meets") && !strcmp(s_owner, "lang") && !strcmp(s_other, "fonts"));
    pe_vram_ledger_release(&l, lang);
    /* the same owner's two claims meeting: nothing (RE-Play's room picture and its battle picture) */
    s_told = 0;
    const uint32_t a = pe_vram_ledger_claim(&l, "re_play", "room picture", R(320, 256, 320, 240), PE_TEX_SCOPE_SESSION);
    const uint32_t b = pe_vram_ledger_claim(&l, "re_play", "battle picture", R(320, 256, 320, 240), PE_TEX_SCOPE_BATTLE);
    assert(a && b && s_told == 0);
    /* a hold stays a clash for the game */
    assert(pe_vram_ledger_game_upload(&l, R(320, 256, 8, 8)) == 2 && s_told == 2 && !strcmp(s_kind, "over"));
    /* scope ending: no longer live */
    pe_vram_ledger_battle(&l, 1);
    pe_vram_ledger_battle(&l, 0);
    assert(!pe_vram_ledger_live(&l, b) && pe_vram_ledger_live(&l, a));
    pe_vram_ledger_end(&l, PE_TEX_SCOPE_SESSION);
    assert(!pe_vram_ledger_live(&l, a) && !pe_vram_ledger_live(&l, font) && !pe_vram_ledger_live(&l, 0));
}

int main(void) {
    test_overlap();
    test_claims();
    test_scopes();
    test_battle_map();
    test_told_cap();
    test_kinds();
    puts("vram ledger passed");
    return 0;
}
