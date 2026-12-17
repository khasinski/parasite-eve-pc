/* Picture decoding for custom models (pe_imp_mesh.h): the registered decoders, and the built-in one
 * for PNG and JPEG (stb_image, public domain or MIT: third_party/). Files are outside input, so a
 * picture's size is checked from its header before anything is decoded. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_imp_mesh.h"

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_MAX_DIMENSIONS PE_IMP_PICTURE_SIDE_MAX
#if defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wunused-function"          /* to the end: GCC reports these there */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wsign-compare"
#endif
#include "third_party/stb_image.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#define DECODERS_MAX 8
static PeImpPictureDecode s_decoder[DECODERS_MAX];
static int s_decoders;

int pe_imp_add_picture_decoder(PeImpPictureDecode decode) {
    if (!decode) return -1;
    for (int i = 0; i < s_decoders; i++) if (s_decoder[i] == decode) return 0;
    if (s_decoders == DECODERS_MAX) return -1;
    s_decoder[s_decoders++] = decode;
    return 0;
}

static int builtin(const uint8_t *data, size_t size, PeImpPicture *out, char *why, size_t n) {
    int w = 0, h = 0, channels = 0;
    const int png = size > 8 && !memcmp(data, "\x89PNG\r\n\x1a\n", 8), jpeg = size > 3 && !memcmp(data, "\xff\xd8\xff", 3);
    if (!png && !jpeg) return 1;
    if (size > 0x7fffffff || !stbi_info_from_memory(data, (int)size, &w, &h, &channels)) {
        if (why && n) snprintf(why, n, "a picture is broken");
        return -1;
    }
    if (w <= 0 || h <= 0 || w > PE_IMP_PICTURE_SIDE_MAX || h > PE_IMP_PICTURE_SIDE_MAX) {
        if (why && n) snprintf(why, n, "a picture is %dx%d: the most is %d a side", w, h, PE_IMP_PICTURE_SIDE_MAX);
        return -1;
    }
    out->rgba = stbi_load_from_memory(data, (int)size, &w, &h, &channels, 4);      /* freed with free(): stb's own malloc */
    if (!out->rgba) {
        if (why && n) snprintf(why, n, "a picture could not be decoded: %s", stbi_failure_reason() ? stbi_failure_reason() : "broken");
        return -1;
    }
    out->w = (uint32_t)w, out->h = (uint32_t)h;
    return 0;
}

int pe_imp_picture_decode(const uint8_t *data, size_t size, PeImpPicture *out, char *why, size_t n) {
    memset(out, 0, sizeof *out);
    for (int i = s_decoders; i >= 0; i--) {
        const int rc = (i ? s_decoder[i - 1] : builtin)(data, size, out, why, n);
        if (rc <= 0) return rc;
    }
    if (why && n) snprintf(why, n, "a picture is neither PNG nor JPEG");
    return -1;
}
