# Light beams through the canopy

Approved by the user on 2026-12-26 ("So bauen").

## Intent

The volumetric fog works but does not reach the picture the user is after: a forest with distinct beams of
light, patches of light on the ground and cool haze that separates the trees by depth (reference: a WoW
forest at Ashenvale). Cost has to stay close to today's fog.

## What is wrong today

Measured with `mmo_edit --capture-view ... --fog-debug 1` in Falwyn Forest and Briarwatch:

- There is not a single beam in the fog, only an even veil. The fog shadow map has texels of about 2 m and
  every lookup is a tent over four of them, so no gap in a canopy survives. That blur is deliberate: it
  removed the flicker while walking (2026-10-19) and must stay.
- The zone fog thins with height. At the test spot in Falwyn Forest (y = 18.5) a quarter of the authored
  density is left, 0.0001 per metre; even a perfect beam three metres wide would be invisible.
- The veil has one colour. Nearly all of it is scattered sunlight; the fog ambient is about ten times weaker.

## Goals

- Beams under tree canopies that follow the sun and stay still in the world while the player walks or turns.
- Their strength is a property of the zone, independent of the fog density.
- Light patches on the ground where beams land.
- Cool haze in the shade of canopies, so depth reads in layers. Sunlit haze stays warm. Zones keep their mood.
- Fog and lighting together cost at most about 0.3 ms more at High, 1080p.

## Non-goals

- Beams on open ground. They need trees.
- Dust motes, hand-placed beam meshes, a blue recolouring of the forests.
- Sharper shadows in the fog. Hills and houses keep the soft shafts they have.

## Approaches

1. **Beam pattern in the canopy (chosen).** Shadow casters are split into solid ones and canopies (alpha-tested
   materials). Where only a canopy blocks the sun, light passes through a fixed, authored pattern of gaps.
   The pattern is ours, so it can be filtered exactly and cannot flicker.
2. **A finer fog shadow map.** Real gaps, but the detail is finer than any affordable number of samples; this
   is what flickered in October. Costs more.
3. **Placed beam meshes.** Closest to the reference, but they do not follow the sun and need hand work in every zone.

## Design

**Two fog shadow maps.** The fog shadow map becomes two maps of the same size and camera: solid casters, and
canopies. Every caster is drawn into exactly one of them, so the number of draws does not change. The existing
sun visibility of the fog is the product of both.

**Gap pattern.** A tiling texture with soft round gaps of varied size and brightness, clustered, about a tenth of
the area. It lies in a horizontal plane and is projected along the sun's direction: the gaps stay where they are
and the beams tilt around them as the sun moves. For a low sun the pattern is stretched along the sun's azimuth in
powers of two with a short crossfade, so a beam keeps its thickness. Lookups use the exact footprint of the fog
cell (anisotropic mip filtering), which is what keeps the beams steady.

**In the fog.** Per cell: beam = solid visibility x canopy shade x pattern. It is stored apart from the sunlit haze
(free alpha channel of the sun volume) and gets its own strength, softened phase and fades near the camera and at the
end of the range.

**Canopy haze.** In canopy shade the fog gains density and a colour of its own from a day curve of the profile.

**On the ground.** The lighting pass adds the same pattern to the sun's shadow term where a canopy, and nothing
solid, blocks the sun.

**Profile fields.** `light_beam_strength`, `light_beam_width`, `canopy_haze_density` and the day curve `canopy_haze`
(rgb colour, a density multiplier), with defaults that suit a temperate forest, editable in the environment
profile editor and blended between zones.

**Switches.** `gxLightBeams` (default on) turns everything off for comparison. With the fog volume off
(`gxAtmosphereQuality 0`) there are no beams, patches or canopy haze.

## Decided by the builder

Field names, the pattern's numbers, the fades, and the tuning of the four outdoor profiles, judged by pictures at several
times of day against the pictures from before.
