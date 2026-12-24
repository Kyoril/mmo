# Particle style

All particle effects of the game are one family, whether a mage casts, a warrior strikes, a chest can be opened or a
campfire burns. This page is the common style. The class pages say what each spell shows.

## The look

- **Fine means small.** Ribbons are 0.015 to 0.05 units wide, sparks and splinters 0.01 to 0.06, cuts are hairlines. A
  weak effect gets more particles or more light, never larger ones. Only mist, dust and halos are large, and faint
  (alpha 0.05 to 0.35, several wisps on top of each other).
- **No star shapes and no round blobs** as the visible motif, no flat discs, no ring of equal particles.
- **Movement carries the effect.** Ribbons wind and rise, splinters tumble, light burns away along its texture. Nothing
  appears or vanishes in one frame, except the first frame of a hard hit.
- **Three to five layers with different jobs and timing:** a short onset (flash, glare, cut), a body that moves (threads,
  flames, spirits), detail (sparks, embers, chips), and air that lingers (mist, dust, halo). Not everything at t = 0.
- **Two related hues per effect.** Colours are authored as they look on screen. Pure primaries look like plastic.
- **Magic is light, matter is lit.** Blood, dust, stone, wax, ink and smoke take the light of the scene and give none.
- **Violet spells carry a cool light.** Grass reflects no blue, so a violet light with much red paints it orange. Keep the
  red of the light below half of its blue and near its green: `(0.46, 0.38, 1.0)`.
- **Readable in a fight.** Hits last 0.3 to 0.8 s, nothing hides a face for long, auras that last for minutes are sparse.

## Palettes

| Who | Colours | Motifs |
|---|---|---|
| Mage | ice blue, ember orange, arcane violet | splinters and mist, licking flames, threads and rune circle |
| Warrior | steel, ember red, gold for rallying | cuts, sparks, chips, dust, fronts over the ground |
| Scout | cold silver, dark blood, amber | hairline cuts, smoke, wind |
| Cleric | ivory and honey gold, silver-azure wards | shafts of light, holy circle, a few feathers |
| Acolyte | violet to indigo, acid green on olive, dull crimson | spirits and smoke, bubbles and tendrils, a skull of vapour |
| Hollow Choir | beeswax gold, grey-blue, cold violet, black ink | small flames, sung threads, close fronts, handwriting |
| World | pale gold for what can be used, natural colours | threads and glitter, simulated fire |

## Building blocks

Recipes compose the blocks of `tools/particle_gen/recipes/fx_common.py`; its docstrings explain each. The sprites are drawn
by `make_fx_sprites.py` and `fx_shapes.py`, the materials by `make_fx_material.py`, all into `data/client/Particles/FX/`.
`tools/tests/test_particle_files.py` fails for effects that use other materials. Exceptions are the simulated fire and its
smoke, which campfires and braziers share.

A block is a loop. `once(block, count, delay, spread)` turns it into a one-shot. Loops belong to casting, channeling and
ground kits, idle auras and projectiles. Everything else has to end by itself.

The ribbon trails of spell kits (the wake of a blade or of a casting hand) use `Particles/FX/FX_Blade.hmi`. Its texture
runs along the ribbon; the thread materials are drawn for particles and lie across it.

## Budgets

| Effect | Live particles | Emitters |
|---|---|---|
| Hit that happens every second | 60 | 5 |
| Large one-shot | 150 | 7 |
| Loop on a hand | 50 | 5 |
| Aura that lasts for minutes | 30 | 4 |

An effect costs what it covers on the screen: large, faint, overlapping particles (mist, dust, halos) take most of the time
on the graphics card, hundreds of threads and sparks hardly any. `mmo_edit --benchmark-particles job.json` measures many
effects at once (keys: `src/mmo_edit/particle_benchmark_job.h`).

## Fewer particles for distance and options

The engine thins out effects by itself (`src/shared/scene_graph/particle_lod.h`): beyond 20 m by their size on the screen, and
by the options `gxParticleDensity` and `gxParticleDensityOthers`. Nothing has to be authored for it. What it does:

- It lowers spawn rates and bursts. An emitter with up to three living particles keeps all of them, so put what carries the
  shape (ring, core, circle) into an emitter of its own.
- Billboards that overlap in a row, like smoke, are thinned out only as far as the row stays closed.
- Effects of creatures and zones on the ground are never thinned out by the options.

## Judging

`mmo_edit --capture-particles job.json` renders effects with the engine next to a character, without a window (keys:
`src/mmo_edit/particle_capture_job.h`). Look at every effect at night and by day, next to one that is known to be good.
A boss mechanic keeps its radius, its duration and a clear edge: compare it with the old one from above.

## Effects the engine places itself

| File | Placed by | Fitted to |
|---|---|---|
| `Sparkles.hpar` | objects and corpses the player can use (`InteractionSparkles`) | size of the object or corpse |
| `Updraft.hpar` | updraft volumes (`UpdraftVisuals`) | footprint |
| `QuestGate.hpar` | quest markers to fly through (`QuestMarkerVisuals`) | length of the edge |
| `GliderOpen.hpar`, `GliderTrail.hpar` | glider (`GliderVisual`) | -- |
