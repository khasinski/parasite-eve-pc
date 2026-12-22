"""Export editable gameplay tables from a disc, or compile them for PE_RESIDENT_TABLES."""
import argparse
import json
from pathlib import Path
import struct
import sys
from tempfile import NamedTemporaryFile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "localization"))
from petext.disc import Game


# Field names follow ItemDataRecord, AyaLevelStats and ParasiteSpellEntry.
ITEM = struct.Struct("<BB2BB2B3BHH3hB11B")
LEVEL = struct.Struct("<3H2B3i2H")
SPELL = struct.Struct("<HH")
ITEM_FIELDS = (("iconId", 1), ("tailCapacity", 1), ("reserved02", 2), ("itemId", 1),
               ("flags", 1), ("kind", 1), ("baseStats", 3), ("ammo", 1), ("reserveAmmo", 1),
               ("bonusStats", 3), ("tailCount", 1), ("tailData", 11))
LEVEL_FIELDS = tuple((key, 1) for key in
                     "hp offense defense battleStat22 inventoryCapacity battleMaxAtk battleAtbRate battleAtbStep statusStep3C statusStep3E".split())
SPELL_FIELDS = (("unlockKey", 1), ("cost", 1))


def decode_records(data, layout, fields):
    records = []
    for values in layout.iter_unpack(data):
        record = {}
        pos = 0
        for key, count in fields:
            record[key] = values[pos] if count == 1 else list(values[pos:pos + count])
            pos += count
        records.append(record)
    return records


def read_tables(path):
    game = Game(path)
    try:
        data = game.resident_pack()
    finally:
        game.disc.f.close()
    slots = struct.unpack_from("<12I", data)
    def table(slot):
        start, end = slots[slot:slot + 2]
        if not 48 <= start <= end <= len(data):
            raise ValueError("invalid resident directory")
        return data[start:end]
    return dict(items=decode_records(table(3), ITEM, ITEM_FIELDS),
                growth=[list(v) for v in struct.iter_unpack("<128i", table(4))],
                levels=decode_records(table(5), LEVEL, LEVEL_FIELDS),
                experience=list(v[0] for v in struct.iter_unpack("<i", table(6))),
                spells=decode_records(table(8), SPELL, SPELL_FIELDS))


def encode_records(records, layout, fields):
    data = bytearray()
    for record in records:
        if set(record) != {key for key, _ in fields}:
            raise ValueError("incorrect record fields")
        values = []
        for key, count in fields:
            group = [record[key]] if count == 1 else record[key]
            if len(group) != count:
                raise ValueError(f"incorrect length for {key}")
            values.extend(group)
        data.extend(layout.pack(*values))
    return data


def compile_tables(tables):
    counts = dict(items=255, growth=7, levels=99, experience=100, spells=20)
    if set(counts) != set(tables) or any(len(tables[k]) != n for k, n in counts.items()):
        raise ValueError("unexpected gameplay table names or lengths")
    return b"".join((b"PERES001", encode_records(tables["items"], ITEM, ITEM_FIELDS),
                     *(struct.pack("<128i", *row) for row in tables["growth"]),
                     encode_records(tables["levels"], LEVEL, LEVEL_FIELDS),
                     struct.pack("<100i", *tables["experience"]),
                     encode_records(tables["spells"], SPELL, SPELL_FIELDS)))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("export", "compile"))
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    if args.action == "export":
        result = (json.dumps(read_tables(args.source), indent=2) + "\n").encode()
    else:
        result = compile_tables(json.loads(args.source.read_text()))
    if args.source.resolve() == args.output.resolve():
        parser.error("select a separate output file")
    with NamedTemporaryFile(dir=args.output.parent, delete=False) as stream:
        pending = Path(stream.name)
        try:
            stream.write(result)
            stream.close()
            pending.replace(args.output)
        finally:
            pending.unlink(missing_ok=True)
