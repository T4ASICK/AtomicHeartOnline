"""Read typed imports in the observed Atomic Heart UE4.27 split cooked headers.

Other package layouts are intentionally rejected. This does not decode export
properties or prove runtime skeleton compatibility. No game files are changed.
"""
import argparse
import json
import struct
from pathlib import Path

if __package__:
    from .scan_paks import BufferReader, PakError
else:
    import sys

    sys.path.insert(0, str(Path(__file__).resolve().parent))
    from scan_paks import BufferReader, PakError

MAX_HEADER = 8 * 1024 * 1024


def require(condition, message):
    if not condition:
        raise PakError(message)


def package_imports(data):
    require(32 <= len(data) <= MAX_HEADER, "header size")
    reader = BufferReader(data)
    require(reader.u32() == 0x9E2A83C1, "package magic")
    require(tuple(reader.i32() for _ in range(4)) == (-7, 0, 0, 0), "unsupported package versions")
    require(reader.i32() == 0, "unsupported custom versions")
    header_size = reader.i32()
    reader.unreal_string()
    require(reader.u32() & 0x80000000, "requires filtered cooked layout")
    require(header_size == len(data), "requires split cooked header")
    name_count, name_offset = reader.i32(), reader.i32()
    reader.read(8)  # Gatherable text count/offset.
    reader.read(4)  # Export count.
    export_offset = reader.i32()
    import_count, import_offset = reader.i32(), reader.i32()
    require(0 < name_count < 10000 and 0 <= import_count < 10000, "table counts")
    require(reader.pos <= name_offset <= import_offset <= len(data), "table offsets")
    require(import_offset + import_count * 28 <= export_offset <= len(data), "import bounds")
    reader.pos = name_offset
    names = []
    for _ in range(name_count):
        length = reader.i32()
        require(0 < abs(length) <= 1024, "name length")
        raw = reader.read(length if length > 0 else -length * 2)
        terminator = b"\0" if length > 0 else b"\0\0"
        require(raw.endswith(terminator), "name terminator")
        names.append(raw[:-len(terminator)].decode("utf-8" if length > 0 else "utf-16-le"))
        reader.read(4)  # Name hashes.
    require(reader.pos <= import_offset, "names overlap imports")
    records = [struct.unpack_from("<iiiiiii", data, import_offset + i * 28) for i in range(import_count)]

    def fname(index, number):
        require(0 <= index < len(names) and number >= 0, "invalid FName")
        return names[index] + (f"_{number - 1}" if number else "")

    def object_path(index, visited=()):
        if not index:
            return ""
        require(-import_count <= index < 0, "unsupported export outer")
        require(index not in visited and len(visited) < 16, "outer cycle/depth")
        row = records[-index - 1]
        parent = object_path(row[4], visited + (index,))
        return (parent + "." if parent else "") + fname(row[5], row[6])

    return [dict(index=-i - 1, class_package=fname(row[0], row[1]),
                 kind=fname(row[2], row[3]), path=object_path(-i - 1))
            for i, row in enumerate(records)]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("assets", type=Path, nargs="+")
    parser.add_argument("--kind", help="Only output this import class, e.g. Skeleton or Function")
    args = parser.parse_args()
    for path in args.assets:
        with path.open("rb") as source:
            imports = package_imports(source.read(MAX_HEADER + 1))
        print(json.dumps(dict(asset=str(path), imports=[row for row in imports
            if not args.kind or row["kind"] == args.kind]), ensure_ascii=True))


if __name__ == "__main__":
    main()
