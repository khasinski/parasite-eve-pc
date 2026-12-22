/* RE2's own numbering of rooms: its map bits, the rooms with items left, its music table's rooms and its
 * area names. Listed in RE2's game pack (pe_re_game_re2.c). */
#include <stdint.h>
#include <string.h>

#include "pe_re_game_re2.h"

int pe_re2_room_left(const PeReFlags *f, unsigned bit) {
    return bit < 128 && pe_re_flag(f, bit < 64 ? 33 : PE_RE_FG_MAP_OPENED, 64 + bit % 64);
}

void pe_re2_room_left_set(PeReFlags *f, unsigned bit, int left) {
    if (bit < 128) pe_re_flag_set(f, bit < 64 ? 33 : PE_RE_FG_MAP_OPENED, 64 + bit % 64, left);
}

int pe_re2_map_bit(unsigned stage, unsigned room) {
    static const uint8_t k_first[8] = {0, 0x1E, 0x3A, 0x48, 0x59, 0x63, 0x7B, 0x80};
    return stage < 7 && room < (unsigned)(k_first[stage + 1] - k_first[stage]) ? (int)(k_first[stage] + room) : -1;
}

int pe_re2_bgm_room_index(unsigned stage, unsigned room)
{
    /* RE2 SND.C's nroom[] gives each stage's first entry. */
    static const unsigned first[] = {0x00, 0x1f, 0x3d, 0x4d, 0x60, 0x6c, 0x86, PE_RE2_BGM_ROOMS};
    if (stage >= sizeof first / sizeof *first - 1 || room >= first[stage + 1] - first[stage]) return -1;
    return (int)(first[stage] + room);
}

const char *pe_re2_stage_name(unsigned stage) {
    static const char *const k_names[] = {
        "Streets & R.P.D. 1F",
        "R.P.D. 2F / B1F",
        "R.P.D. Upper / Clock Tower",
        "Sewers",
        "Factory / Marshalling Yard",
        "Laboratory Upper",
        "Laboratory Lower",
    };
    return stage < sizeof k_names / sizeof *k_names ? k_names[stage] : "Area";
}

/* RE2's visited rooms as saved before v7 into its own numbering. The bits its scripts set themselves, 0x80 to
 * 0x8A, can't be told from stage 5's first rooms there, so they count as both. */
void pe_re2_renumber_old_save(PeReFlags *f) {
    PeReFlags old = *f;
    memset(f->bits[PE_RE_FG_MAP], 0, 0xE0 / 8);            /* stages 1 to 7; what's past them is kept */
    for (unsigned bit = 0; bit < 0xE0; bit++) {
        if (!pe_re_flag(&old, PE_RE_FG_MAP, bit)) continue;
        const int own = pe_re2_map_bit(bit >> 5, bit & 31);
        if (own >= 0) pe_re_flag_set(f, PE_RE_FG_MAP, (unsigned)own, 1);
        if (bit >= 0x80 && bit <= 0x8A) pe_re_flag_set(f, PE_RE_FG_MAP, bit, 1);
    }
}
