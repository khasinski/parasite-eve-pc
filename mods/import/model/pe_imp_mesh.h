#ifndef PE_IMP_MESH_H
#define PE_IMP_MESH_H
/* A person's own model as any 3D format holds it: full-colour pictures, smooth skin, joints with
 * names. It is the meeting point of custom model import (docs/CUSTOM_MODELS.md):
 *
 *   format readers   write one   pe_imp_gltf.c (.glb); another format is another reader, nothing else
 *   converters       read one    pe_imp_person.c makes a costume's Model (pe_imp.h) of it; a target that
 *                                draws full skinned models takes the mesh itself
 *
 * Neither side knows the other, and no game is named here. The frame is glTF's: right-handed, y up, any
 * unit. Everything is in the pose the file shows when opened, already skinned. */
#include <stddef.h>
#include <stdint.h>

#define PE_IMP_MESH_NAME 64
#define PE_IMP_MESH_TRIS_MAX (4u << 20)          /* what a reader holds; a converter has limits of its own */
#define PE_IMP_MESH_VERTS_MAX (8u << 20)
#define PE_IMP_MESH_JOINTS_MAX 1024
#define PE_IMP_PICTURE_SIDE_MAX 8192
#define PE_IMP_MESH_PIXELS_MAX (128u << 20)      /* of all a model's pictures together: 512 MB decoded */

typedef struct { uint32_t w, h; uint8_t *rgba; } PeImpPicture;        /* 8 bits a channel, sRGB, top row first */
typedef struct {
    char name[PE_IMP_MESH_NAME];
    int parent;                                  /* another joint, or -1 */
    double pos[3];
} PeImpMeshJoint;
typedef struct {
    float p[3], n[3], uv[2];                     /* uv: 0..1 over the picture, repeating past it; v down */
    uint16_t joint[4];
    float weight[4];                             /* sum 1; all 0 where the model has no joints */
} PeImpMeshVertex;
typedef struct { uint32_t v[3], material; } PeImpMeshTri;            /* counter-clockwise from its front */
typedef struct {
    float colour[3];                             /* sRGB 0..1: times the picture, or alone */
    int picture;                                 /* -1: none */
    int cutout;                                  /* texels with alpha under cutoff aren't drawn */
    float cutoff;
} PeImpMeshMaterial;
typedef struct {
    uint32_t joints, verts, tris, materials, pictures;
    PeImpMeshJoint *joint;
    PeImpMeshVertex *vert;
    PeImpMeshTri *tri;
    PeImpMeshMaterial *material;
    PeImpPicture *picture;
    uint32_t loose_tris;                         /* left out: not attached to the skeleton (a floor, a prop) */
} PeImpMesh;

void pe_imp_mesh_free(PeImpMesh *m);
/* Every index, weight and number in range: what a converter may rely on. 0, or -1 with a reason. */
int pe_imp_mesh_check(const PeImpMesh *m, char *why, size_t n);

/* ---- pictures ----
 * Decoding is by whoever is registered, the last one first, so a host can bring its own decoder for a
 * format (WebP) or replace the built-in one (PNG and JPEG). decode: 0 done (rgba malloc'd), 1 not a
 * format it knows, -1 broken with a reason. */
typedef int (*PeImpPictureDecode)(const uint8_t *data, size_t size, PeImpPicture *out, char *why, size_t n);
int pe_imp_add_picture_decoder(PeImpPictureDecode decode);             /* 0, or -1 (full) */
int pe_imp_picture_decode(const uint8_t *data, size_t size, PeImpPicture *out, char *why, size_t n);

#endif
