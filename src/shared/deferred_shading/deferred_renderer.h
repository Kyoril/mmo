// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "shadow_camera_setup.h"
#include "cascaded_shadow_camera_setup.h"
#include "ssao_pass.h"
#include "contact_shadow_pass.h"
#include "post_process_pass.h"
#include "tonemap_pass.h"
#include "volumetric_fog_pass.h"
#include "ocean_pass.h"
#include "bloom_pass.h"
#include "light_beams.h"
#include "light_tiles.h"
#include "frame_ui/geometry_buffer.h"
#include "graphics/material_compiler.h"
#include "graphics/g_buffer.h"
#include "graphics/material.h"
#include "graphics/sampler_state.h"
#include "graphics/structured_buffer.h"
#include "scene_graph/scene.h"
#include "scene_graph/light.h"
#include "math/vector2.h"

#include <array>
#include <limits>
#include <vector>

#ifdef _WIN32
#   include <d3d11.h>
#   include <wrl/client.h>
using Microsoft::WRL::ComPtr;
#endif

namespace mmo
{
    /// @brief The b3 constant buffer of the deferred lighting pixel shader. Defined in the .cpp,
    ///        since only DeferredRenderer ever fills it.
    struct ShadowBuffer;

    /// @brief Class that implements deferred rendering.
    class DeferredRenderer
    {
    public:
        /// @brief Creates a new instance of the DeferredRenderer class.
        /// @param device The graphics device to use.
        /// @param width The width of the renderer.
        /// @param height The height of the renderer.
        DeferredRenderer(GraphicsDevice& device, Scene& scene, uint32 width, uint32 height);

        /// @brief Destructor.
        ~DeferredRenderer();

    public:
        /// @brief Resizes the renderer.
        /// @param width The new width of the renderer.
        /// @param height The new height of the renderer.
        void Resize(uint32 width, uint32 height);

        /// @brief Renders a scene using deferred rendering.
        /// @param scene The scene to render.
        /// @param camera The camera to use for rendering.
        void Render(Scene& scene, Camera& camera);

        /// @brief Gets the final render target.
        /// @return The final render target.
        [[nodiscard]] TexturePtr GetFinalRenderTarget() const;

        /// @brief Gets the G-buffer filled by the last Render call (e.g. to read back unlit albedo).
        [[nodiscard]] GBuffer& GetGBuffer() { return m_gBuffer; }

        /// @brief Sets the underwater state used by the post-process pass for the next frame.
        /// @param state The state, normally produced by the client's WaterVolumeSystem.
        /// @remark Left at its default (dry) by every tool that does not track water, which is
        ///         what keeps the post-process pass skipped and GetFinalRenderTarget() returning
        ///         exactly the texture it always did.
        void SetUnderwaterState(const UnderwaterState& state) { m_underwaterState = state; }

        /// @brief Gets the underwater state currently driving the post-process pass.
        [[nodiscard]] const UnderwaterState& GetUnderwaterState() const { return m_underwaterState; }

        /// @brief Gets the post-process pass, for setting the caustics texture and tuning.
        [[nodiscard]] PostProcessPass* GetPostProcessPass() const { return m_postProcessPass.get(); }

        Camera* GetShadowCamera() const
        {
            return m_shadowCameras[0];
        }

        /// @brief Gets the cascaded shadow camera setup.
        [[nodiscard]] CascadedShadowCameraSetup* GetCascadedShadowSetup() const
        {
            return m_cascadedShadowSetup.get();
        }

        /// @brief Enables or disables cascaded shadow maps.
        void SetCascadedShadowsEnabled(bool enabled) { m_useCascadedShadows = enabled; }

        /// @brief Checks if cascaded shadow maps are enabled.
        [[nodiscard]] bool IsCascadedShadowsEnabled() const { return m_useCascadedShadows; }

        /// @brief Enables or disables temporal cascade staggering (distant cascades refreshed every few
        ///        frames instead of every frame). Disabling refreshes every cascade every frame.
        void SetTemporalShadowsEnabled(bool enabled) { m_temporalShadows = enabled; m_shadowFrameCounter = 0; }

        /// @brief Checks whether temporal cascade staggering is enabled.
        [[nodiscard]] bool IsTemporalShadowsEnabled() const { return m_temporalShadows; }

        /// @brief Refreshes every shadow cascade in the next frames. To be called when the camera cuts to
        ///        another place, where the cascades kept from the last frames show the wrong shadows.
        void RefreshAllShadowCascades() { m_shadowFrameCounter = 0; }

        /// @brief Enables or disables cascade debug visualization.
        void SetCascadeDebugVisualization(bool enabled) { m_debugCascades = enabled; }

        /// @brief Checks if cascade debug visualization is enabled.
        [[nodiscard]] bool IsCascadeDebugVisualizationEnabled() const { return m_debugCascades; }

        void SetDepthBias(float bias, float slope, float clamp)
        {
			m_depthBias = bias;
			m_slopeScaledDepthBias = slope;
			m_depthBiasClamp = clamp;
        }

        // Advanced shadow parameters getters and setters
        void SetShadowBias(float bias) { m_shadowBias = bias; }
        float GetShadowBias() const { return m_shadowBias; }

        void SetNormalBiasScale(float scale) { m_normalBiasScale = scale; }
        float GetNormalBiasScale() const { return m_normalBiasScale; }

        void SetShadowSoftness(float softness) { m_shadowSoftness = softness; }
        float GetShadowSoftness() const { return m_shadowSoftness; }

        void SetBlockerSearchRadius(float radius) { m_blockerSearchRadius = radius; }
        float GetBlockerSearchRadius() const { return m_blockerSearchRadius; }
          void SetLightSize(float size) { m_lightSize = size; }
        float GetLightSize() const { return m_lightSize; }
        
        void SetShadowMapSize(uint16 size);
        uint16 GetShadowMapSize() const { return m_shadowMapSize; }

        /// @brief Applies a coarse shadow-quality preset that trades visual quality for performance.
        /// @param level 0 = Low, 1 = Medium, 2 = High (anything higher is treated as High).
        /// @remark This controls the number of rendered cascades (each is a full scene geometry
        ///         re-submission), the number of PCF taps in the lighting shader, and how many of the
        ///         near cascades use the full shadow map size (the others use half of it). The base
        ///         shadow map size has its own setting.
        void SetShadowQuality(int level);

        /// @brief Sets how far from the camera sun shadows reach, in world units.
        /// @remark The cascades split this range, so a shorter distance both drops distant casters
        ///         (most of the far cascades' cost in forests) and sharpens the near cascades.
        void SetShadowDistance(const float distance)
        {
            const float clamped = distance < 50.0f ? 50.0f : (distance > 1000.0f ? 1000.0f : distance);
            if (m_cascadedShadowSetup->GetConfig().maxShadowDistance == clamped)
            {
                return;
            }

            m_cascadedShadowSetup->GetConfig().maxShadowDistance = clamped;
            m_shadowFrameCounter = 0;
        }

        /// @brief Gets the current PCF tap count used by the shadow filter.
        [[nodiscard]] uint32 GetPcfSampleCount() const { return m_pcfSampleCount; }

        /// @brief Sets the shadow light direction quantization step in degrees (0 disables it).
        /// @remark Larger steps mean rock-stable shadows that visibly jump on each step; smaller
        ///         steps move more smoothly but re-rasterize the cascades more often. Purely a CPU
        ///         scheduling knob — no GPU cost either way.
        void SetShadowLightStepDegrees(float degrees)
        {
            m_cascadedShadowSetup->GetConfig().lightStepDegrees = degrees < 0.0f ? 0.0f : degrees;
        }

        /// @brief Enables or disables the opaque depth pre-pass for the G-Buffer geometry pass.
        /// @remark When enabled, a cheap depth-only pass populates the depth buffer first so the
        ///         expensive G-Buffer shader only runs on visible (front-most) pixels — a large win
        ///         in scenes with heavy opaque overdraw (e.g. overlapping alpha-tested foliage).
        void SetDepthPrepassEnabled(bool enabled) { m_depthPrepassEnabled = enabled; }

        /// @brief Switches the sorting of lights into screen tiles off, to measure and check it: the picture
        ///        is the same, every pixel just evaluates all lights in view.
        void SetLightTilesEnabled(bool enabled) { m_lightTilesEnabled = enabled; }

        /// @brief Draws render queue groups from the given id upwards after bloom instead of in the
        ///        regular forward pass, so they are still tone mapped but never glow. Meant for editor
        ///        tooling (transform gizmo, selection overlays) whose saturated unlit colours would
        ///        otherwise bloom. Pass a value above RenderQueueGroupId::Max to disable (the default).
        /// @param firstGroupId The first render queue group id that is excluded from bloom.
        void SetBloomExcludedGroupStart(const uint32 firstGroupId) { m_bloomExcludedGroupStart = firstGroupId; }

        /// @brief Returns whether the opaque depth pre-pass is enabled.
        [[nodiscard]] bool IsDepthPrepassEnabled() const { return m_depthPrepassEnabled; }

        /// @brief Enables or disables screen-space ambient occlusion.
        /// @remark When disabled the pass holds no render targets and yields a 1x1 white
        ///         texture, so the lighting pass needs no permutation.
        void SetSsaoEnabled(bool enabled) { m_ssaoPass->GetSettings().enabled = enabled; }

        /// @brief Returns whether screen-space ambient occlusion is enabled.
        [[nodiscard]] bool IsSsaoEnabled() const { return m_ssaoPass->GetSettings().enabled; }

        /// @brief Applies a coarse SSAO quality preset.
        /// @param level 0 = Low, 1 = Medium, 2 = High. Out-of-range values clamp.
        void SetSsaoQuality(int level) { m_ssaoPass->GetSettings().ApplyQualityLevel(level); }

        /// @brief Renders AO at half the G-Buffer resolution and upsamples it.
        void SetSsaoHalfResolution(bool enabled) { m_ssaoPass->GetSettings().halfResolution = enabled; }

        /// @brief Sets the AO sampling radius in world units (metres).
        void SetSsaoRadius(float radius) { m_ssaoPass->GetSettings().SetRadius(radius); }

        /// @brief Sets the AO strength multiplier.
        void SetSsaoIntensity(float intensity) { m_ssaoPass->GetSettings().SetIntensity(intensity); }

        /// @brief Sets the assumed occluder thickness in world units (metres).
        void SetSsaoThickness(float thickness) { m_ssaoPass->GetSettings().SetThickness(thickness); }

        /// @brief Enables or disables raw AO debug visualization.
        void SetSsaoDebugVisualization(bool enabled) { m_ssaoPass->GetSettings().debugVisualization = enabled; }

        /// @brief Enables or disables screen-space contact shadows for the sun.
        /// @remark Unlike SSAO there is no pass object to switch off: the march is inline in the
        ///         lighting shader, and disabling it just means uploading a step count of zero.
        void SetContactShadowsEnabled(bool enabled) { m_contactShadowPass->GetSettings().enabled = enabled; }

        /// @brief Returns whether screen-space contact shadows are enabled.
        [[nodiscard]] bool IsContactShadowsEnabled() const { return m_contactShadowPass->GetSettings().enabled; }

        /// @brief Applies a coarse contact shadow quality preset.
        /// @param level 0 = Low, 1 = Medium, 2 = High. Out-of-range values clamp.
        void SetContactShadowQuality(int level) { m_contactShadowPass->GetSettings().ApplyQualityLevel(level); }

        /// @brief Sets the contact shadow ray length in world units (metres).
        void SetContactShadowRayLength(float length) { m_contactShadowPass->GetSettings().SetRayLength(length); }

        /// @brief Sets the assumed occluder thickness in world units (metres).
        void SetContactShadowThickness(float thickness) { m_contactShadowPass->GetSettings().SetThickness(thickness); }

        /// @brief Sets the contact shadow strength, in [0, 1].
        void SetContactShadowIntensity(float intensity) { m_contactShadowPass->GetSettings().SetIntensity(intensity); }

        /// @brief Sets the ray origin's normal bias in world units (metres).
        void SetContactShadowNormalBias(float bias) { m_contactShadowPass->GetSettings().SetNormalBias(bias); }

        /// @brief Sets the distance in world units (metres) at which contact shadows finish fading out.
        void SetContactShadowFadeDistance(float distance) { m_contactShadowPass->GetSettings().SetFadeDistance(distance); }

        /// @brief Enables or disables raw contact shadow debug visualization.
        void SetContactShadowDebugVisualization(bool enabled) { m_contactShadowPass->GetSettings().debugVisualization = enabled; }

        /// @brief Sets the exposure applied before tone mapping. Clamped to [0.1, 8].
        void SetExposure(float exposure) { m_tonemapPass->GetSettings().SetExposure(exposure); }

        /// @brief Gets the exposure applied before tone mapping.
        [[nodiscard]] float GetExposure() const { return m_tonemapPass->GetSettings().exposure; }

        /// @brief Sets the colour grade applied after tone mapping.
        /// @param settings Saturation, contrast and colour filter.
        /// @param lut Target LUT texture path (empty = none).
        /// @param lutFrom LUT being faded out (empty = none).
        /// @param lutBlend Weight of lut; lutFrom gets 1 - lutBlend.
        void SetColorGrading(const ColorGradingSettings& settings, const String& lut, const String& lutFrom, float lutBlend)
        {
            m_tonemapPass->GetSettings().grading = settings;
            m_tonemapPass->SetLuts(lut, lutFrom, lutBlend);
        }

        /// @brief Applies the volumetric fog quality preset: 0 Off (closed-form fog only), 1 Low ... 4 Ultra.
        void SetAtmosphereQuality(int level) { m_volumetricFogPass->GetSettings().ApplyQualityLevel(level); }

        /// @brief Sets the view depth the fog volume covers in metres (clamped to [50, 300]).
        void SetVolumetricFogRange(float range) { m_volumetricFogPass->GetSettings().SetRange(range); }

        /// @brief Sets the weight of the volumetric fog's reprojected history, clamped to [0, 0.95].
        void SetVolumetricFogHistory(float weight) { m_volumetricFogPass->GetSettings().SetHistoryWeight(weight); }

        /// @brief Gets the view depth the fog volume covers in metres.
        [[nodiscard]] float GetVolumetricFogRange() const { return m_volumetricFogPass->GetSettings().range; }

        /// @brief Direct access to the volumetric fog settings (grid size, history, debug view) for tools and tests.
        [[nodiscard]] VolumetricFogSettings& GetVolumetricFogSettings() { return m_volumetricFogPass->GetSettings(); }

        /// @brief Sets the fog debug view: 0 off, 1 scattered light, 2 transmittance, 3 density, 4 lights per fog block.
        void SetAtmosphereDebugMode(int mode) { m_volumetricFogPass->GetSettings().SetDebugMode(mode); }

        /// @brief Sets how strongly point and spot lights scatter in the volumetric fog, clamped to [0, 8].
        void SetFogLightScattering(float strength) { m_volumetricFogPass->GetSettings().SetLightScatterStrength(strength); }

        /// @brief Sets how light falls through tree canopies in the current zone: beams, patches on the ground, haze.
        void SetLightBeams(const LightBeamParameters& parameters) { m_lightBeams->SetParameters(parameters); }

        /// @brief Switches the light through tree canopies on or off. Needs the fog volume (SetAtmosphereQuality).
        void SetLightBeamsEnabled(bool enabled) { m_lightBeams->SetEnabled(enabled); }

        /// @brief The FFT ocean. Feed it the sea's surface state, mask and settings; it simulates and
        ///        draws itself each frame while active. Check OceanPass::IsSupported before handing the
        ///        terrain's ocean over to it.
        [[nodiscard]] OceanPass& GetOceanPass() { return *m_oceanPass; }

        /// @brief Sets this frame's local fog volumes (already selected and time-of-day scaled). Call each
        ///        frame; an empty vector clears them. Entries beyond fog_volume::MaxVolumesPerFrame are ignored.
        /// @param volumes The selected fog volume instances.
        void SetFogVolumes(const std::vector<FogVolumeInstance>& volumes);

        /// @brief Applies the bloom quality preset: 0 Off, 1 Low, 2 High.
        void SetBloomQuality(int level) { m_bloomPass->GetSettings().ApplyQualityLevel(level); }

        /// @brief Sets the bloom intensity, clamped to [0, 1].
        void SetBloomIntensity(float intensity) { m_bloomPass->GetSettings().SetIntensity(intensity); }

        /// @brief Sets the bloom soft threshold (linear brightness), clamped to [0, 16].
        void SetBloomThreshold(float threshold) { m_bloomPass->GetSettings().SetThreshold(threshold); }

        /// @brief Gets the light rendering statistics from the last frame.
        /// @return Reference to the light render statistics.
        const Scene::LightRenderStats& GetLightRenderStats() const { return m_lastLightStats; }

    private:
        /// @brief Renders the geometry pass.
        /// @param scene The scene to render.
        /// @param camera The camera to use for rendering.
        void RenderGeometryPass(Scene& scene, Camera& camera);

        /// @brief Renders the lighting pass.
        /// @param scene The scene to render.
        /// @param camera The camera to use for rendering.
        void RenderLightingPass(Scene& scene, Camera& camera);

        /// @brief Gathers visible lights from the scene and uploads them to the GPU.
        /// @param scene The scene to gather lights from.
        /// @param camera The camera used for frustum culling.
        void FindLights(Scene& scene, Camera& camera);

        /// @brief Sorts the lights found by FindLights into screen tiles and distance slices (see LightTiles).
        void UpdateLightTiles(Camera& camera);

		void RenderShadowMap(Scene& scene, Camera& camera);

        void RenderCascadedShadowMaps(Scene& scene, Camera& camera);

        /// @brief Fills m_fogShadowCasters with the gathered casters that belong to one slice of a refresh.
        /// @param slice The slice, below sliceCount.
        /// @param sliceCount Number of slices. Every caster is in the same slice for as long as it exists.
        void SelectFogShadowSlice(uint32 slice, uint32 sliceCount);

        /// @brief Fills every ShadowBuffer field that does not depend on which shadow path ran.
        /// @remark Called from ALL THREE sites that fill the buffer: the cascaded path, the legacy
        ///         single-map path, and the branch in Render() taken when there is no shadow-casting
        ///         directional light at all. That last one is the reason this helper exists. It used
        ///         to zero-initialise the buffer and set nothing else, which silently disabled every
        ///         lighting-pass flag living here regardless of its cvar - gxSsaoDebug was a
        ///         documented casualty. Routing all three through one function means a flag added
        ///         here works in every scene by construction, rather than by everyone remembering
        ///         three call sites.
        /// @remark Callers are responsible only for the cascade-specific fields: the view-projection
        ///         matrices, the split distances, cascadeCount and cascadeBlendFactor.
        void FillShadowBufferCommonSettings(ShadowBuffer& buffer) const;

        /// @brief Binds the cascade comparison sampler at pixel shader slot s1.
        void BindShadowSampler();

        /// @brief Resizes every cascade shadow map to its current GetCascadeShadowMapSize.
        void ResizeCascadeShadowMaps();

        /// @brief Returns the shadow-map resolution to use for a given cascade index. Cascades past the
        ///        quality level's full-resolution count render at half the base resolution (floored at 256).
        [[nodiscard]] uint16 GetCascadeShadowMapSize(uint32 cascadeIndex) const
        {
            // The cascade setup snaps each cascade to this same size's texel grid, so both read it
            // from the one config.
            return m_cascadedShadowSetup->GetConfig().GetCascadeMapSize(cascadeIndex);
        }

#ifdef _WIN32
        /// @brief Creates the GPU timestamp queries used for per-pass GPU timing.
        void InitGpuTimers();

        /// @brief Issues the disjoint-begin and the start timestamp for the current frame.
        void GpuTimerBegin();

        /// @brief Records a timestamp marking the boundary between two passes.
        /// @param point Index of the timestamp point (0 = start ... GpuTimerPointCount-1 = end).
        void GpuTimerMark(uint32 point);

        /// @brief Ends the disjoint query and reads back an older frame's results into the Profiler.
        void GpuTimerEndAndCollect();
#endif

    public:
        /// @brief Maximum number of lights that can be processed in a single pass.
        /// With structured buffers, we can support many more lights than constant buffers allow.
        static constexpr uint32 MAX_LIGHTS = 256;

    private:
        /// @brief The graphics device.
        GraphicsDevice& m_device;

        Scene& m_scene;

        /// @brief The G-Buffer.
        GBuffer m_gBuffer;

        /// @brief The screen-space ambient occlusion pass. Runs between the geometry and
        ///        lighting passes and produces the AO term the lighting pass multiplies into
        ///        its ambient contribution.
        std::unique_ptr<SsaoPass> m_ssaoPass;

        /// @brief The screen-space contact shadow pass. Runs between the geometry and lighting
        ///        passes and produces the term the lighting pass multiplies into the sun's shadow.
        std::unique_ptr<ContactShadowPass> m_contactShadowPass;

        /// @brief Froxel volumetric fog and light shafts. Runs after lighting, before the forward pass.
        std::unique_ptr<VolumetricFogPass> m_volumetricFogPass;
        /// @brief Light falling through tree canopies, read by the fog volume and the lighting pass.
        std::unique_ptr<LightBeams> m_lightBeams;

        std::unique_ptr<OceanPass> m_oceanPass;

        /// @brief Waves of lakes and rivers, read by their materials (see water_waves.h).
        std::unique_ptr<WaveSimulation> m_inlandWaves;
        SamplerStatePtr m_inlandWavesSampler;
        bool m_inlandWavesStarted { false };

        /// @brief Bloom over the finished linear HDR scene, added by the TonemapPass.
        std::unique_ptr<BloomPass> m_bloomPass;

        /// @brief The screen-space post-process pass. Skipped entirely, and holding no render
        ///        target at all, while the camera is out of water.
        std::unique_ptr<PostProcessPass> m_postProcessPass;

        /// @brief Final pass: bloom composite, exposure, ACES, gamma and dither. Everything before
        ///        it works in linear HDR.
        std::unique_ptr<TonemapPass> m_tonemapPass;

        /// @brief Underwater state for the current frame. Dry by default.
        UnderwaterState m_underwaterState;

        /// @brief The light metadata constant buffer (contains light count and ambient color).
        ConstantBufferPtr m_lightMetadataBuffer;

        /// @brief The structured buffer containing light data.
        StructuredBufferPtr m_lightStructuredBuffer;

        /// @brief Which lights reach which part of the screen, and its copy for the lighting shader.
        LightTiles m_lightTiles;
        StructuredBufferPtr m_lightMaskBuffer;
        bool m_lightTilesEnabled { true };

        ConstantBufferPtr m_shadowBuffer;

        ShaderPtr m_deferredLightVs;

        ShaderPtr m_deferredLightPs;

        VertexBufferPtr m_quadBuffer;

        RenderTexturePtr m_renderTexture;

        /// @brief A copy of the lit opaque scene color captured before the forward/translucent pass.
        /// Bound as an SRV (register t14) so translucent materials can sample SceneColor for
        /// refraction effects. Sampling the live m_renderTexture is impossible while water renders
        /// into it (read/write hazard), hence the dedicated copy.
        RenderTexturePtr m_sceneColorCopy;

        /// @brief Frames since the copy was last made only for the map of the sky that a hidden sea keeps up to date.
        uint32 m_framesSinceSkyCapture { 0 };

        Light* m_shadowCastingDirectionalLight;

        /// @brief Shadow map render textures for each cascade.
        std::array<RenderTexturePtr, NUM_SHADOW_CASCADES> m_cascadeShadowMaps;

        /// @brief Legacy single shadow map (kept for compatibility).
        RenderTexturePtr m_shadowMapRT;

        /// @brief Shadow camera nodes for each cascade.
        std::array<SceneNode*, NUM_SHADOW_CASCADES> m_shadowCameraNodes{};

        /// @brief Shadow cameras for each cascade.
        std::array<Camera*, NUM_SHADOW_CASCADES> m_shadowCameras{};

        /// @brief Edge length of the volumetric fog's shadow map: texels of roughly 1-2 m over the fog range. Measured
        ///        in the client, a 1024 map carried canopy detail far finer than a fog cell, and the shafts flickered
        ///        back and forth while walking however many taps a cell took.
        static constexpr uint16 FogShadowMapSize = 256;

        /// @brief Frames between refreshes of the fog shadow map while the view stays inside it and the light does not
        ///        step: about twice a second. Figures are too small for the map, so only what the world streams in
        ///        and large moving things (airships) change it then.
        static constexpr uint32 FogShadowRefreshInterval = 32;

        /// @brief Over how many frames one refresh of the fog shadow map is spread. The map reaches over the whole
        ///        fog range, so in a town it draws nearly every house; in one frame that is a visible hitch.
        static constexpr uint32 FogShadowRefreshSlices = 6;

        /// @brief The volumetric fog's own shadow map: one coarse, texel-snapped map over the whole fog range.
        ///        The cascades resolve single leaves (~2 cm near the camera), far finer than a fog cell's shadow
        ///        taps can sample, so the taps landed on a different random set of leaf gaps after every step and
        ///        the shafts rearranged while walking. CS_FogInject also tent-filters every tap over 4x4 of these
        ///        texels and takes enough taps along a cell's depth to step about one texel at a time.
        ///        Holds the solid casters only.
        RenderTexturePtr m_fogShadowMap;

        /// @brief The other half of m_fogShadowMap, same camera and size: canopies (alpha-tested casters). Kept apart
        ///        because light beams (LightBeams) shine where a canopy, and nothing solid, blocks the sun.
        RenderTexturePtr m_fogCanopyShadowMap;

        /// @brief The maps a refresh is drawn into. They trade places with the two above once all slices are in.
        RenderTexturePtr m_nextFogShadowMap;
        RenderTexturePtr m_nextFogCanopyShadowMap;

        /// @brief The next slice of the running refresh, FogShadowRefreshSlices while none is running.
        uint32 m_fogShadowSlice = FogShadowRefreshSlices;
        SceneNode* m_fogShadowCameraNode = nullptr;
        Camera* m_fogShadowCamera = nullptr;
        Matrix4 m_fogShadowViewProj = Matrix4::Identity;
        bool m_fogShadowValid = false;

        /// @brief Cascade comparison sampler (lighting pass s1, fog inject s1). Null on backends
        ///        without explicit sampler objects.
        SamplerStatePtr m_shadowSampler;

        /// @brief Cascaded shadow camera setup.
        std::shared_ptr<CascadedShadowCameraSetup> m_cascadedShadowSetup = nullptr;
        
        std::shared_ptr<ShadowCameraSetup> m_shadowCameraSetup = nullptr;

        /// @brief Whether to use cascaded shadow maps.
        bool m_useCascadedShadows = true;

        /// @brief When true, distant cascades are re-rendered only every few frames (temporal
        ///        staggering) and reuse their previous depth map on the frames in between. The near
        ///        cascade is always refreshed. Large GPU saving with only a small lag for distant
        ///        moving-object shadows.
        bool m_temporalShadows = true;

        /// @brief Monotonic frame counter used to schedule which cascades refresh each frame.
        uint32 m_shadowFrameCounter = 0;

        /// @brief Whether to show cascade debug colors.
        bool m_debugCascades = false;

        float m_depthBias = 138.6f;
		float m_slopeScaledDepthBias = 0.1f;
		float m_depthBiasClamp = 0.0f;

        // Advanced shadow parameters
        float m_shadowBias = 0.00002f;         // Depth bias in shadow space (reduced for less peter panning)
        float m_normalBiasScale = 0.2f;      // Normal-based bias scale factor (reduced)
        float m_shadowSoftness = 0.25f;        // Overall shadow softness
        float m_blockerSearchRadius = 0.03f; // Search radius for blocker search phase
        float m_lightSize = 0.0268f;           // Size of the virtual light (smaller = sharper shadows)
        uint16 m_shadowMapSize = 2048;        // Size of the shadow map texture (increased for quality)
        uint32 m_pcfSampleCount = 16;         // PCF taps per shadow lookup (shadow quality preset)
        bool m_depthPrepassEnabled = false;   // Opaque depth pre-pass before the G-Buffer pass
        uint32 m_bloomExcludedGroupStart = std::numeric_limits<uint32>::max(); // See SetBloomExcludedGroupStart

        /// @brief Cached light render statistics from the last frame.
        Scene::LightRenderStats m_lastLightStats;

        /// @brief Reusable scratch buffer of shadow casters gathered once per frame and shared across
        ///        all cascades (see RenderCascadedShadowMaps). Kept as a member so its capacity is
        ///        retained between frames instead of reallocating every frame.
        std::vector<ShadowCaster> m_shadowCasterCache;

        /// @brief The shadow maps drawn in this frame, for which m_shadowCasterCache is gathered.
        std::vector<ShadowView> m_shadowViews;

        /// @brief The casters the fog shadow map draws in this frame, see SelectFogShadowSlice.
        std::vector<ShadowCaster> m_fogShadowCasters;

        /// @brief GPU light record mirroring the shader's StructuredBuffer element. Reused across
        ///        frames via m_shaderLights to avoid a per-frame heap allocation.
        struct alignas(16) ShaderLight
        {
            Vector3 position;
            float range;
            Vector3 color;
            float intensity;
            Vector3 direction;
            float spotCosOuter;   // cos(outer cone / 2); spot lights only
            uint32 type;          // 0 = Point, 1 = Directional, 2 = Spot
            int32 shadowMap;
            float spotCosInner;   // cos(inner cone / 2), always above spotCosOuter; spot lights only
            float fogScattering;  // Multiplier on scattering into volumetric fog
        };

        static_assert(sizeof(ShaderLight) == 64, "ShaderLight must match struct Light in LightCommon.hlsli");

        /// @brief Reused scratch buffers for light gathering (see FindLights). Kept as members so their
        ///        capacity is retained between frames instead of allocating (and copying) every frame.
        std::vector<Scene::VisibleLightInfo> m_visibleLights;
        std::vector<ShaderLight> m_shaderLights;

#ifdef _WIN32
        // --- Per-pass GPU timing (only active while the profiler/perf overlay is enabled) ---
        // Timestamp points: 0 = start, 1 = after shadows, 2 = after G-Buffer, 3 = after SSAO,
        // 4 = after contact shadows, 5 = after lighting, 6 = after atmosphere, 7 = after forward,
        // 8 = after bloom, 9 = after tonemap (end). Differences give per-pass GPU time.
        static constexpr uint32 GpuTimerPointCount = 10;
        // Deep ring so we read results back several frames late and never stall the GPU, and so
        // that all timestamps in a frame have comfortably resolved before we poll them.
        static constexpr uint32 GpuTimerFrameCount = 6;

        ComPtr<ID3D11Query> m_gpuDisjointQueries[GpuTimerFrameCount];
        ComPtr<ID3D11Query> m_gpuTimestampQueries[GpuTimerFrameCount][GpuTimerPointCount];
        bool m_gpuTimerFrameStarted[GpuTimerFrameCount] = {};
        uint32 m_gpuTimerWriteFrame = 0;
        bool m_gpuTimersInitialized = false;
        bool m_gpuTimingActiveThisFrame = false;

        // Device draw/triangle counters sampled at the same points as the timestamps, so each pass
        // also reports how much geometry it submitted.
        uint64 m_passDrawMarks[GpuTimerPointCount] = {};
        uint64 m_passPrimitiveMarks[GpuTimerPointCount] = {};
#endif
    };
}
