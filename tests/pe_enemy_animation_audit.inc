/* CLI of the enemy guess test: rebuild source packs in memory or inspect an
 * installed pack with exactly the same loader and skinning as combat. */
static FILE *s_audit_out;   /* where the rows go (NULL: stdout); the test reads them back */
#define AUDIT_OUT (s_audit_out ? s_audit_out : stdout)
static void fputc_audit(int c) { fputc(c, AUDIT_OUT); }
static void audit_text(const char *text) {
    for (; *text; ++text) fputc_audit(*text == '\t' || *text == '\r' || *text == '\n' ? ' ' : *text);
}

static void audit_header(void) {
    fputs("asset\tname\tclip\tmove\tframes\tfps\thit\tmarked\tmarks\tcontact\tfront\tbest_frame\tbest_contact\t"
         "top\tbottom\trange\tradius\tadvance\trole_overlap\tstatus\tdetail\n", AUDIT_OUT);
}

static void audit_status(const char *asset, const char *name, const char *status, const char *detail) {
    audit_text(asset); fputc_audit('\t'); audit_text(name);
    for (int i = 0; i < 18; ++i) fputc_audit('\t');
    audit_text(status); fputc_audit('\t'); audit_text(detail); fputc_audit('\n');
}

/* The pack's attack rows, its body `lift` (pack units) above the floor: a rider seated on its parent
 * (PeImpEnemyMount) is tested for the standing player's contact band from where its seat holds it. */
static void audit_attacks(const char *asset, const PeEnemyPack *pack, int16_t (*pose)[3], int lift, const char *where) {
    const double angle = pack->yaw * 2 * acos(-1.0) / 4096.0;
    const double fx = -sin(angle), fz = cos(angle);
    const PeImpEnemyMoveHints hints = pe_imp_enemy_move_hints(pack->source);
    for (int attack = 0; attack < pack->attacks; ++attack) {
        const PeEnemyAttack *strike = &pack->attack[attack];
        /* a blow the source lands by touch on any frame (PeImpEnemyMoveHints.touch) has no contact pose */
        int touch = 0;
        for (int k = 0; strike->move > 0 && k < PE_IMP_ENEMY_ATTACKS && hints.touch[k]; k++) touch |= hints.touch[k] == strike->move;
        const PeEnemyAnim *clip = &pack->anim[strike->anim];
        double best = -1, contact = -1, front = -1;
        int best_frame = -1, top = 0, bottom = 0, marks = 0, overlap = 0;
        for (int role = 0; role < PE_ANIM_ROLES; ++role) {
            if (pack->role[role] < 0) continue;
            const PeEnemyAnim *other = &pack->anim[pack->role[role]];
            if (other->frames == clip->frames && !memcmp(other->data, clip->data,
                (size_t)clip->frames * (3 + 3 * pack->bones) * sizeof *clip->data)) overlap |= 1 << role;
        }
        for (int frame = 0; frame < clip->frames; ++frame) {
            if (clip->event && (clip->event[frame] & PE_ENEMY_EVENT_HIT)) ++marks;
            if (pe_enemy_pose(pack, strike->anim, frame, pose)) continue;
            double reach = -1, extent = 0;
            int ymin = 32767, ymax = -32768;
            for (int v = 0; v < pack->vertices; ++v) {
                const double forward = fmax(0, pose[v][0] * fx + pose[v][2] * fz);
                const int y = pose[v][1] - lift;              /* from the floor */
                if (forward > extent) extent = forward;
                if (y >= -PE1_PERSON && y <= 0 && forward > reach) reach = forward;
                if (y < ymin) ymin = y;
                if (y > ymax) ymax = y;
            }
            if (reach > best) best = reach, best_frame = frame;
            if (frame == strike->hit) contact = reach, front = extent, top = ymin, bottom = ymax;
        }
        audit_text(asset); fputc_audit('\t'); audit_text(pack->name); fputc_audit('\t'); audit_text(clip->name);
        fprintf(AUDIT_OUT, "\t%d\t%d\t%d\t%d\t%d\t%d\t%.0f\t%.0f\t%d\t%.0f\t%d\t%d\t%d\t%d\t%.0f\t%d\t%s\t%s\n",
               strike->move, clip->frames, pack->fps, strike->hit,
               !!(clip->event && (clip->event[strike->hit] & PE_ENEMY_EVENT_HIT)), marks,
               contact, front, best_frame, best, top, bottom, strike->range, pack->radius,
               pe_enemy_attack_advance(pack, attack), overlap, touch ? "body_touch" : "attack",
               touch ? "The source lands it when the body touches the player, on any frame" : where);
    }
}

/* What `pack` rides on (PeImpEnemyMount) is `parent` (NULL: not found): its attacks are audited once a
 * seat, from where the seat holds it on the parent's idle pose, or a mount_unplaced row says why not. */
static void audit_pack_on(const char *asset, const PeEnemyPack *pack, const PeEnemyPack *parent) {
    int16_t (*pose)[3] = malloc((size_t)pack->vertices * sizeof *pose);
    if (!pose) { audit_status(asset, pack->name, "error", "Unable to allocate posed vertices"); return; }
    if (!pack->attacks) audit_status(asset, pack->name, "no_attacks", "No pack attack clips; check source rules or profile");
    const double angle = pack->yaw * 2 * acos(-1.0) / 4096.0;
    const double fx = -sin(angle), fz = cos(angle);
    const PeImpEnemyMoveHints hints = pe_imp_enemy_move_hints(pack->source);
    const PeImpEnemyMount *mount = &hints.mount;
    char where[160];
    if (mount->seats <= 0) {
        audit_attacks(asset, pack, pose, 0, "");
    } else if (!parent || parent->role[PE_ANIM_IDLE] < 0) {
        snprintf(where, sizeof where, "Rides on kind 0x%X, whose pack isn't here: its seats can't be placed", mount->parent);
        audit_status(asset, pack->name, "mount_unplaced", where);
    } else {
        for (int seat = 0; seat < mount->seats && seat < PE_IMP_ENEMY_SEATS; ++seat) {
            double at[3];
            if (pe_enemy_seat_point(parent, parent->role[PE_ANIM_IDLE], 0, mount->part, mount->seat[seat], 0, at)) {
                snprintf(where, sizeof where, "Seat %d on %s: the pack has no source scale or part %d (re-import)",
                         seat, parent->name, mount->part);
                audit_status(asset, pack->name, "mount_unplaced", where);
                continue;
            }
            const int lift = (int)lrint(-at[1]) + parent->altitude;
            snprintf(where, sizeof where, "Mounted: seat %d on %s, %d up", seat, parent->name, lift);
            audit_attacks(asset, pack, pose, lift, where);
        }
    }
    /* Each named clip the source's own code plays (PeImpEnemyMoveHints.named) gets a row saying what it
     * is for. A blow's frames (source frames, the pack's own here) must lie in its clip; the pose's best
     * reach on them is reported, though the source may test the body's distance (a leap) and not a pose. */
    for (int i = 0; i < PE_IMP_ENEMY_NAMED && hints.named[i].name; i++) {
        const char *name = hints.named[i].name;
        const int anim = pe_enemy_pack_anim(pack, name), use = hints.named[i].use;
        if (anim < 0) { audit_status(asset, pack->name, "named_missing", name); continue; }
        const PeEnemyAnim *clip = &pack->anim[anim];
        static const char *const kinds[] = {"named_unsaid", "named_travel", "named_blow", "named_after_kill", "named_death"};
        const char *status = use >= 0 && use < (int)(sizeof kinds / sizeof *kinds) ? kinds[use] : "named_unsaid";
        int lo = 0, hi = clip->frames - 1, outside = 0;
        char detail[160] = "";
        if (use == PE_IMP_CLIP_BLOW && hints.named[i].to >= hints.named[i].from) {
            lo = (int)floor(hints.named[i].from * pack->fps / 30.0);
            hi = (int)floor(hints.named[i].to * pack->fps / 30.0);
            outside = lo >= clip->frames;
            if (hi >= clip->frames) hi = clip->frames - 1;
            snprintf(detail, sizeof detail, "Source lands it on its frames %d to %d", hints.named[i].from, hints.named[i].to);
        } else if (use == PE_IMP_CLIP_BLOW) {
            snprintf(detail, sizeof detail, "Source lands it on any frame, by its own test");
        }
        double best = -1, contact = -1, front = -1;
        int best_frame = -1, hit = -1, top = 0, bottom = 0, marks = 0;
        for (int frame = 0; frame < clip->frames; ++frame) {
            if (clip->event && (clip->event[frame] & PE_ENEMY_EVENT_HIT)) ++marks;
            if (pe_enemy_pose(pack, anim, frame, pose)) continue;
            double reach = -1, extent = 0;
            int ymin = 32767, ymax = -32768;
            for (int v = 0; v < pack->vertices; ++v) {
                const double forward = fmax(0, pose[v][0] * fx + pose[v][2] * fz);
                const int y = pose[v][1];
                if (forward > extent) extent = forward;
                if (y >= -PE1_PERSON && y <= 0 && forward > reach) reach = forward;
                if (y < ymin) ymin = y;
                if (y > ymax) ymax = y;
            }
            if (reach > best) best = reach, best_frame = frame;
            if (use == PE_IMP_CLIP_BLOW && !outside && frame >= lo && frame <= hi && reach > contact)
                contact = reach, front = extent, hit = frame, top = ymin, bottom = ymax;
        }
        if (outside) status = "named_blow_outside";
        audit_text(asset); fputc_audit('\t'); audit_text(pack->name); fputc_audit('\t'); audit_text(name);
        fprintf(AUDIT_OUT, "\t%d\t%d\t%d\t%d\t0\t%d\t%.0f\t%.0f\t%d\t%.0f\t%d\t%d\t0\t%d\t0\t0\t%s\t%s\n",
               hints.named[i].move, clip->frames, pack->fps, hit, marks, contact, front, best_frame, best, top, bottom,
               pack->radius, status, detail);
    }
    /* clips a host adds or looks up by name that no source list covers: a summon is the room's own
     * move (pe_enemy_add_room_move); any other is shown for review */
    static const char *const special[] = {"leap", "leap_fall", "grab", "finish", "canister", "summon"};
    for (unsigned i = 0; i < sizeof special / sizeof *special; ++i) {
        const int anim = pe_enemy_pack_anim(pack, special[i]);
        if (anim < 0) continue;
        int listed = 0;
        for (int a = 0; a < pack->attacks; ++a) listed |= pack->attack[a].anim == anim;
        for (int k = 0; k < PE_IMP_ENEMY_NAMED && hints.named[k].name; k++) listed |= !strcmp(hints.named[k].name, special[i]);
        if (!listed) audit_status(asset, pack->name, strcmp(special[i], "summon") ? "runtime_clip" : "runtime_spawn", special[i]);
    }
    free(pose);
}

static void audit_pack(const char *asset, const PeEnemyPack *pack) { audit_pack_on(asset, pack, NULL); }

static int audit_register(const char *game) {
    pe_imp_registry_reset();
    if (pe_imp_add_game(game, game, "Resident Evil") || pe_imp_set_enemy_frame(game, PE_RE_ENEMY_YAW, PE_RE_PERSON)) return -1;
    if (!strcmp(game, "re1")) return pe_imp_add_reader(&g_re1_emd_ps1) || pe_imp_add_reader(&g_re1_emd_alt_ps1) || pe_imp_add_reader(&g_re1_emd_npc_ps1) || pe_imp_add_reader(&g_re1_monsters_ps1) || pe_imp_set_naming(game, g_re1_naming);
    if (!strcmp(game, "re2")) return pe_imp_add_reader(&g_re2_emd_ps1) || pe_imp_set_naming(game, g_re2_naming) || pe_re2_enemies_register();
    if (strcmp(game, "re3")) return -1;
    if (pe_imp_add_reader(&g_re3_emd_ps1) || pe_imp_add_reader(&g_re3_emd_pc) || pe_imp_set_naming(game, g_re3_naming)) return -1;
    return pe_re3_enemies_register();
}

/* Builds the asset's pack as the importer would, from the store: 0, or -1 with `why`. */
static int audit_build(const char *store, const char *id, const char *name, const char *game, PeEnemyPack *pack,
                       char *why, size_t n) {
    char moves[PE_IMP_ID_MAX];
    PeImpModel model = {0}; PeImpAnimation anim = {0};
    PeImpEnemyGuess guess;
    PeEnemyBuildInfo info;
    int rc = -1;
    const PeImpEnemyProfile *profile = pe_imp_enemy_for(id);
    if (profile) snprintf(moves, sizeof moves, "%s:%s", game, profile->moves);
    else if (pe_imp_enemy_moves_id(id, moves, sizeof moves)) { snprintf(why, n, "Enemy animation ID is too long"); return -1; }
    if (pe_imp_fit(store, id, PE_IMP_USE_ENEMY, &model, NULL, why, n) ||
        pe_imp_catalog_animation(store, moves, &anim, why, n)) goto done;
    if (!profile) {
        int yaw = 0, scale = 0;
        pe_imp_enemy_defaults(game, PE1_PERSON, &yaw, &scale);
        if (pe_imp_enemy_guess_body(&model, &anim, name, moves + strlen(game) + 1, yaw, scale,
                                     pe_imp_enemy_body(id), pe_imp_enemy_move_hints(id), &guess, why, n)) goto done;
        pe_imp_enemy_known_strength(id, &guess.p);
        profile = &guess.p;
    }
    rc = pe_enemy_build(&model, &anim, profile, NULL, 0, id, pack, &info, why, n) ? -1 : 0;
done:
    pe_imp_animation_free(&anim); pe_imp_model_free(&model);
    return rc;
}

static void audit_source(const char *store, const PeImpAsset *asset, const char *game, const PeImpAsset *all, int count) {
    const char *id = asset->id;
    char why[200] = "";
    if (!pe_imp_enemy_model_allowed(id) || pe_imp_enemy_body(id) == PE_IMP_ENEMY_SCENE) {
        audit_status(id, asset->name, "scene", "Excluded from ordinary combat by source registry"); return;
    }
    PeEnemyPack pack, parent;
    if (audit_build(store, id, asset->name, game, &pack, why, sizeof why)) { audit_status(id, asset->name, "error", why); return; }
    /* what it rides on (PeImpEnemyMount), built the same way, places its seats */
    const PeImpEnemyMount mount = pe_imp_enemy_move_hints(id).mount;
    char parent_id[PE_IMP_ID_MAX];
    int have_parent = 0;
    if (mount.seats > 0 && !pe_imp_enemy_kind_asset(game, mount.parent, parent_id, sizeof parent_id)) {
        const char *name = parent_id;
        for (int i = 0; i < count; ++i)
            if (!strcmp(all[i].id, parent_id) && !strcmp(all[i].type, pe_imp_type_name(PE_IMP_MODEL))) name = all[i].name;
        have_parent = !audit_build(store, parent_id, name, game, &parent, why, sizeof why);
    }
    audit_pack_on(id, &pack, have_parent ? &parent : NULL);
    if (have_parent) pe_enemy_pack_free(&parent);
    pe_enemy_pack_free(&pack);
}

/* An installed pack's parent (PeImpEnemyMount) is the sibling pack built from the parent's asset. */
static int audit_installed_parent(const char *folder, const PeEnemyPack *pack, PeEnemyPack *parent) {
    const char *colon = strchr(pack->source, ':');
    char game[16], parent_id[PE_IMP_ID_MAX], dir[1200], path[1200], why[200];
    if (!colon || (size_t)(colon - pack->source) >= sizeof game) return -1;
    memcpy(game, pack->source, (size_t)(colon - pack->source));
    game[colon - pack->source] = 0;
    const PeImpEnemyMount mount = pe_imp_enemy_move_hints(pack->source).mount;
    if (mount.seats <= 0 || pe_imp_enemy_kind_asset(game, mount.parent, parent_id, sizeof parent_id)) return -1;
    const char *slash = strrchr(folder, '/');
    snprintf(dir, sizeof dir, "%.*s", slash ? (int)(slash - folder) : 1, slash ? folder : ".");
    DIR *d = opendir(dir);
    if (!d) return -1;
    int found = -1;
    for (const struct dirent *e; found && (e = readdir(d));) {
        if (e->d_name[0] == '.') continue;
        const int written = snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        if (written < 0 || (size_t)written >= sizeof path || pe_enemy_pack_load(parent, path, why, sizeof why)) continue;
        if (!strcmp(parent->source, parent_id)) found = 0;
        else pe_enemy_pack_free(parent);
    }
    closedir(d);
    return found;
}

/* Installed profiles may predate a source-specific bank correction. Check
 * the profile against the registry, which owns the native move numbering. */
static void audit_installed_bank(const char *folder, const PeEnemyPack *pack) {
    if (strncmp(pack->source, "re2:", 4) || audit_register("re2")) return;
    const PeImpEnemyMoveHints hints = pe_imp_enemy_move_hints(pack->source);
    if (!hints.bank) return;
    char expected[PE_IMP_ID_MAX], path[1200], why[200] = "", detail[400];
    if (pe_imp_enemy_moves_id(pack->source, expected, sizeof expected)) return;
    const int written = snprintf(path, sizeof path, "%s/profile.json", folder);
    PeImpEnemyGuess profile;
    if (written < 0 || (size_t)written >= sizeof path || pe_imp_enemy_profile_load(path, &profile, why, sizeof why)) {
        snprintf(detail, sizeof detail, "Expected combat bank %s; installed profile unavailable", expected);
        audit_status(pack->source, pack->name, "bank_unverified", detail);
        return;
    }
    if (strcmp(profile.p.moves, expected + 4)) {
        snprintf(detail, sizeof detail, "Profile uses %s; source combat bank is %s", profile.p.moves, expected);
        audit_status(pack->source, pack->name, "wrong_bank", detail);
    }
}

static int enemy_animation_audit(int argc, char **argv) {
    audit_header();
    if (argc == 3 && !strcmp(argv[1], "--audit-pack")) {
        PeEnemyPack pack; char why[200] = "";
        if (pe_enemy_pack_load(&pack, argv[2], why, sizeof why)) {
            audit_status(argv[2], "", "error", why); return 0;
        }
        const char *colon = strchr(pack.source, ':');   /* its game's hints, as the battle reads them */
        if (colon) {
            char game[16];
            if ((size_t)(colon - pack.source) < sizeof game) {
                memcpy(game, pack.source, (size_t)(colon - pack.source));
                game[colon - pack.source] = 0;
                audit_register(game);
            }
        }
        PeEnemyPack parent;
        const int have_parent = !audit_installed_parent(argv[2], &pack, &parent);
        audit_pack_on(pack.source[0] ? pack.source : argv[2], &pack, have_parent ? &parent : NULL);
        if (have_parent) pe_enemy_pack_free(&parent);
        audit_installed_bank(argv[2], &pack);
        pe_enemy_pack_free(&pack); return 0;
    }
    if (argc == 4 && !strcmp(argv[1], "--audit-catalog")) {
        if (audit_register(argv[3])) { fprintf(stderr, "Cannot register source %s\n", argv[3]); return 1; }
        PeImpAsset *assets = NULL;
        const int count = pe_imp_catalog_assets(argv[2], argv[3], &assets);
        if (count < 0) { fprintf(stderr, "Cannot read %s catalog\n", argv[3]); return 1; }
        for (int i = 0; i < count; ++i)
            if (!strcmp(assets[i].type, pe_imp_type_name(PE_IMP_MODEL)) && strstr(assets[i].id, ":enemy/"))
                audit_source(argv[2], &assets[i], argv[3], assets, count);
        free(assets); return 0;
    }
    fprintf(stderr, "Usage: --audit-pack DIRECTORY | --audit-catalog STORE re1|re2|re3\n"); return 2;
}
