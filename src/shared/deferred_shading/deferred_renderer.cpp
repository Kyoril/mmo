// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "deferred_renderer.h"
#include "cascaded_shadow_camera_setup.h"
#include "inland_waves.h"
#include "ssao_pass.h"
#include "contact_shadow_pass.h"
#include "post_process_pass.h"
#include "volumetric_fog_pass.h"
#include "bloom_pass.h"

#include "frame_ui/rect.h"
#include "graphics/global_shader_parameters.h"
#include "graphics/graphics_device.h"
#include "graphics/shader_compiler.h"
#include "graphics/structured_buffer.h"
#include "scene_graph/camera.h"
#include "scene_graph/render_queue.h"
#include "scene_graph/light_math.h"
#include "log/default_log_levels.h"
#include "base/profiler.h"

#include <atomic>

#ifdef WIN32
#   include <Windows.h>
#   include "shaders/VS_DeferredLighting.h"
#   include "shaders/PS_DeferredLighting.h"
#   include "graphics_d3d11/graphics_device_d3d11.h"
#   include "graphics_d3d11/render_texture_d3d11.h"
#elif defined(__APPLE__)
#   include "VS_DeferredLighting.metal.h"
#   include "PS_DeferredLighting.metal.h"
#endif

namespace mmo
{
	struct alignas(16) ShadowBuffer
    {
        // Cascade view-projection matrices
        Matrix4 cascadeViewProjections[NUM_SHADOW_CASCADES];
        
        // Cascade split distances (in view space)
        Vector4 cascadeSplitDistances;
        
        float shadowBias;           // Depth bias to prevent shadow acne
        float normalBiasScale;      // Bias scale factor based on normal
        float shadowSoftness;       // Controls general softness of shadows  
        float blockerSearchRadius;  // Search radius for the blocker search phase
        
        float lightSize;            // Controls the size of the virtual light (larger = softer shadows)
        uint32 cascadeCount;        // Number of active cascades
        uint32 debugCascades;       // Whether to show cascade debug colors
        float cascadeBlendFactor;   // Blend factor for cascade transitions

        uint32 pcfSampleCount;      // Number of PCF taps per shadow lookup (shadow quality)
        uint32 ssaoDebugMode;       // Non-zero: lighting pass outputs the raw SSAO term instead
                                    // of the lit scene.

        // MUST stay field-for-field in sync with the ShadowBuffer cbuffer in
        // PS_DeferredLighting.hlsl: a drift of one field silently makes every field after it read
        // garbage, with no error anywhere.
        uint32 contactShadowDebugMode;  // Non-zero: output the raw contact shadow term
        float shadowPadding0;

        float shadowPadding1;
        float shadowPadding2;
    };

    // HLSL packs cbuffer fields into 16-byte rows and never lets a field straddle a row boundary,
    // so a C++ struct whose size is not a multiple of 16 is a sign the two layouts have diverged.
    // This catches the cheap half of that mistake; the expensive half - fields in a different order
    // than the cbuffer in PS_DeferredLighting.hlsl - no compiler can catch, so keep them adjacent.
    static_assert(sizeof(ShadowBuffer) % 16 == 0, "ShadowBuffer must be 16-byte aligned to match the HLSL cbuffer layout");

    // Light metadata constant buffer - small struct with just count and ambient color
    struct alignas(16) LightMetadata
    {
        uint32 lightCount;
        Vector3 ambientColor;
    };

    void DeferredRenderer::FillShadowBufferCommonSettings(ShadowBuffer& buffer) const
    {
        buffer.shadowBias = m_shadowBias;
        buffer.normalBiasScale = m_normalBiasScale;
        buffer.shadowSoftness = m_shadowSoftness;
        buffer.blockerSearchRadius = m_blockerSearchRadius;
        buffer.lightSize = m_lightSize;
        buffer.debugCascades = m_debugCascades ? 1 : 0;
        buffer.pcfSampleCount = m_pcfSampleCount;
        buffer.ssaoDebugMode = m_ssaoPass->GetSettings().debugVisualization ? 1u : 0u;

        // Only the debug flag lives here now: the contact shadow parameters belong to
        // ContactShadowPass's own cbuffer, since the march moved out of the lighting shader.
        buffer.contactShadowDebugMode = m_contactShadowPass->GetSettings().debugVisualization ? 1u : 0u;
    }

    void DeferredRenderer::BindShadowSampler()
    {
        if (m_shadowSampler)
        {
            m_shadowSampler->Bind(ShaderType::PixelShader, 1);
        }
    }

	DeferredRenderer::DeferredRenderer(GraphicsDevice& device, Scene& scene, uint32 width, uint32 height)
        : m_device(device)
		, m_scene(scene)
        , m_gBuffer(device, width, height)
    {
        m_shadowCameraSetup = std::make_shared<DefaultShadowCameraSetup>();
        m_cascadedShadowSetup = std::make_shared<CascadedShadowCameraSetup>();
        
        // Configure CSM defaults for high quality
        auto& csmConfig = m_cascadedShadowSetup->GetConfig();
        csmConfig.maxShadowDistance = 300.0f;
        csmConfig.shadowMapSize = m_shadowMapSize;
        csmConfig.splitLambda = 0.72f;  // Mostly logarithmic for better near-camera detail
        csmConfig.stableCascades = true;
        csmConfig.cascadeBlendFactor = 0.25f;
        
#if defined(WIN32) || defined(__APPLE__)
		m_deferredLightVs = m_device.CreateShader(ShaderType::VertexShader, g_VS_DeferredLighting, std::size(g_VS_DeferredLighting));
        m_deferredLightPs = m_device.CreateShader(ShaderType::PixelShader, g_PS_DeferredLighting, std::size(g_PS_DeferredLighting));
#endif
        // Create the light metadata constant buffer (small - just count and ambient color)
        m_lightMetadataBuffer = m_device.CreateConstantBuffer(sizeof(LightMetadata), nullptr);
        
        // Create the structured buffer for lights (can hold many more lights than a constant buffer)
        m_lightStructuredBuffer = m_device.CreateStructuredBuffer(sizeof(ShaderLight), MAX_LIGHTS, nullptr);
        
        static_assert(MAX_LIGHTS == LightTiles::MaxLights, "Every light needs its bit in the tiles");
        m_lightMaskBuffer = m_device.CreateStructuredBuffer(sizeof(LightTiles::LightMask), LightTiles::ElementCount, nullptr);

        m_shadowBuffer = m_device.CreateConstantBuffer(sizeof(ShadowBuffer), nullptr);

        // Create the render texture with 16-bit per channel format to reduce banding
        m_renderTexture = m_device.CreateRenderTexture("DeferredOutput", width, height, RenderTextureFlags::HasColorBuffer | RenderTextureFlags::ShaderResourceView, R16G16B16A16);
        ASSERT(m_renderTexture);

        // Scene color copy (same HDR format) used as the refraction source for translucent materials.
        m_sceneColorCopy = m_device.CreateRenderTexture("SceneColorCopy", width, height, RenderTextureFlags::HasColorBuffer | RenderTextureFlags::ShaderResourceView, R16G16B16A16);
        ASSERT(m_sceneColorCopy);

        const uint32 color = 0xFFFFFFFF;
        const POS_COL_TEX_VERTEX vertices[6]{
            { { -1.0f,	-1.0f,		0.0f }, color, { 0.0f, 1.0f } },
            { { -1.0f,	1.0f,		0.0f }, color, { 0.0f, 0.0f } },
            { { 1.0f,	1.0f,		0.0f }, color, { 1.0f, 0.0f } },
            { { 1.0f,	1.0f,		0.0f }, color, { 1.0f, 0.0f } },
            { { 1.0f,	-1.0f,		0.0f }, color, { 1.0f, 1.0f } },
            { { -1.0f,	-1.0f,		0.0f }, color, { 0.0f, 1.0f } }
        };

        m_quadBuffer = m_device.CreateVertexBuffer(6, sizeof(POS_COL_TEX_VERTEX), BufferUsage::StaticWriteOnly, vertices);

        m_ssaoPass = std::make_unique<SsaoPass>(m_device, width, height);
        m_contactShadowPass = std::make_unique<ContactShadowPass>(m_device, width, height);
        m_volumetricFogPass = std::make_unique<VolumetricFogPass>(m_device, width, height);
        m_lightBeams = std::make_unique<LightBeams>(m_device);
        m_oceanPass = std::make_unique<OceanPass>(m_device);

        m_inlandWaves = std::make_unique<WaveSimulation>(m_device, water_waves::CascadeCount, "GPU: Inland waves");
        m_inlandWaves->SetSettings(MakeInlandWaveSettings());
        SamplerDesc wavesSampler;
        wavesSampler.filter = SamplerFilter::Anisotropic;
        wavesSampler.address = SamplerAddress::Wrap;
        wavesSampler.maxAnisotropy = 8;
        m_inlandWavesSampler = m_device.CreateSamplerState(wavesSampler);
        m_bloomPass = std::make_unique<BloomPass>(m_device, width, height);
        m_postProcessPass = std::make_unique<PostProcessPass>(m_device, width, height);
        m_tonemapPass = std::make_unique<TonemapPass>(m_device, width, height);

		// Create shadow maps for each cascade. Distant cascades cover a far larger world area per texel,
        // so they are rendered at a lower resolution (see GetCascadeShadowMapSize) — this cuts shadow
        // fill/overdraw for the cascades where the resolution loss is least noticeable.
        for (uint32 i = 0; i < NUM_SHADOW_CASCADES; ++i)
        {
            const uint16 cascadeSize = GetCascadeShadowMapSize(i);
            m_cascadeShadowMaps[i] = m_device.CreateRenderTexture(
                "ShadowMapCascade" + std::to_string(i),
                cascadeSize,
                cascadeSize,
                RenderTextureFlags::HasDepthBuffer | RenderTextureFlags::ShaderResourceView);
        }
        
        m_fogShadowMap = m_device.CreateRenderTexture("FogShadowMap", FogShadowMapSize, FogShadowMapSize,
            RenderTextureFlags::HasDepthBuffer | RenderTextureFlags::ShaderResourceView);
        m_fogCanopyShadowMap = m_device.CreateRenderTexture("FogCanopyShadowMap", FogShadowMapSize, FogShadowMapSize,
            RenderTextureFlags::HasDepthBuffer | RenderTextureFlags::ShaderResourceView);
        m_nextFogShadowMap = m_device.CreateRenderTexture("NextFogShadowMap", FogShadowMapSize, FogShadowMapSize,
            RenderTextureFlags::HasDepthBuffer | RenderTextureFlags::ShaderResourceView);
        m_nextFogCanopyShadowMap = m_device.CreateRenderTexture("NextFogCanopyShadowMap", FogShadowMapSize, FogShadowMapSize,
            RenderTextureFlags::HasDepthBuffer | RenderTextureFlags::ShaderResourceView);

        // Keep a reference to the first cascade for legacy single-shadow-map code paths
		m_shadowMapRT = m_cascadeShadowMaps[0];

        // Setup shadow cameras for each cascade. Scene object names are unique per scene, and a scene
        // can be rendered by several renderers (the world editor bakes terrain LOD with a second one).
        static std::atomic<uint32> s_instanceCounter{ 0 };
        const String instanceTag = std::to_string(s_instanceCounter++);
        for (uint32 i = 0; i < NUM_SHADOW_CASCADES; ++i)
        {
            m_shadowCameraNodes[i] = m_scene.GetRootSceneNode().CreateChildSceneNode("__ShadowCameraNode_" + instanceTag + "_" + std::to_string(i) + "__");
            m_shadowCameras[i] = m_scene.CreateCamera("__DeferredShadowCamera_" + instanceTag + "_" + std::to_string(i) + "__");
            m_shadowCameraNodes[i]->AttachObject(*m_shadowCameras[i]);
        }
        m_fogShadowCameraNode = m_scene.GetRootSceneNode().CreateChildSceneNode("__FogShadowCameraNode_" + instanceTag + "__");
        m_fogShadowCamera = m_scene.CreateCamera("__FogShadowCamera_" + instanceTag + "__");
        m_fogShadowCameraNode->AttachObject(*m_fogShadowCamera);
        m_fogShadowCamera->SetUsesCoarsestDetail(true);

        // Bilinear comparison with a white border: shadow edges fade to lit instead of darkening. The
        // lighting shader's tent filter is built from bilinear taps and relies on exactly 2x2 texel
        // weights per tap (anisotropic filtering has no derivatives under SampleCmpLevelZero, so what
        // it does there is up to the driver).
        SamplerDesc shadowSamplerDesc;
        shadowSamplerDesc.filter = SamplerFilter::ComparisonLinear;
        shadowSamplerDesc.address = SamplerAddress::Border;
        shadowSamplerDesc.comparison = SamplerComparison::LessEqual;
        for (float& channel : shadowSamplerDesc.borderColor)
        {
            channel = 1.0f;
        }
        shadowSamplerDesc.maxAnisotropy = 4;
        m_shadowSampler = m_device.CreateSamplerState(shadowSamplerDesc);
    }

    DeferredRenderer::~DeferredRenderer()
    {
        if (m_fogShadowCamera)
        {
            m_scene.DestroyCamera(*m_fogShadowCamera);
            m_fogShadowCamera = nullptr;
        }

        if (m_fogShadowCameraNode)
        {
            m_scene.DestroySceneNode(*m_fogShadowCameraNode);
            m_fogShadowCameraNode = nullptr;
        }

        for (uint32 i = 0; i < NUM_SHADOW_CASCADES; ++i)
        {
            if (m_shadowCameras[i])
            {
                m_scene.DestroyCamera(*m_shadowCameras[i]);
                m_shadowCameras[i] = nullptr;
            }

            if (m_shadowCameraNodes[i])
            {
                m_scene.DestroySceneNode(*m_shadowCameraNodes[i]);
                m_shadowCameraNodes[i] = nullptr;
            }
        }
    }

#ifdef _WIN32
    void DeferredRenderer::InitGpuTimers()
    {
        if (m_gpuTimersInitialized)
        {
            return;
        }

        GraphicsDeviceD3D11& d3dDev = static_cast<GraphicsDeviceD3D11&>(GraphicsDevice::Get());
        ID3D11Device& dev = d3dDev;

        for (uint32 f = 0; f < GpuTimerFrameCount; ++f)
        {
            D3D11_QUERY_DESC disjointDesc = {};
            disjointDesc.Query = D3D11_QUERY_TIMESTAMP_DISJOINT;
            dev.CreateQuery(&disjointDesc, m_gpuDisjointQueries[f].GetAddressOf());

            for (uint32 p = 0; p < GpuTimerPointCount; ++p)
            {
                D3D11_QUERY_DESC tsDesc = {};
                tsDesc.Query = D3D11_QUERY_TIMESTAMP;
                dev.CreateQuery(&tsDesc, m_gpuTimestampQueries[f][p].GetAddressOf());
            }
        }

        m_gpuTimersInitialized = true;
    }

    void DeferredRenderer::GpuTimerBegin()
    {
        InitGpuTimers();

        GraphicsDeviceD3D11& d3dDev = static_cast<GraphicsDeviceD3D11&>(GraphicsDevice::Get());
        ID3D11DeviceContext& ctx = d3dDev;

        const uint32 frame = m_gpuTimerWriteFrame;
        ctx.Begin(m_gpuDisjointQueries[frame].Get());
        ctx.End(m_gpuTimestampQueries[frame][0].Get()); // start timestamp

        m_passDrawMarks[0] = d3dDev.GetTotalDrawCount();
        m_passPrimitiveMarks[0] = d3dDev.GetTotalPrimitiveCount();
    }

    void DeferredRenderer::GpuTimerMark(const uint32 point)
    {
        if (point >= GpuTimerPointCount)
        {
            return;
        }

        GraphicsDeviceD3D11& d3dDev = static_cast<GraphicsDeviceD3D11&>(GraphicsDevice::Get());
        ID3D11DeviceContext& ctx = d3dDev;
        ctx.End(m_gpuTimestampQueries[m_gpuTimerWriteFrame][point].Get());

        m_passDrawMarks[point] = d3dDev.GetTotalDrawCount();
        m_passPrimitiveMarks[point] = d3dDev.GetTotalPrimitiveCount();
    }

    void DeferredRenderer::GpuTimerEndAndCollect()
    {
        GraphicsDeviceD3D11& d3dDev = static_cast<GraphicsDeviceD3D11&>(GraphicsDevice::Get());
        ID3D11DeviceContext& ctx = d3dDev;

        auto& profiler = Profiler::GetInstance();

        const uint32 frame = m_gpuTimerWriteFrame;
        ctx.End(m_gpuDisjointQueries[frame].Get());
        m_gpuTimerFrameStarted[frame] = true;

        // Geometry submitted per pass this frame (available immediately, unlike the timestamps).
        {
            static constexpr const char* passNames[GpuTimerPointCount - 1] = {
                "Shadows", "GBuffer", "SSAO", "ContactShadows", "Lighting", "Volumetric fog", "Forward", "Bloom", "Tonemap"
            };

            for (uint32 p = 0; p + 1 < GpuTimerPointCount; ++p)
            {
                const String name(passNames[p]);
                profiler.SetCounter("Draws: " + name, static_cast<double>(m_passDrawMarks[p + 1] - m_passDrawMarks[p]));
                profiler.SetCounter("Tris (k): " + name, static_cast<double>(m_passPrimitiveMarks[p + 1] - m_passPrimitiveMarks[p]) / 1000.0);
            }
        }

        // Read back a frame several frames in the past so the GPU is never stalled and all timestamps
        // have resolved (some drivers report the disjoint query complete slightly before the last few
        // timestamps in the region are retrievable, which is why we read well behind the write head).
        const uint32 readFrame = (frame + 1) % GpuTimerFrameCount;
        if (m_gpuTimerFrameStarted[readFrame])
        {
            D3D11_QUERY_DATA_TIMESTAMP_DISJOINT disjoint = {};
            const HRESULT djHr = ctx.GetData(m_gpuDisjointQueries[readFrame].Get(), &disjoint, sizeof(disjoint), 0);

            if (djHr == S_OK && disjoint.Frequency != 0)
            {
                UINT64 timestamps[GpuTimerPointCount] = {};
                bool ready[GpuTimerPointCount] = {};
                for (uint32 p = 0; p < GpuTimerPointCount; ++p)
                {
                    ready[p] = (ctx.GetData(m_gpuTimestampQueries[readFrame][p].Get(), &timestamps[p], sizeof(UINT64), 0) == S_OK);
                }

                const double freq = static_cast<double>(disjoint.Frequency);
                auto emit = [&](const char* name, uint32 a, uint32 b)
                {
                    if (ready[a] && ready[b])
                    {
                        const double ms = (timestamps[b] > timestamps[a])
                            ? (static_cast<double>(timestamps[b] - timestamps[a]) / freq) * 1000.0 : 0.0;
                        profiler.AddTime(name, ms);
                    }
                };

                // Named with a "GPU: " prefix so they group together in the perf overlay. Each pass is
                // emitted independently so partial data still shows even if some timestamps lag.
                emit("GPU: Shadows", 0, 1);
                emit("GPU: GBuffer", 1, 2);
                emit("GPU: SSAO", 2, 3);
                emit("GPU: ContactShadows", 3, 4);
                emit("GPU: Lighting", 4, 5);
                emit("GPU: Volumetric fog", 5, 6);
                emit("GPU: Forward", 6, 7);
                emit("GPU: Bloom", 7, 8);
                emit("GPU: Tonemap", 8, 9);
                emit("GPU: Total (passes)", 0, 9);
            }
        }

        m_gpuTimerWriteFrame = (frame + 1) % GpuTimerFrameCount;
    }
#endif

    void DeferredRenderer::Resize(uint32 width, uint32 height)
    {
        // Resize the G-Buffer
        m_gBuffer.Resize(width, height);
		m_renderTexture->Resize(width, height);
		m_sceneColorCopy->Resize(width, height);
        m_ssaoPass->Resize(width, height);
        m_contactShadowPass->Resize(width, height);
        m_volumetricFogPass->Resize(width, height);
        m_bloomPass->Resize(width, height);
        m_postProcessPass->Resize(width, height);
        m_tonemapPass->Resize(width, height);
    }

    void DeferredRenderer::SetFogVolumes(const std::vector<FogVolumeInstance>& volumes)
    {
        m_volumetricFogPass->SetFogVolumes(volumes);
    }

    void DeferredRenderer::Render(Scene& scene, Camera& camera)
    {
        // Update the scene graph first to ensure all transforms are up-to-date
        scene.UpdateSceneGraph();

        // Everything whose cost depends on the render resolution, which the dynamic resolution judges.
        m_device.BeginGpuScope("GPU: 3D scene");

#ifdef _WIN32
        // Per-pass GPU timing is only collected while the perf overlay/profiler is enabled, so it
        // costs nothing in normal play.
        m_gpuTimingActiveThisFrame = Profiler::GetInstance().IsEnabled();
        if (m_gpuTimingActiveThisFrame)
        {
            GpuTimerBegin();
        }
#endif

        // Traverse the scene graph and find all kind of lighting information for the current frame
        FindLights(scene, camera);

        if (m_shadowCastingDirectionalLight)
        {
            if (m_useCascadedShadows)
            {
                // Render cascaded shadow maps
                RenderCascadedShadowMaps(scene, camera);
            }
            else
            {
                // Render the legacy single shadow map for the directional light
                RenderShadowMap(scene, camera);
            }
        }
        else
        {
            // No shadow-casting light. The cascade matrices are left zeroed, which is safe because
            // cascadeCount = 0 gates every cascade lookup in the shader - but the buffer still
            // carries the lighting-pass settings that have nothing to do with shadow maps (the SSAO
            // debug view, the contact shadow parameters), so they must be filled here too.
            m_fogShadowValid = false;
            ShadowBuffer buffer{};
            FillShadowBufferCommonSettings(buffer);
            buffer.cascadeCount = 0;
            m_shadowBuffer->Update(&buffer);
        }

#ifdef _WIN32
        if (m_gpuTimingActiveThisFrame) { GpuTimerMark(1); } // after shadows
#endif

        // Render the geometry pass
        scene.BeginOcclusionCulling(camera);
        RenderGeometryPass(scene, camera);
        m_device.BeginGpuScope("GPU: Occlusion tests");
        scene.EndOcclusionCulling(camera);
        m_device.EndGpuScope();

#ifdef _WIN32
        if (m_gpuTimingActiveThisFrame) { GpuTimerMark(2); } // after G-Buffer
#endif

        // Screen-space ambient occlusion. Consumes the G-Buffer normal target (normal + radial
        // depth) and produces the AO term sampled by the lighting pass at t4.
        m_ssaoPass->Render(camera, m_gBuffer.GetNormalRT(), *m_quadBuffer, *m_deferredLightVs);

#ifdef _WIN32
        if (m_gpuTimingActiveThisFrame) { GpuTimerMark(3); } // after SSAO
#endif

        // Screen-space contact shadows for the sun, sampled by the lighting pass at t10. Skipped
        // entirely without a sun: this term only ever modulates the directional light, so with no
        // light to modulate the pass has nothing to compute and GetResult() yields white.
        if (m_shadowCastingDirectionalLight)
        {
            // Direction TOWARD the sun. GetDerivedDirection points the way the light travels, and
            // the lighting shader negates it at every use site (`-normalize(light.Direction)`), so
            // negate once here rather than making the pass repeat the convention.
            const Vector3 sunDirection = -m_shadowCastingDirectionalLight->GetDerivedDirection().NormalizedCopy();
            m_contactShadowPass->Render(camera, m_gBuffer.GetNormalRT(), m_gBuffer.GetDepthRT(),
                sunDirection, *m_quadBuffer, *m_deferredLightVs);
        }

#ifdef _WIN32
        if (m_gpuTimingActiveThisFrame) { GpuTimerMark(4); } // after contact shadows
#endif

        // Light through tree canopies, for the lighting pass and the fog below. Never one without the other: a patch of
        // light on the ground belongs to a beam.
        const bool fogPassPossible = scene.IsFogEnabled() && !m_underwaterState.active && m_shadowSampler != nullptr;
        if (fogPassPossible && m_fogShadowValid && m_shadowCastingDirectionalLight)
        {
            m_lightBeams->Update(m_fogShadowViewProj, FogShadowMapSize, -m_shadowCastingDirectionalLight->GetDerivedDirection().NormalizedCopy(),
                camera.GetDerivedPosition(), m_volumetricFogPass->GetSettings().range);
        }
        else
        {
            m_lightBeams->UpdateInactive();
        }

        // Render the lighting pass
        RenderLightingPass(scene, camera);

#ifdef _WIN32
        if (m_gpuTimingActiveThisFrame) { GpuTimerMark(5); } // after lighting
#endif

        // Forward transparency pass: render objects in the Transparent queue group and above
        // (particles, ribbon trails, etc.) on top of the lit scene.
        // Bind the final render texture (color) together with the GBuffer depth so transparent
        // objects depth-test against opaque geometry. Depth write is disabled in RenderParticles
        // via scene state — transparent objects must not corrupt the opaque depth buffer.
        // The GBuffer depth was never bound as an SRV, so there is no D3D11 resource hazard.
        // Capture the lit opaque scene into a separate texture *before* water draws over it, so
        // translucent materials can sample it for refraction. We cannot sample m_renderTexture
        // directly because the forward pass renders into it (read/write hazard).
        // m_sceneColorCopy is never Activated as a render target and is not part of the G-buffer,
        // so its deferred Resize() (which only flags m_resizePending) would otherwise never be
        // applied. Without this, after the window resizes off the constructor size the copy stays
        // at the wrong dimensions, CopyResource becomes a no-op (mismatched sizes), and t14 is left
        // as uninitialized/stale garbage — producing broken refraction (e.g. a white wash).
        m_sceneColorCopy->ApplyPendingResize();

        // Froxel volumetric fog over the lit opaque scene. The composite reads m_renderTexture and
        // writes m_sceneColorCopy, which stays the refraction source; the single CopyResource below
        // then carries the fogged scene back into m_renderTexture for the forward pass. Skipped while
        // submerged (the underwater pass has its own fog), with fog turned off, when neither the height
        // fog (combined density zero) nor the distance fog nor light beams are visible, or without a shadow
        // sampler; the copy then runs in its old direction and
        // the fog history is discarded so it does not reproject a stale frame later.
        const bool runAtmosphere = fogPassPossible
            && (scene.GetCombinedFogDensity() > 0.0f || scene.HasActiveDistanceFog() || m_lightBeams->IsVisibleInFog());
        if (runAtmosphere)
        {
            m_volumetricFogPass->Render(camera, scene.GetWind(), *m_renderTexture, m_gBuffer.GetNormalRT(), *m_sceneColorCopy,
                m_cascadeShadowMaps, m_fogShadowValid ? m_fogShadowMap.get() : nullptr,
                m_fogShadowValid ? m_fogCanopyShadowMap.get() : nullptr, m_fogShadowViewProj, *m_lightBeams, *m_shadowBuffer, *scene.GetCameraBuffer(), *m_lightStructuredBuffer,
                static_cast<uint32>(m_shaderLights.size()), *m_shadowSampler, *m_quadBuffer, *m_deferredLightVs);
        }
        else
        {
            m_volumetricFogPass->InvalidateHistory();
        }

        // Only water and the sea read the copy. Without them in view, the fogged scene becomes the render target as it
        // is. The map of the sky that the sea reflects is kept up to date at a slower pace then, so that the sea does not
        // show up with the sky of another time of day.
        constexpr uint32 skyCaptureInterval = 8;
        const bool seaInView = m_oceanPass->IsActive() && !m_oceanPass->IsHidden();
        const bool captureSky = seaInView || ++m_framesSinceSkyCapture >= skyCaptureInterval;
        if (captureSky)
        {
            m_framesSinceSkyCapture = 0;
        }
        const bool copyIsRead = seaInView || scene.GetRenderQueue().IsSamplingSceneColor()
            || (captureSky && m_oceanPass->IsActive());

#ifdef WIN32
        if (!copyIsRead)
        {
            if (runAtmosphere)
            {
                std::swap(m_renderTexture, m_sceneColorCopy);
            }
        }
        else
        {
            GraphicsDeviceD3D11& d3dDev = static_cast<GraphicsDeviceD3D11&>(GraphicsDevice::Get());
            ID3D11DeviceContext& d3dCtx = d3dDev;
            auto* sceneRt = static_cast<RenderTextureD3D11*>(m_renderTexture.get());
            auto* copyRt = static_cast<RenderTextureD3D11*>(m_sceneColorCopy.get());
            m_device.BeginGpuScope("GPU: Scene color copy");
            if (runAtmosphere)
            {
                d3dCtx.CopyResource(sceneRt->GetTex2D(), copyRt->GetTex2D());
            }
            else
            {
                d3dCtx.CopyResource(copyRt->GetTex2D(), sceneRt->GetTex2D());
            }
            m_device.EndGpuScope();
        }
#endif

#ifdef _WIN32
        if (m_gpuTimingActiveThisFrame) { GpuTimerMark(6); } // after volumetric fog
#endif

        // The ocean simulates on the compute queue before any forward target is bound, so none of its
        // arrays is still attached to the output merger when it writes them.
        m_oceanPass->Simulate();

        // Once at the start as well, so the first lake or river that comes into view has waves right away.
        const bool hasInlandWaves = m_inlandWaves->IsSupported() && m_inlandWavesSampler;
        if (hasInlandWaves)
        {
            if (!m_inlandWavesStarted || water_waves::WereDrawnRecently())
            {
                m_inlandWaves->Advance();
                m_inlandWavesStarted = true;
            }
            else
            {
                m_inlandWaves->Pause();
            }
        }

        {
            RenderTexturePtr forwardColor = m_renderTexture;
            m_device.SetRenderTargetsWithDepthStencil(&forwardColor, 1, m_gBuffer.GetDepthRTPtr());
            m_device.SetViewport(0, 0, m_gBuffer.GetWidth(), m_gBuffer.GetHeight(), 0.0f, 1.0f);

            // Only now: the scene colour copy may still have been a render target above, and D3D11
            // reads an SRV of a bound render target as zeros.
            if (captureSky)
            {
                m_oceanPass->CaptureSky(camera, *m_sceneColorCopy, m_gBuffer.GetNormalRT());
            }

            // Expose the opaque scene's linear depth to forward/translucent materials so they can
            // sample SceneDepth (depth-based effects like shoreline softening, depth-tinted water).
            // The G-buffer normal RT stores linear view-space depth in its alpha channel (see the
            // GBuffer pass: output.normal = float4(N * 0.5 + 0.5, linearDepth)). It is not bound as
            // a render target during the forward pass, so sampling it here is hazard-free.
            // Materials declare this as Texture2D sceneDepthTex : register(t15).
            m_gBuffer.GetNormalRT().Bind(ShaderType::PixelShader, kSceneDepthTextureSlot);

            // Expose the lit scene color copy for refraction (Texture2D sceneColorTex : register(t14)).
            m_sceneColorCopy->Bind(ShaderType::PixelShader, kSceneColorTextureSlot);

            // The ocean draws first and writes depth, so particles and other translucent surfaces
            // behind or under the sea are hidden by it. It reads the same scene colour and depth.
            // It is one large mesh around the camera, so enclosed rooms without a way out in view skip it.
            const PortalInteriorView* enclosedView = scene.GetEnclosedView(camera);
            if (!enclosedView || enclosedView->CanSeeOutside())
            {
                m_oceanPass->Render(camera, *scene.GetCameraBuffer(), m_tonemapPass->GetSettings().exposure);
            }

            if (hasInlandWaves)
            {
                m_inlandWaves->GetSurface().Bind(ShaderType::PixelShader, kWaterWavesTextureSlot);
                m_inlandWavesSampler->Bind(ShaderType::PixelShader, kWaterWavesSamplerSlot);
            }
        }
        scene.SetForwardTransparentOnly(true);
        // The forward pass renders into the linear HDR scene, so materials must leave tone mapping
        // to the TonemapPass below. Materials that convert between display colour and linear HDR
        // (unlit effects, scene-colour samples) need that pass's exposure to invert it correctly.
        scene.SetForwardOutputLinear(true);
        scene.SetForwardExposure(m_tonemapPass->GetSettings().exposure);
        scene.SetForwardGroupRange(0, m_bloomExcludedGroupStart);
        scene.Render(camera, PixelShaderType::Forward);
        scene.SetForwardGroupRange(0, std::numeric_limits<uint32>::max());

#ifdef _WIN32
        if (m_gpuTimingActiveThisFrame) { GpuTimerMark(7); } // after forward
#endif

        // Linear HDR -> display. The underwater post-process below still receives display-referred
        // colour, so its thresholds and tuning are untouched.
        // Bloom sits out while submerged: the underwater pass has its own shafts and a bright
        // surface seen from below would otherwise bloom through the water fog.
        TexturePtr bloom;
        float bloomScale = 0.0f;
        if (!m_underwaterState.active)
        {
            m_bloomPass->Render(*m_renderTexture, *m_quadBuffer, *m_deferredLightVs);
            bloom = m_bloomPass->GetResult();
            bloomScale = m_bloomPass->GetResultScale();
        }

        // Bloom-excluded groups (editor tooling) draw into the HDR scene only now, so they are still
        // tone mapped like everything else but the bloom pass above never saw them. The queue built
        // by the G-Buffer pass is reused, exactly like the forward pass did.
        if (m_bloomExcludedGroupStart <= RenderQueueGroupId::Max)
        {
            RenderTexturePtr forwardColor = m_renderTexture;
            m_device.SetRenderTargetsWithDepthStencil(&forwardColor, 1, m_gBuffer.GetDepthRTPtr());
            m_device.SetViewport(0, 0, m_gBuffer.GetWidth(), m_gBuffer.GetHeight(), 0.0f, 1.0f);
            m_gBuffer.GetNormalRT().Bind(ShaderType::PixelShader, kSceneDepthTextureSlot);
            m_sceneColorCopy->Bind(ShaderType::PixelShader, kSceneColorTextureSlot);

            scene.SetForwardGroupRange(m_bloomExcludedGroupStart, std::numeric_limits<uint32>::max());
            scene.Render(camera, PixelShaderType::Forward);
            scene.SetForwardGroupRange(0, std::numeric_limits<uint32>::max());
        }

        scene.SetForwardOutputLinear(false);
        scene.SetForwardTransparentOnly(false);

        // Release the scene SRVs so they do not collide with render targets bound in next frame.
        m_device.BindTexture(nullptr, ShaderType::PixelShader, kSceneColorTextureSlot);
        m_device.BindTexture(nullptr, ShaderType::PixelShader, kSceneDepthTextureSlot);
        if (hasInlandWaves)
        {
            m_inlandWaves->GetSurface().Unbind(ShaderType::PixelShader, kWaterWavesTextureSlot);
        }

#ifdef _WIN32
        if (m_gpuTimingActiveThisFrame) { GpuTimerMark(8); } // after bloom
#endif

        m_tonemapPass->Render(*m_renderTexture, bloom, bloomScale, *m_quadBuffer, *m_deferredLightVs);

#ifdef _WIN32
        if (m_gpuTimingActiveThisFrame)
        {
            GpuTimerMark(9); // after tonemap
        }
#endif

        // Screen-space post-processing over the finished frame. WouldRun is false whenever the
        // camera is out of water, and then this does nothing, allocates nothing, and
        // GetFinalRenderTarget() below hands back the tonemap output exactly as it always did.
        if (m_postProcessPass)
        {
            if (m_postProcessPass->WouldRun(m_underwaterState))
            {
                // Project the sun into screen space for the shafts. Without a sun the shafts have
                // no origin, so push it off-screen and let the depth/brightness masks yield nothing.
                float sunScreenU = -1.0f;
                float sunScreenV = -1.0f;

                if (m_shadowCastingDirectionalLight)
                {
                    const Vector3 towardSun = -m_shadowCastingDirectionalLight->GetDerivedDirection().NormalizedCopy();

                    // A directional light has no position, so anchor it far along the toward-sun
                    // direction from the camera.
                    const Vector3 sunWorldPos = camera.GetDerivedPosition() + towardSun * 10000.0f;
                    const Vector3 sunViewPos = camera.GetViewMatrix() * sunWorldPos;

                    // Only project a sun that is actually in front of the camera. Matrix4's
                    // operator* divides by w unconditionally, so a sun behind the viewer comes back
                    // mirrored to a plausible-looking on-screen position and would cast shafts from
                    // completely the wrong place. View space looks down -Z.
                    if (sunViewPos.z < 0.0f)
                    {
                        const Vector3 sunClip = camera.GetProjectionMatrix() * sunViewPos;
                        sunScreenU = sunClip.x * 0.5f + 0.5f;
                        sunScreenV = 0.5f - sunClip.y * 0.5f;
                    }
                }

                m_postProcessPass->Render(m_underwaterState, camera, *m_tonemapPass->GetResult(),
                    m_gBuffer.GetNormalRT(), *m_quadBuffer, *m_deferredLightVs,
                    sunScreenU, sunScreenV, scene.GetElapsedTime());
            }
            else
            {
                // Not submerged: make sure a previously allocated output target is released so a
                // long session out of water does not keep a full-resolution R16G16B16A16 target.
                m_postProcessPass->Render(m_underwaterState, camera, *m_tonemapPass->GetResult(),
                    m_gBuffer.GetNormalRT(), *m_quadBuffer, *m_deferredLightVs, 0.0f, 0.0f, 0.0f);
            }
        }

#ifdef _WIN32
        if (m_gpuTimingActiveThisFrame)
        {
            GpuTimerEndAndCollect();
        }
#endif

        m_device.EndGpuScope();
    }

    void DeferredRenderer::RenderGeometryPass(Scene& scene, Camera& camera)
    {
        if (m_depthPrepassEnabled)
        {
            // 1) Depth-only pre-pass. Renders the front-most opaque depth using the cheap ShadowMap
            //    pixel shader (which still alpha-tests foliage). This also builds the render queue
            //    for the frame; SetDepthPrepass(true) makes it capture the full visible set (not
            //    just shadow casters) so the G-Buffer pass below can reuse the same queue.
            //    The pre-pass must alpha test exactly like the G-Buffer pass below: same texture
            //    filter, and never the solid-caster shortcut of the shadow passes. Any pixel whose
            //    alpha test passes here but fails there gets depth without colour - a black hole.
            m_gBuffer.BindDepthOnly();
            scene.SetDepthPrepass(true);
            m_device.SetDepthPrepassActive(true);
            scene.Render(camera, PixelShaderType::ShadowMap);
            m_device.SetDepthPrepassActive(false);
            scene.SetDepthPrepass(false);

            // 2) G-Buffer pass. Keep the pre-pass depth (do not clear it), reuse the queue, and let
            //    materials test LessEqual with depth-write off so occluded pixels are early-Z
            //    rejected before the expensive G-Buffer shader runs.
            m_gBuffer.Bind(false);
            m_gBuffer.GetAlbedoRT().Clear(ClearFlags::Color);
            m_gBuffer.GetNormalRT().Clear(ClearFlags::Color);
            m_gBuffer.GetEmissiveRT().Clear(ClearFlags::Color);
            m_gBuffer.GetMaterialRT().Clear(ClearFlags::Color);

            m_device.SetGBufferDepthPrepass(true);
            scene.SetReuseRenderQueue(true);
            // Tag non-shadow-casters in stencil for the contact shadow pass (Scene::RenderSingleObject
            // sets the ref per object). Enabled only around the G-Buffer render: the depth pre-pass
            // above would otherwise stamp every pixel with a stale ref.
            m_device.SetStencilWriteEnabled(true);
            scene.Render(camera, PixelShaderType::GBuffer);
            m_device.SetStencilWriteEnabled(false);
            scene.SetReuseRenderQueue(false);
            m_device.SetGBufferDepthPrepass(false);
            return;
        }

        // Bind the G-Buffer
        m_gBuffer.Bind();

        m_gBuffer.GetAlbedoRT().Clear(ClearFlags::Color);
        m_gBuffer.GetNormalRT().Clear(ClearFlags::Color);
        m_gBuffer.GetEmissiveRT().Clear(ClearFlags::Color);
        m_gBuffer.GetMaterialRT().Clear(ClearFlags::Color);

        // Render the scene using the camera. Stencil writes tag non-shadow-casting geometry for the
        // contact shadow pass; see Scene::RenderSingleObject.
        m_device.SetStencilWriteEnabled(true);
        scene.Render(camera, PixelShaderType::GBuffer);
        m_device.SetStencilWriteEnabled(false);
    }

    void DeferredRenderer::RenderLightingPass(Scene& scene, Camera& camera)
    {
        // Unbind the G-Buffer
        m_gBuffer.Unbind();

        // Set the render target to the back buffer
        m_renderTexture->Activate();

        // Disable depth testing and writing
        m_device.SetDepthEnabled(false);
        m_device.SetDepthWriteEnabled(false);

        m_device.SetTransformMatrix(World, Matrix4::Identity);
        m_device.SetTransformMatrix(View, camera.GetViewMatrix());
        m_device.SetTransformMatrix(Projection, camera.GetProjectionMatrix());
        scene.RefreshCameraBuffer(camera);

        m_gBuffer.GetAlbedoRT().Bind(ShaderType::PixelShader, 0);
        m_gBuffer.GetNormalRT().Bind(ShaderType::PixelShader, 1);
        m_gBuffer.GetMaterialRT().Bind(ShaderType::PixelShader, 2);
        m_gBuffer.GetEmissiveRT().Bind(ShaderType::PixelShader, 3);
        // Slot 4 now carries the SSAO term. When SSAO is disabled this is a 1x1 white texture,
        // so the lighting shader samples unconditionally with no permutation and no branch.
        m_device.BindTexture(m_ssaoPass->GetResult(), ShaderType::PixelShader, 4);
        // Slot 10 carries the contact shadow term. As with SSAO this is a 1x1 white texture when the
        // effect is disabled, so the lighting shader samples unconditionally with no permutation.
        m_device.BindTexture(m_contactShadowPass->GetResult(), ShaderType::PixelShader, 10);

        // Bind all cascade shadow maps
        for (uint32 i = 0; i < NUM_SHADOW_CASCADES; ++i)
        {
            m_cascadeShadowMaps[i]->Bind(ShaderType::PixelShader, 5 + i);
        }

        // Set the vertex format for the full-screen quad
        m_device.SetVertexFormat(VertexFormat::PosColorTex1);

        // Bind the G-Buffer textures to the lighting material
        m_deferredLightVs->Set();
        m_deferredLightPs->Set();

        // Set the topology type for the full-screen quad
        m_device.SetTopologyType(TopologyType::TriangleList);

        // Render a full screen quad
    	m_quadBuffer->Set(0);

        // Bind buffer to stage
        scene.GetCameraBuffer()->BindToStage(ShaderType::PixelShader, 1);
        m_lightMetadataBuffer->BindToStage(ShaderType::PixelShader, 2);
        m_shadowBuffer->BindToStage(ShaderType::PixelShader, 3);
        
        // Bind the structured buffer for lights (t9 slot in shader)
        m_lightStructuredBuffer->BindToStage(ShaderType::PixelShader, 9);

        // Which of them reach which part of the screen (t14)
        m_lightMaskBuffer->BindToStage(ShaderType::PixelShader, 14);

        m_device.SetFillMode(FillMode::Solid);
        m_device.SetFaceCullMode(FaceCullMode::None);
        m_device.SetTextureAddressMode(TextureAddressMode::Clamp, TextureAddressMode::Clamp, TextureAddressMode::Clamp);
        m_device.SetTextureFilter(TextureFilter::Trilinear);

        BindShadowSampler();

        // Light patches below canopies (t11 to t13, b4, s2). The maps keep their last content while they are not in
        // use; the constants switch the patches off then. The device's texture cache does not see direct bindings, so
        // it has to forget what it believes these slots hold.
        m_fogShadowMap->Bind(ShaderType::PixelShader, 11);
        m_fogCanopyShadowMap->Bind(ShaderType::PixelShader, 12);
        m_lightBeams->Bind(ShaderType::PixelShader, 13);
        for (const uint32 slot : { 2u, 11u, 12u, 13u, 14u })
        {
            m_device.BindTexture(nullptr, ShaderType::PixelShader, slot);
        }

        // Draw a full-screen quad
        m_device.Draw(6);

        m_renderTexture->Update();
    }

    void DeferredRenderer::FindLights(Scene& scene, Camera& camera)
    {
        PROFILE_SCOPE("FindLights");

        m_shadowCastingDirectionalLight = nullptr;

        // Use the scene's efficient light gathering with frustum culling and priority sorting. The
        // fill overload writes into a reused member so no vector is allocated (or copied) per frame.
        scene.GatherVisibleLights(camera, MAX_LIGHTS, m_visibleLights);

        // Convert visible lights to shader format, reusing m_shaderLights so its capacity persists.
        m_shaderLights.clear();
        m_shaderLights.reserve(m_visibleLights.size());

        for (const auto& visibleLight : m_visibleLights)
        {
            ShaderLight shaderLight;
            shaderLight.position = visibleLight.position;
            shaderLight.color = visibleLight.color;
            shaderLight.intensity = visibleLight.intensity;
            shaderLight.range = visibleLight.range;
            shaderLight.direction = visibleLight.direction;
            shaderLight.shadowMap = visibleLight.castsShadows ? 1 : 0;
            shaderLight.spotCosOuter = 0.0f;
            shaderLight.spotCosInner = 0.0f;
            if (visibleLight.type == LightType::Spot)
            {
                const light_math::SpotCosinePair cosines = light_math::SpotCosines(visibleLight.innerConeAngle, visibleLight.outerConeAngle);
                shaderLight.spotCosOuter = cosines.outer;
                shaderLight.spotCosInner = cosines.inner;
            }
            shaderLight.fogScattering = visibleLight.fogScattering;

            // Set light type
            switch (visibleLight.type)
            {
            case LightType::Directional:
                shaderLight.type = 1;
                // Track first shadow-casting directional light
                if (m_shadowCastingDirectionalLight == nullptr && visibleLight.castsShadows)
                {
                    m_shadowCastingDirectionalLight = visibleLight.light;
                }
                break;
            case LightType::Point:
                shaderLight.type = 0;
                break;
            case LightType::Spot:
                shaderLight.type = 2;
                break;
            }

            m_shaderLights.push_back(shaderLight);
        }

        // Update the light metadata constant buffer
        LightMetadata metadata;
        metadata.ambientColor = scene.GetAmbientColor();
        metadata.lightCount = static_cast<uint32>(m_shaderLights.size());
        m_lightMetadataBuffer->Update(&metadata);

        // Update the structured buffer with light data
        if (!m_shaderLights.empty())
        {
            m_lightStructuredBuffer->Update(m_shaderLights.data(), m_shaderLights.size());
        }

        UpdateLightTiles(camera);

        // Register the shadow-casting directional light as the scene's primary light so that
        // forward-rendered translucent objects (water, particles …) use the real sun direction
        // and colour instead of the previously hardcoded fallback values.
        scene.SetPrimaryDirectionalLight(m_shadowCastingDirectionalLight);

        // Store statistics for external access
        m_lastLightStats = scene.GetLightRenderStats();

        // The lighting pass loops over every one of these for every pixel.
        Profiler::GetInstance().SetCounter("Lights", static_cast<double>(m_shaderLights.size()));
    }

    void DeferredRenderer::UpdateLightTiles(Camera& camera)
    {
        const Matrix4& projection = camera.GetProjectionMatrix();
        const Matrix4& view = camera.GetViewMatrix();

        m_lightTiles.Begin(projection[0][0], projection[1][1]);
        for (size_t i = 0; i < m_visibleLights.size(); ++i)
        {
            const Scene::VisibleLightInfo& light = m_visibleLights[i];
            if (light.type == LightType::Directional || !m_lightTilesEnabled)
            {
                m_lightTiles.AddEverywhere(static_cast<uint32>(i));
            }
            else
            {
                m_lightTiles.AddSphere(static_cast<uint32>(i), view * light.position, light.range);
            }
        }

        m_lightMaskBuffer->Update(m_lightTiles.GetMasks().data(), m_lightTiles.GetMasks().size());
    }

    void DeferredRenderer::RenderShadowMap(Scene& scene, Camera& camera)
    {
        if (m_shadowCastingDirectionalLight == nullptr)
        {
            return;
        }

        m_shadowCameraSetup->SetupShadowCamera(scene, camera, *m_shadowCastingDirectionalLight, *m_shadowCameras[0]);

        // Setup some depth bias settings
        m_device.SetDepthBias(m_depthBias);
        m_device.SetSlopeScaledDepthBias(m_slopeScaledDepthBias);
        m_device.SetDepthBiasClamp(m_depthBiasClamp);
        
        // Update the shadow buffer with legacy single cascade data
        ShadowBuffer buffer{};
        FillShadowBufferCommonSettings(buffer);
        buffer.cascadeViewProjections[0] = (m_shadowCameras[0]->GetProjectionMatrix() * m_shadowCameras[0]->GetViewMatrix());
        buffer.cascadeSplitDistances = Vector4(camera.GetFarClipDistance(), 0.0f, 0.0f, 0.0f);
        buffer.cascadeCount = 1;
        buffer.cascadeBlendFactor = 0.0f;
        m_shadowBuffer->Update(&buffer);

        // Render the shadow map
        m_cascadeShadowMaps[0]->Activate();
        m_cascadeShadowMaps[0]->Clear(ClearFlags::Depth);
        scene.Render(*m_shadowCameras[0], PixelShaderType::ShadowMap);
        m_cascadeShadowMaps[0]->Update();

        // Reset
        m_device.SetDepthBias(0);
        m_device.SetSlopeScaledDepthBias(0);
        m_device.SetDepthBiasClamp(0);
    }

    void DeferredRenderer::RenderCascadedShadowMaps(Scene& scene, Camera& camera)
    {
        if (m_shadowCastingDirectionalLight == nullptr)
        {
            return;
        }

        const uint32 activeCascades = m_cascadedShadowSetup->GetConfig().GetActiveCascadeCount();

        // Feed the light-direction quantizer (see CascadedShadowConfig::lightStepDegrees). Between
        // steps the cascade matrices are bit-identical, so static shadows hold perfectly still under
        // the day/night cycle instead of shimmering every frame.
        const bool lightStepped = m_cascadedShadowSetup->UpdateLightDirection(
            m_shadowCastingDirectionalLight->GetDerivedDirection());

        // Temporal cascade staggering: distant cascades change little frame-to-frame, so we re-render
        // them only every few frames and reuse their previous depth map in between. Cascade 0 (near,
        // highest detail) always refreshes. Exactly one distant cascade refreshes on every other
        // frame, in a fixed 4-frame cycle (1, 2, 1, 3), so the per-frame shadow cost stays level:
        // the former independent 2- and 3-frame periods coincided every few frames and stacked three
        // cascades into one frame, which showed up as regular frame time spikes. With two active cascades
        // the slots of cascade 2 and 3 stay empty: cascade 1 never needs more than every second frame, and
        // the fog shadow map takes one of the free slots for its refresh. The first frames
        // force a full update so every cascade's map is initialised before it is sampled. On the frame
        // the quantized light direction steps, all cascades refresh together — letting the stagger
        // spread the step across several frames would make near and far shadows jump at different times.
        ++m_shadowFrameCounter;
        uint32 updateMask = (1u << activeCascades) - 1u; // default: all active cascades
        if (m_temporalShadows && !lightStepped && m_shadowFrameCounter > NUM_SHADOW_CASCADES)
        {
            static constexpr uint32 distantCascadeCycle[4] = { 1u, 2u, 1u, 3u };
            const uint32 distantCascade = distantCascadeCycle[m_shadowFrameCounter % 4u];

            updateMask = 1u << 0;
            if (distantCascade < activeCascades)
            {
                updateMask |= 1u << distantCascade;
            }
            else if (activeCascades == 3u)
            {
                // Three active cascades: the slot of the fourth goes to the third
                updateMask |= 1u << 2u;
            }
        }

        // Setup the cascades scheduled to refresh this frame (others keep their cached camera matrix).
        m_cascadedShadowSetup->SetupCascades(scene, camera, *m_shadowCastingDirectionalLight, m_shadowCameras, updateMask);

        // The volumetric fog's coarse shadow map (see m_fogShadowMap) while the fog volume runs. It has a margin
        // around the view and is re-rendered when the view leaves it, when the quantized light direction steps and
        // every FogShadowRefreshInterval frames. A refresh takes several frames (see FogShadowRefreshSlices); until
        // it is complete the fog keeps sampling the last map with the matrix it was rendered with, which still match
        // each other.
        const bool fogShadowWanted = m_fogShadowMap && m_fogCanopyShadowMap && m_nextFogShadowMap && m_nextFogCanopyShadowMap
            && m_fogShadowCamera && m_volumetricFogPass->GetSettings().IsVolumeEnabled();
        if (!fogShadowWanted)
        {
            m_fogShadowValid = false;
            m_fogShadowSlice = FogShadowRefreshSlices;
        }
        else if (m_fogShadowSlice >= FogShadowRefreshSlices || !m_fogShadowValid)
        {
            const bool refresh = !m_fogShadowValid || lightStepped || m_shadowFrameCounter % FogShadowRefreshInterval == 1;
            if (m_cascadedShadowSetup->UpdateFogShadowCamera(scene, camera, m_volumetricFogPass->GetSettings().range, FogShadowMapSize, refresh, *m_fogShadowCamera))
            {
                m_fogShadowSlice = 0;
            }
        }
        const bool renderFogShadow = m_fogShadowSlice < FogShadowRefreshSlices;

        // Get cascade data
        const auto& cascades = m_cascadedShadowSetup->GetCascades();
        const auto& config = m_cascadedShadowSetup->GetConfig();

        // Cull shadow casters ONCE for the cascades we will render this frame, then reuse the list for
        // each of them. The gather region is the union of those cascades' frusta in world space, so it
        // provably contains every caster any of them could draw; each cascade below re-filters this
        // list with its own (tight) frustum, so the rendered set — and therefore the shadows — are
        // unchanged. This replaces N full octree walks (one per cascade) with a single walk plus N
        // cheap linear filters over a much smaller list.
        AABB gatherRegion;
        gatherRegion.SetNull();
        for (uint32 i = 0; i < activeCascades; ++i)
        {
            if (!m_shadowCameras[i] || (updateMask & (1u << i)) == 0u)
            {
                continue;
            }

            const Vector3* corners = m_shadowCameras[i]->GetWorldSpaceCorners();
            for (int c = 0; c < 8; ++c)
            {
                gatherRegion.Combine(corners[c]);
            }
        }
        if (renderFogShadow)
        {
            const Vector3* corners = m_fogShadowCamera->GetWorldSpaceCorners();
            for (int c = 0; c < 8; ++c)
            {
                gatherRegion.Combine(corners[c]);
            }
        }

        {
            PROFILE_SCOPE("GatherShadowCasters");
            scene.GatherShadowCasters(gatherRegion, m_shadowCasterCache);
        }

        // Setup depth bias
        m_device.SetDepthBias(m_depthBias);
        m_device.SetSlopeScaledDepthBias(m_slopeScaledDepthBias);
        m_device.SetDepthBiasClamp(m_depthBiasClamp);

        // Shadow casters only sample textures for their alpha test. Anisotropic filtering buys nothing
        // there but costs heavily for the dense alpha-tested canopies that dominate this pass.
        m_device.SetTextureFilterCap(TextureFilter::Bilinear);

        // Render each cascade scheduled this frame by re-filtering the gathered caster list against the
        // cascade's own frustum. Cascades not scheduled this frame keep last frame's depth map.
        for (uint32 i = 0; i < activeCascades; ++i)
        {
            if (!m_shadowCameras[i] || (updateMask & (1u << i)) == 0u)
            {
                continue;
            }

            static constexpr const char* cascadeScopeNames[NUM_SHADOW_CASCADES] = {
                "GPU: Shadow cascade 0", "GPU: Shadow cascade 1", "GPU: Shadow cascade 2", "GPU: Shadow cascade 3"
            };
            m_device.BeginGpuScope(cascadeScopeNames[i]);

            m_cascadeShadowMaps[i]->Activate();
            m_cascadeShadowMaps[i]->Clear(ClearFlags::Depth);

            // Sub-texel small-object culling: a caster whose full world extent is below one shadow
            // texel casts a shadow under a single texel — blurred away entirely by the 16-tap PCF —
            // so skipping it has no visible effect. We compare the world half-extent against half a
            // texel (full extent < 1 texel) to stay strictly on the lossless side. worldTexelSize
            // grows with cascade distance, so distant cascades naturally skip more tiny casters while
            // the near cascade keeps virtually everything.
            const float minCasterWorldRadius = cascades[i].worldTexelSize * 0.5f;
            scene.RenderShadowCasters(*m_shadowCameras[i], m_shadowCasterCache, minCasterWorldRadius);

            m_cascadeShadowMaps[i]->Update();
            m_device.EndGpuScope();
        }

        if (renderFogShadow)
        {
            // Without a map to go on with, all of it is drawn at once
            const bool firstSlice = m_fogShadowSlice == 0;
            const uint32 sliceCount = m_fogShadowValid ? FogShadowRefreshSlices : 1;
            SelectFogShadowSlice(m_fogShadowSlice, sliceCount);

            m_device.BeginGpuScope("GPU: Fog shadow map");
            m_nextFogShadowMap->Activate();
            if (firstSlice)
            {
                m_nextFogShadowMap->Clear(ClearFlags::Depth);
            }

            // Two texels instead of the cascades' one: the fog samples a blurred shaft of light, in which a caster of
            // two metres or less does not show. It keeps the many parts of every figure out of this map.
            scene.RenderShadowCasters(*m_fogShadowCamera, m_fogShadowCasters, m_cascadedShadowSetup->GetFogShadowTexelSize(), ShadowCasterKind::Solid);
            m_nextFogShadowMap->Update();

            // Every caster goes into exactly one of the two maps, so the split adds no draws.
            m_nextFogCanopyShadowMap->Activate();
            if (firstSlice)
            {
                m_nextFogCanopyShadowMap->Clear(ClearFlags::Depth);
            }
            scene.RenderQueuedShadowCasters(*m_fogShadowCamera, ShadowCasterKind::Canopy);
            m_nextFogCanopyShadowMap->Update();
            m_device.EndGpuScope();

            if (++m_fogShadowSlice >= sliceCount)
            {
                std::swap(m_fogShadowMap, m_nextFogShadowMap);
                std::swap(m_fogCanopyShadowMap, m_nextFogCanopyShadowMap);
                m_fogShadowViewProj = m_fogShadowCamera->GetProjectionMatrix() * m_fogShadowCamera->GetViewMatrix();
                m_fogShadowValid = true;
                m_fogShadowSlice = FogShadowRefreshSlices;
            }
        }

        // Update the shadow buffer with cascade data
        // Use the actual shadow camera matrices (what we rendered with) instead of computed ones
        ShadowBuffer buffer{};
        FillShadowBufferCommonSettings(buffer);
        for (uint32 i = 0; i < NUM_SHADOW_CASCADES; ++i)
        {
            // Use the shadow camera's actual view-projection matrix
            buffer.cascadeViewProjections[i] = m_shadowCameras[i]->GetProjectionMatrix() * m_shadowCameras[i]->GetViewMatrix();
        }
        buffer.cascadeSplitDistances = Vector4(
            cascades[0].splitDistance,
            cascades[1].splitDistance,
            cascades[2].splitDistance,
            cascades[3].splitDistance
        );
        buffer.cascadeCount = activeCascades;
        buffer.cascadeBlendFactor = config.cascadeBlendFactor;
        m_shadowBuffer->Update(&buffer);

        // Reset depth bias
        m_device.SetDepthBias(0);
        m_device.SetSlopeScaledDepthBias(0);
        m_device.SetDepthBiasClamp(0);
        m_device.SetTextureFilterCap(TextureFilter::Anisotropic);
    }

    void DeferredRenderer::SelectFogShadowSlice(const uint32 slice, const uint32 sliceCount)
    {
        // By the object and not by its place in the list: what the list holds differs from frame to frame
        m_fogShadowCasters.clear();
        for (MovableObject* caster : m_shadowCasterCache)
        {
            const uint64 mixed = static_cast<uint64>(reinterpret_cast<uintptr_t>(caster)) * 0x9E3779B97F4A7C15ull;
            if ((mixed >> 32) % sliceCount == slice)
            {
                m_fogShadowCasters.push_back(caster);
            }
        }
    }

    TexturePtr DeferredRenderer::GetFinalRenderTarget() const
    {
        // Same predicate the Render path uses, so the decision to draw the post-process and the
        // decision to hand out its result can never disagree and show a stale or empty texture.
        if (m_postProcessPass && m_postProcessPass->WouldRun(m_underwaterState))
        {
            if (const TexturePtr processed = m_postProcessPass->GetResult())
            {
                return processed;
            }
        }

        return m_tonemapPass->GetResult();
    }

    void DeferredRenderer::SetShadowQuality(const int level)
    {
        switch (level)
        {
        case 0: // Low: 2 cascades, 3x3 tent PCF (4 taps), only the nearest at full size
            m_cascadedShadowSetup->GetConfig().activeCascadeCount = 2;
            m_pcfSampleCount = 4;
            m_cascadedShadowSetup->GetConfig().fullResolutionCascades = 1;
            break;
        case 1: // Medium: 3 cascades, 5x5 tent PCF (9 taps), only the nearest at full size
            m_cascadedShadowSetup->GetConfig().activeCascadeCount = 3;
            m_pcfSampleCount = 9;
            m_cascadedShadowSetup->GetConfig().fullResolutionCascades = 1;
            break;
        default: // High: 4 cascades, 7x7 tent PCF (16 taps), the two nearest at full size
            m_cascadedShadowSetup->GetConfig().activeCascadeCount = NUM_SHADOW_CASCADES;
            m_pcfSampleCount = 16;
            m_cascadedShadowSetup->GetConfig().fullResolutionCascades = 2;
            break;
        }

        // Force a full (non-staggered) refresh of every cascade for the next few frames so any
        // newly-activated cascade's shadow map is initialised before it is sampled.
        m_shadowFrameCounter = 0;

        ResizeCascadeShadowMaps();
    }

    void DeferredRenderer::ResizeCascadeShadowMaps()
    {
        for (uint32 i = 0; i < NUM_SHADOW_CASCADES; ++i)
        {
            if (m_cascadeShadowMaps[i])
            {
                const uint16 cascadeSize = GetCascadeShadowMapSize(i);
                m_cascadeShadowMaps[i]->Resize(cascadeSize, cascadeSize);
                m_cascadeShadowMaps[i]->ApplyPendingResize();
            }
        }
    }

    void DeferredRenderer::SetShadowMapSize(const uint16 size)
    {
        if (m_shadowMapSize == size || size == 0)
        {
            return;
        }

        m_shadowMapSize = size;

        // Resizing invalidates the cached cascade depth maps; force a full refresh of every cascade.
        m_shadowFrameCounter = 0;

        // Update the CSM config first: GetCascadeShadowMapSize reads the per-cascade size from it.
        m_cascadedShadowSetup->GetConfig().shadowMapSize = size;

        // Resize all cascade shadow maps (distant cascades use a reduced resolution).
        ResizeCascadeShadowMaps();
    }
}
