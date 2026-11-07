#!/usr/bin/env python3
"""List files stored in unencrypted Unreal Engine pak v10/v11 archives."""

from __future__ import annotations

import argparse
import gzip
import hashlib
import struct
import zlib
from dataclasses import dataclass
from pathlib import Path
from typing import BinaryIO, Iterator


PAK_MAGIC = 0x5A6F12E1
MAX_FOOTER_SCAN = 512
MAX_STRING_CHARS = 1_000_000
MAX_DIRECTORY_COUNT = 10_000_000
MAX_FILE_COUNT = 10_000_000


class PakError(RuntimeError):
    pass


class BufferReader:
    def __init__(self, data: bytes) -> None:
        self.data = data
        self.pos = 0

    def read(self, size: int) -> bytes:
        if size < 0 or self.pos + size > len(self.data):
            raise PakError(
                f"buffer read out of bounds: pos={self.pos} size={size} len={len(self.data)}"
            )
        value = self.data[self.pos : self.pos + size]
        self.pos += size
        return value

    def u32(self) -> int:
        return struct.unpack("<I", self.read(4))[0]

    def u8(self) -> int:
        return self.read(1)[0]

    def i32(self) -> int:
        return struct.unpack("<i", self.read(4))[0]

    def u64(self) -> int:
        return struct.unpack("<Q", self.read(8))[0]

    def unreal_string(self) -> str:
        length = self.i32()
        if length == 0:
            return ""
        if abs(length) > MAX_STRING_CHARS:
            raise PakError(f"unreasonable FString length: {length}")

        if length > 0:
            raw = self.read(length)
            if raw.endswith(b"\0"):
                raw = raw[:-1]
            return raw.decode("utf-8", errors="replace")

        raw = self.read(-length * 2)
        if raw.endswith(b"\0\0"):
            raw = raw[:-2]
        return raw.decode("utf-16le", errors="replace")


@dataclass(frozen=True)
class PakFooter:
    version: int
    index_offset: int
    index_size: int
    index_hash: bytes
    encrypted_index: bool
    compression_methods: tuple[str | None, ...]


@dataclass(frozen=True)
class PakEntry:
    path: str
    offset: int
    compressed_size: int
    uncompressed_size: int
    compression_slot: int | None
    encrypted: bool
    compression_block_size: int
    compressed_block_sizes: tuple[int, ...]


@dataclass(frozen=True)
class PakCatalog:
    mount_point: str
    version: int
    declared_entries: int
    compression_methods: tuple[str | None, ...]
    entries: tuple[PakEntry, ...]

    @property
    def paths(self) -> tuple[str, ...]:
        return tuple(entry.path for entry in self.entries)


def read_exact_at(stream: BinaryIO, offset: int, size: int) -> bytes:
    stream.seek(offset)
    data = stream.read(size)
    if len(data) != size:
        raise PakError(
            f"short read at offset {offset}: expected={size} actual={len(data)}"
        )
    return data


def read_footer(stream: BinaryIO, file_size: int) -> PakFooter:
    tail_size = min(file_size, MAX_FOOTER_SCAN)
    tail = read_exact_at(stream, file_size - tail_size, tail_size)
    signature = struct.pack("<I", PAK_MAGIC)
    relative_offset = tail.rfind(signature)
    if relative_offset < 0:
        raise PakError("pak footer magic was not found")

    footer = tail[relative_offset:]
    if len(footer) < 45:
        raise PakError("truncated pak footer")

    magic, version, index_offset, index_size = struct.unpack_from(
        "<IIQQ", footer, 0
    )
    if magic != PAK_MAGIC:
        raise PakError(f"unexpected pak magic: 0x{magic:08X}")
    if version < 10:
        raise PakError(f"pak version {version} does not use the supported index")
    if index_offset + index_size > file_size:
        raise PakError("main index points outside the pak")

    compression_methods: list[str | None] = []
    compression_data = footer[44:]
    for index in range(5):
        raw_name = compression_data[index * 32 : (index + 1) * 32]
        name = raw_name.split(b"\0", 1)[0].decode("ascii", errors="replace")
        compression_methods.append(name or None)

    # Version 11 stores the encrypted-index byte immediately before the magic.
    encrypted_index = relative_offset > 0 and tail[relative_offset - 1] != 0

    return PakFooter(
        version=version,
        index_offset=index_offset,
        index_size=index_size,
        index_hash=footer[24:44],
        encrypted_index=encrypted_index,
        compression_methods=tuple(compression_methods),
    )


def read_secondary_index_descriptor(reader: BufferReader) -> tuple[int, int, bytes] | None:
    if reader.u32() == 0:
        return None
    return reader.u64(), reader.u64(), reader.read(20)


def read_encoded_entry(reader: BufferReader, path: str) -> PakEntry:
    bits = reader.u32()
    encoded_compression = (bits >> 23) & 0x3F
    compression_slot = encoded_compression - 1 if encoded_compression else None
    encrypted = bool(bits & (1 << 22))
    block_count = (bits >> 6) & 0xFFFF
    compression_block_size = bits & 0x3F
    if compression_block_size == 0x3F:
        compression_block_size = reader.u32()
    else:
        compression_block_size <<= 11

    def variable_int(bit: int) -> int:
        return reader.u32() if bits & (1 << bit) else reader.u64()

    offset = variable_int(31)
    uncompressed_size = variable_int(30)
    compressed_size = (
        uncompressed_size if compression_slot is None else variable_int(29)
    )

    if block_count == 1 and not encrypted:
        block_sizes = (compressed_size,)
    elif block_count:
        block_sizes = tuple(reader.u32() for _ in range(block_count))
    else:
        block_sizes = ()

    return PakEntry(
        path=path,
        offset=offset,
        compressed_size=compressed_size,
        uncompressed_size=uncompressed_size,
        compression_slot=compression_slot,
        encrypted=encrypted,
        compression_block_size=compression_block_size,
        compressed_block_sizes=block_sizes,
    )


def read_unencoded_entry(reader: BufferReader, path: str) -> PakEntry:
    offset = reader.u64()
    compressed_size = reader.u64()
    uncompressed_size = reader.u64()
    encoded_compression = reader.u32()
    compression_slot = encoded_compression - 1 if encoded_compression else None
    reader.read(20)  # SHA-1 stored in the full entry.

    block_sizes: tuple[int, ...] = ()
    if compression_slot is not None:
        block_count = reader.u32()
        sizes: list[int] = []
        for _ in range(block_count):
            block_start = reader.u64()
            block_end = reader.u64()
            sizes.append(block_end - block_start)
        block_sizes = tuple(sizes)

    encrypted = reader.u8() != 0
    compression_block_size = reader.u32()
    return PakEntry(
        path=path,
        offset=offset,
        compressed_size=compressed_size,
        uncompressed_size=uncompressed_size,
        compression_slot=compression_slot,
        encrypted=encrypted,
        compression_block_size=compression_block_size,
        compressed_block_sizes=block_sizes,
    )


def read_pak_catalog(path: Path) -> PakCatalog:
    with path.open("rb") as stream:
        stream.seek(0, 2)
        file_size = stream.tell()
        footer = read_footer(stream, file_size)
        if footer.encrypted_index:
            raise PakError("encrypted index is not supported")

        main_index = read_exact_at(
            stream, footer.index_offset, footer.index_size
        )
        if hashlib.sha1(main_index).digest() != footer.index_hash:
            raise PakError("main index SHA-1 mismatch")

        reader = BufferReader(main_index)
        mount_point = reader.unreal_string()
        declared_entries = reader.u32()
        reader.u64()  # Path hash seed.

        read_secondary_index_descriptor(reader)  # Path hash index.
        full_directory = read_secondary_index_descriptor(reader)
        if full_directory is None:
            raise PakError("pak has no full directory index")

        full_offset, full_size, full_hash = full_directory
        if full_offset + full_size > file_size:
            raise PakError("full directory index points outside the pak")
        full_index = read_exact_at(stream, full_offset, full_size)
        if hashlib.sha1(full_index).digest() != full_hash:
            raise PakError("full directory index SHA-1 mismatch")

        encoded_entries_size = reader.u32()
        encoded_entries = reader.read(encoded_entries_size)
        non_encoded_entry_count = reader.u32()
        non_encoded_entries: list[PakEntry] = []
        for index in range(non_encoded_entry_count):
            non_encoded_entries.append(
                read_unencoded_entry(reader, f"<non-encoded:{index}>")
            )

    directory_reader = BufferReader(full_index)
    directory_count = directory_reader.u32()
    if directory_count > MAX_DIRECTORY_COUNT:
        raise PakError(f"unreasonable directory count: {directory_count}")

    indexed_paths: list[tuple[str, int]] = []
    for _ in range(directory_count):
        directory = directory_reader.unreal_string().lstrip("/")
        file_count = directory_reader.u32()
        if file_count > MAX_FILE_COUNT:
            raise PakError(f"unreasonable file count: {file_count}")
        for _ in range(file_count):
            filename = directory_reader.unreal_string()
            encoded_entry_offset = directory_reader.i32()
            indexed_paths.append((directory + filename, encoded_entry_offset))

    if len(indexed_paths) != declared_entries:
        raise PakError(
            "entry count mismatch: "
            f"declared={declared_entries} directory_index={len(indexed_paths)}"
        )

    entries: list[PakEntry] = []
    encoded_reader = BufferReader(encoded_entries)
    for asset_path, encoded_entry_offset in indexed_paths:
        if encoded_entry_offset == -(2**31):
            continue
        if encoded_entry_offset >= 0:
            encoded_reader.pos = encoded_entry_offset
            entries.append(read_encoded_entry(encoded_reader, asset_path))
            continue

        non_encoded_index = -encoded_entry_offset - 1
        if non_encoded_index >= len(non_encoded_entries):
            raise PakError(
                f"invalid non-encoded entry index for {asset_path}: "
                f"{non_encoded_index}"
            )
        source = non_encoded_entries[non_encoded_index]
        entries.append(
            PakEntry(
                path=asset_path,
                offset=source.offset,
                compressed_size=source.compressed_size,
                uncompressed_size=source.uncompressed_size,
                compression_slot=source.compression_slot,
                encrypted=source.encrypted,
                compression_block_size=source.compression_block_size,
                compressed_block_sizes=source.compressed_block_sizes,
            )
        )

    return PakCatalog(
        mount_point=mount_point,
        version=footer.version,
        declared_entries=declared_entries,
        compression_methods=footer.compression_methods,
        entries=tuple(entries),
    )


def serialized_entry_size(entry: PakEntry) -> int:
    size = 8 + 8 + 8 + 4 + 20 + 1 + 4
    if entry.compression_slot is not None:
        size += 4 + 16 * len(entry.compressed_block_sizes)
    return size


def decompress_entry(data: bytes, entry: PakEntry, method: str | None) -> bytes:
    if entry.encrypted:
        raise PakError("encrypted file payload is not supported")
    if entry.compression_slot is None:
        return data
    if not method:
        raise PakError(f"compression slot {entry.compression_slot} has no name")

    block_sizes = entry.compressed_block_sizes or (len(data),)
    blocks: list[bytes] = []
    position = 0
    for block_size in block_sizes:
        block = data[position : position + block_size]
        if len(block) != block_size:
            raise PakError("compressed block points outside the file payload")
        position += block_size
        if method.lower() == "zlib":
            blocks.append(zlib.decompress(block))
        elif method.lower() == "gzip":
            blocks.append(gzip.decompress(block))
        else:
            raise PakError(f"unsupported compression method: {method}")

    output = b"".join(blocks)
    if len(output) != entry.uncompressed_size:
        raise PakError(
            f"decompressed size mismatch: expected={entry.uncompressed_size} "
            f"actual={len(output)}"
        )
    return output


def extract_entry(pak_path: Path, catalog: PakCatalog, entry: PakEntry) -> bytes:
    method = (
        catalog.compression_methods[entry.compression_slot]
        if entry.compression_slot is not None
        and entry.compression_slot < len(catalog.compression_methods)
        else None
    )
    with pak_path.open("rb") as stream:
        payload_offset = entry.offset + serialized_entry_size(entry)
        payload = read_exact_at(stream, payload_offset, entry.compressed_size)
    return decompress_entry(payload, entry, method)


def iter_paks(directory: Path) -> Iterator[Path]:
    yield from sorted(directory.glob("*.pak"), key=lambda path: path.name.lower())


def normalize_asset_path(value: str) -> str:
    path = value.replace("\\", "/")
    if path.startswith("/Game/"):
        path = "AtomicHeart/Content/" + path.removeprefix("/Game/")
    if not path.lower().endswith((".uasset", ".uexp", ".ubulk")):
        path += ".uasset"
    return path.lstrip("/")


def logical_asset_path(catalog: PakCatalog, entry: PakEntry) -> str:
    mount = catalog.mount_point.replace("../", "").strip("/")
    if mount and not entry.path.lower().startswith(mount.lower() + "/"):
        return mount + "/" + entry.path
    return entry.path


def inspect_assets(args: argparse.Namespace) -> int:
    requested = {
        normalize_asset_path(value).lower(): normalize_asset_path(value)
        for value in args.asset
    }
    found: set[str] = set()
    failures = 0

    for pak_path in iter_paks(args.paks):
        try:
            catalog = read_pak_catalog(pak_path)
        except (OSError, PakError) as error:
            failures += 1
            print(f"ERROR {pak_path.name}: {error}")
            continue

        for entry in catalog.entries:
            logical_path = logical_asset_path(catalog, entry)
            key = logical_path.lower()
            if key not in requested:
                continue
            found.add(key)
            method = (
                catalog.compression_methods[entry.compression_slot]
                if entry.compression_slot is not None
                and entry.compression_slot < len(catalog.compression_methods)
                else "none"
            )
            print(
                f"ASSET pak={pak_path.name} path={logical_path} "
                f"offset={entry.offset} compressed={entry.compressed_size} "
                f"uncompressed={entry.uncompressed_size} compression={method} "
                f"encrypted={entry.encrypted} blocks={len(entry.compressed_block_sizes)}"
            )
            if args.extract_dir is None:
                continue

            try:
                data = extract_entry(pak_path, catalog, entry)
            except (OSError, PakError, zlib.error) as error:
                failures += 1
                print(f"ERROR extracting {logical_path}: {error}")
                continue

            output_path = args.extract_dir / logical_path
            output_path.parent.mkdir(parents=True, exist_ok=True)
            output_path.write_bytes(data)
            print(f"EXTRACTED path={output_path} bytes={len(data)}")

    missing = sorted(set(requested) - found)
    for key in missing:
        print(f"MISSING {requested[key]}")
    return 1 if failures or missing else 0


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--paks",
        type=Path,
        default=Path(
            r"C:\Program Files (x86)\Steam\steamapps\common\Atomic Heart"
            r"\AtomicHeart\Content\Paks"
        ),
        help="Atomic Heart Paks directory",
    )
    parser.add_argument(
        "--output",
        type=Path,
        default=Path("reports/atomic-heart-pak-index.tsv"),
        help="TSV catalog to create",
    )
    parser.add_argument(
        "--contains",
        action="append",
        default=[],
        help="Only write paths containing this text; may be repeated",
    )
    parser.add_argument(
        "--asset",
        action="append",
        default=[],
        help="Inspect an exact archive path or /Game path; may be repeated",
    )
    parser.add_argument(
        "--extract-dir",
        type=Path,
        help="Extract requested --asset files below this directory",
    )
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    if not args.paks.is_dir():
        raise SystemExit(f"Paks directory not found: {args.paks}")
    if args.extract_dir is not None and not args.asset:
        raise SystemExit("--extract-dir requires at least one --asset")
    if args.asset:
        return inspect_assets(args)

    filters = tuple(value.lower() for value in args.contains)
    args.output.parent.mkdir(parents=True, exist_ok=True)

    total_entries = 0
    written_entries = 0
    failures = 0
    with args.output.open("w", encoding="utf-8", newline="\n") as output:
        output.write("pak\tversion\tmount_point\tpath\n")
        for pak_path in iter_paks(args.paks):
            try:
                catalog = read_pak_catalog(pak_path)
            except (OSError, PakError) as error:
                failures += 1
                print(f"ERROR {pak_path.name}: {error}")
                continue

            total_entries += catalog.declared_entries
            selected = 0
            for entry in catalog.entries:
                asset_path = entry.path
                if filters and not all(value in asset_path.lower() for value in filters):
                    continue
                output.write(
                    f"{pak_path.name}\t{catalog.version}\t"
                    f"{catalog.mount_point}\t{asset_path}\n"
                )
                written_entries += 1
                selected += 1

            print(
                f"OK {pak_path.name}: version={catalog.version} "
                f"entries={catalog.declared_entries} selected={selected}"
            )

    print(
        f"DONE paks={len(tuple(iter_paks(args.paks)))} failures={failures} "
        f"entries={total_entries} written={written_entries} output={args.output}"
    )
    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main())
