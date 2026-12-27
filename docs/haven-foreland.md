# The land before Haven

Design: [2026-12-27-haven-foreland-design.md](superpowers/specs/2026-12-27-haven-foreland-design.md). Built so far: the first
piece, from the south gate (−571, 1645) to the stranded ship (−758, 1852), pages `30_35` and `31_35`.

## What stands there

- **The ship** is one world model, `Models/Haven/Foreland/Haven_Wreck.hwmo` (kit `data/world/kits/haven_wreck.json`). One goes in
  through the breach in the east side and up a ramp to the forward deck. Hull and deck are separate meshes; ropes, sail and nest
  have no collision.
- **The settlement** is one world model, `Haven_Foreland.hwmo` (kit `haven_foreland.json`): the herdsman's cabin, the rope maker's
  shack and the tavern round a yard in the west, the carters' cabin, a wheelwright's shelter and a boat shed in the east. The
  houses are the rough houses of Briarwatch with their own warmer wood (`House_*.hmsh`, `Foreland_House_*.hmi`). They stand 0.38 m
  above the ground, and both kits are applied with `mmo_edit --apply-prop-kit`.
- **Trees and hedges** are placed foliage with ids from 7 720 000 000 000 000 000 upwards. `Linden_*` and `Hedge_*` use the painted
  leaves of the forest ring (`Models/FalwynRing/Materials`), so a change of those materials reaches them too.
- **The ground**: a ridge under the ship, a hollow way for the south road, and the common with a soft pattern of cushions. The pattern
  is in the height (about half a metre), in the paint and in the vertex colour. It fades out on slopes and beside the ways.
- **People**: Hesper Dunn keeps the tavern and talks about the ship (menus 123 to 125). A rope maker, a carter, a wheelwright, a
  gardener and a swineherd with five pigs are there from 07:00 to 20:00 (`Haven South Gate - Day/Night Routine`).

## Rules for changes

- Nothing solid stands within 2.5 m of the middle of a way. No existing way was moved.
- The plots of the water mill (−484, 1826) and of the reed moor (−830, 2060) belong to the forest ring.
- The trodden paths are painted, not made by the road generator. If a wood is generated here later, keep it off them.
- After a change of the ground: heights of the foliage and of the people in `maps.data`, then `--bake-terrain-lod`,
  `--bake-minimaps --region 30,34,31,35` and the navigation of pages `30_35` and `31_35`.
