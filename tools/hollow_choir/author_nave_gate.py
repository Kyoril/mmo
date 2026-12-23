# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""Fit the animated bronze nave seal to G1 only. Rebuild Test nav with -p afterwards."""
import argparse
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/world'))
from worldkit.formats.chunks import chunk_bytes, iter_chunks, str16_bytes
from worldkit.dressing import editor_running, write_atomic
from worldkit.data import load_proto_modules

CLIENT = ROOT / 'data/client'
DATA = ROOT / 'data/editor/data'
MESH = 'Models/Dungeon/ChoirNaveGate.hmsh'
SCALE = 2.26
POSITION = (-27.18, .965, 0.0)


def bronze_door():
    # Keep both skinned leaves, their bone weights, the Open clip and the collision BVH.
    source = CLIENT / 'Models/Dungeon/Door_01.hmsh'
    old = str16_bytes('Models/Default.hmat')
    new = str16_bytes('Models/Dungeon/Door_01.hmat')
    output = bytearray()
    leaves = 0
    for magic, payload in iter_chunks(source.read_bytes(), str(source)):
        data = bytes(payload)
        if magic == b'SUBM':
            offset = 1 + data[0]
            assert data[offset:].startswith(old)
            data = data[:offset] + new + data[offset+len(old):]
            leaves += 1
        output.extend(chunk_bytes(magic, data))
    assert leaves == 2
    return bytes(output)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--apply', action='store_true')
    args = parser.parse_args()
    modules = load_proto_modules()
    import object_display_pb2

    originals = {}
    updates = {}

    def read(path, cls):
        originals[path] = path.read_bytes()
        table = cls.FromString(originals[path])
        updates[path] = table
        return table

    objects = read(DATA / 'objects.data', modules['objects'].Objects)
    display_id, object_id = 24, 51
    gate = next((o for o in objects.entry if o.id == object_id), None)
    if gate is None:
        gate = objects.entry.add()
        gate.CopyFrom(next(o for o in objects.entry if o.id == 14))
        gate.id = object_id
        gate.displayid = display_id
    assert gate.type == 1 and gate.displayid == display_id and gate.flags == 4
    gate.scale = SCALE

    for folder in (DATA, CLIENT / 'ClientDB'):
        # The two map catalogs may differ outside the dungeon. Patch each independently.
        displays = read(folder / 'object_displays.data', object_display_pb2.ObjectDisplayData)
        display = next((r for r in displays.entry if r.id == display_id), None)
        if display is None:
            displays.entry.add(id=display_id, name='Hollow Choir - Bronze Nave Gate', filename=MESH)
        else:
            assert display.filename == MESH
        maps = read(folder / 'maps.data', modules['maps'].Maps)
        dungeon = next(m for m in maps.entry if m.id == 1)
        seal, = [s for s in dungeon.objectspawns if s.name == 'HollowChoir_G1']
        assert seal.objectentry in (14, object_id) and seal.location.rotationw == 1
        seal.objectentry = object_id
        seal.location.positionx, seal.location.positiony, seal.location.positionz = POSITION

    mesh = bronze_door()
    assert not (CLIENT / MESH).exists() or (CLIENT / MESH).read_bytes() == mesh
    assert all(t.IsInitialized() for t in updates.values())
    if args.apply:
        if editor_running() or any(p.read_bytes() != b for p, b in originals.items()):
            sys.exit('Editor open or catalogs changed')
        write_atomic(CLIENT / MESH, mesh)
        for path, table in updates.items():
            if table != type(table).FromString(originals[path]):
                write_atomic(path, table.SerializeToString())
                assert type(table).FromString(path.read_bytes()) == table
    print('HollowChoir_G1', object_id, display_id, POSITION, SCALE, 'applied' if args.apply else 'dry run')


if __name__ == '__main__':
    main()

