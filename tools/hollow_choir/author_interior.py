# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""Build the Hollow Choir interior from the shared monastery. Dry run by default.

Use --apply for the first installation, --replace to regenerate a previously built
variant after reviewing edits. The Collision test world keeps the bare monastery.
Coordinates in the recipe are Test world coordinates, not model-local.
"""
import argparse
import math
from pathlib import Path
import struct
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/world'))
from worldkit.dressing import editor_running, write_atomic
from worldkit.formats.chunks import chunk_bytes, iter_chunks
from worldkit.formats.hwmo import parse_hwmo
from worldkit.formats.wobj import parse_wobj, wobj_bytes

CLIENT = ROOT / "data/client"
SOURCE = "Models/Dungeon/Monastery_001.hwmo"
TARGET = "Models/Dungeon/HollowChoir_Interior.hwmo"
ENTITY = CLIENT / "Worlds/Test/Test/Entities/8224/5140959699598044752.wobj"
FIRE = "Haven_BrazierFlame"
GOLD, COLD, ICE, VIOLET = 0xff7619, 0x447fef, 0x29b5d5, 0x9042ff
EXTERIOR, ENCLOSED = 0x8, 0x100000   # WorldModelGroupFlags
# The entrance, the only opening to the outside: a rectangle around it where its frame is narrowest (model space)
ENTRANCE_Z, ENTRANCE_X, ENTRANCE_Y = 1.25, (-1.75, 1.75), (-.25, 5.25)


def local(x, y, z):
    return -z, y - 1, x - 8


def string(value):
    data = value.encode()
    return struct.pack("<I", len(data)) + data + b"\0"


def open_entrance(chunks):
    """Gives the hall a portal to the forecourt, an exterior group without geometry, and marks all rooms as enclosed.

    The monastery's portals join its rooms only. Without a way out the forecourt in front of the door is never drawn
    from the hall, and the terrain below the dungeon would be drawn from every room.
    """
    by_magic = {magic: data for magic, data in chunks}   # only groups repeat
    groups = [data for magic, data in chunks if magic == b'PGOM']
    outside = len(groups)
    header = bytearray(68)
    struct.pack_into('<2iI6f', header, 0, -1, -1, EXTERIOR, -6, -1.5, 3, 6, 8, 12)
    for data in groups:
        struct.pack_into('<I', data, 8, struct.unpack_from('<I', data, 8)[0] | ENCLOSED)

    # The hall's volume follows its floor, which reaches out of the door. A camera out there is not in the hall.
    hall = groups[0]
    box = hall.index(b'PVCM') + 8
    count, name = struct.unpack_from('<2I', hall, box)
    assert count == 1
    struct.pack_into('<f', hall, box+8+name+1+20, ENTRANCE_Z)

    groups.append(header + chunk_bytes(b'MNGM', b'Forecourt\0'))
    chunks.append([b'PGOM', groups[-1]])

    corners, portals, links = by_magic[b'VPOM'], by_magic[b'TPOM'], by_magic[b'RPOM']
    corner_count, = struct.unpack_from('<I', corners)
    portal, = struct.unpack_from('<I', portals)
    (left, right), (bottom, top) = ENTRANCE_X, ENTRANCE_Y
    for x, y in ((left, top), (right, top), (right, bottom), (left, bottom)):
        corners.extend(struct.pack('<3f', x, y, ENTRANCE_Z))
    portals.extend(struct.pack('<2H10f', corner_count, 4, 0, 0, 1, 0, right-left, top-bottom, 1, 0, 0, 0))
    struct.pack_into('<I', corners, 0, corner_count+4)
    struct.pack_into('<I', portals, 0, portal+1)

    # The links of a group are consecutive: lay all of them out again
    new_links = {0: [(portal, outside, 1, 0)], outside: [(portal, 0, -1, 0)]}
    laid_out = []
    for index, data in enumerate(groups):
        first, count = struct.unpack_from('<2H', data, 36)
        own = [struct.unpack_from('<2H2h', links, 4+8*i) for i in range(first, first+count)] + new_links.get(index, [])
        struct.pack_into('<2H', data, 36, len(laid_out), len(own))
        laid_out.extend(own)
    links[:] = struct.pack('<I', len(laid_out)) + b''.join(struct.pack('<2H2h', *link) for link in laid_out)
    by_magic[b'IGOM'][:] = struct.pack('<I', len(groups)) + b''.join(bytes(data[8:36]) + struct.pack('<i', -1) for data in groups)
    struct.pack_into('<2I', by_magic[b'DHOM'], 4, len(groups), portal+1)


class Interior:
    def __init__(self):
        self.groups = [[] for _ in range(8)]
        self.lights = []
        self.meshes = {p.stem: p for p in (CLIENT / 'Models/Dungeon').rglob('*.hmsh')}
        for folder in ('Models/FalwynPlains/Props/Furniture', 'Models/Flag_Banner_02', 'Models/Dreamscape/Props'):
            self.meshes.update({p.stem: p for p in (CLIENT / folder).glob('*.hmsh')})

    def add(self, group, name, x, y, z, yaw=0, size=1):
        particle = CLIENT / f'Particles/{name}.hpar'
        asset = particle if particle.is_file() else self.meshes[name]
        angle = math.radians(yaw - 90) / 2
        scale = (size,) * 3 if isinstance(size, (int, float)) else size
        refs = self.groups[group]
        label = f'Choir {group}.{len(refs):02} {name}'
        override = 'Models/Dungeon/ChoirStandard.hmi' if name == 'Flag_Banner_02' else ''
        refs.append(string(asset.relative_to(CLIENT).as_posix()) + string(label) + string(override) +
                    struct.pack('<10fB', *local(x, y, z), math.cos(angle), 0, math.sin(angle), 0, *scale, 1))

    def light(self, x, y, z, color, power, radius, flicker=0, fog=.35):
        self.lights.append(struct.pack('<4BI13f', 0, 1, round(255*flicker), 0, 0xff000000 | color,
                                       *local(x, y, z), power, 0, 0, 0, 1, 0, radius, 30, 45, fog))

    def brazier(self, group, x, y, z, height=1.3):
        self.add(group, 'Pedestal_01', x, y, z, size=(.91, height/2, .91))
        self.add(group, 'SM_hc_Brazier_B', x, y+height, z, size=1.75)
        self.add(group, FIRE, x, y+height+.66, z)
        self.light(x, y+height+1.35, z, GOLD, 3.8, 8.4, .34, .68)

    def vigil(self, group, x, y, z, side=1):
        self.add(group, 'Candlestick_Floor_01', x, y, z, 17*side)
        self.add(group, 'Candles_02', x+.52*side, y, z+.26, 34, 1.28)
        self.add(group, 'Candles_03', x+.17*side, y, z+.68, -14)
        self.light(x+.33*side, y+1.55, z+.36, 0xff8a26, 2.45, 5.2, .23, .42)

    def build(self):
        add, light = self.add, self.light

        # Vestibule. The remaining braziers frame the turn towards the nave.
        light(7, 4, 0, VIOLET, 1.65, 10)
        light(-4, 6, 4, COLD, 2.45, 13, fog=.9)
        light(-13, 5, -4, 0x608add, 1.8, 10)
        add(0, 'Choir_Incense', -4, 3, 3)
        for side in (-1, 1):
            self.brazier(0, -19.6, 1, side*3.75)
            add(0, 'Flag_Banner_02', -20.42, 7.8, side*4.65, 90, .86)
        self.vigil(0, .35, 1, -4.7)
        add(0, 'Bench_01', -13.1, 1, 4.77, -5, 1.28)
        add(0, 'Books_Preset_03', -11.45, 1, 4.6, 25, 1.25)
        add(0, 'SM_hc_Vase_B', -14.95, 1, 4.55)
        # The scriptorium is locked: bars in its four windows, the door and its lock are world objects.
        for x in (-18, -12, 0, 6):
            add(0, 'Bars_01', x, 2.6, 6, 0, (.66, 1.2, 1))
        add(0, 'Candles_02', -3.45, 1, 5.05, 20, 1.25)
        add(0, 'Candles_03', -2.75, 1, 4.95, -30)
        light(-3.2, 2.35, 4.55, 0xff8a26, 1.9, 3.6, .2, .3)

        # Oswin. An interrupted funeral vigil, ending at the empty reliquary.
        light(-6, 9, -18, 0x547ac6, 2.8, 16, fog=.65)
        light(-6, 7, -39, 0xffa43d, 2.45, 10, fog=.9)
        light(-6, 4, -44, 0xff591e, 3.8, 7, .23)
        add(1, 'SM_hc_Grave_A', -6, 1, -43.7, -90, 1.72)
        add(1, 'Choir_Incense', -6, 3.4, -40)
        for side in (-1, 1):
            self.brazier(1, -6+side*5.25, 1, -36.8, 1.7)
            self.vigil(1, -6+side*2.35, 1, -40.45, -side)
            self.vigil(1, -6+side*7.45, 1, -18, -side)
            add(1, 'Flag_Banner_02', -6+side*3, 8.6, -40.81, 0, 1.14)
            for z in (-24, -30):
                add(1, 'SM_hc_Grave_B', -6+side*7.5, 1, z, 180 if side>0 else 0, 1.38)
                add(1, 'Candles_02', -6+side*7.25, 1, z+.96, 22, 1.5)
            light(-6+side*10, 4, -27, 0xd35419, 2, 9, .18)
        add(1, 'Bricks_03', 6.7, 1, -31, 40, .84)
        add(1, 'Column_Ruined_02', 7, 1, -32)

        # Scriptorium. A few occupied desks amid the dark stacks. The fourth book lies on the lectern as a world object.
        add(2, 'Plinth_Square_01', -7, .98, 28.5, 0, (.52, .22, .42))
        # Against the pier: with room behind it, a fighter there would be out of Wystan's sight and end the fight.
        add(2, 'SM_BookStand', -7, 1.35, 29.0, 0, .85)
        for side in (-1, 1):
            self.vigil(2, -7+side*2.35, 1, 28.3, side)
        light(-7, 5.4, 27.4, 0x7f9bdc, 1.35, 7.5, fog=.9)
        for x, z in ((-19, 12), (-7, 24), (5, 12)):
            light(x, 3.4, z, GOLD, 2.4, 8, .2)
        light(-6, 7, 11, COLD, 1.6, 11)
        light(-18, 6, 24, 0x5384ab, 1.7, 10)
        add(2, 'Choir_Incense', -7, 3, 24)

        # Nave. Preserve the entire sunken aisle. Standards hang from the piers.
        for side in (-1, 1):
            for x in (-43, -61, -73):
                add(3, 'Flag_Banner_02', x+1.09, 6.45, side*6, 90, .78)
            self.brazier(3, -35.1, 1, side*5.95, 1.05)
            self.brazier(3, -79, 1, side*8.15, 1.65)
            self.vigil(3, -59.3, 1, side*6.8)
            for x in (-46, -52, -69.9):
                if side > 0 and x == -69.9:
                    continue  # South arch to the cloister stairs.
                add(3, 'Bench_01', x, 1, side*10.2, 90 if side<0 else -90, 1.12)
        # Raking light reveals the bronze relief on both sides of the first seal.
        light(-23.7, 5.3, -1.6, 0xffaa52, 1.75, 6.5)
        light(-30.8, 5.8, 1.5, 0xd3965d, 1.55, 7)
        light(-36, 5, 0, 0x7796ce, 1.42, 11)
        light(-37, 4, 18, GOLD, 2.7, 8, .2)
        light(-37, 5, -18, ICE, 2.15, 9)
        light(-51, 7, -3, 0x477cd6, 3.35, 14, fog=1.2)
        light(-67, 6, 4, 0x496bca, 2.45, 13, fog=.84)
        light(-81, 10, 0, VIOLET, 1.7, 13)
        add(3, 'Choir_Requiem', -51, 3.4, -2.25)
        add(3, 'Choir_Incense', -75, 4, 5)
        add(3, 'SM_hc_Bookcase_Damaged_A', -40.7, 1, -16.3, 5)
        add(3, 'Books_Preset_03', -39.7, 1, -16.5, -27, 1.55)
        add(3, 'Rostrum_01', -37, 1, -21.2)

        # Veyr. A broken organ-like silhouette in the apse. Leave the dais clear.
        for i, height in enumerate((3.7, 5.4, 7.3, 5.4, 3.7)):
            add(3, 'Column_Ruined_01', -104.3+.38*abs(i-2), 5, (i-2)*1.12,
                67*i, (.63, height/6.68, .63))
        light(-99, 7.3, 0, 0xa284eb, 1.6, 5.7)
        add(3, 'SM_hc_Throne', -102, 5, 0, 180, 1.48)
        for side in (-1, 1):
            add(3, 'Flag_Banner_02', -102.72, 11.26, side*3.02, 90, 1.06)
            self.vigil(3, -100.4, 5, side*3.25)
            add(3, 'Choir_Echo', -100.3, 8, side*2)
            light(-92, 7, side*10, 0x483aaf, 1.75, 8)
        light(-103, 9.5, 0, 0xa92cff, 5.7, 9, .09, 1.1)
        light(-93, 10.2, 0, 0x9861ee, 2.6, 11, fog=.6)
        light(-91, 8, -21, GOLD, 2.1, 7, .24)

        # Approach stairs, cloister and the long descent.
        light(-71, 4.5, 15, GOLD, 2.4, 8, .32)
        light(-71, 8.5, 27, GOLD, 2.3, 8, .32)
        light(-91, 15, 30, 0x4887a2, 2.5, 17)
        light(-80, 8, 37, 0x538cd3, 2.45, 11)
        light(-103, 8, 22, 0x36a1aa, 2.5, 10)
        self.brazier(4, -104.48, 5, 33)
        self.vigil(4, -84, 5, 19.48)
        add(4, 'Bricks_03', -104.6, 5, 28.5, -32, .36)
        for x, z in ((-85, 43), (-97, 43), (-111, 45)):
            light(x, 8, z, ICE, 2.3, 8, fog=1)
        add(4, 'Choir_Requiem', -97, 7, 44)
        self.vigil(4, -104.8, 5, 46.7)
        for x in (-88, -100):
            add(4, 'Flag_Banner_02', x, 10.37, 43.08, 0, .82)
        add(4, 'Bench_01', -84, 5, 46.84, 180, 1.26)
        add(4, 'SM_hc_Vase_B', -85.96, 5, 46.9, 20, .87)
        add(4, 'Flag_Banner_02', -91, 11.75, 47.39, 180, .91)
        add(4, 'Torch_01', -91, 8, 47.42, 180)
        light(-91, 8.44, 46.38, GOLD, 2.45, 6.75, .32)
        add(4, 'Bench_01', -97.8, 5, 46.8, 174)
        add(4, 'Books_Preset_01', -96.3, 5, 46.92, -25, 1.4)
        light(-121, 7, 45, 0x5190ba, 2.2, 9)
        light(-127, .6, 34, ICE, 2.6, 10, fog=1.1)
        light(-127, .5, 18, GOLD, 1.75, 7, .28)

        # Mereth. Broken stones and cold glimmers pick out the old burial rows.
        light(-127, 2, -1, 0x3381ac, 1.85, 11, fog=.78)
        light(-127, .5, -13, ICE, 4.15, 9, .09, 1.1)
        add(7, 'Choir_Requiem', -127, -.4, -11.6)
        for side in (-1, 1):
            x = -127+side*11
            light(x, .35, -8, 0x397beb, 2.7, 9)
            light(x, .5, 7, 0x4263ac, 1.75, 8)
            add(7, 'Choir_Requiem', x, -1.35, -8.7)
            add(7, 'Flag_Banner_02', -127+side*3, 1.95, -11.9, 0, .8)
            add(7, 'SM_hc_Vase_A', -127+side*1.72, -3, -12.56, 20, .87)
            add(7, 'SM_hc_Vase_F', -127+side*1.37, -3, -11.92, -7, .56)
            light(-127+side*2.6, -1.24, -10.8, 0xf58637, 1.84, 4.5, .24)
            self.vigil(7, -127+side*6, -3, 9.2, -side)
            add(7, 'Bricks_04', -127+side*14, -3, 7.7, side*34, .55)
            for z in (-9.8, 9.7):
                add(7, 'Candles_01', x, -3, z, 27, 1.6)

    def serialize(self):
        # Keep every portal, visibility volume, material override and original mesh ref intact.
        chunks = []
        group = 0
        for magic, payload in iter_chunks((CLIENT / SOURCE).read_bytes(), SOURCE):
            data = bytearray(payload)
            if magic == b'DHOM':
                struct.pack_into('<I', data, 12, len(self.lights))
            elif magic == b'TLOM':
                data = bytearray(struct.pack('<I', len(self.lights)) + b''.join(self.lights))
            elif magic == b'PGOM':
                data = data[:68]
                for key, sub in iter_chunks(bytes(payload[68:]), SOURCE):
                    part = bytearray(sub)
                    if key == b'FRMM':
                        extra = self.groups[group]
                        count, = struct.unpack_from('<I', part)
                        struct.pack_into('<I', part, 0, count+len(extra))
                        part.extend(b''.join(extra))
                    data.extend(chunk_bytes(key, part))
                group += 1
            chunks.append([magic, data])
        assert group == len(self.groups)
        open_entrance(chunks)
        return b''.join(chunk_bytes(magic, data) for magic, data in chunks)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--apply', action='store_true')
    parser.add_argument('--replace', action='store_true')
    args = parser.parse_args()
    entity = parse_wobj(ENTITY)
    assert entity.asset in (SOURCE, TARGET) and entity.position == (8, 1, 0)
    assert entity.scale == (1, 1, 1) and abs(entity.rotation[2] - math.sqrt(.5)) < 1e-5
    fields = {k: getattr(entity, k) for k in ('kind', 'unique_id', 'position', 'rotation', 'scale', 'name', 'category', 'kits')}
    original = ENTITY.read_bytes()
    assert original == wobj_bytes(**fields, asset=entity.asset)
    model = parse_hwmo(CLIENT / SOURCE)
    assert model.version == 0x201
    scene = Interior()
    scene.build()
    data = scene.serialize()
    with tempfile.TemporaryDirectory() as folder:
        test = Path(folder) / 'choir.hwmo'
        test.write_bytes(data)
        result = parse_hwmo(test)
        assert len(result.mesh_refs) == len(model.mesh_refs) + sum(map(len, scene.groups))
        assert all((CLIENT / r.mesh).is_file() for r in result.mesh_refs)
    print('Added references per group:', list(map(len, scene.groups)), 'Lights:', len(scene.lights))
    if args.apply:
        target = CLIENT / TARGET
        if editor_running() or ENTITY.read_bytes() != original:
            sys.exit('Editor open or placement changed')
        if target.exists() and target.read_bytes() != data and not args.replace:
            sys.exit('Variant exists. Review before using --replace.')
        write_atomic(target, data)
        if entity.asset != TARGET:
            write_atomic(ENTITY, wobj_bytes(**fields, asset=TARGET))


if __name__ == '__main__':
    main()

