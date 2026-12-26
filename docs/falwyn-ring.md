# The land around Falwyn Forest

The ring of land around the old zone on map 0, built on 2026-12-26 for levels 10 to 15. It holds landscape, roads and
landmarks. There are no creatures, quests or buildings yet; the places for them are laid out and kept free. All names
are working titles. The reasons behind the land are in the
[design](superpowers/specs/2026-12-26-falwyn-ring-design.md).

[`superpowers/specs/falwyn-ring/plan.json`](superpowers/specs/falwyn-ring/plan.json) is the plan of the ring: outlines of
the regions, courses of roads and waters, bridges, fords and the plots for later places.
`tools/tests/test_falwyn_ring_data.py` checks the world against it. If you move a road or a plot, change the plan as well.

## Regions

| Region | Zone | Where | Leading plants | Ground (tile material) | Light profile |
|---|---|---|---|---|---|
| Nordwald | 28 Northwood | north, both sides of the Nordstraße | tall spruces, ferns | `Ring_Nordwald` | 7: cool, mist between the trunks |
| Kornland | 29 The Grainlands | west | field oaks, poplars along the road | `Ring_Kornland` | 8: warm and clear |
| Seenland | 30 The Meres | south | willows, alders, reeds | `Ring_Seenland` | 9: fresh green, low mist over the water |
| Silberhain | 31 Silvergrove | south-east | birches | `Ring_Silberhain` | 10: pale and still |
| Windschatten | 32 Leeward Heath | east | pines bent by the wind, dry shrubs | `Ring_Windschatten` | 11: dry, far views, strong wind |

The zones are children of Falwyn Forest (zone 1). The strips along the outer edge already belong to the neighbours
(Whispering Woods, Dawnbreak Plains, Silvermere, Greenvale Forest, Valemarch), so the name on the screen changes there.

Every region has its own plants in `Models/FalwynRing/<region>`. Use them only there; they are what makes the regions
differ.

## Plots

A plot is level ground without trees, laid out for one purpose (`plots` in the plan). Build a village, mine or fort on
its plot and nothing has to be moved. Each one is reached by a road or path. Before you place anything, look up what the
plot is for in section 7 of the design.

## Landmarks

Each site is one world model `Models/FalwynRing/Wonders/Site_*.hwmo`, made by a job in
`data/world/props/falwyn_ring_wonder_*.json`. To change a site, edit the job and run
`mmo_edit --apply-prop-kit <job.json>`.

| Site | Position | A traveller |
|---|---|---|
| Root Gate | −634 / −1219 | walks under a root that spans the Nordstraße |
| Silent Grove Elders | 780 / −1500 | stands among four trees as high as a tower |
| The Sleeper | −1287 / 470 | walks 250 m towards the face of a giant |
| Willow Mother, Lilies | −1221 / 2431 and the bays of both lakes | can cross the bays on the lily pads |
| Torn Ground | 1350 / 1560 | looks up at the ground that hangs above the crater |
| Dragon of the Heath | 1160 / 690 | passes between the ribs of a dragon |
| Wind Gate | 1650 / 330 | passes through an arch on the way to the old fortress |

Rules for another one: a road leads towards it, one sentence says why it stands there, it uses one family of materials,
and it leaves the road open. The test measures the last point.

## Land made with PCG

- Roads and paths are controls named `Ring road / <name>`. The graph `RingLand` paints them and clears the plants beside
  them. One instance (`Ring / Nordwald 01` …) covers one sector of about two pages, so a change rebuilds only its sector.
- Woods are controls named after their kind (`NorthwoodGrove`, `ForestGrove`, `BirchGrove` …). A `Glade` inside a grove
  stays open.
- `RingPlot` controls keep plots and landmarks free of trees.
- Waters belong to the instances `Falwyn Waters` and `Ring Waters North`. Their graph does not know `RingPlot`: the
  plants on a bank come with the template of the water, so keep plots and landmarks a few metres back from the shore.

`mmo_edit --pcg-batch <world.hwld> <job.json>` applies many controls and instances in one run without a window. The job
has `controls` (type, name, points and overrides) and `graphs` (graph, name, seed, outline and overrides). An entry with
the name of an existing one replaces it.
