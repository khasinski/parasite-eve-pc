/* Wardrobe game adapter registry: connects the game-agnostic core to the active game's
 * PeWardrobeHost and optional PeWardrobeBackend. Zero pe1/ includes. */
#include <stdio.h>
#include <string.h>

#include "pe_wardrobe.h"

static char s_default_game[16] = "pe1";

static void stub_init(const char *mod_id) { (void)mod_id; }
static const char *stub_char(void) { return "default"; }
static int stub_zero(void) { return 0; }
static int stub_neg1(void) { return -1; }
static int stub_valid_bank(int bank) { return bank >= 0; }
static int stub_legacy_import(char *out, size_t cap) { (void)out; (void)cap; return 0; }
static void stub_void(void) {}

static const PeWardrobeHost k_plain_host = {
    "plain",
    "default",
    "Default outfit",
    "junk",
    "Junk",
    stub_init,
    stub_char,
    stub_zero,
    stub_zero,
    stub_zero,
    stub_valid_bank,
    stub_neg1,
    stub_neg1,
    stub_zero,
    stub_void,
    stub_legacy_import,
    NULL,
    NULL,
};

static int stub_skin_avail(const char *f) { (void)f; return 0; }
static int stub_skin_ensure(const char *f, char *w, size_t n) {
    (void)f;
    if (w && n) snprintf(w, n, "skin backend unavailable");
    return 0;
}
static int stub_skin_preview(const char *f, PeModelSource *out) { (void)f; (void)out; return 0; }
static void stub_skin_inv(const char *f) { (void)f; }
static int stub_skin_ready(const PeCostume *c) { (void)c; return 1; }
static int stub_skin_reg(const PeSkinAutoBuilder *b) { (void)b; return 0; }

static const PeWardrobeBackend k_plain_backend = {
    stub_skin_avail,
    stub_skin_avail,
    stub_skin_ensure,
    stub_skin_preview,
    stub_skin_avail,
    stub_skin_inv,
    stub_zero,
    stub_skin_ready,
    NULL,
    stub_skin_reg,
    NULL,
};

static int stub_pack_and_write(const void *ctx, const void *m, const void *rig,
                               const char *folder, char *log, size_t logn, char *why, size_t n) {
    (void)ctx; (void)m; (void)rig; (void)folder; (void)log; (void)logn;
    if (why && n) snprintf(why, n, "no skin packer registered for this game");
    return -1;
}

static const PeWardrobeSkinPacker k_plain_packer = {
    "plain",
    1,
    stub_pack_and_write,
};

static PeWardrobeHost s_host;
static PeWardrobeBackend s_backend;
static PeWardrobeSkinPacker s_packer;
static int s_registered, s_packer_registered;

static void pe_ensure_defaults(void) {
    if (s_registered) return;
    s_host = k_plain_host;
    s_backend = k_plain_backend;
    s_registered = 1;
}

void pe_wardrobe_packer_register(const PeWardrobeSkinPacker *packer) {
    s_packer = k_plain_packer;
    if (packer) {
        if (packer->target_game && *packer->target_game) s_packer.target_game = packer->target_game;
        if (packer->target_abi > 0) s_packer.target_abi = packer->target_abi;
        if (packer->pack_and_write) s_packer.pack_and_write = packer->pack_and_write;
        s_packer.pack_and_write_with = packer->pack_and_write_with;
    }
    s_packer_registered = 1;
}

const PeWardrobeSkinPacker *pe_wardrobe_packer(void) {
    if (!s_packer_registered) { s_packer = k_plain_packer; s_packer_registered = 1; }
    return &s_packer;
}

void pe_wardrobe_game_register(const PeWardrobeHost *host, const PeWardrobeBackend *backend) {
    s_host = k_plain_host;
    s_backend = k_plain_backend;
    if (host) {
        if (host->game_id && *host->game_id) {
            s_host.game_id = host->game_id;
            pe_wardrobe_set_default_game(host->game_id);
        }
        if (host->default_character && *host->default_character) s_host.default_character = host->default_character;
        if (host->default_outfit_label && *host->default_outfit_label) s_host.default_outfit_label = host->default_outfit_label;
        s_host.currency_service = host->currency_service;
        if (host->currency_name && *host->currency_name) s_host.currency_name = host->currency_name;
        if (host->init) s_host.init = host->init;
        if (host->active_character) s_host.active_character = host->active_character;
        if (host->game_loaded) s_host.game_loaded = host->game_loaded;
        if (host->in_battle) s_host.in_battle = host->in_battle;
        if (host->free_field) s_host.free_field = host->free_field;
        if (host->valid_bank) s_host.valid_bank = host->valid_bank;
        if (host->story_bank) s_host.story_bank = host->story_bank;
        if (host->loaded_bank) s_host.loaded_bank = host->loaded_bank;
        if (host->request_reload) s_host.request_reload = host->request_reload;
        if (host->notify_changed) s_host.notify_changed = host->notify_changed;
        if (host->legacy_import) s_host.legacy_import = host->legacy_import;
        if (host->rebuild_one) s_host.rebuild_one = host->rebuild_one;
        if (host->build_all) s_host.build_all = host->build_all;
    }
    if (backend) {
        if (backend->available) s_backend.available = backend->available;
        if (backend->on_disk) s_backend.on_disk = backend->on_disk;
        if (backend->ensure) s_backend.ensure = backend->ensure;
        if (backend->preview_source) s_backend.preview_source = backend->preview_source;
        if (backend->rebuild_ready) s_backend.rebuild_ready = backend->rebuild_ready;
        if (backend->invalidate_cache) s_backend.invalidate_cache = backend->invalidate_cache;
        if (backend->instant) s_backend.instant = backend->instant;
        if (backend->appearance_ready) s_backend.appearance_ready = backend->appearance_ready;
        if (backend->weapon_move) s_backend.weapon_move = backend->weapon_move;
        if (backend->register_builder) s_backend.register_builder = backend->register_builder;
        if (backend->validate_pack_char) s_backend.validate_pack_char = backend->validate_pack_char;
    }
    s_registered = 1;
}

const PeWardrobeHost *pe_wardrobe_host(void) { pe_ensure_defaults(); return &s_host; }
const PeWardrobeBackend *pe_wardrobe_backend(void) { pe_ensure_defaults(); return &s_backend; }

const char *pe_wardrobe_default_game(void) { return s_default_game[0] ? s_default_game : "pe1"; }
void pe_wardrobe_set_default_game(const char *id) {
    snprintf(s_default_game, sizeof s_default_game, "%s", id && *id ? id : "pe1");
}

/* ---- convenience wrappers delegating to the active PeWardrobeBackend ---- */
int pe_skin_register_builder(const PeSkinAutoBuilder *b) { return pe_wardrobe_backend()->register_builder(b); }
int pe_skin_available(const char *f) { return pe_wardrobe_backend()->available(f); }
int pe_skin_on_disk(const char *f) { return pe_wardrobe_backend()->on_disk(f); }
int pe_skin_ensure(const char *f, char *w, size_t n) { return pe_wardrobe_backend()->ensure(f, w, n); }
int pe_skin_preview_source(const char *f, PeModelSource *out) { return pe_wardrobe_backend()->preview_source(f, out); }
int pe_skin_rebuild_ready(const char *f) { return pe_wardrobe_backend()->rebuild_ready(f); }
void pe_skin_invalidate_cache(const char *f) { pe_wardrobe_backend()->invalidate_cache(f); }
int pe_skin_instant(void) { return pe_wardrobe_backend()->instant(); }
int pe_skin_appearance_ready(const PeCostume *c) { return pe_wardrobe_backend()->appearance_ready(c); }
