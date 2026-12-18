"""Exercise the adult G's in-battle offspring using the Leon disc's room placements."""

import argparse
import json
import os
import re
import struct
import time
from pathlib import Path

from enemy_import_fights import Failed, Game, check, start_fight, wait_home, win_when_ready
from re2_alligator_canister import TESTING, encounter_log, room_state


ROOM = "Room 3-03"
SUMMON = re.compile(r"\bbattle: EM28\S* summoned EM27\S*")


def _read_iso_file(disc_path, target_path):
    """Read a file (e.g. 'PL0/RDT/ROOM3030.RDT') from a PS1 .cue/.bin or .iso image."""
    bin_path = disc_path
    if disc_path.suffix.lower() == ".cue":
        for line in disc_path.read_text(encoding="utf-8", errors="replace").splitlines():
            m = re.match(r'\s*FILE\s+"([^"]+)"', line, re.IGNORECASE)
            if m:
                bin_path = disc_path.parent / m.group(1)
                break
    with bin_path.open("rb") as f:
        head = f.read(16)
        raw = head[:12] == b"\x00" + b"\xff" * 10 + b"\x00"
        sec_size = 2352 if raw else 2048

        def read_sectors(lba, count):
            out = bytearray()
            for s in range(lba, lba + count):
                f.seek(s * sec_size)
                buf = f.read(sec_size)
                if raw:
                    skip = 24 if buf[15] == 2 else 16
                    out.extend(buf[skip:skip + 2048])
                else:
                    out.extend(buf)
            return bytes(out)

        pvd = read_sectors(16, 1)
        root = pvd[156:190]
        lba, size = struct.unpack_from("<I", root, 2)[0], struct.unpack_from("<I", root, 10)[0]
        parts = [p.upper() for p in target_path.strip("/").split("/")]
        for idx, want in enumerate(parts):
            data = read_sectors(lba, (size + 2047) // 2048)
            at, found = 0, None
            while at < len(data):
                n = data[at]
                if n == 0:
                    at = (at // 2048 + 1) * 2048
                    continue
                name = data[at + 33:at + 33 + data[at + 32]].decode("ascii", "replace").split(";")[0].upper()
                if name == want:
                    found = (struct.unpack_from("<I", data, at + 2)[0], struct.unpack_from("<I", data, at + 10)[0])
                    break
                at += n
            check(found is not None, f"{target_path} not found in {bin_path}")
            lba, size = found
        return read_sectors(lba, (size + 2047) // 2048)[:size]


def _make_single_file_iso(rdt_bytes):
    """Build a minimal ISO-9660 image containing only PL0/RDT/ROOM3030.RDT."""
    def dir_entry(name_bytes, lba, size, is_dir):
        rec = bytearray(33 + len(name_bytes) + (1 if len(name_bytes) % 2 == 0 else 0))
        rec[0] = len(rec)
        struct.pack_into("<I", rec, 2, lba)
        struct.pack_into(">I", rec, 6, lba)
        struct.pack_into("<I", rec, 10, size)
        struct.pack_into(">I", rec, 14, size)
        rec[25] = 2 if is_dir else 0
        struct.pack_into("<H", rec, 28, 1)
        struct.pack_into(">H", rec, 30, 1)
        rec[32] = len(name_bytes)
        rec[33:33 + len(name_bytes)] = name_bytes
        return bytes(rec)

    def pad_sec(b):
        rem = len(b) % 2048
        return b + (b"\x00" * (2048 - rem) if rem else b"")

    out = bytearray(16 * 2048)
    pvd = bytearray(2048)
    pvd[0:7] = b"\x01CD001\x01"
    pvd[40:54] = b"RE2_ROOM3030  "
    total_secs = 21 + (len(rdt_bytes) + 2047) // 2048
    struct.pack_into("<I", pvd, 80, total_secs)
    struct.pack_into(">I", pvd, 84, total_secs)
    struct.pack_into("<H", pvd, 128, 2048)
    struct.pack_into(">H", pvd, 130, 2048)
    root_rec = dir_entry(b"\x00", 18, 2048, True)
    pvd[156:156 + len(root_rec)] = root_rec
    out.extend(pvd)

    term = bytearray(2048)
    term[0:7] = b"\xffCD001\x01"
    out.extend(term)

    out.extend(pad_sec(dir_entry(b"\x00", 18, 2048, True) + dir_entry(b"\x01", 18, 2048, True) + dir_entry(b"PL0", 19, 2048, True)))
    out.extend(pad_sec(dir_entry(b"\x00", 19, 2048, True) + dir_entry(b"\x01", 18, 2048, True) + dir_entry(b"RDT", 20, 2048, True)))
    out.extend(pad_sec(dir_entry(b"\x00", 20, 2048, True) + dir_entry(b"\x01", 19, 2048, True) + dir_entry(b"ROOM3030.RDT;1", 21, len(rdt_bytes), False)))
    out.extend(pad_sec(rdt_bytes))
    return bytes(out)


def release_placements(config, re2_disc):
    # Seed the room with its own adult G and initial offspring. The room-session test
    # exercises the original entrance; this fixture isolates the native fight and return.
    catalog_path = config / "import/store/re2/catalog.json"
    cat = json.loads(catalog_path.read_text(encoding="utf-8"))
    source = cat["re2:logic/303-0"]["sources"][0]
    logic = catalog_path.parent / source["sha256"] / source["item"] / "roomlogic.bin"
    if logic.is_file():
        fixture = bytearray(logic.read_bytes())
        at = 28
        while fixture[at:at + 4] != b"RDT0":
            check(at + 12 <= len(fixture), "No RDT section in room 3-03")
            length, = struct.unpack_from("<I", fixture, at + 8)
            at += 12 + (length + 3 & ~3)
        rdt_off = at + 12
    else:
        fixture = bytearray(_read_iso_file(re2_disc, source.get("path", "PL0/RDT/ROOM3030.RDT")))
        rdt_off = 0
    init, main, end = struct.unpack_from("<3I", fixture, rdt_off + 8 + 16 * 4)
    placements = {}
    for i in range(rdt_off + main, rdt_off + end - 21):
        row = fixture[i:i + 22]
        if row[:6] in (b"\x44\0\0\x28\0\0", b"\x44\0\x01\x27\0\0") and row[9] in (0x62, 0xff):
            placements[row[2]] = row
    check(set(placements) == {0, 1}, "Missing the adult G's first placements in room 3-03")
    # Init proc 0: place both actors, select enemy 0, set Sce_free0 to release the adult.
    script = b"\x02\0" + placements[0] + placements[1] + b"\x2e\x03\0\x34\x17\x01\0\x01\0"
    check(len(script) <= main - init, "The room's init section is too short for the fixture")
    fixture[rdt_off + init:rdt_off + init + len(script)] = script
    if logic.is_file():
        logic.write_bytes(fixture)
    else:
        patch_iso = catalog_path.parent / "room3030_patch.iso"
        patch_iso.write_bytes(_make_single_file_iso(bytes(fixture)))
        discs_path = catalog_path.parent / "discs.json"
        discs = json.loads(discs_path.read_text(encoding="utf-8"))
        discs["room3030_patch.iso"] = str(patch_iso)
        discs_path.write_text(json.dumps(discs, indent=1), encoding="utf-8")
        source["image"] = "room3030_patch.iso"
        source["path"] = "PL0/RDT/ROOM3030.RDT"
        catalog_path.write_text(json.dumps(cat, indent=1), encoding="utf-8")


def run_route(exe, disc, re2_disc, work):
    def setup(config):
        folders = config / "import" / "folders.txt"
        folders.parent.mkdir()
        folders.write_text(f"{re2_disc.parent}\n", encoding="utf-8")

    game = Game(exe, str(disc), work, setup=setup, ini="Cheats/God mode=1\nManage mods/Play imported games=1\n")
    try:
        game.ask("mod-action Import/Scan RE2")
        for _ in range(240):
            if "automatic import:" in encounter_log(game):
                break
            time.sleep(0.5)
            game.adv(2)
        else:
            raise Failed("RE2 disc scan did not finish")
        release_placements(game.config, re2_disc)
        game.ask("mod-action Play imported games/Refresh the list")
        game.ask("mod-action Play imported games/Start")
        game.ask(f"ini-set {TESTING}/Stage 3")
        game.ask(f"ini-set {TESTING}/Room 3")
        jump = f"mod-action {TESTING}/Go to that room"
        game.ask(jump)
        before = room_state(game)
        check(before["Status"].startswith(ROOM) and "0x28" in before["Enemies"] and "0x27" in before["Enemies"], before)
        start_fight(game, 0, 1)

        end = game.vblank + 4000
        while game.vblank < end:
            enemies = game.battle()["enemies"]
            if len(enemies) == 2 and all(enemy["type"] == 0xee for enemy in enemies):
                break
            game.adv(15)
        else:
            raise Failed(f"Adult G and its placed offspring never joined: battle={game.battle()} room={room_state(game)}")
        log = encounter_log(game)
        check(re.search(r"\bbattle: EM28\S* joins", log) and re.search(r"\bbattle: EM27\S* joins", log), enemies)
        check(not SUMMON.search(log), "A summoned offspring was present at battle entry")

        end = game.vblank + 4000
        while game.vblank < end and not SUMMON.search(encounter_log(game)):
            game.adv(12)
        enemies = game.battle()["enemies"]
        check(SUMMON.search(encounter_log(game)) and len(enemies) == 3, f"No third combatant: {enemies}")
        check(all(enemy["type"] == 0xee and enemy["hp"] > 0 for enemy in enemies), enemies)
        win_when_ready(game)
        wait_home(game)
        check(game.picker()["Last fight"].endswith(": won"), game.picker())
        after = room_state(game)
        check(after["Status"].startswith(ROOM) and not any(kind in after["Enemies"] for kind in ("0x28", "0x27")), after)
        game.ask(jump)
        check("0x28" not in room_state(game)["Enemies"], "The adult G returned after re-entering its room")
        print("Adult G: an offspring joined during battle and the adult's defeat persisted on re-entry")
    finally:
        game.quit()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("work", type=Path)
    args = parser.parse_args()
    discs = {}
    for name in ("PE_TEST_DISC", "PE_TEST_RE2_DISC"):
        path = os.getenv(name)
        if not path or not Path(path).is_file():
            print(f"{name} is not set to a disc: skipped")
            return 77
        discs[name] = Path(path).resolve()
    try:
        run_route(args.exe.resolve(), discs["PE_TEST_DISC"], discs["PE_TEST_RE2_DISC"], args.work.resolve())
    except Failed as error:
        print(f"FAILED: {error}")
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
