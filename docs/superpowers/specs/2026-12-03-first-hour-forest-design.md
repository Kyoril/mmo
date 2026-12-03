# First-hour polish: forest variety (short design)

## Why

Within 200 m of the start there are about 265 trees of two kinds and hardly any undergrowth (4 bushes,
3 shrubs, one flower). All broadleaf crowns have the same yellow-green.

## Approaches

- **New trees between the old ones** - rejected: trees collide, so the navmesh would have to be rebuilt.
- **Swapping a third of `Tree_02` for `Tree_01`** - tried and reverted: `Tree_01` has a narrower crown, which
  tore holes into the canopy over Oakenshire and removed its shade.
- **Chosen:** undergrowth and young growth from the unused FalwynPlains plant set, all without collision,
  and a tint variation in the leaf material.

## Design

1. Pages 8224 and 8225, within 230 m of the line start to boar field: 905 instances in 217 groups. Fern
   patches at trunks, leaf patches, bush groups, flower patches in the open, young growth (`Tree_Bush_01`,
   `Tree_01` saplings) 4 to 11 m from a tree. Only on grass, slope up to 30 degrees, out of water, outside
   object footprints; bushes and saplings at least 5 m from spawn points and waypoints.
2. `Models/Trees/Tree_01.hmat` (leaves of `Tree_02` and `SM_Tree_05`): base colour multiplied by a tint that
   moves between a warmer and a cooler green with `sin(x / 31 m) * cos(z / 43 m)` of the world position.
   Applies wherever these trees stand.

Placement was done with a one-off script on top of `tools/world/worldkit`; the navmesh is unchanged.

## Verification

Before/after captures at three forest spots, the start, the boar field and from above; one capture with
the depth pre-pass. Not checked: the real client, frame time with the additional instances, other zones
that use these trees.
