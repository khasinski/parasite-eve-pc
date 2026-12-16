/* Final Fantasy VIII PS1 monolithic disc archive (FF8DISC1.IMG .. FF8DISC4.IMG).
 *
 * Layout verified against retail NTSC-U SLUS_008.92 (and nocash PSXSPX for PAL):
 *   Root directory  At IMG sector 0 (NTSC) or sector 5 / offset 0x2800 (PAL): array of
 *                   (u32 iso_lba, u32 byte_size) pairs using absolute ISO sector numbers.
 *   Entry [25]      Uncompressed battle engine overlay (~340 KiB). Contains the battle file
 *                   (iso_lba, byte_size) table; playable party character models sit in a
 *                   50-slot block starting with Squall (7-section .DAT, 23 bones) followed
 *                   by Squall SeeD, 7 gunblades, Zell, Irvine, Quistis, Rinoa, Selphie,
 *                   Seifer, Edea (10-section .DAT), Laguna, Kiros, and Ward.
 *
 * Every LBA and size is bounds-checked against the disc image before reading or adding. */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_imp.h"
#include "pe_imp_ff8_img.h"

#define FF8_SECTOR      2048u
#define FF8_ROOT_BATTLE 25u
#define FF8_OVERLAY_MIN 0x30000u
#define FF8_OVERLAY_MAX 0x100000u

static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | (uint16_t)p[1] << 8); }
static uint32_t le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int is_ff8_img_name(const char *name) {
    /* Match "FF8DISC1.IMG" .. "FF8DISC4.IMG" (case-insensitive, root of ISO). */
    static const char k_pre[] = "FF8DISC";
    static const char k_suf[] = ".IMG";
    if (!name) return 0;
    for (int i = 0; i < 7; i++)
        if (toupper((unsigned char)name[i]) != k_pre[i]) return 0;
    if (name[7] < '1' || name[7] > '4') return 0;
    for (int i = 0; i < 4; i++)
        if (toupper((unsigned char)name[8 + i]) != k_suf[i]) return 0;
    return name[12] == '\0';
}

/* Validate a battle character .DAT header in sector `sec` against expected `sz`. */
static int check_char_dat_header(const uint8_t sec[FF8_SECTOR], uint32_t sz, uint32_t expect_nsec) {
    uint32_t nsec = le32(sec);
    if (expect_nsec ? (nsec != expect_nsec) : (nsec != 7 && nsec != 10)) return 0;
    uint32_t s0 = 4u + (nsec + 1u) * 4u;
    if (le32(sec + 4) != s0) return 0;
    uint32_t prev = s0;
    for (uint32_t i = 0; i <= nsec; i++) {
        uint32_t o = le32(sec + 4 + i * 4);
        if (o < prev || o > sz) return 0;
        prev = o;
    }
    if (prev != sz) return 0;
    if (s0 + 16 > FF8_SECTOR) return 0;
    uint16_t nbones = le16(sec + s0);
    uint32_t s1 = le32(sec + 8);
    if (nbones < 15 || nbones > 64) return 0;
    if (s1 != s0 + 16u + (uint32_t)nbones * 48u) return 0;
    return 1;
}

/* The 17 playable character battle models inside the 50-slot party block of Entry [25].
 * Slot indices are offsets from Squall (slot 0, the first 7-section character .DAT). */
static const struct {
    int slot;
    uint32_t nsec;
    const char *path;
} k_party_slots[] = {
    { 0,  7, "FF8/BATTLE/D0C000.DAT"},  /* Squall */
    { 1,  7, "FF8/BATTLE/D0C001.DAT"},  /* Squall (SeeD Uniform) */
    {10,  7, "FF8/BATTLE/D1C000.DAT"},  /* Zell */
    {11,  7, "FF8/BATTLE/D1C001.DAT"},  /* Zell (SeeD Uniform) */
    {16,  7, "FF8/BATTLE/D2C000.DAT"},  /* Irvine */
    {21,  7, "FF8/BATTLE/D3C000.DAT"},  /* Quistis */
    {26,  7, "FF8/BATTLE/D4C000.DAT"},  /* Rinoa */
    {32,  7, "FF8/BATTLE/D5C000.DAT"},  /* Selphie */
    {33,  7, "FF8/BATTLE/D5C001.DAT"},  /* Selphie (SeeD Uniform) */
    {38,  7, "FF8/BATTLE/D6C000.DAT"},  /* Seifer */
    {40, 10, "FF8/BATTLE/D7C000.DAT"},  /* Edea */
    {41,  7, "FF8/BATTLE/D8C000.DAT"},  /* Laguna (Galbadian Soldier) */
    {42,  7, "FF8/BATTLE/D8C001.DAT"},  /* Laguna */
    {44,  7, "FF8/BATTLE/D9C000.DAT"},  /* Kiros (Galbadian Soldier) */
    {45,  7, "FF8/BATTLE/D9C001.DAT"},  /* Kiros */
    {47,  7, "FF8/BATTLE/D10C000.DAT"}, /* Ward (Galbadian Soldier) */
    {48,  7, "FF8/BATTLE/D10C001.DAT"}, /* Ward */
};

/* The 32 weapons in the same block, after their owners: "FF8/BATTLE/D<owner>W<n>.DAT". */
static const struct { int owner, slot, count; uint32_t nsec; } k_weapon_slots[] = {
    { 0,  2, 7, 8},  /* Squall: the gunblades */
    { 1, 12, 4, 5},  /* Zell: gloves */
    { 2, 17, 4, 8},  /* Irvine */
    { 3, 22, 4, 8},  /* Quistis */
    { 4, 27, 5, 8},  /* Rinoa */
    { 5, 34, 4, 8},  /* Selphie */
    { 6, 39, 1, 8},  /* Seifer */
    { 8, 43, 1, 8},  /* Laguna */
    { 9, 46, 1, 5},  /* Kiros: a pair */
    {10, 49, 1, 8},  /* Ward */
};

/* A weapon .DAT: 8 sections starting with a small skeleton, or 5 (hung on its owner's hands). */
static int check_weapon_dat_header(const uint8_t sec[FF8_SECTOR], uint32_t sz, uint32_t nsec) {
    const uint32_t s0 = 4u + (nsec + 1u) * 4u;
    uint32_t prev = s0;
    if (le32(sec) != nsec || le32(sec + 4) != s0) return 0;
    for (uint32_t i = 0; i <= nsec; i++) {
        const uint32_t o = le32(sec + 4 + i * 4);
        if (o < prev || o > sz) return 0;
        prev = o;
    }
    if (prev != sz) return 0;
    if (nsec == 5) return 1;
    const uint32_t bones = le16(sec + s0);
    return bones >= 2 && bones <= 16 && le32(sec + 8) == s0 + 16u + bones * 48u;
}

int pe_imp_ff8_img_expand(struct PeImpDisc *d, PeImpDiscAddFileFn add_file) {
    int img_idx = -1;
    int nfiles = pe_imp_disc_files(d);
    for (int i = 0; i < nfiles; i++) {
        if (is_ff8_img_name(pe_imp_disc_name(d, i))) { img_idx = i; break; }
    }
    if (img_idx < 0) return 0;

    uint32_t disc_secs = pe_imp_disc_count(d);
    uint32_t img_lba = pe_imp_disc_lba(d, img_idx);
    uint32_t img_size = pe_imp_disc_size(d, img_idx);
    uint32_t img_secs = (img_size + FF8_SECTOR - 1u) / FF8_SECTOR;
    if (img_lba >= disc_secs || img_secs < 32 || img_lba + img_secs > disc_secs) return 0;

    /* Read Root Directory at IMG sector 0 (NTSC) or sector 5 (PAL, 0x2800). */
    static const uint32_t k_dir_off[2] = {0u, 5u};
    uint32_t ovl_lba = 0, ovl_sz = 0;
    for (int try_i = 0; try_i < 2; try_i++) {
        uint8_t dir[FF8_SECTOR];
        if (pe_imp_disc_sectors(d, img_lba + k_dir_off[try_i], 1, dir, NULL, 0)) continue;
        uint32_t l0 = le32(dir), s0 = le32(dir + 4);
        uint32_t l25 = le32(dir + FF8_ROOT_BATTLE * 8u), s25 = le32(dir + FF8_ROOT_BATTLE * 8u + 4u);
        if (l0 > img_lba && l0 < img_lba + img_secs && s0 > 0 && s0 < 0x100000u &&
            l25 > img_lba && l25 < img_lba + img_secs &&
            s25 >= FF8_OVERLAY_MIN && s25 <= FF8_OVERLAY_MAX) {
            ovl_lba = l25;
            ovl_sz = s25;
            break;
        }
    }
    if (!ovl_lba || !ovl_sz) return 0;

    uint32_t ovl_secs = (ovl_sz + FF8_SECTOR - 1u) / FF8_SECTOR;
    if (ovl_lba + ovl_secs > disc_secs) return 0;
    uint8_t *ovl = malloc((size_t)ovl_secs * FF8_SECTOR);
    if (!ovl) return 0;
    if (pe_imp_disc_sectors(d, ovl_lba, ovl_secs, ovl, NULL, 0)) { free(ovl); return 0; }

    /* Locate the 50-slot party character block inside Entry [25]:
     * Look for consecutive (lba0, sz0), (lba1, sz1) where lba1 == lba0 + ceil(sz0/2048),
     * both sizes are ~40..150 KiB, and both sectors are valid 7-section character .DATs. */
    int base_off = -1;
    uint8_t sec[FF8_SECTOR];
    for (uint32_t off = 0; off + 50u * 8u <= ovl_sz; off += 4u) {
        uint32_t l0 = le32(ovl + off), s0 = le32(ovl + off + 4u);
        uint32_t l1 = le32(ovl + off + 8u), s1 = le32(ovl + off + 12u);
        if (l0 <= img_lba || l0 >= img_lba + img_secs) continue;
        if (s0 < 40000u || s0 > 150000u || s1 < 40000u || s1 > 150000u) continue;
        if (l1 != l0 + (s0 + FF8_SECTOR - 1u) / FF8_SECTOR) continue;
        if (l0 + (s0 + FF8_SECTOR - 1u) / FF8_SECTOR > disc_secs) continue;
        if (pe_imp_disc_sectors(d, l0, 1, sec, NULL, 0)) continue;
        if (!check_char_dat_header(sec, s0, 7u)) continue;
        if (pe_imp_disc_sectors(d, l1, 1, sec, NULL, 0)) continue;
        if (!check_char_dat_header(sec, s1, 7u)) continue;
        base_off = (int)off;
        break;
    }

    if (base_off >= 0) {
        for (size_t i = 0; i < sizeof k_party_slots / sizeof k_party_slots[0]; i++) {
            uint32_t off = (uint32_t)base_off + (uint32_t)k_party_slots[i].slot * 8u;
            uint32_t lba = le32(ovl + off), sz = le32(ovl + off + 4u);
            if (lba <= img_lba || lba >= disc_secs || sz < 1024u || sz > PE_IMP_FILE_MAX) continue;
            uint32_t secs = (sz + FF8_SECTOR - 1u) / FF8_SECTOR;
            if (lba + secs > disc_secs) continue;
            if (pe_imp_disc_sectors(d, lba, 1, sec, NULL, 0)) continue;
            if (!check_char_dat_header(sec, sz, k_party_slots[i].nsec)) continue;
            if (add_file(d, k_party_slots[i].path, lba, sz)) { free(ovl); return -1; }
        }
        for (size_t i = 0; i < sizeof k_weapon_slots / sizeof k_weapon_slots[0]; i++)
            for (int w = 0; w < k_weapon_slots[i].count; w++) {
                uint32_t off = (uint32_t)base_off + (uint32_t)(k_weapon_slots[i].slot + w) * 8u;
                uint32_t lba = le32(ovl + off), sz = le32(ovl + off + 4u);
                char path[40];
                if (lba <= img_lba || lba >= disc_secs || sz < 1024u || sz > PE_IMP_FILE_MAX) continue;
                if ((sz + FF8_SECTOR - 1u) / FF8_SECTOR > disc_secs - lba) continue;
                if (pe_imp_disc_sectors(d, lba, 1, sec, NULL, 0)) continue;
                if (!check_weapon_dat_header(sec, sz, k_weapon_slots[i].nsec)) continue;
                snprintf(path, sizeof path, "FF8/BATTLE/D%dW%03d.DAT", k_weapon_slots[i].owner, w);
                if (add_file(d, path, lba, sz)) { free(ovl); return -1; }
            }
    }

    free(ovl);
    return 0;
}
