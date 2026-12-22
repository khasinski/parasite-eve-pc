#!/usr/bin/env python3
"""Writes tests/pe_re_save_fixtures.h: one golden RE-Play save image per save version (v1 to v7).

The images are laid out here from the format notes in mods/pe_re_play/pe_re_save.h, not by
RE-Play's own encoder, so tests/pe_re_save_test.c can check the encoder and decoder against an
independent copy of the layout. Each version's image is what a save of that version holds: the
same made-up game state, cut to the fields that version had.

These images are frozen. When the save format changes, add a v8 image and keep v1 to v7 as they
are: the point is that saves already on players' memory cards keep loading. Run from the repo root:

    python3 tools/re_play_save_fixtures.py > tests/pe_re_save_fixtures.h
"""
import struct
import sys

SIZES = {1: 1040, 2: 1808, 3: 1954, 4: 1958, 5: 2046, 6: 2046, 7: 2046}
STORED = 0x8000


def put16(b, at, v):
    struct.pack_into("<H", b, at, v & 0xFFFF)


def put32(b, at, v):
    struct.pack_into("<i", b, at, v)


def image(version):
    b = bytearray(2046)
    # header: game 2 (re2), playing, player 1 (Claire), stage 3, room 0x05, camera 4,
    # facing 1234 with floor 2 in the top four bits, place (-12345, 23456)
    b[0:6] = bytes([2, 1, 1, 3, 0x05, 4])
    put16(b, 6, 1234 | 2 << 12)
    put32(b, 8, -12345)
    put32(b, 12, 23456)
    b[16] = 0x01                                    # locks 0 and 255 opened
    b[16 + 31] = 0x80
    for i, (item, count) in enumerate([(0x13, 15), (0x2F, 1), (0x40, 2)]):   # the pocket
        put16(b, 48 + 4 * i, item)
        put16(b, 50 + 4 * i, count)
    b[304] = 0xA5                                   # flag group 0, first byte
    b[304 + 32 * 1] = 0x02                          # group 1 bit 1: scenario B (STAT_SCENARIO_B)
    b[304 + 32 * 9 + 31] = 0x5A                     # group 9, last byte
    b[624] = 0x11                                   # group 10, first byte
    b[624 + 16 * 25 + 15] = 0x22                    # group 35, last kept byte
    if version >= 2:
        for i, (item, count) in enumerate([(0x20, 5), (0x31, 1)]):           # the item box
            put16(b, 1040 + 4 * i, item)
            put16(b, 1042 + 4 * i, count)
        put16(b, 1296 + 2 * 0, -2)                  # work variables
        put16(b, 1296 + 2 * 0x10, 77)
        put16(b, 1296 + 2 * 255, 0x1234)
    if version >= 3:
        put16(b, 1808, 0x02)                        # equipped: the handgun
        weapons = [(0x02, 13, 0x14, 0),             # handgun, 13 in it
                   (0x09, 4, 0x19, 0),              # grenade launcher with flame rounds
                   (0x12, 0xFF, 0, 0)]              # gatling gun, endless
        if version >= 6:                            # v6: the launcher (now acid) and gatling stored
            weapons = [(0x02, 13, 0x14, 0), (0x09, 6, 0x1A, 1), (0x12, 0xFF, 0, 1)]
        for i, (item, loaded, ammo, stored) in enumerate(weapons):
            at = 1810 + 6 * i
            put16(b, at, item)
            put16(b, at + 2, loaded)
            put16(b, at + 4, ammo | (STORED if stored else 0))
    if version >= 4:
        put16(b, 1954, 7)                           # saves made
        b[1956] = 2                                 # the typewriter's area
        b[1957] = 1                                 # scenario B
    if version >= 5:
        overrides = [(3, 0x0102), (141, 0xFFFF)]   # Sce_bgmtbl_set overrides
        b[1958] = len(overrides)
        for i, (room, cue) in enumerate(overrides):
            b[1959 + 3 * i] = room
            put16(b, 1960 + 3 * i, cue)
    if version >= 7:                                # visited rooms numbered as the game does
        b[1] |= 2
        b[304 + 32 * 9 + 4] = 0x02                  # group 9 bit 0x21: room 2-03
    return bytes(b[:SIZES[version]])


def runs(data):
    """The non-zero stretches, as (offset, bytes); zeros between short gaps are kept in a run."""
    out, i = [], 0
    while i < len(data):
        if not data[i]:
            i += 1
            continue
        start = end = i
        while end < len(data):
            if data[end]:
                end += 1
            elif any(data[end:end + 4]):
                end += 1
            else:
                break
        out.append((start, data[start:end]))
        i = end
    return out


def main():
    w = sys.stdout.write
    w("/* Golden RE-Play save images, v1 to v7. Written by tools/re_play_save_fixtures.py from the layout\n"
      " * in pe_re_save.h; frozen: add a new version's image, never change these. Each image is the\n"
      " * non-zero runs of a save that size; everything else is zero. */\n")
    w("#ifndef PE_RE_SAVE_FIXTURES_H\n#define PE_RE_SAVE_FIXTURES_H\n#include <stdint.h>\n\n")
    w("typedef struct { unsigned at, n; const uint8_t *bytes; } PeReSaveRun;\n")
    w("typedef struct { unsigned version, size, nruns; const PeReSaveRun *runs; } PeReSaveFixture;\n\n")
    for v in sorted(SIZES):
        rs = runs(image(v))
        for k, (at, data) in enumerate(rs):
            hexes = ", ".join("0x%02X" % x for x in data)
            w("static const uint8_t pe_re_save_v%d_%d[] = {%s};\n" % (v, k, hexes))
        w("static const PeReSaveRun pe_re_save_v%d_runs[] = {\n" % v)
        for k, (at, data) in enumerate(rs):
            w("    {%d, %d, pe_re_save_v%d_%d},\n" % (at, len(data), v, k))
        w("};\n\n")
    w("static const PeReSaveFixture pe_re_save_fixtures[] = {\n")
    for v in sorted(SIZES):
        w("    {%d, %d, sizeof pe_re_save_v%d_runs / sizeof pe_re_save_v%d_runs[0], pe_re_save_v%d_runs},\n"
          % (v, SIZES[v], v, v, v))
    w("};\n\n#endif\n")


if __name__ == "__main__":
    main()
