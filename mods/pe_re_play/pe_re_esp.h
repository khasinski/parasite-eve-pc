/* RE2's effect sprites as the game runs them: ESP.C's pool of 96 effects (Esp_call*, Esp_kill*,
 * Esp_ctrl, Esp_move, Esp_pos, Esp_pos_matrix) and ESP_R.C's move routines Esp_00..Esp_5f, ported
 * from the decompilation (Bio2/prog) with the game's own fields, numbers and order. What the effects
 * need from the game around them comes through PeReEspHost: the effect data, a work's matrix, the
 * ground and water under a point, sounds and a flag. Hits on enemies and on the player (Pos_em_at_ck,
 * PL_Hit_em, Pos_pl_at_ck, Oba_ck_em_at) find nothing here, since the host runs its own battles; the
 * screen flashes of the Spark Shot (Fade_set) and the light flag are not kept. docs/RE_PLAY_ROADMAP.md. */
#ifndef PE_RE_ESP_H
#define PE_RE_ESP_H

#include <stdint.h>

enum { PE_RE_ESP_SLOTS = 96 };

/* SCE2.C Get_matrix's (work kind, work number): 0 GsIDMATRIX, 1 the player, 2 the partner, 3 enemy
 * no, 4 object no; with the 0x80 bit a part (kind & 0x1F) of the player (0x80), partner (0xA0) or
 * enemy no (0xC0). PE_RE_ESP_MAT_SLOT is effect slot no's own matrix (the routines' pESP->m).
 * pe_re_esp_mat normalizes it, so two that name the same matrix compare equal. */
enum { PE_RE_ESP_MAT_SLOT = 0x7F };
typedef struct {
    uint8_t kind, no;
} PeReEspMat;
PeReEspMat pe_re_esp_mat(unsigned kind, unsigned no);

/* A MATRIX: rotation in 4096ths, translation in room units. */
typedef struct {
    int16_t m[3][3];
    int32_t t[3];
} PeReEspMatrix;

/* An effect's data (ESP.C pEspdt[id], pEspmv[id]): its animation frames (SSEQUENCE, 8 bytes each),
 * its move tables, and the header's Clut and Tpage. `tag` is the host's, kept on the slot. */
typedef struct {
    const uint8_t *frames;
    uint32_t frame_count;
    const uint8_t *moves;
    uint32_t move_size;
    uint16_t clut, tpage, tag;
} PeReEspData;

typedef struct {
    void *ctx;
    /* effect `id`'s data for type `type` (its palette is type >> 3); 0, or -1 when it isn't loaded */
    int (*data)(void *ctx, unsigned id, unsigned type, PeReEspData *out);
    /* the matrix Get_matrix gives; 0, or -1 when that work isn't there */
    int (*matrix)(void *ctx, PeReEspMat mat, PeReEspMatrix *out);
    /* SCA.C Sca_get_ground: the ground's y under `pos` (y grows downward), and whether the point is
     * inside the ground (Ground_in_flg). Optional: no ground, never inside. */
    int32_t (*ground)(void *ctx, const int32_t pos[3], int *inside);
    /* Water_ck: the water's surface y at (x, z), 0 for none. Optional. */
    int32_t (*water)(void *ctx, int32_t x, int32_t z);
    /* SND.C Snd_se_stad(code, pos): bank code >> 24, sound (code >> 16) & 0xFF. Optional. */
    void (*sound)(void *ctx, uint32_t code, const int32_t pos[3]);
    /* a flag of `group` (SCE1.C Flg_addr), as Flg_ck reads it. Optional: off. */
    int (*flag)(void *ctx, unsigned group, unsigned bit);
    /* G.Player.Type, and the y of the player's head (Pos_y + Atd[0].Ofs_y). Optional: 0, 0. */
    void (*player)(void *ctx, unsigned *type, int32_t *head_y);
} PeReEspHost;

/* ESP.H ESP_WORK. Free4 and Free5 together are the ground y some routines keep (ESP_GROUND_Y). */
typedef struct {
    uint8_t Routine0, Routine1, Free0, Free1;
    uint16_t Transx, Transy;
    int8_t Add_x, Add_y, Add_z;
    uint8_t Free2;
    int16_t Speed_x, Speed_y, Speed_z;
    uint16_t Free3, Free4, Free5;
    uint16_t Be_flg;
    uint8_t Wk_no;
    int8_t Padd0;
    uint8_t Id, Id2, Type, Mov_cnt, Anm_time, Anm_cnt;
    int16_t DirY;
    int16_t Mov_x, Mov_y, Mov_z;
    uint16_t Tpage;
    int16_t Hot_x, Hot_y, Hot_z;
    uint16_t Clut;
    int16_t Pos_x, Pos_y, Pos_z;
    uint16_t Mag;
    int16_t Old_x, Old_y, Old_z;
    int16_t Padd1;
    int16_t Cdir_x, Cdir_y, Cdir_z;
    int16_t Padd2;
    int16_t m[3][3];
    int32_t t[3];
    PeReEspMat pMat;
    /* the data the pointers pAnmseq and pMoveseq point into, and pMoveseq as a byte offset */
    const uint8_t *anm, *moves;
    uint32_t anm_count, move_size, pMoveseq;
    uint16_t tag;
} PeReEspWork;

typedef struct {
    PeReEspWork slot[PE_RE_ESP_SLOTS];      /* ESP.C Esp[96] */
    uint16_t random;                       /* G.Random as EM_SUB.C Rnd steps it */
} PeReEspPool;

/* Be_flg: 0x8000 runs, 0x4000 starts next frame (Esp_call3*), 0x2000 drawn, 0x1000 semi-transparent,
 * 0x800 follows its matrix, 0x400 Hot and Mov turned by the matrix alone, 0x200 flat in the scene,
 * 2 moves by Speed and Add, 1 animates. Shown when (Be_flg & 0xA000) == 0xA000 (TRANS.C). */
enum { PE_RE_ESP_RUN = 0x8000, PE_RE_ESP_SHOWN = 0xA000, PE_RE_ESP_FLAT = 0x200, PE_RE_ESP_HALF = 0x1000 };

/* Esp_call, Esp_call2 (tagged with an Id2), Esp_call3 (starts in Esp_move's second pass), Esp_call3D
 * (with Cdir) and Esp_call3D2. `dir` is DirY, except for call2 and 3D2, where it is
 * (dir_y << 16) | Id2 as the game passes it. */
enum { PE_RE_ESP_CALL, PE_RE_ESP_CALL2, PE_RE_ESP_CALL3, PE_RE_ESP_CALL3D, PE_RE_ESP_CALL3D2 };

void pe_re_esp_init(PeReEspPool *pool);
/* EM_SUB.C Rnd on the pool's G.Random, for a host that calls an effect as the game's own code does */
unsigned pe_re_esp_rnd(PeReEspPool *pool);
/* The parent's slot; 0xFF when the data or matrix is missing or the pool is full, 0xFE when it ran
 * out while placing the children (the parent and the children placed stay). */
unsigned pe_re_esp_call(PeReEspPool *pool, const PeReEspHost *host, int variant, uint32_t bit, uint32_t dir,
                        PeReEspMat mat, const int16_t svec[3], const int16_t dsv[3]);
/* Esp_kill (mat NULL: any matrix), Esp_kill2, Esp_kill_all, Esp_ctrl, Sce_espr_task's kill by matrix */
void pe_re_esp_kill(PeReEspPool *pool, unsigned id, unsigned type, const PeReEspMat *mat);
void pe_re_esp_kill2(PeReEspPool *pool, unsigned id2);
void pe_re_esp_kill_all(PeReEspPool *pool);
void pe_re_esp_ctrl(PeReEspPool *pool, unsigned id, unsigned type, unsigned routine, const PeReEspMat *mat);
void pe_re_esp_kill_on(PeReEspPool *pool, PeReEspMat mat);
/* Esp_move: one game frame (1/30 s). `paused` is Stop_flg's 0x10000000 (only some ids run). */
void pe_re_esp_move(PeReEspPool *pool, const PeReEspHost *host, int paused);
/* Whether slot i is drawn this frame (Be_flg & 0xA000 == 0xA000 and its frame has sprites). */
int pe_re_esp_shown(const PeReEspPool *pool, unsigned i);

#endif
