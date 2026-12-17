/* The Wardrobe's second costume build, keeping the model's own proportions (pe_skin_target.c),
 * without discs: it is registered beside "Build as a costume"; its builds go to a folder of their
 * own in the Wardrobe's pack ("claire_own.re2", shown as "Claire (RE2, own proportions)") so the
 * two can be worn one after the other; and a game's packer passes it the option (the PE1 packer's
 * fit with it is mod-proportions'). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_imp.h"
#include "pe_skin_build.h"
#include "pe_wardrobe.h"

static int s_fail;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #c); s_fail = 1; } } while (0)

static int read_text(const char *path, char *out, size_t n) {
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    const size_t k = fread(out, 1, n - 1, f);
    out[k] = 0;
    fclose(f);
    return 0;
}

static unsigned s_flags = 99;
static int fake_with(const void *ctx, const void *m, const void *rig, unsigned flags, const char *folder, char *log,
                     size_t logn, char *why, size_t n) {
    (void)ctx, (void)m, (void)rig, (void)folder, (void)log, (void)logn, (void)why, (void)n;
    s_flags = flags;
    return 0;
}
static int fake(const void *ctx, const void *m, const void *rig, const char *folder, char *log, size_t logn, char *why, size_t n) {
    return fake_with(ctx, m, rig, 0, folder, log, logn, why, n);
}

int main(void) {
    char packs[512], folder[1100], why[200], text[2048], path[1200];
    snprintf(packs, sizeof packs, "%s", PE_TEST_DIR);
    PeImpAsset a;
    memset(&a, 0, sizeof a);
    snprintf(a.id, sizeof a.id, "re2:player/claire"), snprintf(a.name, sizeof a.name, "Claire");
    snprintf(a.sha256, sizeof a.sha256, "%064d", 0), snprintf(a.platform, sizeof a.platform, "ps1");
    snprintf(a.path, sizeof a.path, "PL1/PLD/PL01.PLD");

    /* both targets, the second a variant beside the first */
    CHECK(!pe_skin_target_register());
    const PeImpTarget *plain = NULL, *own = NULL;
    for (int i = 0; i < pe_imp_targets(); i++) {
        if (!strcmp(pe_imp_target(i)->module, "skins")) plain = pe_imp_target(i);
        if (!strcmp(pe_imp_target(i)->module, "skins_own")) own = pe_imp_target(i);
    }
    CHECK(plain && own);
    if (!plain || !own) return 1;
    CHECK(!plain->variant_tag && own->variant_tag && !strcmp(own->variant_tag, "own") && own->needs_rig && !own->place);
    CHECK(strstr(own->verb, "proportions") != NULL);

    /* their folders and names in the pack */
    CHECK(!pe_imp_target_place(plain, packs, &a, "pe_import 1, skins 2", folder, sizeof folder, why, sizeof why));
    CHECK(strstr(folder, "/re2-local/characters/claire.re2") != NULL);
    snprintf(path, sizeof path, "%s/character.json", folder);
    CHECK(!read_text(path, text, sizeof text) && strstr(text, "\"name\": \"Claire (RE2)\""));
    CHECK(!pe_imp_target_place(own, packs, &a, "pe_import 1, skins_own 1", folder, sizeof folder, why, sizeof why));
    CHECK(strstr(folder, "/re2-local/characters/claire_own.re2") != NULL);
    snprintf(path, sizeof path, "%s/character.json", folder);
    CHECK(!read_text(path, text, sizeof text) && strstr(text, "\"name\": \"Claire (RE2, own proportions)\"") &&
          strstr(text, "skins_own 1"));
    /* a long name still fits the pack's folder rule (at most 47) */
    snprintf(a.id, sizeof a.id, "re2:player/a_very_long_model_name_from_somewhere");
    CHECK(!pe_imp_target_place(own, packs, &a, "pe_import 1, skins_own 1", folder, sizeof folder, why, sizeof why));
    CHECK(strlen(strrchr(folder, '/') + 1) <= 47 && strstr(folder, "_own.re2"));

    /* a game's packer is handed the option; one without it is left without */
    static const PeWardrobeSkinPacker with = {"test", 1, fake, fake_with}, without = {"test", 1, fake, NULL};
    pe_wardrobe_packer_register(&with);
    CHECK(pe_wardrobe_packer()->pack_and_write_with != NULL);
    CHECK(!pe_wardrobe_packer()->pack_and_write_with(NULL, NULL, NULL, PE_WARDROBE_PACK_OWN_PROPORTIONS, folder, NULL, 0, why, sizeof why));
    CHECK(s_flags == PE_WARDROBE_PACK_OWN_PROPORTIONS);
    pe_wardrobe_packer_register(&without);
    CHECK(pe_wardrobe_packer()->pack_and_write_with == NULL);

    /* how wide a costume may stay: loose by default, the others by name or percentage */
    int w;
    double cl;
    CHECK(!pe_skin_width_setting(NULL, &w, &cl) && w == 1 && cl == PE_SKIN_WIDTH_LOOSE);
    CHECK(!pe_skin_width_setting("", &w, &cl) && w == 1 && cl == PE_SKIN_WIDTH_LOOSE);
    CHECK(!pe_skin_width_setting("tight", &w, &cl) && w == 1 && cl == PE_SKIN_WIDTH_TIGHT);
    CHECK(!pe_skin_width_setting("off", &w, &cl) && w == 0);
    CHECK(!pe_skin_width_setting("25", &w, &cl) && w == 1 && cl == 1.25);
    CHECK(pe_skin_width_setting("wide", &w, &cl) == -1 && w == 1 && cl == PE_SKIN_WIDTH_LOOSE);
    CHECK(pe_skin_width_setting("-5", &w, &cl) == -1 && pe_skin_width_setting("30%", &w, &cl) == -1);
    if (s_fail) return 1;
    printf("skin variant: ok\n");
    return 0;
}
