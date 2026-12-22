/* Resident Evil 2 moves from an EMR (key frames) and an EDD (moves): shared by the enemy and player
 * model readers (pe_src_re2_emd.c) and the room animations (pe_src_re2_rbj.c), so it sits apart
 * from either. Layout from IntelOrca's biohazard-utils (Model/Edd1.cs, Model/Emr.cs; MIT, Ted John):
 *   EMR  u16 tree offset, u16 key frames offset, u16 bones, u16 key frame size. A key frame: s16
 *        x, y, z root offset, s16 x, y, z speed, then 12-bit angles x, y, z per bone, two bones in
 *        9 bytes (as RE3's, see pe_src_re3_emd.c).
 *   EDD  per move u16 frames, u16 offset (the first offset / 4 = the moves); a frame u32: low 12
 *        bits the key frame, the rest flags.
 * Per frame: the key frame's root offset and its angles (4096 = a full turn, as -2048..2047), and its
 * speed as the move's travel (EM_SUB.C Spd_get reads the same three words). */
#include <stdlib.h>

#include "pe_src_re2.h"

static uint32_t le16(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8; }
static uint32_t le32(const uint8_t *p) { return le16(p) | le16(p + 2) << 16; }
static int16_t s16(const uint8_t *p) { uint32_t v = le16(p); return (int16_t)(v < 0x8000 ? (int)v : (int)v - 0x10000); }
static int16_t angle(unsigned a) { return (int16_t)(a < 2048 ? (int)a : (int)a - 4096); }

/* one RBJ animation (EMR at emr, EDD from edd to end, offsets inside rdt) as an Animation */
PeImpAnimation *re2_moves(const uint8_t *rdt, uint32_t size, uint32_t emr, uint32_t edd, uint32_t end, uint32_t kf_end) {
    if (size < 8 || emr > size - 8 || end > size || end < 4 || edd > end - 4 || kf_end > size) return NULL;
    uint32_t kf = emr + le16(rdt + emr + 2), bones = le16(rdt + emr + 4), kf_size = le16(rdt + emr + 6);
    if (!bones || bones > PE_IMP_MODEL_BONES_MAX || kf_size < 12 + (bones * 9 + 1) / 2 || kf > size) return NULL;
    uint32_t keys = (kf_end > kf ? kf_end - kf : 0) / kf_size;
    uint32_t moves = le16(rdt + edd + 2) / 4;
    if (!keys || !moves || moves > PE_IMP_ANIM_MOVES_MAX || 4 * moves > end - edd) return NULL;
    PeImpAnimation *a = calloc(1, sizeof *a);
    if (!a) return NULL;
    a->bones = bones, a->fps = 30, a->moves = moves;
    a->move = calloc(moves, sizeof *a->move);
    if (!a->move) { free(a); return NULL; }
    uint64_t bytes = 0;
    for (uint32_t mv = 0; mv < moves; mv++) {
        uint32_t frames = le16(rdt + edd + 4 * mv), at = edd + le16(rdt + edd + 4 * mv + 2);
        if (!frames || frames > PE_IMP_ANIM_FRAMES_MAX || at + 4ull * frames > end) continue;   /* left empty */
        bytes += frames * (2ull * (3 + 3 * bones) + 8);              /* moves can share frames: bound what they unpack to */
        if (bytes > PE_IMP_FILE_MAX) { pe_imp_animation_free(a); free(a); return NULL; }
        PeImpMove *m = &a->move[mv];
        m->data = calloc((size_t)frames * (3 + 3 * bones), sizeof *m->data);
        m->event = calloc(frames, sizeof *m->event);
        m->speed = calloc((size_t)frames * 3, sizeof *m->speed);
        if (!m->data || !m->event || !m->speed) { pe_imp_animation_free(a); free(a); return NULL; }
        m->frames = frames;
        for (uint32_t f = 0; f < frames; f++) {
            uint32_t key = le32(rdt + at + 4 * f) & 0xFFF;
            if (key >= keys) key = keys - 1;
            const uint8_t *k = rdt + kf + key * kf_size;
            int16_t *out = m->data + (size_t)f * (3 + 3 * bones);
            out[0] = s16(k), out[1] = s16(k + 2), out[2] = s16(k + 4);
            m->speed[3 * f] = s16(k + 6), m->speed[3 * f + 1] = s16(k + 8), m->speed[3 * f + 2] = s16(k + 10);
            for (uint32_t b = 0; b < bones; b++) {
                const uint8_t *p = k + 12 + (b >> 1) * 9;
                unsigned x, y, z;
                if (!(b & 1)) x = p[0] | (p[1] & 15u) << 8, y = p[1] >> 4 | (unsigned)p[2] << 4, z = p[3] | (p[4] & 15u) << 8;
                else x = p[4] >> 4 | (unsigned)p[5] << 4, y = p[6] | (p[7] & 15u) << 8, z = p[7] >> 4 | (unsigned)p[8] << 4;
                out[3 + 3 * b] = angle(x), out[4 + 3 * b] = angle(y), out[5 + 3 * b] = angle(z);
            }
        }
    }
    char quiet[120];
    if (pe_imp_animation_check(a, quiet, sizeof quiet)) { pe_imp_animation_free(a); free(a); return NULL; }
    return a;
}
