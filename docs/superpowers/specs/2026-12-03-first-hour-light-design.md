# First-hour polish: light and windows (short design)

## Why

A visual audit of the first hour (2026-12-03, `mmo_edit --capture-view` and `ui_test`) found that the
start forest reads as unfinished mainly because of light: shade under the canopy is nearly black at
noon, shaded trunks and rocks have no form, and building windows are flat saturated yellow at every
time of day, also from inside the inn.

## Findings

- Profile 1 "Falwyn Forest" (start zone and default of map 0) has a noon ambient of
  (0.046, 0.053, 0.062). Profile 4 "Briarwatch Valley" uses exactly 1.5 times that.
- `PS_DeferredLighting.hlsl` computes ambient as `albedo * AmbientColor * ao`: no direction, so every
  shaded surface gets the same tone.
- `Models/FalwynPlains/Buildings/Windows_Orange.hmat` (inn, town hall) multiplies its emissive mask by
  an orange `Color` and a constant `Glow` of 5. The engine already publishes the globals `NightFactor`
  (0 day, 1 night) and `SkyHorizonColor`; the material uses neither.
- UI: the two experience bar labels overlap; reward item names in the quest log wrap.

## Goals

1. Shade in the start forest is readable at noon; the night stays as dark as it is.
2. Shaded surfaces show form.
3. Windows look like glass by day (from outside and inside) and like lamp light at night, with the
   mullions still visible.
4. The two UI defects are gone.

Non-goals: indirect lighting from probes; forward and translucent materials (they keep the flat
ambient, changing them means a material compiler change and a rebuild of every material); Haven,
cliffs, forest variety (later packages).

Anti-goal: any other zone looking different enough to need retuning. The directional ambient must be
neutral on average.

## Approaches

- **Raise exposure only** - rejected: it brightens sunlit surfaces too and burns out the sky.
- **Probe-based indirect light** - rejected: a project of its own.
- **Chosen:** raise the profile's daytime ambient (data), make the ambient hemispheric in the deferred
  lighting shader (engine, all zones), drive the window emissive from the existing globals (material).

## Design

1. **Profile 1 ambient.** Daytime keys (time 0.216 to 0.78) are multiplied by 1.5, which puts noon at
   Briarwatch's level. Night keys (0, 0.103, 0.171, 0.88, 1) are unchanged. Both copies of
   `environment_profiles.data` (`data/editor/data`, `data/client/ClientDB`) change together. The factor
   may be tuned against captures within 1.3 to 1.8.
2. **Hemispheric ambient.** `ambient = AmbientColor * lerp(ground, sky, normal.y * 0.5 + 0.5)` with
   `sky = 1 + d` and `ground = 1 - d`, `d = (0.10, 0.18, 0.35)`. A vertical surface (normal.y = 0)
   gets exactly `AmbientColor`, so the average is unchanged. The math lives in a header that is unit
   tested and mirrored in the shader, like `volumetric_fog_settings.h`.
3. **Windows.** Emissive = mask * lerp(`SkyHorizonColor` * `DayGlow`, `Color` * `NightGlow`,
   `NightFactor`), `DayGlow` 0.9, `NightGlow` 1.0 (was a constant 5), lamp `Color` (0.95, 0.60, 0.22).
   Tuned against captures: a lower day glow made the windows read as night from inside the inn. No code change, no material
   compiler version bump (the generator is untouched).
4. **UI.** Experience bar labels no longer overlap (Wayfinder theme: rail spacing 2 to 8). The wrapping
   reward names in the quest log were dropped from scope on inspection: a two-line name in the
   two-column reward grid is laid out on purpose and reads cleanly.

## Verification

Before/after captures of the same viewpoints: start area at noon, dusk and night; inn interior; Haven;
Hollow Choir as a control for the engine change. Whether `--capture-view` applies the zone profile the
way the client does is confirmed first. Unit test for the hemisphere math; `ui_test` shots for the UI;
fast gate.
