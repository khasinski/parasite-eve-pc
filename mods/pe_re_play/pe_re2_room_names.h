#ifndef PE_RE2_ROOM_NAMES_H
#define PE_RE2_ROOM_NAMES_H

#include <stddef.h>

/* Disc room IDs (ROOM2XX0.RDT), with compact labels for the card list.
 * Stage in RE-Play saves is zero-based. The labels are shared by both discs.
 * References: Evil Resource's RE2 typewriter list and Raccoon Insider's
 * file-level room index. Leave unverified rooms to the numeric fallback. */
static inline const char *pe_re2_room_name(unsigned stage, unsigned room) {
    static const struct {
        unsigned disc_id;
        const char *name;
    } rooms[] = {
        {0x100, "Raccoon City Street"},
        {0x101, "Kendo Gun Shop"},
        {0x102, "Back Alley"},
        {0x103, "RPD Courtyard"},
        {0x104, "Raccoon City Bus"},
        {0x10F, "RPD Waiting Room 2F"},
        {0x112, "RPD Library"},
        {0x200, "RPD Main Hall"},
        {0x201, "RPD Waiting Room 1F"},
        {0x202, "RPD West Office"},
        {0x203, "RPD S.T.A.R.S. Office"},
        {0x206, "RPD Conference Room"},
        {0x208, "RPD Darkroom"},
        {0x210, "RPD Night Duty Room"},
        {0x301, "RPD Basement"},
        {0x401, "Sewer Control Room"},
        {0x403, "Sewer Monitor Room"},
        {0x500, "Cable Car Platform"},
        {0x503, "Factory Turntable"},
        {0x604, "Lab Main Shaft"},
        {0x608, "Lab P-4 Level"},
        {0x612, "Lab Monitor Room"},
    };

    if (stage >= 7 || room > 0xFF) return NULL;
    const unsigned disc_id = ((stage + 1) << 8) | room;
    for (size_t i = 0; i < sizeof rooms / sizeof rooms[0]; ++i) {
        if (rooms[i].disc_id == disc_id) return rooms[i].name;
    }
    return NULL;
}

#endif
