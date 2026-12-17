/* Resident Evil 1 moves from an EMR (key frames) and an EDD (moves): shared by the player model
 * reader (pe_src_re1_emd.c) and the room animations (pe_src_re1_anims.c), so it sits apart from
 * either. Layout from IntelOrca's biohazard-utils (Model/Emr.cs, Model/Edd1.cs; MIT, Ted John):
 *   EMR  u16 tree offset, u16 key frames offset, u16 bones, u16 key frame size. A key frame: s16
 *        x, y, z root offset, s16 x, y, z speed, then s16 x, y, z angles per bone.
 *   EDD  per move u16 frames, u16 offset (the first offset / 4 = the moves); a frame u32: low 12
 *        bits the key frame, the rest flags.
 * Per frame: the key frame's root offset and its angles (4096 = a full turn), 30 frames a second. */
#include <stdlib.h>

#include "pe_src_re1.h"
#include "pe_bytes.h"

PeImpAnimation *re1_moves(const uint8_t *rdt, uint32_t size, uint32_t emr, uint32_t edd) {
    if (!edd || emr + 8 > size || edd + 4 > size) return NULL;
    uint32_t kf = emr + pe_le16(rdt + emr + 2), bones = pe_le16(rdt + emr + 4), kf_size = pe_le16(rdt + emr + 6);
    if (!bones || bones > PE_IMP_MODEL_BONES_MAX || kf_size < 12 + 6 * bones || kf >= size) return NULL;
    uint32_t keys = (size - kf) / kf_size;                       /* bounded again by the frames below */
    if (edd > kf && (edd - kf) / kf_size < keys) keys = (edd - kf) / kf_size;
    uint32_t moves = pe_le16(rdt + edd + 2) / 4;
    if (!keys || !moves || moves > PE_IMP_ANIM_MOVES_MAX || edd + 4 * moves > size) return NULL;
    PeImpAnimation *a = calloc(1, sizeof *a);
    if (!a) return NULL;
    a->bones = bones, a->fps = 30, a->moves = moves;
    a->move = calloc(moves, sizeof *a->move);
    if (!a->move) { free(a); return NULL; }
    for (uint32_t mv = 0; mv < moves; mv++) {
        uint32_t frames = pe_le16(rdt + edd + 4 * mv), at = edd + pe_le16(rdt + edd + 4 * mv + 2);
        if (!frames || frames > PE_IMP_ANIM_FRAMES_MAX || at + 4ull * frames > size) continue;   /* left empty */
        PeImpMove *m = &a->move[mv];
        m->data = calloc((size_t)frames * (3 + 3 * bones), sizeof *m->data);
        m->event = calloc(frames, sizeof *m->event);
        if (!m->data || !m->event) { pe_imp_animation_free(a); free(a); return NULL; }
        m->frames = frames;
        for (uint32_t f = 0; f < frames; f++) {
            uint32_t key = pe_le32(rdt + at + 4 * f) & 0xFFF;
            if (key >= keys) key = keys - 1;
            const uint8_t *k = rdt + kf + key * kf_size;
            int16_t *out = m->data + (size_t)f * (3 + 3 * bones);
            out[0] = pe_le16s(k), out[1] = pe_le16s(k + 2), out[2] = pe_le16s(k + 4);
            for (uint32_t b = 0; b < 3 * bones; b++) out[3 + b] = pe_le16s(k + 12 + 2 * b);
        }
    }
    char quiet[120];
    if (pe_imp_animation_check(a, quiet, sizeof quiet)) { pe_imp_animation_free(a); free(a); return NULL; }
    return a;
}
