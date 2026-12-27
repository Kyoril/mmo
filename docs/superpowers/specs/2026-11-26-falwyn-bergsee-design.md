# The tower lake as a mountain lake ("Bergsee"): design revision for the north

Date: 2026-11-26. Branch: `feature/falwyn-expansion`. This revises
[the Falwyn expansion design](2026-11-26-falwyn-expansion-design.md): it **replaces its sections 6.1, 6.1a, 6.2, 6.5
and 6.7** for the north region. Everything else there still holds (sections 1–5, 6.1b, 6.3, 6.4, 6.6, 6.8, 7).

Markers: **[U]** the user decided this. **[M]** my call, open to correction. **[B]** left to the builder.

## 1. Why this changes

Gliders are in the game. The user wants the land to work with height: more mountains, mountain paths, bridges,
secrets that are reached mainly or only by glider, and updrafts. [U] Asked whether the tower lake itself should
move into the mountains or stay in a valley with mountains around it, the user chose the mountain lake. [U]

The earlier design gave the north gentle ground (2–12 m of roll, 35 m backdrop hills). That is dropped.

## 2. Goals, non-goals, anti-goals

**Goals**

- A mountain massif north of the built land with the tower lake in a high basin, about 70 m above the foreland.
- **Height is the way there:** the Northroad climbs as a mountain path with switchbacks and two bridges.
- **Height is the way back:** from the basin, the tower and the rim, a glider carries the player down and across.
- Five places that the glider opens: four that cannot be walked to, one fast descent.
- Updrafts where the land explains them (the gorge, the waterfall, cliff faces, the tower).

**Non-goals**

- Loot, quests, NPCs or creatures for the secrets. This work builds the places and marks them; what is found there
  is content for the follow-up project. [M]
- New glider rules or glide stats.
- The east and Greystone Pass (still stage 3, its own design).

**Anti-goals**

- A secret that can be walked to by an unintended slope, or a main path that needs the glider.
- Mountains that are a ring of even cones. The rejected early terrain attempts failed on exactly that; the
  terrain-author skill's layout-driven, reference-guided method is binding.
- Any change to hand-built land.

## 3. The rules the layout is built on

From `src/shared/game/traversal.h`, `game_unit_c.h` and `nav_build/mesh_builder.cpp`:

| Rule | Value | What it means for the land |
|---|---|---|
| Glide forward speed / sink speed | 10 m/s / 2.5 m/s | Glide ratio 4 : 1 |
| Vigor: 100, 5 to start, 8 per second gliding | 11.9 s of glide | **One glide covers at most about 119 m and loses about 30 m.** Longer lines need an updraft or a landing. |
| Updraft | 8 m/s upward, drain halved (4/s) | A 60 m column takes 7.5 s and 30 Vigor. Updrafts are area triggers with `updraft_strength`. |
| Vigor regeneration | 25/s after 1 s without drain, **on the ground only** | A landing of 5 s refills the bar. There is no refill in the air, not even in an updraft. |
| Vigor at zero | the glide is stopped and the player falls; a 40 m fall kills | Every line must end on ground before the bar is empty. |
| Opening the glider | only while falling and not swimming | An updraft column must start over ground one can jump from, not over water. |
| Player walkable slope | up to 55° | A face must be **steeper than 55° all round** to keep walkers off. |
| Terrain cell | 4.17 m | 55° is 6 m of rise per cell: glider-only places need faces of at least 8 m per cell. |
| Navmesh walkable slope / step | 75° / 0.5 m | The navmesh is more generous than the player; walkability checks use the 55° rule on the heights, not the navmesh alone. |

## 4. The site

- **Massif:** pages 31–32 × 29–30, that is x −533..533, z −1600..−533 (1,067 × 1,067 m). All four pages exist.
  `worldkit query` reads them as flat at height 0 with no zone and no content.
- **Two of the four pages are old-format.** `31_29` and `32_29` are version 1 tiles, like `33_29`. `terrain_io`
  cannot read version 1, so `terrain_tool` can neither export nor preview them; a full import replaces them without
  reading them. They are overwritten after one check: worldkit's snapshot shows every cell of both at height 0 with
  no water, no zone, and no entity or foliage file for those pages. If that check finds anything, stop. [M]
- Page `33_29` is not touched. Its west edge must be at height 0 for the seam to match; that is checked with
  worldkit the same way before the import. If it is not 0, stop.
- **Approach:** the strip x −60..60, z −533..−300 on pages 31–32 × 31 is flat land south of the massif; south of
  z −300 lies hand-sculpted land.
- **Edges:** the heightmap is exactly 0 on all four borders of the rectangle, so the seams to the flat neighbours
  match. The southern foothills start at z −533 from 0.
- **Zone:** the massif becomes area 5 "Mage Tower". [M]

## 5. Layout

North is up. Heights are metres above the foreland (which is at 0). Positions are a first placement. [M]

```
 z -1600 +----------------------------------------------------------+
         |  outer slopes, forest thinning to rock                   |
         |          north ridge 125-135                             |
         |      .--------------------------.                        |
         |  Westhorn 145   KESSEL floor 70   east rim 115           |
         |     /      lake 68, 170 x 140      \                     |
         |    |   island + TOWER (roof 155)    |   3 floating       |
         |    |        ruin terrace NW         |   islands 95-115   |
         |     \     fields on the E shelf    /                     |
         |      '-----.   NOTCH 66   .-------'                      |
         |  NEEDLE 90  \  waterfall  /                              |
         |  (SW, free)  | GORGE 35  |   bridge 2 at 62              |
         |              | bridge 1  |   at 40                       |
         |   switchbacks on the west flank of the gorge             |
         |        foothills 0-25      pond (180,-600)               |
 z -533  +---------------------+------------------------------------+
         x -533              x 0  Northroad                     x 533
```

**The massif**

- A horseshoe of rim around a basin ("Kessel"), open only at a notch in the south-south-east.
- Rim heights: the **Westhorn** at 145 m, the north ridge 125–135 m, the east rim about 115 m, the **south rim
  no higher than 95 m** on both sides of the notch. The rim is ragged, not a ring: spurs run out, the north ridge
  has two saddles.
- The low south rim is what lets the tower show: from the Northroad at z −300 the roof and the top 30 m of the
  tower stand over it. From the foothills directly below nothing of the tower shows; that is accepted. [M]
- **Kessel:** floor at 70 m, about 260 × 220 m, centre about (60, −1050).
- **Lake:** level 68 m, about 170 × 140 m, irregular. The island with the tower lies west of its centre, so the
  tower stands 90–110 m from the Westhorn's inner face.
- **Tower:** base at about 70 m, roof tip at about 155 m: the highest point of the region, seen over the rim from
  the south.
- **Ruin terrace** on the north-west shelf of the Kessel, **wheat fields** on the flatter east shelf. Both use the
  blocks from plan 2 (`RuinLine`, `WheatField`).
- **Notch and waterfall:** the lake's outflow leaves through the notch at 66 m and falls into a gorge.
- **Gorge:** runs south from the notch, floor falling from 35 m to 5 m, 30–45 m wide, walls steeper than 55°.
  The stream ends in a pond in the foothills at about (180, −600). [M]
- **Foothills:** z −533..−700, rising from 0 to 25 m, forested.
- **Outer slopes** west, north and east fall to 0 at the rectangle's border within 150–250 m: steep rock high up,
  forested lower down.

**The mountain path** (the Northroad's last stretch)

- Enters the foothills at (0, −560) and climbs the **west flank of the gorge** to the notch.
- 70 m of climb over at least 420 m of path: about 10° on average, never more than 18°.
- Three or four switchbacks. The path is a bench cut into the slope by the heightmap itself, 5 m wide.
- **Bridge 1** crosses the gorge from the west flank to the east flank at about 40 m, span about 45 m.
- **Bridge 2** crosses back near the top at about 62 m, span about 35 m, and lands at the notch.
- The path is the only way into the Kessel on foot. The outer faces of the massif are steeper than 55°
  wherever they would otherwise give a way up.
- **The crest trail:** inside the Kessel a second, narrower trail climbs the inner west face from the lake shore
  to a ledge on the Westhorn's south shoulder at 120 m, and a short spur climbs the north ridge's inner face to a
  ledge at 100 m. These two ledges are the launch points for the glider places. [M]

**The five glider places**

| # | Place | Where | How it is reached | Why it cannot be walked |
|---|---|---|---|---|
| 1 | **Tower top** | The tower's roof gallery, and its attic floor (59 m above the base, no stairs) if the gallery opens into it | An updraft column on the island beside the tower, starting over the island's ground, rises 65 m to above the gallery (8 s, 37 Vigor); a short glide lands on it | No stairs; walls |
| 2 | **Three floating islands** | Over the lake's north-east, at 118, 108 and 98 m, each 35 m from the next | From the north ridge's ledge at 100 m an updraft lifts to 130 m; glide 35 m to the highest island, then 35 m down to each next one. Height binds here, not Vigor: 35 m of glide loses 9 m against 10 m steps | They float |
| 3 | **The Needle** | A free-standing rock pillar outside the south-west rim, top at 90 m, 90 m from the Westhorn ledge | Glide from the ledge at 120 m: 90 m across loses 23 m, arrival at 97 m, 77 Vigor | Faces steeper than 55° all round |
| 4 | **Gorge grotto** | A ledge with a niche 12 m below bridge 1, 20 m to its side | Step off the bridge, drop, open the glider and steer in (20 m of glide alone loses only 5 m) | The ledge has no path; the gorge walls are too steep |
| 5 | **The long way down** | From the notch to the pond, 420 m | **A chain of five legs, not one flight** (revised 2026-11-27 after E2E flights): four landing shelves in the gorge walls (38 / 33 / 25 / 24 m). After a climb a player has only about 55–70 Vigor left (Vigor refills on the ground only), so the legs after a climb are 55–70 m and arrive about 3 m above the next shelf. Shelves 1–3 have an updraft column (strength 8) 14 m beside them over the canyon (on the shelf it lifted players away while landing); shelf 4 needs none, a free glide reaches the pond. The canyon is 12 m wide (half) under the bridges so the glide passes beside their middle pillars. Flown end to end by `e2e/scenarios/bergsee_glides.lua` | Not a secret: the fast descent, and the reward for the climb. The shelves cannot be walked to |

- Whether the tower's gallery opens into the attic is not known from the pictures. If it is closed, place 1 is
  the gallery outside; the world model is not changed for it. [B]
- Each place gets what makes it readable from the ground: a rune stone circle on the Needle, crystal clusters in
  the grotto, a small ruin on the top floating island, the tower's lit gallery. [M]
- Each gets an atlas pin (placeholder) named for what it is.
- **Updrafts** are area triggers on map 0 with `updraft_strength` 8, sized as columns as tall as the climb they
  serve. How the existing Haven updrafts are shown to the player (effect, sound) is reused as it is. [B]

**The approach** (replaces 6.5 of the earlier design)

- The Northroad is extended from the atlas' end at (−24, 116) to the foothills at (0, −560).
- From z −300 south it crosses 416 m of hand-sculpted land: painted only, no height change, no props, never
  switching a tile's material (unchanged from the earlier design, and still the one touch on existing land).
- From z −300 to z −533 it crosses flat land on page row 31 as an ordinary PCG road.

## 6. How it is built

**The mountain is hand-base terrain, not PCG.**

- The heights of the four pages come from one heightmap, made by a script in the terrain-author skill's method
  (mountain-mass blobs, relief borrowed from the reference samples, the gorge and the path bench carved, anti-flood
  clamp around the lake) and imported with `terrain_tool`. The script lives outside the repository.
- This is deliberate: the plan 2 test showed that PCG's step sections cannot make a mountain (a 5 m step is one
  sloped cell and the high side falls away). The PCG design itself says massing must come from terrain.
- Consequence: **deleting the PCG region does not remove the mountain.** The earlier goal "deleting it restores
  the flat land" now holds for what PCG places, not for the heights. [M]
- The heights are reviewed as shaded previews and editor captures **before** anything is placed on them.

**PCG on top** (the `TowerLake` graph from plan 2, extended)

- One graph instance over the massif; a second small one for the Northroad's flat stretch.
- Lake, island, forest, understorey, ruins, fields as built in plan 2. The lake level is absolute (68 m).
- Forest only on slopes under 28°; above that, rock.
- New in the graph: **cliff scatter** on steep faces (Dreamscape cliff and rock pieces where the slope is over 45°),
  so the rock faces are not bare terrain. [M] These are entities and disappear beyond 256 m; from far the terrain
  material's own steep-slope rock carries the look.
- The mountain path is a `Road` control whose section keeps the ground (`keepGround`): the bench is in the
  heightmap, the road only paints and places its props. A new road section without lanterns and fences on the
  valley side is needed for the mountain stretch. [M]
- The stream is a `River` control in the gorge; the waterfall uses the existing `Waterfall` section.

**Hand-placed world models**

- Tower, floating islands (three placements of `FloatingIsland.hwmo`, scaled differently) and the two bridges.
- The bridges are new lengths of `TowerLakeBridge`-style models. The kit's pillar is 15 m tall; the demo map scales
  bridge pieces up to nine times, so tall pillars for the gorge are scaled pieces. [B]
- The lake bridge from plan 2 stays: north shore of the Kessel to the tower door.

**Order**

1. Heightmap, previews, import on a scratch copy. **User review of the mountain's shape.**
2. Import on map 0, then PCG, world models, updrafts, Northroad. **User review of the region.**
3. Zone, atlas, bible, navmesh, minimaps, far-terrain bake, world map. Gate, ship on the user's yes.

## 7. How it is checked

Added to section 7 of the earlier design:

- **Seams:** every border cell of the four pages is at height 0.
- **Path:** a navmesh path from the Northroad at (0, −560) to the tower's top stair floor exists, and along the
  authored path line no 4 m step is steeper than 18°.
- **Secrets are glider-only:** for places 1–4, no navmesh path from the Northroad reaches them, and on the heights
  every way off the place has a cell steeper than 55° (checked on the heightmap around each place).
- **Secrets are glider-reachable:** for each, the launch point, distance and height loss are computed with the
  4 : 1 ratio and the Vigor budget, including the updrafts, and the arrival height is above the target.
  The numbers go into the review packet.
- **Flown once:** each glide line is flown in the client or by an E2E scenario before the region is called done.
  [B] for the means; if neither is possible unattended, the review packet says so and the user flies them.
- **Lake:** no ground below the water level outside the lake outline (the pit check from plan 2).

## 8. Left to the builder

- The heightmap script's recipe and iteration; the exact course of rim, gorge and path.
- Bridge composition and pillar scaling.
- Where exactly each updraft column stands and its size.
- How area triggers are added to the game data (the Skywright quest line added updrafts at Haven; do it the same
  way).

Stop and bring it to the user if: a glider-only place cannot be made unwalkable at the terrain's resolution; the
path cannot stay under 18°; or an engine or PCG feature is missing.

## 9. Calls made here that the user should check

1. **The mountain is hand-base terrain**; deleting the PCG region leaves it standing (section 6).
1a. **Two old-format pages of map 0 (`31_29`, `32_29`) are overwritten** after a check that they are flat and
    empty; the terrain tool cannot read them first (section 4).
2. **The secrets are places, not rewards**: no loot or quests in this work (section 2).
3. **Sizes:** rim 115–145 m, Kessel at 70 m, tower roof at 155 m, 1,067 × 1,067 m footprint (section 5).
4. **The five glider places** and how each is reached (section 5).
5. **The only way into the Kessel on foot is the path with two bridges**; inside, a crest trail leads to two
   launch ledges (section 5).
5a. **The long way down is five legs with four landings** (revised after E2E flights), because Vigor does not refill in the air.
5b. **The south rim is kept under 95 m** so the tower shows from the Northroad.
6. **The stream ends in a pond in the foothills** instead of running on south.
7. **The whole massif is zone 5 "Mage Tower".**
8. **Cliff pieces on rock faces disappear beyond 256 m**, as all entities do.
