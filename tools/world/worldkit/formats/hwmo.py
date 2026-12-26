# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""World model (.hwmo) bounds and mesh references, mirroring src/shared/scene_graph/world_model_serializer.cpp.

Every magic is written byte-reversed (REVM, DHOM, PGOM, ...). DHOM (MOHD) is 64 bytes with the model
AABB at offset 32 (min 3f, max 3f). A PGOM (MOGP) group payload is a 68-byte header followed by
sub-chunks; its FRMM (MMRF) sub-chunk lists the group's mesh references: u32 count, then per ref
strz32 mesh, strz32 name, strz32 material override, 3f position, 4f rotation (w,x,y,z), 3f scale,
u8 visible. A group's MNGM sub-chunk is its name, PVCM (MCVP) its containment volumes: u32 count, then per
volume strz32 name, 6f box, u32 plane count, 4f per plane. Portals are VPOM (corners), TPOM (first corner
u16, corner count u16, 10f plane, size and rotation) and RPOM (portal u16, group u16, side i16, filler u16);
a group's header holds its first portal link and their number at offset 36. RWCM (MCWR) places child world
models. RAOM (MOAR) holds the areas, zones inside the model: u32 count, then per area str16 name, u32 zone (0 = the
placement's) and its volumes like PVCM. Doodads (MODD) are not read, and previews draw group meshes only.
"""

from __future__ import annotations

import struct
from dataclasses import dataclass, field
from pathlib import Path

from .chunks import Cursor, FormatError, iter_chunks

VERSIONS = (0x200, 0x201)
_GROUP_HEADER = 68
_GROUP_INTERIOR = 0x2000


@dataclass(frozen=True)
class MeshRef:
    mesh: str
    position: tuple[float, float, float]
    rotation: tuple[float, float, float, float]   # (w, x, y, z)
    scale: tuple[float, float, float]
    visible: bool


@dataclass(frozen=True)
class ChildRef:
    model: str
    position: tuple[float, float, float]
    rotation: tuple[float, float, float, float]   # (w, x, y, z)
    scale: tuple[float, float, float]
    visible: bool


@dataclass
class Group:
    name: str
    flags: int
    mesh_refs: list[MeshRef]
    volumes: list[tuple[tuple[float, float, float], tuple[float, float, float]]]   # boxes of the containment volumes
    portal_links: list[tuple[int, int]]   # (portal index, group it leads to)

    @property
    def interior(self) -> bool:
        return bool(self.flags & _GROUP_INTERIOR)


@dataclass(frozen=True)
class Area:
    name: str
    zone: int   # 0 = the zone of the placement
    volumes: list[tuple[tuple[float, float, float], tuple[float, float, float]]]   # boxes


@dataclass
class WorldModelData:
    version: int
    bounds_min: tuple[float, float, float]
    bounds_max: tuple[float, float, float]
    mesh_refs: list[MeshRef]
    groups: list[Group] = field(default_factory=list)
    portals: list[list[tuple[float, float, float]]] = field(default_factory=list)   # corners in model space
    children: list[ChildRef] = field(default_factory=list)
    areas: list[Area] = field(default_factory=list)


def _placement(cur: Cursor) -> tuple:
    return tuple(cur.f32() for _ in range(3)), tuple(cur.f32() for _ in range(4)), tuple(cur.f32() for _ in range(3)), cur.u8() != 0


def _volumes(cur: Cursor) -> list:
    volumes = []
    for _ in range(cur.u32()):
        cur.strz32()
        box = tuple(cur.f32() for _ in range(6))
        cur.floats(4 * cur.u32())
        volumes.append((box[:3], box[3:]))
    return volumes


def _areas(payload: memoryview, source: str) -> list[Area]:
    cur = Cursor(payload, source, b"RAOM")
    return [Area(cur.str16(), cur.u32(), _volumes(cur)) for _ in range(cur.u32())]


def _children(payload: memoryview, source: str) -> list[ChildRef]:
    cur = Cursor(payload, source, b"RWCM")
    children = []
    for _ in range(cur.u32()):
        model = cur.strz32()
        cur.strz32()   # instance name
        children.append(ChildRef(model, *_placement(cur)))
    return children


def _portals(corners: memoryview, infos: memoryview, source: str) -> list:
    cur = Cursor(corners, source, b"VPOM")
    points = [tuple(cur.f32() for _ in range(3)) for _ in range(cur.u32())]
    cur = Cursor(infos, source, b"TPOM")
    portals = []
    for _ in range(cur.u32()):
        first, count = cur.u16(), cur.u16()
        cur.floats(10)
        portals.append(points[first:first + count])
    return portals


def _portal_links(payload: memoryview, source: str) -> list[tuple[int, int]]:
    cur = Cursor(payload, source, b"RPOM")
    links = []
    for _ in range(cur.u32()):
        links.append((cur.u16(), cur.u16()))
        cur.u32()   # side, filler
    return links


def _mesh_refs(payload: memoryview, source: str) -> list[MeshRef]:
    cur = Cursor(payload, source, b"FRMM")
    refs = []
    for _ in range(cur.u32()):
        mesh = cur.strz32()
        cur.strz32()   # instance name
        cur.strz32()   # material override
        position = (cur.f32(), cur.f32(), cur.f32())
        rotation = (cur.f32(), cur.f32(), cur.f32(), cur.f32())
        scale = (cur.f32(), cur.f32(), cur.f32())
        refs.append(MeshRef(mesh, position, rotation, scale, cur.u8() != 0))
    if not cur.done():
        raise FormatError(f"{source}: {cur.remaining()} trailing bytes in FRMM")
    return refs


def parse_hwmo(path: Path) -> WorldModelData:
    path = Path(path)
    source = str(path)
    chunks = iter_chunks(path.read_bytes(), source)
    if not chunks or chunks[0][0] != b"REVM":
        raise FormatError(f"{source}: expected a REVM version chunk first")
    version = Cursor(chunks[0][1], source, b"REVM").u32()
    if version not in VERSIONS:
        raise FormatError(f"{source}: unsupported world model version 0x{version:x}")
    bounds = None
    refs: list[MeshRef] = []
    groups: list[Group] = []
    children: list[ChildRef] = []
    areas: list[Area] = []
    by_magic = dict(chunks[1:])   # only groups repeat
    portals = _portals(by_magic[b"VPOM"], by_magic[b"TPOM"], source) if b"VPOM" in by_magic and b"TPOM" in by_magic else []
    links = _portal_links(by_magic[b"RPOM"], source) if b"RPOM" in by_magic else []
    for magic, payload in chunks[1:]:
        if magic == b"DHOM":
            if len(payload) != 64:
                raise FormatError(f"{source}: MOHD header is {len(payload)} bytes, expected 64")
            bounds = (struct.unpack_from("<3f", payload, 32), struct.unpack_from("<3f", payload, 44))
        elif magic == b"PGOM":
            if len(payload) < _GROUP_HEADER:
                raise FormatError(f"{source}: group chunk shorter than its header")
            first_link, link_count = struct.unpack_from("<2H", payload, 36)
            group = Group("", struct.unpack_from("<I", payload, 8)[0], [], [], links[first_link:first_link + link_count])
            groups.append(group)
            for sub_magic, sub in iter_chunks(bytes(payload[_GROUP_HEADER:]), source):
                if sub_magic == b"FRMM":
                    group.mesh_refs = _mesh_refs(sub, source)
                    refs.extend(group.mesh_refs)
                elif sub_magic == b"MNGM":
                    group.name = bytes(sub).rstrip(b"\0").decode("utf-8")
                elif sub_magic == b"PVCM":
                    group.volumes = _volumes(Cursor(sub, source, b"PVCM"))
        elif magic == b"RWCM":
            children = _children(payload, source)
        elif magic == b"RAOM":
            areas = _areas(payload, source)
    if bounds is None:
        raise FormatError(f"{source}: no MOHD header")
    return WorldModelData(version, tuple(bounds[0]), tuple(bounds[1]), refs, groups, portals, children, areas)
