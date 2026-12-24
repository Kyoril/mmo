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
   eight times per second in coarse steps, so its box stays right and it ends in time. When it comes into view it catches
   up at once.
2. **Detail by size on screen** (`particle_lod.h`): radius divided by distance decides about density, points per trail and,
   below a few pixels, about drawing at all. An emitter never falls below three particles because of it: single rings, cores
   and circles carry the shape of an effect.
3. **Audience.** Every effect knows for whom it is: `World`, `Own`, `Foreign` (caused by another player and not on oneself)
   or `Essential` (cast by creatures, and zones on the ground). Density options never thin out `Essential`: players dodge by
   these effects.
4. **Options:** `gxParticleDensity` (0.25 to 1) and `gxParticleDensityOthers` (0.25 to 1, a factor on top). Presets: Low
   0.4 / 0.5, Medium 0.6 / 0.5, High 0.8 / 0.75, Ultra 1 / 1.
5. **Compute** (`ParticleGeometryBuffer`): one buffer with all particles of the frame, one with all trail points, two
   dispatches, one vertex buffer that every emitter draws a range of.
6. **Cheaper glow material:** the glow material is lit although its surface is black. Measured first, changed if it pays.

## Checks

- Unit tests for the rules (`test_particle_lod.cpp`) and for the scheduling of unseen effects.
- The compute shader against the CPU code: pictures of the same effect through both ways.
- `mmo_edit --benchmark-particles` before and after, client measurement, pictures in the client.
