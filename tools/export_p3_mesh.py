"""Export observed UE4.27 cooked skeletal LOD0 buffers to private preview JSON.

Standard-library only. Reads explicit local .uasset/.uexp/.ubulk copies; does not
open the game or modify archives. Unsupported layouts fail closed. The variable
influence buffer follows UE4.27 SkinWeightVertexBuffer.cpp (lookup >> 8 / & 255),
which stock UModel build 1590 deliberately asserts is unsupported.

Format cross-check: gildor2/UEViewer commit
a0bfb468d42be831b126632fd8a0ae6b3614f981, Unreal/UnrealMesh/UnMesh4.cpp.
"""
from __future__ import annotations

import argparse
from collections import Counter
import hashlib
import json
import math
from pathlib import Path
import re
import struct

if __package__:
    from .scan_paks import BufferReader, PakError
else:
    import sys

    sys.path.insert(0, str(Path(__file__).resolve().parent))
    from scan_paks import BufferReader, PakError

ROOT = Path(__file__).resolve().parents[1]
MAX_BYTES = 256 * 1024 * 1024


def check(condition, message):
    if not condition:
        raise PakError(message)


class Reader(BufferReader):
    def unpack(self, fmt):
        values = struct.unpack("<" + fmt, self.read(struct.calcsize("<" + fmt)))
        return values[0] if len(values) == 1 else values

    def boolean(self):
        value = self.i32()
        check(value in (0, 1), "invalid serialized bool")
        return bool(value)

    def array(self, fmt, maximum=2_000_000):
        count = self.i32()
        check(0 <= count <= maximum, "array count exceeds bound")
        size = struct.calcsize("<" + fmt)
        return [item[0] for item in struct.iter_unpack("<" + fmt, self.read(count * size))]

    def bulk(self, sizes, maximum=8_000_000):
        size, count = self.unpack("ii")
        check(size in sizes and 0 <= count <= maximum, "unsupported bulk array metadata")
        return size, count, self.read(size * count)

    def strip(self):
        global_flags, class_flags = self.unpack("BB")
        check(not global_flags & 2, "server-stripped data has no preview geometry")
        return class_flags


def bounded_read(path):
    check(path.is_file() and path.stat().st_size <= MAX_BYTES, "missing/oversized input: " + str(path))
    return path.read_bytes()


def name_table(header):
    r = Reader(header)
    check(r.u32() == 0x9E2A83C1, "not an Unreal package")
    check(tuple(r.i32() for _ in range(4)) == (-7, 0, 0, 0), "unsupported package version")
    check(r.i32() == 0, "unsupported custom-version container")
    check(r.i32() == len(header), "requires split cooked header")
    r.unreal_string()
    check(r.u32() & 0x80000000, "requires filtered cooked layout")
    count, offset = r.i32(), r.i32()
    check(0 < count < 100_000 and r.pos <= offset < len(header), "invalid name table")
    r.pos = offset
    result = []
    for _ in range(count):
        result.append(r.unreal_string())
        r.read(4)
    return result


def cross(a, b):
    return [a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0]]


def rotate(q, v):
    t = [2*x for x in cross(q[:3], v)]
    u = cross(q[:3], t)
    return [v[i] + q[3]*t[i] + u[i] for i in range(3)]


def multiply(a, b):
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return [aw*bx+ax*bw+ay*bz-az*by, aw*by-ax*bz+ay*bw+az*bx,
            aw*bz+ax*by-ay*bx+az*bw, aw*bw-ax*bx-ay*by-az*bz]


def reference_skeleton(data, names, root_name="root"):
    """Find a unique *complete* reference skeleton, validating its trailing map.

    Export properties/morph targets vary. Candidate discovery uses a root record,
    then verifies every parent, transform and name-to-index entry, and the cooked
    LOD header. This is not a naked substring-based claim about bone membership.
    """
    check(root_name in names, "root FName absent: " + root_name)
    marker = struct.pack("<IIi", names.index(root_name), 0, -1)
    candidates = []
    start = 0
    while True:
        offset = data.find(marker, start)
        if offset < 0:
            break
        start = offset + 1
        if offset < 4:
            continue
        try:
            r = Reader(data)
            r.pos = offset - 4
            count = r.i32()
            check(1 <= count <= 4096, "bone count")
            bones = []
            for index in range(count):
                name, number, parent = r.unpack("iii")
                check(0 <= name < len(names) and 0 <= number < 10000, "bone FName")
                check(parent == -1 if index == 0 else 0 <= parent < index, "bone parent ordering")
                bones.append(dict(name=names[name] + (f"_{number-1}" if number else ""), parent=parent))
            check(len({bone["name"] for bone in bones}) == count, "duplicate bone names")
            check(r.i32() == count, "reference transform count")
            for bone in bones:
                values = r.unpack("10f")
                check(all(math.isfinite(v) for v in values), "nonfinite reference transform")
                check(abs(sum(v*v for v in values[:4])-1) < .001, "reference quaternion norm")
                check(all(1e-6 <= abs(v) <= 1000 for v in values[7:]), "unsupported reference scale")
                q, p, scale = list(values[:4]), list(values[4:7]), list(values[7:])
                bone["local_p"], bone["local_q"], bone["local_s"] = p, q, scale
                if bone["parent"] >= 0:
                    parent = bones[bone["parent"]]
                    p = [a+b for a, b in zip(parent["p"], rotate(parent["q"],
                         [parent["s"][i]*p[i] for i in range(3)]))]
                    q = multiply(parent["q"], q)
                    scale = [parent["s"][i]*scale[i] for i in range(3)]
                bone["p"], bone["q"], bone["s"] = p, q, scale
            check(r.i32() == count, "reference name map count")
            seen = set()
            for _ in range(count):
                name, number, index = r.unpack("iii")
                check(0 <= name < len(names) and 0 <= index < count and number >= 0, "reference map")
                expanded = names[name] + (f"_{number-1}" if number else "")
                check(expanded == bones[index]["name"] and index not in seen, "reference map mismatch")
                seen.add(index)
            check(r.boolean(), "not cooked")
            lods = r.i32()
            check(1 <= lods <= 16, "LOD count")
            candidates.append((bones, r.pos, lods))
        except (PakError, struct.error):
            continue
    check(len(candidates) == 1, "expected one validated reference skeleton; found " + str(len(candidates)))
    return candidates[0]


def sections_lod0(data, offset, bone_count):
    r = Reader(data)
    r.pos = offset
    r.strip()
    check(not r.boolean(), "LOD0 cooked out")
    inline = r.boolean()
    required = r.array("H", 4096)
    check(all(index < bone_count for index in required), "required bone index")
    count = r.i32()
    check(1 <= count <= 256, "section count")
    sections = []
    for _ in range(count):
        flags = r.strip()
        material = r.unpack("H")
        first_index, triangles = r.unpack("II")
        r.boolean()  # Recompute tangents.
        check(r.unpack("B") <= 3, "tangent mask")
        r.boolean()  # Cast shadow.
        first_vertex = r.u32()
        check(r.i32() == 0, "cloth mapping sections unsupported")
        palette = r.array("H", 4096)
        vertices, influences = r.unpack("ii")
        check(palette and all(index < bone_count for index in palette), "section bone palette")
        check(0 < vertices <= 2_000_000 and 1 <= influences <= 32, "section vertex metadata")
        r.read(2 + 16 + 4)  # Clothing asset index, GUID, clothing LOD.
        if not flags & 1:
            r.array("I")  # Duplicated vertex indices.
            r.array("Q")  # Length/index pairs.
        disabled = r.boolean()
        sections.append(dict(material=material, first_index=first_index, triangles=triangles,
                             first_vertex=first_vertex, vertices=vertices,
                             bone_palette=palette, max_influences=influences, disabled=disabled))
    active = r.array("H", 4096)
    check(all(index < bone_count for index in active), "active bone index")
    buffer_size = r.u32()
    check(buffer_size <= MAX_BYTES, "LOD buffer bound")
    if inline:
        return sections, data[r.pos:], dict(inline=True, buffer_size=buffer_size)
    flags, count, size = r.unpack("III")
    bulk_offset = r.unpack("q")
    check(not flags & 8 and not flags & 2, "unsupported compressed/unused bulk data")
    check(count == size == buffer_size and bulk_offset >= 0, "streamed LOD bulk descriptor")
    return sections, None, dict(inline=False, buffer_size=buffer_size, bulk_offset=bulk_offset)


def streamed_buffers(data, render_attributes=False):
    r = Reader(data)
    r.strip()
    index_size = r.unpack("B")
    check(index_size in (2, 4), "index width")
    size, index_count, raw = r.bulk((index_size,))
    check(index_count % 3 == 0, "triangle index count")
    indices = [item[0] for item in struct.iter_unpack("<H" if size == 2 else "<I", raw)]
    stride, vertex_count = r.unpack("II")
    check(stride == 12 and 0 < vertex_count <= 2_000_000, "position metadata")
    _, count, raw = r.bulk((12,))
    check(count == vertex_count, "position count")
    positions = [list(item) for item in struct.iter_unpack("<3f", raw)]
    check(all(all(math.isfinite(v) and abs(v) <= 1e6 for v in p) for p in positions), "position bounds")
    check(not indices or max(indices) < vertex_count, "vertex index bound")
    r.strip()
    uv_count, static_count = r.unpack("II")
    full_uv, high_tangent = r.boolean(), r.boolean()
    check(1 <= uv_count <= 8 and static_count == vertex_count, "static vertex metadata")
    _, count, raw_tangents = r.bulk((16 if high_tangent else 8,))
    check(count == vertex_count, "tangent count")
    _, count, raw_uv = r.bulk((8 if full_uv else 4,))
    check(count == vertex_count * uv_count, "UV count")
    uvfmt = "2f" if full_uv else "2e"
    uvstride = struct.calcsize("<" + uvfmt) * uv_count
    uv = [list(struct.unpack_from("<" + uvfmt, raw_uv, i*uvstride)) for i in range(vertex_count)]
    r.strip()
    variable = r.boolean()
    max_influences, bone_entries, skin_vertices = r.unpack("III")
    index16 = r.boolean()
    check(1 <= max_influences <= 32 and skin_vertices == vertex_count, "skin metadata")
    _, weight_bytes, weights = r.bulk((1,))
    check(weight_bytes == bone_entries * (3 if index16 else 2), "skin byte count")
    r.strip()
    lookup_vertices = r.u32()
    _, count, lookup = r.bulk((4,))
    check(lookup_vertices in (0, vertex_count) and count == lookup_vertices, "lookup vertex count")
    check(not variable or lookup_vertices == vertex_count, "variable weights require lookup")
    influences = []
    histogram = Counter()
    for index in range(vertex_count):
        if variable:
            packed = struct.unpack_from("<I", lookup, index*4)[0]
            offset, n = packed >> 8, packed & 255
        else:
            n = max_influences
            offset = index*n*(3 if index16 else 2)
        check(1 <= n <= max_influences and offset+n*(3 if index16 else 2) <= len(weights), "weight lookup bounds")
        ids = list(struct.unpack_from("<" + str(n) + ("H" if index16 else "B"), weights, offset))
        values = list(weights[offset+n*(2 if index16 else 1):offset+n*(3 if index16 else 2)])
        check(sum(values) == 255, "vertex weights do not sum to 255")
        influences.append([(bone, weight/255) for bone, weight in zip(ids, values) if weight])
        histogram[len(influences[-1])] += 1
    metadata=dict(variable_influences=variable,
        bone_index_bytes=2 if index16 else 1, max_influences=max_influences,
        influence_histogram=dict(histogram), decoded_stream_bytes=r.pos)
    if render_attributes:
        maximum=32767 if high_tangent else 127
        tangents=[]; normals=[]; bitangents=[]
        for row in struct.iter_unpack('<8h' if high_tangent else '<8b',raw_tangents):
            def normal(v):
                length=math.sqrt(sum(x*x for x in v))
                check(length>1e-6,'degenerate imported tangent')
                return [x/length for x in v]
            x=normal([v/maximum for v in row[:3]])
            z=normal([v/maximum for v in row[4:7]])
            y=[v*(1 if row[7]>=0 else -1) for v in cross(z,x)]
            tangents.append(x); normals.append(z); bitangents.append(y)
        channels=[[list(struct.unpack_from('<'+uvfmt,raw_uv,i*uvstride+c*struct.calcsize('<'+uvfmt)))
                   for c in range(uv_count)] for i in range(vertex_count)]
        r.strip(); stride,colors_count=r.unpack('II')
        check(colors_count in (0,vertex_count),'vertex color count')
        colors=[]
        if colors_count:
            check(stride==4,'vertex color stride')
            _,count,color_data=r.bulk((4,))
            check(count==vertex_count,'vertex color buffer count')
            colors=[[red,green,blue,alpha] for blue,green,red,alpha in struct.iter_unpack('<4B',color_data)]
        metadata['render_attributes']=dict(tangents=tangents,normals=normals,bitangents=bitangents,
                                           uv_channels=channels,colors=colors)
    return positions,indices,influences,uv,metadata


def export_mesh(path, root_name="root", render_attributes=False):
    path = path.resolve()
    check(path.is_relative_to(ROOT / "local") and path.suffix == ".uasset", "input must be an explicit local .uasset copy")
    header = bounded_read(path)
    payload_path = path.with_suffix(".uexp")
    payload = bounded_read(payload_path)
    skeleton, offset, lod_count = reference_skeleton(payload, name_table(header), root_name)
    sections, streamed, meta = sections_lod0(payload, offset, len(skeleton))
    sources = [(path, header), (payload_path, payload)]
    if streamed is None:
        bulk_path = path.with_suffix(".ubulk")
        bulk = bounded_read(bulk_path)
        sources.append((bulk_path, bulk))
        start = meta["bulk_offset"]
        check(start + meta["buffer_size"] <= len(bulk), "LOD bulk range")
        streamed = bulk[start:start+meta["buffer_size"]]
    positions, indices, influences, uv, skin_meta = streamed_buffers(streamed,render_attributes)
    joints, weights = [None]*len(positions), [None]*len(positions)
    covered_indices = [False]*len(indices)
    triangle_materials = [0]*(len(indices)//3)
    for section in sections:
        first, count = section["first_vertex"], section["vertices"]
        check(first+count <= len(positions), "section vertex range")
        for vertex in range(first, first+count):
            check(joints[vertex] is None, "overlapping section vertices")
            palette = section["bone_palette"]
            check(all(bone < len(palette) for bone, _ in influences[vertex]), "section-relative influence bound")
            joints[vertex] = [skeleton[palette[bone]]["name"] for bone, _ in influences[vertex]]
            weights[vertex] = [weight for _, weight in influences[vertex]]
        begin, end = section["first_index"], section["first_index"]+section["triangles"]*3
        check(begin % 3 == 0 and end <= len(indices), "section triangle range")
        check(all(first <= index < first+count for index in indices[begin:end]), "triangle crosses section vertex palette")
        check(not any(covered_indices[begin:end]), "overlapping section triangles")
        covered_indices[begin:end] = [True]*(end-begin)
        triangle_materials[begin//3:end//3] = [section["material"]]*section["triangles"]
    check(all(bone is not None for bone in joints) and all(covered_indices), "incomplete section coverage")
    asset = "/Game/" + path.as_posix().split("/Content/", 1)[1][:-7] if "/Content/" in path.as_posix() else None
    return dict(name=path.stem, asset=asset, positions=positions,
                render_attributes=skin_meta.pop('render_attributes',None),
                triangles=[indices[i:i+3] for i in range(0, len(indices), 3)],
                joints=joints, weights=weights, uv=uv, triangle_materials=triangle_materials,
                skeleton=skeleton, sections=sections,
                metadata=dict(lod=0, lod_count=lod_count, **meta, **skin_meta,
                    sources=[dict(path=str(p.relative_to(ROOT)), sha256=hashlib.sha256(data).hexdigest()) for p, data in sources]))


def weapon_profiles(path):
    """Read complete assemblies, including assets shared by cosmetic variants."""
    source = bounded_read(path).decode("utf-8")
    groups = dict(re.findall(r"inline constexpr std::array<WeaponMesh,\s*\d+>\s+"
                             r"(weapon_meshes_\w+)\{\{(.*?)\}\};", source, re.S))
    ids = {name: int(value) for value, name in re.findall(
        r'\{\s*(\d+)\s*,\s*"[^"]+"\s*,\s*(weapon_meshes_\w+)\s*\}', source)}
    result = {}
    for group, block in groups.items():
        check(group in ids and 1 <= ids[group] <= 255 and ids[group] != 13, "weapon whitelist group")
        pieces = []
        pattern = (r'\{\s*L"(/Game/[^"\n]+)\.[^"\n]+"\s*,\s*'
                   r'L"([^"\n]+)"\s*,\s*(true|false)'
                   r'(?:\s*,\s*L"([^"\n]+)")?\s*\}')
        for asset, skeleton, follow, attachment in re.findall(pattern, block):
            check(asset not in [piece['asset'] for piece in pieces], "duplicate weapon profile mesh")
            pieces.append(dict(asset=asset, skeleton=skeleton, follow=follow=='true', attachment=attachment))
        check(pieces and not pieces[0]['follow'] and not pieces[0]['attachment'], "weapon profile base")
        check(ids[group] not in result, "duplicate weapon profile ID")
        result[ids[group]] = pieces
    check(result, "weapon whitelist empty")
    return result


def weapon_ids(path, profile=None):
    """Map assets to the first profile, or explicitly select a shared variant."""
    profiles = weapon_profiles(path)
    if profile is not None:
        check(profile in profiles, "unknown weapon profile")
        profiles = {profile: profiles[profile]}
    result = {}
    for weapon, pieces in profiles.items():
        for piece in pieces:
            result.setdefault(piece['asset'], weapon)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("assets", type=Path, nargs="+")
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--weapon-whitelist", type=Path,
                        help="Add mesh.weapon IDs from the exact native/include/ghost/visual/weapon_assets.hpp whitelist")
    args = parser.parse_args()
    out = args.out.resolve()
    check(out.is_relative_to(ROOT / "local"), "private geometry output must remain under local/")
    meshes = []
    ids = weapon_ids(args.weapon_whitelist) if args.weapon_whitelist else None
    for path in args.assets:
        mesh = export_mesh(path)
        if ids is not None:
            check(mesh["asset"] in ids, "mesh is not in the supplied weapon whitelist")
            mesh["weapon"] = ids[mesh["asset"]]
        meshes.append(mesh)
        print(f"{mesh['name']}: {len(mesh['positions'])} vertices, {len(mesh['triangles'])} triangles, "
              f"{len(mesh['skeleton'])} bones, variable={mesh['metadata']['variable_influences']}")
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(dict(schema="ah-cooked-skeletal-preview-v1", units="centimeters",
        quaternion="xyzw", skeleton_space="component reference", meshes=meshes),
        ensure_ascii=True, separators=(",", ":"), allow_nan=False) + "\n", encoding="utf-8")
    print(f"Saved {out.relative_to(ROOT)} ({out.stat().st_size} bytes)")


if __name__ == "__main__":
    main()
