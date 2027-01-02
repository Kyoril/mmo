# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""Rebuild Murrow's idle electricity and the PART chunk on her 0x302 mesh."""

import math
from pathlib import Path
import struct

import fx_common as fx
import hpar
from murrow import fit


# Bone-local sockets on the outer primaries and the two wing carpal joints.
# Stagger the double strikes and use different periods so the wings drift apart.
SOCKETS = (
	("WingLeftH", (-.0202, .01886, .0267), "LeftTip", 3.17, (.12, .29, 1.48, 2.71)),
	("WingRightH", (-.02024, -.01914, .02671), "RightTip", 3.71, (.55, 1.21, 1.38, 2.89)),
	("CROW_ L Hand", (.0773, -.05868, -.00231), "LeftWing", 4.13, (.05, 1.36, 3.16)),
	("CROW_ R Hand", (.0773, -.05868, .00231), "RightWing", 4.67, (.44, 2.43, 2.58, 3.85)),
)


def discharge(period, times, size):
	"""A short forked flash that changes shape twice, then a few dying points of light."""
	bolt = hpar.Emitter(
		name="Feather discharge", simulation_space=hpar.SIM_LOCAL, duration=period,
		spawn_rate=0, max_particles=4, bursts=[hpar.Burst(t, 1) for t in times],
		min_velocity=fx.STILL, max_velocity=fx.STILL, gravity=fx.STILL,
		min_lifetime=.145, max_lifetime=.19, min_start_size=.74 * size, max_start_size=size,
		min_start_rotation=-math.pi, max_start_rotation=math.pi,
		sprite_sheet_columns=2, sprite_sheet_rows=2, sprite_animation=hpar.SPRITE_ANIMATE_OVER_LIFE,
		material_name=fx.FX + "FX_StormArc.hmi",
		color_over_lifetime=hpar.color_curve(
			(0, (.15, .48, 1, .32)), (.1, (.4, .82, 1, 1)), (.34, (.1, .46, 1, .31)),
			(.48, (.24, .65, 1, .88)), (1, (.09, .24, 1, 0))))
	sparks = fx.sparks("Residual charge", .085, (.27, .67, 1), .92, .32, .14, .16,
		rate=0, duration=period, max_particles=16, bursts=[hpar.Burst(t, 4) for t in times],
		min_velocity=(-.83, -.36, -.83), max_velocity=(.83, 1.15, .83))
	return fit(hpar.ParticleSystem([bolt, sparks]))


def attach(mesh, payload):
	"""Replace only the particle chunk, preserving skin, materials and animation references."""
	data = mesh.read_bytes()
	if not data.startswith(struct.pack("<4sII", b"MESH", 4, 0x302)):
		raise ValueError("Expected Murrow mesh version 0x302")
	result = bytearray()
	pos = 0
	while pos < len(data):
		tag, size = struct.unpack_from("<4sI", data, pos)
		end = pos + 8 + size
		if end > len(data):
			raise ValueError("Truncated mesh chunk")
		if tag != b"TRAP":  # MakeChunkMagic('PART') on disk
			result.extend(data[pos:end])
		pos = end
	result.extend(struct.pack("<4sI", b"TRAP", len(payload)) + payload)
	if result != data:
		mesh.write_bytes(result)


def main():
	client = Path(fx.ROOT) / "data/client"
	mesh = client / "Models/Creatures/Crow/Murrow.hmsh"
	payload = bytearray(struct.pack("<BH", 1, len(SOCKETS)))
	for bone, offset, suffix, period, times in SOCKETS:
		filename = "Murrow_Storm" + suffix + ".hpar"
		fx.write(discharge(period, times, 2.65 if suffix.endswith("Tip") else 2.1), "Murrow", filename)
		for value in (bone, "Particles/Murrow/" + filename):
			payload.extend(struct.pack("<H", len(value)) + value.encode("ascii"))
		payload.extend(struct.pack("<3f", *offset))
	attach(mesh, payload)


if __name__ == "__main__":
	main()

