# Light Beams Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Distinct, steady beams of light under tree canopies, with light patches on the ground and cool haze in the shade.

**Architecture:** The fog shadow map is split by caster kind (solid, canopy). A CPU-generated tiling gap pattern, projected
along the sun, decides where a canopy lets light through; the fog injection and the lighting pass both sample it.

**Tech Stack:** C++17, HLSL SM5 (D3D11, converted for Metal), protobuf game data, Catch2.

**Spec:** [2026-12-26-light-beams-design.md](../specs/2026-12-26-light-beams-design.md)

## Global Constraints

- Allman braces, tabs, `m_camelCase`, Doxygen on public members, copyright header.
- No history, no per-frame jitter for beams. Nothing about a beam may depend on the camera position except its fades.
- The camera constant buffer (b1) stays untouched: no material rebuild.
- `src/shared/proto_data/environment_profiles.proto` and `src/shared/client_data/environment_profiles.proto` stay identical apart from the package.
- Fog plus lighting at High, 1080p: at most about 0.3 ms more than before.

## Review Focus

- Sun near the horizon or straight up: the projection must stay finite and the beams fade out instead of smearing.
- Backends without texture arrays (null device): rendering continues without beams.
- A profile without the new fields renders with the defaults, and blending two zones never leaves their range.
- Crossing a stretch level while the sun sinks: no jump.
- Interiors and caves under trees: no beams, patches or haze behind solid walls.

---

### Task 1: Beam projection and gap pattern

**Files:** Create `src/shared/deferred_shading/light_beam_math.h`, `light_beam_pattern.h/.cpp`; test `src/tests/deferred_shading_tests/test_light_beams.cpp`; modify its `CMakeLists.txt`.

**Produces:** `light_beams::ComputeProjection(const Vector3& towardSun, const Vector3& cameraPosition, float beamWidth) -> Projection`
(two sets of plane rows for camera-relative positions, `levelBlend`, `sunFade`), `GenerateLightBeamPattern(uint32 size, uint32 seed) -> std::vector<uint8>` (RG8).

- [ ] Tests: a point moved along the sun's direction keeps its pattern coordinate; the coordinate of a world point does not depend on the camera; rows are finite at zenith and horizon and `sunFade` is 0 at the horizon; beam thickness stays within a factor of about 1.5 of the authored width between 8 and 90 degrees; the blend is continuous across a level; the pattern tiles, is deterministic, and covers 5-20 % of the area.
- [ ] Implement, run `deferred_shading_tests "[light_beams]"`, commit.

### Task 2: Split shadow casters by kind

**Files:** `src/shared/scene_graph/scene.h/.cpp`, `src/shared/deferred_shading/deferred_renderer.h/.cpp`.

**Produces:** `enum class ShadowCasterKind { All, Solid, Canopy }`; `Scene::RenderShadowCasters(..., ShadowCasterKind kind = All)`; `Scene::RenderQueuedShadowCasters(Camera&, ShadowCasterKind)` which draws the queue built by the previous call again; `m_fogCanopyShadowMap`.

- [ ] Implement; the fog shadow map draw counter must equal the one before the change in the same view. Commit.

### Task 3: Profile fields

**Files:** both `environment_profiles.proto`, `src/shared/scene_graph/light_beam_parameters.h` (new), `environment_profile.h/.cpp`, `environment_profile_proto.h`, `environment_state.h/.cpp`, the editor window, `environment_apply.cpp`, `world_editor_instance.cpp`; tests in `client_data_tests` and `scene_graph_tests`.

**Produces:** `struct LightBeamParameters { float strength; float width; Vector3 hazeColor; float hazeDensity; }`, `EnvironmentState::lightBeams`, `DeferredRenderer::SetLightBeams(const LightBeamParameters&)`.

- [ ] Tests: proto defaults equal the engine defaults; out-of-range values clamp; the curve's alpha multiplies the density; blending is linear except the width, which steps at the midpoint (like the noise size, a moving scale would sweep the pattern).
- [ ] Implement, run the suites, commit.

### Task 4: Beams, haze and patches in the shaders

**Files:** create `shaders/LightBeamCommon.hlsli` (with its own constant buffer b4, so the shadow constants stay where they are) and `light_beams.h/.cpp`; modify `CS_FogInject.hlsl`, `CS_FogIntegrate.hlsl`, `PS_DeferredLighting.hlsl`, `volumetric_fog_pass.h/.cpp`, `deferred_renderer.cpp`.

- [ ] Implement; compare pictures with `gxLightBeams` off against the ones from before (must match), then with beams on.
- [ ] Commit.

### Task 5: Tuning and data

**Files:** `data/editor/data/environment_profiles.data`, `data/client/ClientDB/environment_profiles.data`, client cvar and options.

- [ ] Tune profiles 1, 2, 4, 5 and 6 with pictures at morning, noon, evening and night. Commit in both data repositories and here.

### Task 6: Measurements, docs, review

- [ ] Walking flicker with consecutive frames (2 cm steps), beams on against off.
- [ ] Pass times, alternating, beams on against off.
- [ ] `docs/rendering-atmosphere.md`; fresh reviewer over the branch; fast gate once on the final commit.
