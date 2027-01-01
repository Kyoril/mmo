#!/usr/bin/env python3
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Guards the rooms of Haven's houses and other buildings against portal culling hiding what the camera sees.

A camera inside a room volume sees that room and, through its portals, the outside. So a volume that
reaches out of the walls hides the town from a camera in the street, and a floor, stair or wall that
belongs to another group than the room vanishes from inside. Both had happened: the volumes were made of
4 m floor tiles, and the floors and stairs of the houses belonged to the town.

From points all over every room volume this looks in fixed directions and takes the first surface that
is drawn. It must belong to the room, unless the view goes through one of the room's portals.

Rooms with the flag Enclosed go further: from them the client draws nothing of the world but what their portals
show, neither terrain nor trees nor lights. An opening without a portal would show the bare sky there, so only
rooms that are checked here may carry the flag.

Skips rather than fails when the data submodules are unavailable.

	python tools/tests/test_haven_rooms_data.py
"""

import functools
import sys
import unittest
from pathlib import Path
from types import SimpleNamespace

sys.path.insert(0, str(Path(__file__).resolve().parent))
import world_fixtures  # noqa: F401,E402

import numpy as np  # noqa: E402

from worldkit.formats.hmsh import parse_hmsh  # noqa: E402
from worldkit.formats.hwmo import parse_hwmo  # noqa: E402
from worldkit.formats.wobj import parse_wobj  # noqa: E402

CLIENT = Path(__file__).resolve().parents[2] / "data" / "client"
TOWN = "Models/Haven/Haven_Town.hwmo"
# The tunnel below the new city. Its rooms lead into each other; two portals lead outside.
TUNNEL = "Models/Haven/Study/S2_Kg.hwmo"
HOUSES = [f"Models/Haven/Buildings/Haven_House_{number}.hwmo" for number in ("03", "07", "08", "13", "16")]
# One mesh is the whole inn, inside and outside: it lies in an exterior group that is always drawn.
INN = "Models/FalwynPlains/Buildings/Oakenshire_Inn_001.hwmo"
# The small house of the farms and of Oakenshire.
FARMHOUSE = "Models/FalwynPlains/Buildings/HouseTest.hwmo"
# The dungeon: eight rooms, and the entrance as the only way out.
CHOIR = "Models/Dungeon/HollowChoir_Interior.hwmo"
CHOIR_WORLD = "Test"
# How many portals lead outside from the models whose openings are all checked here.
WAYS_OUT = {TUNNEL: 2, INN: 1, FARMHOUSE: 1, CHOIR: 1}
ALWAYS_DRAW = 0x10000   # WorldModelGroupFlags::AlwaysDraw
ENCLOSED = 0x100000   # WorldModelGroupFlags::Enclosed
EYE_HEIGHT = 1.6
# Alpha-tested cards and ropes: not walls, and drawn over what lies behind them.
SEE_THROUGH = ("Vine", "Plants", "Foliage", "Rope")
# The camera counts as standing in both rooms this close to a portal (PortalDoorwayDistance).
DOORWAY = 0.5
# Wall pieces meet with hairline gaps. A view through one of them is not a hole.
MAX_HIDDEN_SHARE = 0.005


def rotation_matrix(q):
	w, x, y, z = q
	return np.array([
		[1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)],
		[2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)],
		[2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)]])


@functools.lru_cache(None)
def mesh_triangles(path):
	subs = [s for s in parse_hmsh(CLIENT / path).submeshes if s.visible and len(s.indices) and not any(word in s.material for word in SEE_THROUGH)]
	if not subs:
		return np.zeros((0, 3, 3)), np.zeros(0, bool)
	triangles = np.concatenate([s.positions[s.indices.reshape(-1, 3)].astype(np.float64) for s in subs])
	return triangles, np.concatenate([np.full(len(s.indices) // 3, "Glass" in s.material) for s in subs])


def placed(refs, offset):
	"""Triangles of the references in the house's space, and which of them are two-sided (window glass)."""
	triangles, glass = [np.zeros((0, 3, 3))], [np.zeros(0, bool)]
	for ref in (ref for ref in refs if ref.mesh.endswith(".hmsh")):  # smoke hides nothing
		if ref.visible:
			mesh, two_sided = mesh_triangles(ref.mesh)
			mesh = mesh @ (rotation_matrix(ref.rotation) * np.array(ref.scale)).T + np.array(ref.position) - offset
			triangles.append(mesh[:, ::-1] if np.prod(ref.scale) < 0 else mesh)
			glass.append(two_sided)
	return np.concatenate(triangles), np.concatenate(glass)


def directions():
	flat = [(np.cos(a), 0.0, np.sin(a)) for a in np.arange(12) * np.pi / 6 + 0.11]
	steep = [(np.cos(a) * 0.7, y, np.sin(a) * 0.7) for a in np.arange(4) * np.pi / 2 + 0.4 for y in (-0.7, 0.7)]
	return [np.array(d) / np.linalg.norm(d) for d in flat + steep + [(0.03, 1.0, 0.02), (0.03, -1.0, 0.02)]]


def first_hits(eyes, direction, triangles, two_sided):
	"""Index of the first drawn triangle each eye sees in the direction, -1 for none, and its distance."""
	facing = np.cross(triangles[:, 1] - triangles[:, 0], triangles[:, 2] - triangles[:, 0]) @ direction
	drawn = np.nonzero((facing < -1e-9) | (two_sided & (np.abs(facing) > 1e-9)))[0]
	helper = np.array([0.0, 1.0, 0.0]) if abs(direction[1]) < 0.9 else np.array([1.0, 0.0, 0.0])
	u = np.cross(helper, direction)
	u /= np.linalg.norm(u)
	axes = np.stack([u, np.cross(direction, u), direction], axis=1)
	t, points = triangles[drawn] @ axes, eyes @ axes
	low, high, far = t[:, :, :2].min(axis=1), t[:, :, :2].max(axis=1), t[:, :, 2].max(axis=1)
	hits, distances = np.full(len(eyes), -1), np.full(len(eyes), np.inf)
	# Neighbours share what can be in front of them, so most triangles are sorted out once for several eyes.
	order = np.lexsort((points[:, 1], np.floor(points[:, 0] / 4)))
	for some in np.array_split(order, max(1, len(order) // 12)):
		if not len(some):
			continue
		ahead = np.nonzero((low <= points[some, :2].max(axis=0)).all(axis=1) & (high >= points[some, :2].min(axis=0)).all(axis=1) & (far > points[some, 2].min()))[0]
		first_hits_of_neighbours(points, some, t[ahead], low[ahead], high[ahead], far[ahead], drawn[ahead], hits, distances)
	return hits, distances


def first_hits_of_neighbours(points, some, t, low, high, far, drawn, hits, distances):
	"""The exact part of first_hits for some of its eyes, with the triangles that can be in front of any of them."""
	for i in some:
		p = points[i]
		near = np.nonzero((low <= p[:2]).all(axis=1) & (high >= p[:2]).all(axis=1) & (far > p[2]))[0]
		a, b, c = t[near, 0], t[near, 1], t[near, 2]
		area = (b[:, 0] - a[:, 0]) * (c[:, 1] - a[:, 1]) - (b[:, 1] - a[:, 1]) * (c[:, 0] - a[:, 0])
		wb = ((p[0] - a[:, 0]) * (c[:, 1] - a[:, 1]) - (p[1] - a[:, 1]) * (c[:, 0] - a[:, 0])) / area
		wc = ((b[:, 0] - a[:, 0]) * (p[1] - a[:, 1]) - (b[:, 1] - a[:, 1]) * (p[0] - a[:, 0])) / area
		depth = a[:, 2] + wb * (b[:, 2] - a[:, 2]) + wc * (c[:, 2] - a[:, 2]) - p[2]
		depth[(wb < 0) | (wc < 0) | (wb + wc > 1) | (depth <= 1e-4)] = np.inf
		if len(depth) and np.isfinite(depth.min()):
			hits[i], distances[i] = drawn[near[depth.argmin()]], depth.min()


def through_portal(eyes, direction, portal):
	"""Which eyes look through the portal, or stand in its doorway. Portals of the houses are upright and
	parallel to an axis."""
	low, high = portal.min(axis=0), portal.max(axis=0)
	axis = int(np.argmin(high - low))
	others = [i for i in range(3) if i != axis]
	distance = low[axis] - eyes[:, axis]
	doorway = (np.abs(distance) <= DOORWAY) & ((eyes >= low - DOORWAY) & (eyes <= high + DOORWAY))[:, others].all(axis=1)
	if abs(direction[axis]) < 1e-9:
		return doorway
	along = distance / direction[axis]
	at = eyes + direction * along[:, None]
	return doorway | ((along > 0) & ((at >= low - 0.05) & (at <= high + 0.05))[:, others].all(axis=1))


def floor_eyes(model):
	"""Eyes all over the floors of each room."""
	from test_haven_city_data import floor_points
	for room in (group for group in model.groups if group.interior):
		# A room without a mesh of its own is the inside of the building around it.
		floors = room if room.mesh_refs else SimpleNamespace(volumes=room.volumes, mesh_refs=[ref for group in model.groups for ref in group.mesh_refs])
		eyes = floor_points(floors) + [0, EYE_HEIGHT, 0]
		yield room.name, eyes[::max(1, len(eyes) // 60)]


def creature_eyes(model):
	"""Eyes where the creatures of the dungeon stand. Its ledges and wall tops face up as well, but nobody gets there."""
	from worldkit.data import load_game_data
	from worldkit.spawns import unit_spawn_records
	try:
		world = load_game_data().map_by_directory(CHOIR_WORLD)
	except (FileNotFoundError, OSError, SystemExit) as exc:
		raise unittest.SkipTest(f"data or protoc unavailable: {exc}")
	entity = next(entity for entity in map(parse_wobj, (CLIENT / "Worlds" / CHOIR_WORLD).rglob("*.wobj")) if entity.asset == CHOIR)
	spawns = np.array([(record.x, record.y, record.z) for record in unit_spawn_records(world)])
	yield "all", (spawns - entity.position) @ rotation_matrix(entity.rotation) + [0, EYE_HEIGHT, 0]


@world_fixtures.requires_live_data
class HavenRoomsDataTest(unittest.TestCase):
	@classmethod
	def setUpClass(cls):
		town = parse_hwmo(CLIENT / TOWN)
		cls.town = town
		cls.houses = {}
		for child in town.children:
			model = parse_hwmo(CLIENT / child.model)
			if any(group.interior for group in model.groups):
				cls.houses[Path(child.model).stem] = (model, np.array(child.position))

	def test_five_houses_can_be_entered(self):
		self.assertEqual(sorted(self.houses), [f"Haven_House_{n}" for n in ("03", "07", "08", "13", "16")])

	def test_only_the_rooms_checked_here_are_enclosed(self):
		enclosed = {}
		for path in (CLIENT / "Models").rglob("*.hwmo"):
			flags = [bool(group.flags & ENCLOSED) for group in parse_hwmo(path).groups if group.interior]
			if any(flags):
				enclosed[path.relative_to(CLIENT).as_posix()] = all(flags)
		# A room without the flag in view switches the culling off again, so it is all rooms of a model or none.
		self.assertEqual(enclosed, {name: True for name in [*WAYS_OUT, *HOUSES]})

	def test_the_walls_of_the_inn_stay_in_view_from_its_room(self):
		model = parse_hwmo(CLIENT / INN)
		for group in model.groups:
			if group.mesh_refs:
				self.assertTrue(group.flags & ALWAYS_DRAW, group.name)

	def test_portal_links_lead_to_rooms_that_exist(self):
		for name in [*WAYS_OUT, *HOUSES]:
			model = parse_hwmo(CLIENT / name)
			for group in model.groups:
				for portal, target in group.portal_links:
					with self.subTest(model=name, group=group.name, portal=portal):
						self.assertLess(portal, len(model.portals))
						self.assertLess(target, len(model.groups))

	def test_no_opening_lacks_a_portal(self):
		for name, ways_out in WAYS_OUT.items():
			self.check_openings(name, ways_out)

	def check_openings(self, name, expected_ways_out):
		model = parse_hwmo(CLIENT / name)
		triangles, two_sided = placed([ref for group in model.groups for ref in group.mesh_refs], np.zeros(3))
		ways_out = [np.array(model.portals[portal]) for group in model.groups if group.interior for portal, target in group.portal_links if not model.groups[target].interior]
		self.assertEqual(len(ways_out), expected_ways_out)
		for portal in ways_out:
			with self.subTest(model=name, portal=portal.round(2).tolist()):
				self.check_way_out(model, portal, triangles, two_sided)
		for room, eyes in (creature_eyes(model) if name == CHOIR else floor_eyes(model)):
			with self.subTest(model=name, room=room):
				# Not every surface that faces up is a floor. Behind the walls nothing is above it, or most views
				# end nowhere.
				eyes = eyes[first_hits(eyes, np.array([0.0, 1.0, 0.0]), triangles, two_sided)[0] >= 0]
				looks = directions()
				gone = np.stack([first_hits(eyes, direction, triangles, two_sided)[0] < 0 for direction in looks], axis=1)
				inside = gone.mean(axis=1) < 1 / 3
				self.assertGreater(inside.sum(), 20)
				for i, direction in enumerate(looks):
					for portal in ways_out:
						gone[:, i] &= ~through_portal(eyes, direction, portal)
				lost = [(eyes[e].round(2).tolist(), looks[i].round(2).tolist()) for e, i in np.argwhere(gone) if inside[e]]
				self.assertLessEqual(len(lost) / (inside.sum() * len(looks)), MAX_HIDDEN_SHARE, f"{len(lost)} views leave the room, e.g. (eye, direction) {lost[:3]}")

	def check_way_out(self, model, portal, triangles, two_sided):
		"""A door is a small part of all views, so look at it from close by: the portal must cover the whole opening."""
		low, high = portal.min(axis=0), portal.max(axis=0)
		axis = int(np.argmin(high - low))
		side = 2 - axis
		volumes = np.array([volume for group in model.groups if group.interior for volume in group.volumes])
		center = (low + high) / 2
		step = np.zeros(3)
		step[axis] = 1.5
		inward = next(way for way in (step, -step) if ((center + 2 * way >= volumes[:, 0]) & (center + 2 * way <= volumes[:, 1])).all(axis=1).any())
		across, up = np.meshgrid(np.linspace(low[side] - 0.75, high[side] + 0.75, 12), np.linspace(low[1] + 0.5, high[1] + 0.75, 8))
		eyes = np.zeros((across.size, 3)) + center + inward
		eyes[:, side], eyes[:, 1] = across.ravel(), up.ravel()
		# Only a camera in a room is culled.
		eyes = eyes[((eyes[:, None] >= volumes[:, 0]) & (eyes[:, None] <= volumes[:, 1])).all(axis=2).any(axis=1)]
		inside = np.mean([first_hits(eyes, direction, triangles, two_sided)[0] < 0 for direction in directions()], axis=0) < 1 / 3
		eyes = eyes[inside]
		self.assertGreater(len(eyes), 20)
		through, lost = 0, []
		for sideways in (-0.6, -0.3, 0, 0.3, 0.6):
			for upwards in (-0.2, 0.2):
				direction = -inward / 1.5
				direction[side], direction[1] = sideways, upwards
				direction = direction / np.linalg.norm(direction)
				gone = first_hits(eyes, direction, triangles, two_sided)[0] < 0
				framed = through_portal(eyes, direction, portal)
				through += (gone & framed).sum()
				lost += [(eye.round(2).tolist(), direction.round(2).tolist()) for eye in eyes[gone & ~framed]]
		self.assertGreater(through, 20, "nothing is open behind this portal")
		self.assertLess(len(lost), through * 0.03, f"{len(lost)} views leave beside the portal, {through} through it, e.g. (eye, direction) {lost[:3]}")

	def test_a_camera_in_a_room_sees_only_the_room_and_what_its_portals_show(self):
		for name, (model, offset) in self.houses.items():
			with self.subTest(house=name):
				rooms = [group for group in model.groups if group.interior]
				self.assertEqual(len(rooms), 1, "storeys see each other's floors and ceilings: one group holds them all")
				room = rooms[0]
				self.assertTrue(room.volumes)
				portals = [np.array(model.portals[portal]) for portal, _ in room.portal_links]
				inside, inside_glass = placed(room.mesh_refs, np.zeros(3))
				low, high = np.array(room.volumes).min(axis=(0, 1)) - 1, np.array(room.volumes).max(axis=(0, 1)) + 1
				near = [ref for group in self.town.groups for ref in group.mesh_refs if (np.abs(np.array(ref.position) - offset) < 30).all()]
				outside = [placed([ref for group in model.groups if not group.interior for ref in group.mesh_refs], np.zeros(3)), placed(near, offset)]
				others, others_glass = np.concatenate([t for t, _ in outside]), np.concatenate([g for _, g in outside])
				# Further away they can only be seen past the room, which counts as hidden anyway.
				close = ((others.min(axis=1) < high) & (others.max(axis=1) > low)).all(axis=1)
				triangles = np.concatenate([inside, others[close]])
				two_sided = np.concatenate([inside_glass, others_glass[close]])

				eyes = np.concatenate([np.stack(np.meshgrid(*(np.linspace(a, b, n) for a, b, n in zip(*volume, (4, 2, 3)))), axis=-1).reshape(-1, 3) for volume in room.volumes])
				hidden, looks = [], 0
				for direction in directions():
					hits, distances = first_hits(eyes, direction, triangles, two_sided)
					seen = (hits >= 0) & (hits < len(inside))
					for portal in portals:
						seen |= through_portal(eyes, direction, portal)
					looks += len(eyes)
					hidden += [(eyes[i].round(2).tolist(), direction.round(2).tolist(), round(float(distances[i]), 2)) for i in np.nonzero(~seen)[0]]
				self.assertLessEqual(len(hidden) / looks, MAX_HIDDEN_SHARE, f"{len(hidden)} of {looks} views are culled, e.g. (eye, direction, distance) {hidden[:3]}")


if __name__ == "__main__":
	unittest.main()
