# The farms west of Haven's river

The Wainbrook and Thistledown farms, their fields and the cottage by the river, rebuilt on 2026-12-26. They lie on
the terrain pages `30_32` and `30_33` (foliage files `7712` and `7713`), x −935 to −600 and z 470 to 800. The quests that
play there are described in [haven-road-quests.md](haven-road-quests.md).

## What grows where

| Field | Centre | Crop |
|---|---|---|
| North | −792 / 498 | ripe wheat with the trails of sows and dusklings |
| Ploughstone field | −792 / 555 | half cut: stubble, stooks and the cart in the east, standing wheat in the west |
| Scarecrow field | −796 / 614 | ripe wheat with poppies and cornflowers |
| North-west | −877 / 513 | wheat still green |
| South-west | −877 / 578 | turnips |
| Thistledown | −800 / 752 | turnips and cabbage, weeds, patches rooted up by boars |
| Thistledown fallow | −893 / 768 | dock, thistles, self-sown wheat |
| By the cottage | −641 / 712 | young crop and cabbage |

The places tell the quests: the pen lost its rails when the sows broke out (82), two scarecrows lie in rings of straw
(83), Old Rootsnout's holes are in the widow's turnips (89).

## The kit

Everything is in `Models/FalwynPlains/Farm`. The crops are placed foliage without collision; players and creatures walk through them.

- **Standing grain** is laid in patches of 4 × 4 m (`Wheat_Field_*`), 4 × 1.7 m (`Wheat_Strip_*`) and 1.7 × 1.7 m
  (`Wheat_Tuft_*`). The strips follow the outline of a field, the big patches fill it, tufts close the corners and
  `Wheat_Edge_*` breaks up the rim. A patch is 140 triangles: crossed cards and a closed roof of ears.
- **Rows** (`Stubble_*`, `Turnip_Row_*`, `Cabbage_Row_*`, `Sprout_Row_*`) are 4 m long and run along world Z, like the furrows
  in the ground textures. The furrows repeat every 1.25 m. A row stands on one when x = c + n · 1.25, with c = 0.443 for
  `Briarwatch_Farmland_Stubble`, 0.391 for `_Plowed` and 1.122 for `_Sprouts`.
- **Fences** are `Fence_Post_*` and `Fence_Rails_*`. A rail begins at the origin and is 2.5 m long along +X. It is placed on
  one post, turned and pitched to the next and scaled along X to the exact distance, so both ends are inside a post. Posts
  stand upright. Openings have two `Gate_Post_01` and a `Gate_Leaf_01` hinged at its origin. Do not use
  `SM_Fence_02` to `_04` for a run of fence: those are single broken pieces.
- **What it costs**: the engine draws all plants of one mesh and material together, so the number of different models
  counts, not the number of plants. Turn and mirror a model before you add another variant. What hardly stands above the
  grass uses `Farm_Greens_Low` or `Farm_Wheat`, whose *Cast Shadows* is off. The shadow of standing grain comes from its
  roof of ears alone (`Farm_Wheat_Canopy`).
- **Colour textures** are read without gamma correction. A texture painted for the kit has to be stored darker (exponent
  1.9), or it looks washed out.

`tools/tests/test_falwyn_farms_data.py` checks that every rail ends in a post and that no standing grain covers a creature or
a quest object.

## The ground

- The three materials `Briarwatch_Farmland_*` have crop soil on layer 3 and are used on these two pages only. They bring their own
  plant list: meadow on layer 0, small tufts on the bare earth and next to nothing between the crops. The parent's
  flowering shrubs on layer 3 are what stood on the fields before. Other tile materials here have no crop soil, so a field
  must end before them.
- The slope under the barn is cut down to 25.30, below its floor.
- The mouth of the farm lane is painted over the edge of the PCG area `Haven Road`. After regenerating that area, paint the
  mouth at −668 / 590 again.

## Frame times

Milliseconds per frame at 2560 × 1440 on an RTX 2080 Ti, measured on 2026-12-26 with `mmo_edit --capture-view ... --grass
--foliage-lods --prepass --fog --frames <n>` in alternating runs:

| View | before the farms, GPU / CPU | with the farms, GPU / CPU |
|---|---|---|
| Across all fields from the western hill (−836 / 560, looking east) | 11.8 / 10.8 | 13.0 / 11.9 |
| Wainbrook's yard (−690 / 590) | 8.9 / 9.7 | 9.2 / 10.3 |
| Standing in the wheat (−800 / 612) | 8.3 / 9.4 | 8.6 / 9.3 |

The first view is the most expensive one, because it shows every model of the farms at once: about 260 more draw calls per frame.
Grain, rows, fences and yards share them, no single part stands out. The other two views were measured in two runs each and
are accurate to about 0.4 ms.

## The yards

| Place | Kit file | World model |
|---|---|---|
| Wainbrook: barn, well, sty, cider mill | `data/world/kits/wainbrook_farm.json` | `Models/FalwynPlains/Places/WainbrookFarm.hwmo` |
| Thistledown: root store, clamp, hives | `data/world/kits/thistledown_farm.json` | `Models/FalwynPlains/Places/ThistledownFarm.hwmo` |
| Cottage by the river | `data/world/kits/river_cottage_yard.json` | `Models/FalwynPlains/Places/RiverCottageYard.hwmo` |

Change the kit file and run `mmo_edit --apply-prop-kit <file>`, not the model. The dwelling houses are separate placements of
`HouseTest.hwmo`. They are 16 × 10 m with a wing on the door side, larger than they look from their origin: check that
props stand outside the walls.

**The pigsty collides with simple shapes** (collision recipe of `Buildings/Rough/Pigsty_01.hmsh`, also used in Briarwatch): walls flush with
the boards, a beam over the pigs' opening and two wedges for the roof. The thatch that sticks out over the walls has no collision: it
hangs as low as a head, and players got wedged between it and the ground. The body of a player is 1.8 m high
(`UnitMovement::CreateCapsuleAtPosition`) and its head is round above 1.55 m, so the beam reaches down to 1.5 m. Whoever builds the mesh
again has to set the shapes again.

After a change of anything with collision: the navigation of the touched pages, and `--bake-minimaps` for the region `30,32,30,33`.
