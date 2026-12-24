# Mage effects at AAA level

Date: 2026-12-24. Follows [the first mage pass](../../mage_spell_visuals.md).
Status: approach approved by the user on 2026-12-24.

Decisions made by the user are marked **(user)**, decisions made while writing are marked **(call)**.

## Why

The mage's particle effects read as simple, too big and childlike: Frost Armor is about a dozen star sprites, 0.2 to 0.3 units
wide, that circle the caster, and its mist is a flat blue disc. The user wants finer particles, more motion, glow and finer fog,
for every effect of the class, with sounds to match. **(user)**

Two causes were found in the engine:

- **The colours clip.** `Particle_Alpha_Tex.hmat` is unlit, and an unlit forward material treats its colour as display-referred:
  `InverseTonemap(pow(baseColor, 2.2))`, which applies the gamma twice and then inverts the tone curve. A channel at 1.0 becomes
  6.8 in linear light, one at 0.88 becomes 0.4. The authored ice blue (0.55, 0.88, 1.0) turns into (0.06, 0.40, 6.8), a pure blue
  that already shows at 86 % brightness where the sprite is 10 % opaque. Soft sprites get hard edges, and hues drift to blue.
- **The effects predate HDR and bloom.** They were authored for a renderer with neither, from large soft sprites.

## Goals

- Every mage effect (27 files) is rebuilt from fine parts: threads, splinters, sparks and thin mist. **(user)**
- Particles glow through HDR and bloom. **(user)**
- Each school keeps its own signature: ice splinters, fire licks and throws sparks, arcane draws threads of light.
- The 23 mage sounds are rebuilt from two to four separately generated layers each.
- Frost Armor comes first and is judged by the user in pictures of the real client before anything else follows. **(user)**

## Non-goals

- Effects of the other classes. They keep their materials and look the same as before. **(user)**
- Game mechanics, spell data other than visuals, the network protocol.
- A GPU particle system.

## Approaches

1. **Swap textures and numbers only.** Fast, but the clipping stays.
2. **New glow material, fine textures, particles with trails, rebuilt effects.** Chosen by the user.
3. **Own GPU particle system.** Much work, with next to no visible gain at a few dozen to a few hundred particles per effect.

## Design

### Glow material

`Particles/FX/FX_Glow.hmat`, a new material used only by the new effects. Lit with a black base colour and no specular, so its
output is the emissive colour alone, in linear light, without the display conversion of unlit materials. No change to the material
compiler, so no shader of another material becomes stale. Parameters, all of them overridable per instance:

| Parameter | Meaning |
|---|---|
| Intensity | brightness in linear light; above the bloom threshold (0.8) the particle glows |
| Occlusion | 1 = normal alpha blending, near 0 = the particle only adds light |
| Core Heat | how far the bright middle of the sprite turns white |
| Erosion | 0 = fades evenly, 1 = dissolves along the texture |
| Soft Distance | depth over which the particle fades in front of solid surfaces |

The engine has no additive blend state. The material divides the opacity by a factor and multiplies the light by it, which gives
the same picture through the existing alpha state.

### Particle system

Two render modes are added, each with parameters written behind the existing ones and only when used, so that files of the other
effects keep their bytes:

- **Trail:** a ribbon through the particle's last positions, tapering and fading to its end.
- **Tumbling:** a flat splinter that spins around its own axis in space. It thins when seen from the edge and flashes when it faces
  the camera.

### Preview

The particle editor draws with the plain forward path, without HDR and bloom, and would show the glow material wrongly. Its viewport
moves to the deferred renderer, and `mmo_edit --capture-particles` renders an effect with a character to pictures without a window.
The editor shows the effect in the dark, at night or by day, always in front of a ground and a backdrop, because soft particles
vanish in front of nothing.

### Frost Armor

- **Idle:** hair-thin frost threads circle the body at different heights and speeds, tear off and form again. Dozens of splinters of
  0.02 to 0.05 units tumble and flash. Fibrous cold mist sinks along the body and thins out at the ground. Calm enough for 30 minutes.
- **Cast:** threads spiral up from the ground, splinters shoot in and lock around the body, a thin ring of frost runs out over the
  ground.

## Anti-goals

- Star shapes and round blobs as the visible motif.
- Effects that hide the character or flicker for the full length of a long buff.
