/* Golden RE-Play save images, v1 to v7. Written by tools/re_play_save_fixtures.py from the layout
 * in pe_re_save.h; frozen: add a new version's image, never change these. Each image is the
 * non-zero runs of a save that size; everything else is zero. */
#ifndef PE_RE_SAVE_FIXTURES_H
#define PE_RE_SAVE_FIXTURES_H
#include <stdint.h>

typedef struct { unsigned at, n; const uint8_t *bytes; } PeReSaveRun;
typedef struct { unsigned version, size, nruns; const PeReSaveRun *runs; } PeReSaveFixture;

static const uint8_t pe_re_save_v1_0[] = {0x02, 0x01, 0x01, 0x03, 0x05, 0x04, 0xD2, 0x24, 0xC7, 0xCF, 0xFF, 0xFF, 0xA0, 0x5B, 0x00, 0x00, 0x01};
static const uint8_t pe_re_save_v1_1[] = {0x80, 0x13, 0x00, 0x0F, 0x00, 0x2F, 0x00, 0x01, 0x00, 0x40, 0x00, 0x02};
static const uint8_t pe_re_save_v1_2[] = {0xA5};
static const uint8_t pe_re_save_v1_3[] = {0x02};
static const uint8_t pe_re_save_v1_4[] = {0x5A, 0x11};
static const uint8_t pe_re_save_v1_5[] = {0x22};
static const PeReSaveRun pe_re_save_v1_runs[] = {
    {0, 17, pe_re_save_v1_0},
    {47, 12, pe_re_save_v1_1},
    {304, 1, pe_re_save_v1_2},
    {336, 1, pe_re_save_v1_3},
    {623, 2, pe_re_save_v1_4},
    {1039, 1, pe_re_save_v1_5},
};

static const uint8_t pe_re_save_v2_0[] = {0x02, 0x01, 0x01, 0x03, 0x05, 0x04, 0xD2, 0x24, 0xC7, 0xCF, 0xFF, 0xFF, 0xA0, 0x5B, 0x00, 0x00, 0x01};
static const uint8_t pe_re_save_v2_1[] = {0x80, 0x13, 0x00, 0x0F, 0x00, 0x2F, 0x00, 0x01, 0x00, 0x40, 0x00, 0x02};
static const uint8_t pe_re_save_v2_2[] = {0xA5};
static const uint8_t pe_re_save_v2_3[] = {0x02};
static const uint8_t pe_re_save_v2_4[] = {0x5A, 0x11};
static const uint8_t pe_re_save_v2_5[] = {0x22, 0x20, 0x00, 0x05, 0x00, 0x31, 0x00, 0x01};
static const uint8_t pe_re_save_v2_6[] = {0xFE, 0xFF};
static const uint8_t pe_re_save_v2_7[] = {0x4D};
static const uint8_t pe_re_save_v2_8[] = {0x34, 0x12};
static const PeReSaveRun pe_re_save_v2_runs[] = {
    {0, 17, pe_re_save_v2_0},
    {47, 12, pe_re_save_v2_1},
    {304, 1, pe_re_save_v2_2},
    {336, 1, pe_re_save_v2_3},
    {623, 2, pe_re_save_v2_4},
    {1039, 8, pe_re_save_v2_5},
    {1296, 2, pe_re_save_v2_6},
    {1328, 1, pe_re_save_v2_7},
    {1806, 2, pe_re_save_v2_8},
};

static const uint8_t pe_re_save_v3_0[] = {0x02, 0x01, 0x01, 0x03, 0x05, 0x04, 0xD2, 0x24, 0xC7, 0xCF, 0xFF, 0xFF, 0xA0, 0x5B, 0x00, 0x00, 0x01};
static const uint8_t pe_re_save_v3_1[] = {0x80, 0x13, 0x00, 0x0F, 0x00, 0x2F, 0x00, 0x01, 0x00, 0x40, 0x00, 0x02};
static const uint8_t pe_re_save_v3_2[] = {0xA5};
static const uint8_t pe_re_save_v3_3[] = {0x02};
static const uint8_t pe_re_save_v3_4[] = {0x5A, 0x11};
static const uint8_t pe_re_save_v3_5[] = {0x22, 0x20, 0x00, 0x05, 0x00, 0x31, 0x00, 0x01};
static const uint8_t pe_re_save_v3_6[] = {0xFE, 0xFF};
static const uint8_t pe_re_save_v3_7[] = {0x4D};
static const uint8_t pe_re_save_v3_8[] = {0x34, 0x12, 0x02, 0x00, 0x02, 0x00, 0x0D, 0x00, 0x14, 0x00, 0x09, 0x00, 0x04, 0x00, 0x19, 0x00, 0x12, 0x00, 0xFF};
static const PeReSaveRun pe_re_save_v3_runs[] = {
    {0, 17, pe_re_save_v3_0},
    {47, 12, pe_re_save_v3_1},
    {304, 1, pe_re_save_v3_2},
    {336, 1, pe_re_save_v3_3},
    {623, 2, pe_re_save_v3_4},
    {1039, 8, pe_re_save_v3_5},
    {1296, 2, pe_re_save_v3_6},
    {1328, 1, pe_re_save_v3_7},
    {1806, 19, pe_re_save_v3_8},
};

static const uint8_t pe_re_save_v4_0[] = {0x02, 0x01, 0x01, 0x03, 0x05, 0x04, 0xD2, 0x24, 0xC7, 0xCF, 0xFF, 0xFF, 0xA0, 0x5B, 0x00, 0x00, 0x01};
static const uint8_t pe_re_save_v4_1[] = {0x80, 0x13, 0x00, 0x0F, 0x00, 0x2F, 0x00, 0x01, 0x00, 0x40, 0x00, 0x02};
static const uint8_t pe_re_save_v4_2[] = {0xA5};
static const uint8_t pe_re_save_v4_3[] = {0x02};
static const uint8_t pe_re_save_v4_4[] = {0x5A, 0x11};
static const uint8_t pe_re_save_v4_5[] = {0x22, 0x20, 0x00, 0x05, 0x00, 0x31, 0x00, 0x01};
static const uint8_t pe_re_save_v4_6[] = {0xFE, 0xFF};
static const uint8_t pe_re_save_v4_7[] = {0x4D};
static const uint8_t pe_re_save_v4_8[] = {0x34, 0x12, 0x02, 0x00, 0x02, 0x00, 0x0D, 0x00, 0x14, 0x00, 0x09, 0x00, 0x04, 0x00, 0x19, 0x00, 0x12, 0x00, 0xFF};
static const uint8_t pe_re_save_v4_9[] = {0x07, 0x00, 0x02, 0x01};
static const PeReSaveRun pe_re_save_v4_runs[] = {
    {0, 17, pe_re_save_v4_0},
    {47, 12, pe_re_save_v4_1},
    {304, 1, pe_re_save_v4_2},
    {336, 1, pe_re_save_v4_3},
    {623, 2, pe_re_save_v4_4},
    {1039, 8, pe_re_save_v4_5},
    {1296, 2, pe_re_save_v4_6},
    {1328, 1, pe_re_save_v4_7},
    {1806, 19, pe_re_save_v4_8},
    {1954, 4, pe_re_save_v4_9},
};

static const uint8_t pe_re_save_v5_0[] = {0x02, 0x01, 0x01, 0x03, 0x05, 0x04, 0xD2, 0x24, 0xC7, 0xCF, 0xFF, 0xFF, 0xA0, 0x5B, 0x00, 0x00, 0x01};
static const uint8_t pe_re_save_v5_1[] = {0x80, 0x13, 0x00, 0x0F, 0x00, 0x2F, 0x00, 0x01, 0x00, 0x40, 0x00, 0x02};
static const uint8_t pe_re_save_v5_2[] = {0xA5};
static const uint8_t pe_re_save_v5_3[] = {0x02};
static const uint8_t pe_re_save_v5_4[] = {0x5A, 0x11};
static const uint8_t pe_re_save_v5_5[] = {0x22, 0x20, 0x00, 0x05, 0x00, 0x31, 0x00, 0x01};
static const uint8_t pe_re_save_v5_6[] = {0xFE, 0xFF};
static const uint8_t pe_re_save_v5_7[] = {0x4D};
static const uint8_t pe_re_save_v5_8[] = {0x34, 0x12, 0x02, 0x00, 0x02, 0x00, 0x0D, 0x00, 0x14, 0x00, 0x09, 0x00, 0x04, 0x00, 0x19, 0x00, 0x12, 0x00, 0xFF};
static const uint8_t pe_re_save_v5_9[] = {0x07, 0x00, 0x02, 0x01, 0x02, 0x03, 0x02, 0x01, 0x8D, 0xFF, 0xFF};
static const PeReSaveRun pe_re_save_v5_runs[] = {
    {0, 17, pe_re_save_v5_0},
    {47, 12, pe_re_save_v5_1},
    {304, 1, pe_re_save_v5_2},
    {336, 1, pe_re_save_v5_3},
    {623, 2, pe_re_save_v5_4},
    {1039, 8, pe_re_save_v5_5},
    {1296, 2, pe_re_save_v5_6},
    {1328, 1, pe_re_save_v5_7},
    {1806, 19, pe_re_save_v5_8},
    {1954, 11, pe_re_save_v5_9},
};

static const uint8_t pe_re_save_v6_0[] = {0x02, 0x01, 0x01, 0x03, 0x05, 0x04, 0xD2, 0x24, 0xC7, 0xCF, 0xFF, 0xFF, 0xA0, 0x5B, 0x00, 0x00, 0x01};
static const uint8_t pe_re_save_v6_1[] = {0x80, 0x13, 0x00, 0x0F, 0x00, 0x2F, 0x00, 0x01, 0x00, 0x40, 0x00, 0x02};
static const uint8_t pe_re_save_v6_2[] = {0xA5};
static const uint8_t pe_re_save_v6_3[] = {0x02};
static const uint8_t pe_re_save_v6_4[] = {0x5A, 0x11};
static const uint8_t pe_re_save_v6_5[] = {0x22, 0x20, 0x00, 0x05, 0x00, 0x31, 0x00, 0x01};
static const uint8_t pe_re_save_v6_6[] = {0xFE, 0xFF};
static const uint8_t pe_re_save_v6_7[] = {0x4D};
static const uint8_t pe_re_save_v6_8[] = {0x34, 0x12, 0x02, 0x00, 0x02, 0x00, 0x0D, 0x00, 0x14, 0x00, 0x09, 0x00, 0x06, 0x00, 0x1A, 0x80, 0x12, 0x00, 0xFF, 0x00, 0x00, 0x80};
static const uint8_t pe_re_save_v6_9[] = {0x07, 0x00, 0x02, 0x01, 0x02, 0x03, 0x02, 0x01, 0x8D, 0xFF, 0xFF};
static const PeReSaveRun pe_re_save_v6_runs[] = {
    {0, 17, pe_re_save_v6_0},
    {47, 12, pe_re_save_v6_1},
    {304, 1, pe_re_save_v6_2},
    {336, 1, pe_re_save_v6_3},
    {623, 2, pe_re_save_v6_4},
    {1039, 8, pe_re_save_v6_5},
    {1296, 2, pe_re_save_v6_6},
    {1328, 1, pe_re_save_v6_7},
    {1806, 22, pe_re_save_v6_8},
    {1954, 11, pe_re_save_v6_9},
};

static const uint8_t pe_re_save_v7_0[] = {0x02, 0x03, 0x01, 0x03, 0x05, 0x04, 0xD2, 0x24, 0xC7, 0xCF, 0xFF, 0xFF, 0xA0, 0x5B, 0x00, 0x00, 0x01};
static const uint8_t pe_re_save_v7_1[] = {0x80, 0x13, 0x00, 0x0F, 0x00, 0x2F, 0x00, 0x01, 0x00, 0x40, 0x00, 0x02};
static const uint8_t pe_re_save_v7_2[] = {0xA5};
static const uint8_t pe_re_save_v7_3[] = {0x02};
static const uint8_t pe_re_save_v7_4[] = {0x02};
static const uint8_t pe_re_save_v7_5[] = {0x5A, 0x11};
static const uint8_t pe_re_save_v7_6[] = {0x22, 0x20, 0x00, 0x05, 0x00, 0x31, 0x00, 0x01};
static const uint8_t pe_re_save_v7_7[] = {0xFE, 0xFF};
static const uint8_t pe_re_save_v7_8[] = {0x4D};
static const uint8_t pe_re_save_v7_9[] = {0x34, 0x12, 0x02, 0x00, 0x02, 0x00, 0x0D, 0x00, 0x14, 0x00, 0x09, 0x00, 0x06, 0x00, 0x1A, 0x80, 0x12, 0x00, 0xFF, 0x00, 0x00, 0x80};
static const uint8_t pe_re_save_v7_10[] = {0x07, 0x00, 0x02, 0x01, 0x02, 0x03, 0x02, 0x01, 0x8D, 0xFF, 0xFF};
static const PeReSaveRun pe_re_save_v7_runs[] = {
    {0, 17, pe_re_save_v7_0},
    {47, 12, pe_re_save_v7_1},
    {304, 1, pe_re_save_v7_2},
    {336, 1, pe_re_save_v7_3},
    {596, 1, pe_re_save_v7_4},
    {623, 2, pe_re_save_v7_5},
    {1039, 8, pe_re_save_v7_6},
    {1296, 2, pe_re_save_v7_7},
    {1328, 1, pe_re_save_v7_8},
    {1806, 22, pe_re_save_v7_9},
    {1954, 11, pe_re_save_v7_10},
};

static const PeReSaveFixture pe_re_save_fixtures[] = {
    {1, 1040, sizeof pe_re_save_v1_runs / sizeof pe_re_save_v1_runs[0], pe_re_save_v1_runs},
    {2, 1808, sizeof pe_re_save_v2_runs / sizeof pe_re_save_v2_runs[0], pe_re_save_v2_runs},
    {3, 1954, sizeof pe_re_save_v3_runs / sizeof pe_re_save_v3_runs[0], pe_re_save_v3_runs},
    {4, 1958, sizeof pe_re_save_v4_runs / sizeof pe_re_save_v4_runs[0], pe_re_save_v4_runs},
    {5, 2046, sizeof pe_re_save_v5_runs / sizeof pe_re_save_v5_runs[0], pe_re_save_v5_runs},
    {6, 2046, sizeof pe_re_save_v6_runs / sizeof pe_re_save_v6_runs[0], pe_re_save_v6_runs},
    {7, 2046, sizeof pe_re_save_v7_runs / sizeof pe_re_save_v7_runs[0], pe_re_save_v7_runs},
};

#endif
