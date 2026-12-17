#ifndef PE_IMP_GLTF_H
#define PE_IMP_GLTF_H
/* glTF 2.0 in one binary file (.glb) into the neutral mesh. Everything must be inside the file: no
 * outside files are opened. Every offset, count and index is checked; what can't be read faithfully
 * (compressed geometry, an extension the file says is required) is refused by name. */
#include "pe_imp_mesh.h"

int pe_imp_gltf_read(const uint8_t *data, uint32_t size, PeImpMesh *out, char *why, size_t n);

#endif
