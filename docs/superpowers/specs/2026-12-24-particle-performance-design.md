# Particle performance

Status: approach approved by the user on 2026-12-24 ("Variante A").

## Why

The fine effects of the particle overhaul cost the CPU about three times as much as the old ones (40 effects at once:
0.41 -> 1.34 ms, 100 effects: 0.85 -> 2.94 ms on an i9-13900K; GPU 0.14 -> 0.86 ms on an RTX 2080 Ti at 1080p; measured
with `mmo_edit --benchmark-particles`). The number of particles hardly changed. About 80 % of the CPU time goes into the
vertices of the threads (ribbons), which the main thread rebuilds every frame. Moving the particles is about 10 % and
already runs on the workers. Effects behind the camera or 150 m away cost as much as the ones in front of it.

## Goals

- Ultra costs the CPU about as much as the old effects did, the lower presets clearly less.
- Particle density as a graphics option that follows the presets; effects of other players on a scale of their own.
- The look of a near effect of one's own at full density does not change.

Not a goal: more particles, other looks, any change of data files or of the wire format.

## Approaches

- **A (chosen): the GPU builds the vertices.** A compute shader turns compact particles and trail points into the vertices
  the materials already know. The simulation stays on the workers.
- B: everything on the GPU. An emitter has 13 particles on average; moving them there saves another 0.1 to 0.3 ms and
  needs new sorting, culling boxes and detection of an effect's end.
- C: vertices on the workers. Least work, but keeps the cost on machines with few cores. It is the fallback of A for
  devices without writable vertex buffers (Metal, null device).

## Design

1. **Only what is seen is built** (`Scene::UpdateParticles`). An effect outside the view gets no vertices and is simulated
   ten times per second in coarse steps, so its box stays right and it ends in time. When it comes into view it catches up
   at once.
2. **Every effect is drawn once** (`Scene::QueueEffects`). Until now the scene queued all effects, even hidden ones and
   those behind the camera, and the ones in view a second time by way of their nodes. All looks were made with this double
   drawing. The particle materials (`FX_Glow`, `Particle_Alpha_Tex`, `Alpha`) therefore square what shines through:
   `1 - (1 - opacity)^2` with one draw is the picture of two.
3. **Detail by size on screen** (`particle_lod.h`): radius divided by distance decides about density, points per trail and,
   below a few pixels, about drawing at all. Everything is shown in full up to 20 m. An emitter never falls below three
   particles because of it: single rings, cores and circles carry the shape of an effect. Streams of large overlapping
   particles (smoke) keep enough of them to stay closed.
4. **Audience.** Every effect knows for whom it is: `World`, `Own`, `Foreign` (caused by another player and not on oneself)
   or `Essential` (cast by creatures, and zones on the ground). Density options never thin out `Essential`: players dodge by
   these effects.
5. **Options:** `gxParticleDensity` and `gxParticleDensityOthers` (0.1 to 1, a factor on top). Both presets: Low 0.4,
   Medium 0.6, High 0.8, Ultra 1.
6. **Compute** (`ParticleGeometry`): one buffer with all particles of the frame, one with all trail points, two dispatches,
   one vertex buffer that every emitter draws a range of. The emitters describe their particles on the workers.
   `gxParticleCompute 0` switches to the fallback C.
7. **Glow material:** it is lit although its surface is black. Without the lighting code it would be 5 to 20 % faster on
   the GPU, too little for a change of the material compiler. Left as it is.

## Checks

- Unit tests for the rules (`test_particle_lod.cpp`), for the vertices and for the scheduling of unseen effects
  (`test_particle_geometry.cpp`).
- The compute shader against the CPU code: pictures of the same effect through both ways.
- `mmo_edit --benchmark-particles` before and after, client measurement, pictures in the client.

## Results

i9-13900K, RTX 2080 Ti, 1080p, Release, milliseconds per frame (`mmo_edit --benchmark-particles`). CPU is what the main
thread spends on particles. "Before" is the state after the particle overhaul, "old effects" the one before it.

| Effects at once | CPU old effects | CPU before | CPU now | GPU old effects | GPU before | GPU now | Draws before | Draws now |
|---|---|---|---|---|---|---|---|---|
| 40 | 0.49 | 1.46 | 0.26 | 0.33 | 1.73 | 0.74 | 349 | 173 |
| 100 | 1.11 | 3.3 | 0.49 | 0.55 | 2.70 | 1.33 | 897 | 449 |
| 100, density 0.4 (preset Low) | | | 0.33 | | | 0.64 | | 441 |
| 100 of other players at 0.5 | | | 0.33 | | | 0.72 | | 443 |
| 40, all behind the camera | | 1.21 | 0.15 | | | 0.01 | | 19 |
| 40, 60 m away | | | 0.21 | | 0.21 | 0.05 | | 180 |
| 100, vertices on the CPU | | | 0.68 | | | 1.58 | | 449 |

GPU numbers are the drawing of the effects; the compute pass adds 0.07 ms (40 effects) to 0.14 ms (100 effects).

The look of near effects at full density: 27 pictures of 18 effects with the same random numbers differed by 0.05 of 255 on
average (measured before the emission of a step was made exact, which draws the random numbers in another order). The largest difference (0.6, Brood Summon) is dark smoke over a glow, where one draw with the squared opacity is not
exactly two draws.
