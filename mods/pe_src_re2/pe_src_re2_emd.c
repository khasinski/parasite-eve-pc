/* Resident Evil 2 enemies, PS1: PL0/PLD/CDEMD0.EMS and CDEMD2.EMS hold them, each a TIM then its
 * EMD, both on 2 KB boundaries (the archive's own index holds RAM addresses and isn't read; the
 * pairs are found by their headers: 57 and 15). An EMD (layout as in biohazard-utils' EmdFile, MIT,
 * Ted John): u32 directory offset; there 8 u32 section offsets: 0 unknown, then three move sets
 * (EDD, EMR) at 1-2, 3-4, 5-6, and the MD1 mesh at 7. The first set's EMR is the skeleton. The model
 * is read as a PLD's (pe_src_re2_pld.c) with the TIM before it; the sets' moves as RE2's room
 * animations (pe_src_re2_rbj.c), back to back in one Animation at 30 frames a second. Each becomes
 * "enemy/<archive>-<n>" (n in archive order) and its moves. Each set is also an Animation of its own,
 * numbered as the game numbers it: "<id>/own" (EM_SET.C's pKan_t_ptr / pSeq_t_ptr, the bank
 * Spl_Scenario is handed), "<id>/sub0" and "<id>/sub1" (pSub0_ / pSub1_), as a scene's clips need. Which enemy each is: the disc's executable
 * (SLUS_*) holds the archives' tables, 32 bytes per enemy: (sector, size) of two sound entries, the
 * TIM and the EMD. In the main archive's table (CDEMD0 on disc 1, CDEMD1 on disc 2) record k is
 * enemy 0x10 + k: lined up with biohazard-utils' Bio2ConstantTable g_enemyNames, every record's bone
 * count fits its name (15-bone zombies and people, the 17-bone dog, 22-bone lickers). Those become
 * "enemy/em<nn>", with archive-specific aliases for use when a campaign selects its own archive.
 * The other archives' tables start at 0x10 too (bone counts agree with the main
 * archive's same-numbered enemies on both discs): "enemy/em<nn>-cdemd2" and so on. Read only. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_src_re2.h"
#include "pe_bytes.h"

static int is_tim8(const uint8_t *p, uint32_t avail) { return avail >= 20 && pe_le32(p) == 0x10 && pe_le32(p + 4) == 9; }

/* an EMD at `at`: its 8 section offsets (absolute), else 0 */
static int emd_at(const uint8_t *b, uint32_t size, uint32_t at, uint32_t sec[9]) {
    if (at + 8 > size) return 0;
    uint32_t dir = pe_le32(b + at);
    if (dir < 64 || dir > 0x100000 || at + dir + 32 > size) return 0;
    for (int i = 0; i < 8; i++) {
        uint32_t o = pe_le32(b + at + dir + 4 * (uint32_t)i);
        if (o < 8 || o >= dir || (i && o < sec[i - 1] - at)) return 0;
        sec[i] = at + o;
    }
    sec[8] = at + dir;                                                  /* the mesh runs to the directory */
    return 1;
}

/* Parts the skeleton (the first EMR) doesn't link: RE2 gives every mesh part a joint (JOINT.C
 * PartsWork_set counts parts from the mesh), and parts past the EMR's links hang free until the
 * enemy's own code links them. G5 (EM36.C Em36_init) hangs parts 2 and 3 on part 0 and parts 4 to 6
 * on part 2; part 2 is where G's arms sit (EM37.C), so without these joints its arms have no seat
 * and those parts don't follow its body. Offsets are the source's units, as an EMR's. */
typedef struct { uint32_t em, part; int16_t parent; int32_t rel[3]; } LoosePart;
static const LoosePart k_loose_parts[] = {
    {0x36, 2, 0, {1800, 4500, 0}},    {0x36, 3, 0, {800, 500, 0}},
    {0x36, 4, 2, {1698, -1398, 0}},   {0x36, 5, 2, {1432, -2691, 1023}}, {0x36, 6, 2, {1430, -2284, -2078}},
};

/* Joints for `em`'s loose parts (above), so every part has one: the new bone count, or the old one
 * (nothing to add, or out of memory: the model is left as it was). */
static uint32_t link_loose_parts(PeImpModel *m, uint32_t em) {
    uint32_t bones = m->bones;
    for (size_t i = 0; i < sizeof k_loose_parts / sizeof *k_loose_parts; i++)
        if (k_loose_parts[i].em == em && k_loose_parts[i].part >= bones && k_loose_parts[i].part < m->parts)
            bones = k_loose_parts[i].part + 1 > bones ? k_loose_parts[i].part + 1 : bones;
    if (bones == m->bones) return bones;
    int16_t *parent = malloc(bones * sizeof *parent);
    int32_t (*rel)[3] = calloc(bones, sizeof *rel), (*pos)[3] = calloc(bones, sizeof *pos);
    if (!parent || !rel || !pos) { free(parent), free(rel), free(pos); return m->bones; }
    for (uint32_t b = 0; b < bones; b++) parent[b] = b < m->bones ? m->parent[b] : 0;   /* unlisted: on the root */
    memcpy(rel, m->rel, m->bones * sizeof *rel);
    for (size_t i = 0; i < sizeof k_loose_parts / sizeof *k_loose_parts; i++) {
        const LoosePart *l = &k_loose_parts[i];
        if (l->em != em || l->part < m->bones || l->part >= bones || l->parent < 0 || (uint32_t)l->parent >= l->part) continue;
        parent[l->part] = l->parent;
        memcpy(rel[l->part], l->rel, sizeof rel[l->part]);
    }
    for (uint32_t b = 0; b < bones; b++)
        for (int c = 0; c < 3; c++) pos[b][c] = (parent[b] >= 0 ? pos[parent[b]][c] : 0) + rel[b][c];
    free(m->parent), free(m->rel), free(m->pos);
    m->parent = parent, m->rel = rel, m->pos = pos, m->bones = bones;
    return bones;
}

/* `a` widened to `bones` bones: the added ones keep their rest angles (0) in every frame, as the
 * enemy's code, not its moves, turns them. 0, or -1 (out of memory: `a` unchanged). */
static int widen_moves(PeImpAnimation *a, uint32_t bones) {
    if (!a || a->bones >= bones) return 0;
    const size_t was = 3 + 3 * (size_t)a->bones, now = 3 + 3 * (size_t)bones;
    for (uint32_t i = 0; i < a->moves; i++) {
        PeImpMove *mv = &a->move[i];
        if (!mv->frames) continue;
        int16_t *data = calloc((size_t)mv->frames * now, sizeof *data);
        if (!data) return -1;
        for (uint32_t f = 0; f < mv->frames; f++) memcpy(data + f * now, mv->data + f * was, was * sizeof *data);
        free(mv->data);
        mv->data = data;
    }
    a->bones = bones;
    return 0;
}

/* Frames an enemy's own code tests for a blow landing: RE2 keeps these marks in the high bits of each
 * frame's word in a move's EDD, which the enemy's routine reads as it plays (`pNow_seq`); each kind
 * gives its own bits their meaning. These are the moves whose landing RE-Play's battle tests on the
 * marked frames (PeBlow.marked): G's first form's catch (EM30, own move 6, its hand on frames with
 * 0x30000), the second form's grab (EM31, own move 5, 0x30000) and the fourth form's claws (EM34, own
 * moves 3 and 4, 0x10000). Numbers only; the code that reads them is the game's. */
typedef struct { uint32_t em; uint32_t move, mask; } BlowMarks;
static const BlowMarks k_blow_marks[] = {
    {0x30, 6, 0x30000}, {0x31, 5, 0x30000}, {0x34, 3, 0x10000}, {0x34, 4, 0x10000},
};

/* PE_IMP_EVENT_HIT on the frames of own-set moves that `em`'s code tests for a blow (k_blow_marks) */
static void mark_blows(const uint8_t *b, uint32_t size, uint32_t edd, PeImpAnimation *a, uint32_t em) {
    for (size_t i = 0; a && i < sizeof k_blow_marks / sizeof *k_blow_marks; i++) {
        const BlowMarks *k = &k_blow_marks[i];
        if (k->em != em || k->move >= a->moves || (uint64_t)edd + 4 * k->move + 4 > size) continue;
        PeImpMove *m = &a->move[k->move];
        const uint32_t frames = pe_le16(b + edd + 4 * k->move), at = edd + pe_le16(b + edd + 4 * k->move + 2);
        if (!m->event || frames != m->frames || (uint64_t)at + 4ull * frames > size) continue;
        for (uint32_t f = 0; f < frames; f++)
            if (pe_le32(b + at + 4 * f) & k->mask) m->event[f] |= PE_IMP_EVENT_HIT;
    }
}

/* set s's moves (0 own, 1 sub bank 0, 2 sub bank 1), else NULL (empty, or not `bones` bones); the own
 * set's blows marked for enemy `em` (0: not known) */
static PeImpAnimation *set_moves(const uint8_t *b, uint32_t size, const uint32_t sec[9], uint32_t bones, int s,
                                 uint32_t em) {
    uint32_t edd = sec[1 + 2 * s], emr = sec[2 + 2 * s], next = sec[3 + 2 * s];
    if (emr - edd < 4 || next - emr < 8) return NULL;                   /* an empty set */
    PeImpAnimation *a = re2_moves(b, size, emr, edd, emr, next);
    if (a && a->bones != bones) pe_imp_animation_free(a), free(a), a = NULL;
    if (a && s == 0 && em) mark_blows(b, size, edd, a, em);
    return a;
}

/* the three sets' moves, back to back */
static PeImpAnimation *moves(const uint8_t *b, uint32_t size, const uint32_t sec[9], uint32_t bones, uint32_t em) {
    PeImpAnimation *set[3] = {0};
    uint32_t total = 0;
    for (int s = 0; s < 3; s++) {
        set[s] = set_moves(b, size, sec, bones, s, em);
        if (set[s]) total += set[s]->moves;
    }
    PeImpAnimation *a = total && total <= PE_IMP_ANIM_MOVES_MAX ? calloc(1, sizeof *a) : NULL;
    if (a && !(a->move = calloc(total, sizeof *a->move))) free(a), a = NULL;
    if (a) a->bones = bones, a->fps = 30;
    for (int s = 0; s < 3; s++) {
        if (!set[s]) continue;
        for (uint32_t m = 0; a && m < set[s]->moves; m++) a->move[a->moves++] = set[s]->move[m];
        if (a) free(set[s]->move), set[s]->move = NULL, set[s]->moves = 0;     /* moved into a */
        pe_imp_animation_free(set[s]);
        free(set[s]);
    }
    return a;
}

#define TABLE_ROWS 0x70
static int is_record(const uint8_t *exe, uint32_t exe_size, uint64_t at, uint32_t t, uint32_t e) {
    return at + 32 <= exe_size && pe_le32(exe + at + 16) == t && pe_le32(exe + at + 24) == e && pe_le32(exe + at + 20) && pe_le32(exe + at + 28);
}

/* the archive's table in the executable: of the places the first pair's record sits (the executable
 * holds a table per archive, and the archives share their first enemies), the one where the most of
 * the archive's pairs (TIM sector t[i], EMD sector e[i]) have their record, 32 bytes a row; -1 if none */
static int64_t find_table(const uint8_t *exe, uint32_t exe_size, const uint32_t *t, const uint32_t *e, uint32_t pairs) {
    int64_t best = -1;
    uint32_t best_score = 0;
    for (uint32_t c = 0; pairs && c + 32 <= exe_size; c += 4) {
        if (!is_record(exe, exe_size, c, t[0], e[0])) continue;
        uint32_t score = 0;
        for (uint32_t i = 0; i < pairs; i++)
            for (uint32_t j = 0; j < TABLE_ROWS; j++)
                if (is_record(exe, exe_size, (uint64_t)c + 32 * j, t[i], e[i])) { score++; break; }
        if (score > best_score) best_score = score, best = c;
    }
    return best;
}

/* "<disc>/SLUS_004.21": the disc's executable, at its root */
static int find_exe(PeImpDisc *d, const char *path) {
    (void)path;
    for (int i = 0; i < pe_imp_disc_files(d); i++) {
        const char *f = pe_imp_disc_name(d, i);
        if (!strchr(f, '/') && (!strncmp(f, "SLUS_", 5) || !strncmp(f, "SCUS_", 5) || !strncmp(f, "SLES_", 5) || !strncmp(f, "SLPS_", 5)))
            return i;
    }
    return -1;
}

static int read_ems(const uint8_t *data, uint32_t size, const uint8_t *exe, uint32_t exe_size, const char *path,
                    PeImpSink *sink, char *why, size_t n) {
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    char stem[16] = "";
    size_t k = 0;
    for (const char *c = base; *c && *c != '.' && k + 1 < sizeof stem; c++) stem[k++] = (char)(*c >= 'A' && *c <= 'Z' ? *c + 32 : *c);
    stem[k] = 0;
    int main_archive = !strcmp(stem, "cdemd0") || !strcmp(stem, "cdemd1");
    int64_t table = -1;                                                 /* row 0: enemy 0x10 */
    uint32_t tim = 0, made = 0;
    if (exe) {                                                          /* the pairs first, to find the table */
        uint32_t pt[128], pe2[128], np = 0, last = 0;
        int seen = 0;
        for (uint32_t at = 0; at + 64 <= size && np < 128; at += 2048) {
            uint32_t sec[9];
            if (is_tim8(data + at, size - at)) { last = at, seen = 1; continue; }
            if (seen && emd_at(data, size, at, sec)) pt[np] = last / 2048, pe2[np] = at / 2048, np++, seen = 0;
        }
        table = find_table(exe, exe_size, pt, pe2, np);
    }
    int have_tim = 0;
    for (uint32_t at = 0; at + 64 <= size; at += 2048) {
        uint32_t sec[9];
        if (is_tim8(data + at, size - at)) { tim = at, have_tim = 1; continue; }
        if (!have_tim || !emd_at(data, size, at, sec)) continue;
        have_tim = 0;                                                   /* each TIM goes with the EMD after it */
        PeImpModel *m = calloc(1, sizeof *m);
        if (!m) { snprintf(why, n, "out of memory"); return -1; }
        char quiet[160], id[40], mid[PE_IMP_ID_MAX], name[48], alias[48] = "";
        if (re2_skeleton_mesh(data, size, sec[2], sec[7], tim, m, quiet, sizeof quiet)) { free(m); continue; }
        const uint32_t bones = m->bones;                                /* m is the sink's once emitted: an index-only scan frees it there */
        uint32_t em = 0;
        for (uint32_t j = 0; table >= 0 && !em && j < TABLE_ROWS; j++)
            if (is_record(exe, exe_size, (uint64_t)table + 32 * j, tim / 2048, at / 2048)) em = 0x10 + j;
        PeImpAnimation *a = moves(data, size, sec, bones, em);
        if (em && main_archive) {
            snprintf(id, sizeof id, "enemy/em%02x", em);
            snprintf(name, sizeof name, "EM%02X", em);
            snprintf(alias, sizeof alias, "%s-%s", id, stem);
        } else if (em) {                                                /* another archive's version of it */
            snprintf(id, sizeof id, "enemy/em%02x-%s", em, stem);
            snprintf(name, sizeof name, "EM%02X (%s)", em, stem);
        } else {
            snprintf(id, sizeof id, "enemy/%s-%u", stem, (unsigned)made);
            snprintf(name, sizeof name, "%s enemy %u", stem, (unsigned)made);
        }
        made++;
        const uint32_t skeleton = bones, joints = em ? link_loose_parts(m, em) : bones;
        if (widen_moves(a, joints)) { pe_imp_animation_free(a), free(a), a = NULL; }
        if (pe_imp_emit(sink, PE_IMP_MODEL, id, name, m)) {
            if (a) pe_imp_animation_free(a), free(a);
            snprintf(why, n, "could not catalog %s", id);
            return -1;
        }
        if (alias[0] && pe_imp_emit_alias(sink, alias, name)) {
            if (a) pe_imp_animation_free(a), free(a);
            snprintf(why, n, "could not catalog %s", alias);
            return -1;
        }
        if (!a) continue;
        snprintf(mid, sizeof mid, "%s/moves", id);
        strncat(name, " moves", sizeof name - strlen(name) - 1);
        if (pe_imp_emit(sink, PE_IMP_ANIMATION, mid, name, a)) { snprintf(why, n, "could not catalog %s", mid); return -1; }
        if (alias[0]) {
            snprintf(mid, sizeof mid, "%s/moves", alias);
            if (pe_imp_emit_alias(sink, mid, name)) { snprintf(why, n, "could not catalog %s", mid); return -1; }
        }
        static const char *const k_set[3] = {"own", "sub0", "sub1"};
        for (int s = 0; s < 3; s++) {
            PeImpAnimation *one = set_moves(data, size, sec, skeleton, s, em);
            if (one && widen_moves(one, joints)) { pe_imp_animation_free(one), free(one), one = NULL; }
            if (!one) continue;
            char set_name[64];
            snprintf(mid, sizeof mid, "%s/%s", id, k_set[s]);
            snprintf(set_name, sizeof set_name, "%.40s (%s)", name, k_set[s]);
            if (pe_imp_emit(sink, PE_IMP_ANIMATION, mid, set_name, one)) { snprintf(why, n, "could not catalog %s", mid); return -1; }
            if (alias[0]) {
                snprintf(mid, sizeof mid, "%s/%s", alias, k_set[s]);
                if (pe_imp_emit_alias(sink, mid, set_name)) { snprintf(why, n, "could not catalog %s", mid); return -1; }
            }
        }
    }
    return 0;
}

const PeImpReader g_re2_emd_ps1 = {
    .api = {PE_IMP_API_VERSION, sizeof(PeImpReader)},
    .game = "re2", .platform = "ps1", .format = "ems",
    .version = 7, .produces = PE_IMP_MODEL | PE_IMP_ANIMATION, .match = "PL?/PLD/CDEMD?.EMS",   /* 5: sets apart; 6: scans number them as loads do; 7: loose parts' joints */
    .tags = "enemy", .read_pair = read_ems, .find_companion = find_exe
};


/* BioRand (biohazard-utils' emdui, MIT, Ted John): a weapon file's first mesh part replaces the
 * player model's part 11 (the right hand, here in RE2's part order), and its 56 x 32 picture goes into
 * page 1 of the player's texture at (72, 224), each colour the nearest in palette row 1 (TimExtensions
 * .WithWeaponTexture). */
static int weapon_texture(PeImpModel *m, const uint8_t *t, uint32_t size) {
    if (size < 20 || pe_le32(t) != 0x10 || (pe_le32(t + 4) & 3) != 1 || !(pe_le32(t + 4) & 8) || pe_le16(t + 16) != 256) return -1;
    uint32_t ln = pe_le32(t + 8);
    if (ln < 12 + 512 || 8ull + ln + 12 > size) return -1;
    const uint8_t *img = t + 8 + ln;
    uint32_t w = 2u * pe_le16(img + 8), h = pe_le16(img + 10);
    if (w != 56 || h != 32 || 8ull + ln + 12 + (uint64_t)w * h > size) return -1;
    if (m->w < 256 || m->h < 256 || m->pal_rows < 2) return -1;
    int16_t best[256];
    for (int i = 0; i < 256; i++) best[i] = -1;
    for (uint32_t y = 0; y < h; y++)
        for (uint32_t x = 0; x < w; x++) {
            unsigned idx = img[12 + y * w + x];
            if (best[idx] < 0) {
                unsigned c = pe_le16(t + 20 + 2 * idx);
                long bd = -1;
                for (int k = 0; k < 256; k++) {
                    unsigned p = m->pal[1][k];
                    if ((p == 0) != (c == 0)) continue;                     /* see-through stays see-through */
                    long dr = (long)(c & 31) - (long)(p & 31), dg = (long)(c >> 5 & 31) - (long)(p >> 5 & 31),
                         db = (long)(c >> 10 & 31) - (long)(p >> 10 & 31), dist = dr * dr + dg * dg + db * db;
                    if (bd < 0 || dist < bd) bd = dist, best[idx] = (int16_t)k;
                }
                if (best[idx] < 0) best[idx] = 0;
            }
            m->image[(size_t)(224 + y) * m->w + 128 + 72 + x] = (uint8_t)best[idx];
        }
    return 0;
}

/* m's part `to` takes w's part 0 (its faces move over) */
static void swap_hand(PeImpModel *m, uint32_t to, PeImpModel *w) {
    free(m->part[to].tri), free(m->part[to].quad);
    m->part[to].tri = w->part[0].tri, m->part[to].tris = w->part[0].tris;
    m->part[to].quad = w->part[0].quad, m->part[to].quads = w->part[0].quads;
    w->part[0].tri = w->part[0].quad = NULL, w->part[0].tris = w->part[0].quads = 0;
}

/* "<dir>/PLxxWyy.PLW" -> "<dir>/PLxx.PLD" */
static int find_pld(PeImpDisc *d, const char *path) {
    char p[PE_IMP_PATH_MAX];
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    const char *w = base + 4;                                           /* "PLxx" then 'W' */
    if (strncmp(base, "PL", 2) || strlen(base) < 5 || *w != 'W' || (size_t)(w - path) + 5 > sizeof p) return -1;
    snprintf(p, sizeof p, "%.*s.PLD", (int)(w - path), path);
    return pe_imp_disc_find(d, p);
}

/* Players and weapons. PL?/PLD/PLxx.PLD and PLxxWyy.PLW share a layout: u32 directory offset; there
 * EDD, EMR, MD1, TIM offsets. A PLD's EDD/EMR are the player's moves ("player/pl00/moves", bones as
 * the model's). A PLW's are the player's moves with that weapon (aim, fire, reload), and the weapon
 * Model "weapon/pl00w02" is the player PLxx.PLD holding it: part 11 swapped for the PLW's first part,
 * the PLW's picture in the texture (above). Its moves play on it as they are. */
/* Weapon names: the item table's (pe_src_re2_items.c), whose numbers the PLW files use (PL00W00 to
 * W12 are items 0 to 0x12, as BioRand's per-weapon tables line up); 0 is the bare hand. */
static const char *const k_weapon[] = {
    "No weapon", "Knife", "Handgun Leon", "Handgun Claire", "Custom Handgun", "Magnum", "Custom Magnum",
    "Shotgun", "Custom Shotgun", "Grenade Launcher", "Grenade Launcher Flame", "Grenade Launcher Acid",
    "Bowgun", "Colt SAA", "Sparkshot", "SMG", "Flamethrower", "Rocket Launcher", "Gatling Gun"};
static const struct { unsigned pl; const char *who; } k_who[] = {
    {0x00, "Leon"}, {0x01, "Claire"}, {0x08, "Tank Top Leon"}, {0x09, "Flame Jacket Claire"},
    {0x0A, "Leather Jacket Leon"}, {0x0C, "HUNK"}, {0x0D, "Tofu"}, {0x0E, "Ada"}, {0x0F, "Sherry"}};

/* "PLxxWyy" -> "<weapon> (<who>)": yy is the weapon's item number, xx the player
 * (as the naming table names them); numbers past the tables keep their hex. */
static void weapon_name(const char *stem, char *out, size_t n) {
    char hex[3] = {0};
    unsigned pl = 0xFFu, w = 0xFFu;
    if (strlen(stem) == 7) {
        hex[0] = stem[2], hex[1] = stem[3], pl = (unsigned)strtoul(hex, NULL, 16);
        hex[0] = stem[5], hex[1] = stem[6], w = (unsigned)strtoul(hex, NULL, 16);
    }
    const char *who = NULL;
    for (size_t i = 0; i < sizeof k_who / sizeof k_who[0]; i++) if (k_who[i].pl == pl) who = k_who[i].who;
    char weapon[32], person[24];
    if (w < sizeof k_weapon / sizeof k_weapon[0]) snprintf(weapon, sizeof weapon, "%s", k_weapon[w]);
    else snprintf(weapon, sizeof weapon, "Weapon %02X", w);
    if (who) snprintf(person, sizeof person, "%s", who);
    else snprintf(person, sizeof person, "PL%02X", pl);
    snprintf(out, n, "%s (%s)", weapon, person);
}

static int emit_weapon(const uint8_t *data, uint32_t size, const uint8_t *pld, uint32_t pld_size, const char *path,
                       PeImpSink *sink, char *why, size_t n) {
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    char stem[16] = "", low[16] = "", id[48], name[48];
    size_t k = 0;
    for (const char *c = base; *c && *c != '.' && k + 1 < sizeof stem; c++, k++) stem[k] = *c, low[k] = (char)(*c >= 'A' && *c <= 'Z' ? *c + 32 : *c);
    stem[k] = low[k] = 0;
    int weapon = strchr(base, '.') && !strcmp(strchr(base, '.'), ".PLW");
    if (size < 8) return 0;
    uint32_t dir = pe_le32(data);
    if (dir < 16 || dir + 16 > size) return 0;
    uint32_t edd = pe_le32(data + dir), emr = pe_le32(data + dir + 4), md1 = pe_le32(data + dir + 8), tim = pe_le32(data + dir + 12);
    if (!(edd < emr && emr < md1 && md1 < tim && tim < dir)) return 0;
    PeImpAnimation *a = re2_moves(data, size, emr, edd, emr, md1);
    if (weapon && pld) {
        PeImpModel *m = calloc(1, sizeof *m), *w = calloc(1, sizeof *w);
        char quiet[160];
        int ok = m && w && !re2_pld_parse(pld, pld_size, m, quiet, sizeof quiet);
        int wok = ok && !re2_object_parse(data, size, md1, tim, w, quiet, sizeof quiet);
        if (wok && m->parts > 11 && w->parts >= 1 && !weapon_texture(m, data + tim, dir - tim)) {
            swap_hand(m, 11, w);
            pe_imp_model_free(w), free(w), w = NULL;
            snprintf(id, sizeof id, "weapon/%s", low);
            weapon_name(stem, name, sizeof name);
            if (pe_imp_emit(sink, PE_IMP_MODEL, id, name, m)) {
                if (a) pe_imp_animation_free(a), free(a);
                snprintf(why, n, "could not catalog %s", id);
                return -1;
            }
            m = NULL;
        }
        if (m) { if (ok) pe_imp_model_free(m); free(m); }
        if (w) { if (wok) pe_imp_model_free(w); free(w); }
    }
    if (!a) return 0;
    snprintf(id, sizeof id, "%s/%s/moves", weapon ? "weapon" : "player", low);
    snprintf(name, sizeof name, "%s moves", stem);
    if (pe_imp_emit(sink, PE_IMP_ANIMATION, id, name, a)) { snprintf(why, n, "could not catalog %s", id); return -1; }
    return 0;
}

static int read_player(const uint8_t *data, uint32_t size, const char *path, PeImpSink *sink, char *why, size_t n) {
    return emit_weapon(data, size, NULL, 0, path, sink, why, n);
}

static int read_weapon(const uint8_t *data, uint32_t size, const uint8_t *pld, uint32_t pld_size, const char *path,
                       PeImpSink *sink, char *why, size_t n) {
    return emit_weapon(data, size, pld, pld_size, path, sink, why, n);
}

const PeImpReader g_re2_player_moves_ps1 = {
    .api = {PE_IMP_API_VERSION, sizeof(PeImpReader)},
    .game = "re2", .platform = "ps1", .format = "pld-moves",
    .version = 1, .produces = PE_IMP_ANIMATION, .match = "PL?/PLD/PL??.PLD",
    .tags = "human player", .read = read_player, .path_key = 1
};

const PeImpReader g_re2_weapons_ps1 = {
    .api = {PE_IMP_API_VERSION, sizeof(PeImpReader)},
    .game = "re2", .platform = "ps1", .format = "plw",
    .version = 3, .produces = PE_IMP_MODEL | PE_IMP_ANIMATION, .match = "PL?/PLD/PL??W??.PLW",   /* 3: named */
    .tags = "weapon", .read_pair = read_weapon, .find_companion = find_pld
};

/* "weapon/plxxwyy": yy the weapon's number, 00 an empty hand and 01 the knife; the Model is a whole
 * person (above), the weapon and its hand in part 11. */
static int describe_weapon(const char *local_id, PeImpWeaponInfo *out) {
    if (strncmp(local_id, "weapon/", 7) || strlen(local_id) != 14 || strchr(local_id + 7, '/') || !strcmp(local_id + 12, "00")) return -1;
    out->uses = !strcmp(local_id + 12, "01") ? PE_IMP_WEAPON_MELEE : PE_IMP_WEAPON_GUN;
    out->part = 11;
    return 0;
}

const PeImpWeaponSource g_re2_weapon_source = {{PE_IMP_API_VERSION, sizeof(PeImpWeaponSource)}, "re2", describe_weapon};
