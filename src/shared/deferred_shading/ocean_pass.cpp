// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "ocean_pass.h"

#include "ocean_grid.h"
#include "ocean_spectrum.h"

#include "graphics/global_shader_parameters.h"
#include "log/default_log_levels.h"
#include "graphics/texture.h"
#include "scene_graph/camera.h"

#include <algorithm>
#include <cmath>

// --- Shader bytecode seam ---------------------------------------------------------------
// Mirrors the seam in volumetric_fog_pass.cpp; the Metal build generates the same symbols from the HLSL (hlsl2msl).
#if defined(_WIN32) || defined(__APPLE__)
#	ifdef _WIN32
#		include <Windows.h>
#		include "shaders/CS_OceanSkyCapture.h"
#		include "shaders/VS_Ocean.h"
#		include "shaders/PS_Ocean.h"
#	else
#		include "CS_OceanSkyCapture.metal.h"
#		include "VS_Ocean.metal.h"
#		include "PS_Ocean.metal.h"
#	endif
#	define MMO_OCEAN_SHADER(name) g_##name, std::size(g_##name)
#	define MMO_OCEAN_HAS_SHADERS 1
#else
#	define MMO_OCEAN_SHADER(name) nullptr, 0
#	define MMO_OCEAN_HAS_SHADERS 0
#endif
// ---------------------------------------------------------------------------------------

namespace mmo
{
	namespace
	{
		/// @brief Vertices per ring of the surface grid.
		constexpr uint32 gridSegments = 320;
		/// @brief Radius of the innermost ring around the camera (m).
		constexpr float gridInnerRadius = 0.35f;
		/// @brief Radius of the outermost ring (m). Far enough that the gap to the true horizon of a
		///        flat sea stays below a pixel for any normal camera height.
		constexpr float gridOuterRadius = 200000.0f;

		/// @brief Distance at which displacement starts to flatten, and how long that takes (m).
		constexpr float waveFadeStart = 1500.0f;
		constexpr float waveFadeRange = 2500.0f;

		/// @brief Mirrors OceanRenderConstants in OceanRenderCommon.hlsli (b4).
		struct alignas(16) OceanRenderConstants
		{
			float cascadeSize[4];
			float cascadeWaveNumber[4];

			float seaLevel;
			float gridAngularStep;
			float shallowDepth;
			float maskEnabled;

			float maskOrigin[2];
			float maskInvExtent;
			float refractionStrength;

			float absorption[3];
			float subsurfaceStrength;

			float troughColor[3];
			float subsurfaceAnisotropy;

			float crestColor[3];
			float ambientScatter;

			float skyHorizon[3];
			float roughness;

			float skyZenith[3];
			float reflectionStrength;

			float sunSpecularStrength;
			float foamBrightness;
			float shoreFoamStrength;
			float shoreFoamWidth;

			float crestHeightScale;
			float oceanTime;
			float waveFadeStart;
			float waveFadeInverseRange;

			float inverseExposure;
			float renderPadding[3];
		};
		static_assert(sizeof(OceanRenderConstants) == 192, "OceanRenderConstants must match OceanRenderCommon.hlsli");

		/// Layout of OceanSkyCaptureConstants in CS_OceanSkyCapture.hlsl.
		struct OceanSkyCaptureConstants
		{
			Matrix4 viewProj;
			float cameraPosition[3];
			float blendWeight;
			float maxRadiance;
			float padding[3];
		};
		static_assert(sizeof(OceanSkyCaptureConstants) == 96, "OceanSkyCaptureConstants must match CS_OceanSkyCapture.hlsl");

		/// Size of the captured sky map; SKY_MAP_WIDTH / SKY_MAP_HEIGHT in the shaders.
		constexpr uint16 skyMapWidth = 64;
		constexpr uint16 skyMapHeight = 16;

		/// Share of a new sky observation per frame: settles within a second without flickering with
		/// every passing cloud edge.
		constexpr float skyCaptureBlend = 0.1f;

		/// Brightest a captured sky sample may be (linear HDR), so the sun disc does not light a whole
		/// texel of the map; the sun's own highlight on the water is drawn separately.
		constexpr float skyCaptureMaxRadiance = 6.0f;

		void copyVector(const Vector3& source, float destination[3])
		{
			destination[0] = source.x;
			destination[1] = source.y;
			destination[2] = source.z;
		}
	}

	OceanPass::OceanPass(GraphicsDevice& device)
		: m_device(device)
		, m_waves(device, OceanCascadeCount, "GPU: Ocean simulation")
	{
		if (MMO_OCEAN_HAS_SHADERS)
		{
			CreateResources();
		}
	}

	bool OceanPass::IsSupported() const
	{
		return m_waves.IsSupported() && m_surfaceVs && m_surfacePs && m_wrapSampler && m_clampSampler && m_gridVertices && m_gridIndices;
	}

	void OceanPass::CreateResources()
	{
		m_skyCaptureCs = m_device.CreateShader(ShaderType::ComputeShader, MMO_OCEAN_SHADER(CS_OceanSkyCapture));
		m_surfaceVs = m_device.CreateShader(ShaderType::VertexShader, MMO_OCEAN_SHADER(VS_Ocean));
		m_surfacePs = m_device.CreateShader(ShaderType::PixelShader, MMO_OCEAN_SHADER(PS_Ocean));

		m_renderBuffer = m_device.CreateConstantBuffer(sizeof(OceanRenderConstants), nullptr);
		m_skyCaptureBuffer = m_device.CreateConstantBuffer(sizeof(OceanSkyCaptureConstants), nullptr);

		// Both start empty (a = 0: nothing seen yet, the shader falls back to the authored gradient).
		const std::vector<uint8> emptySky(static_cast<size_t>(skyMapWidth) * skyMapHeight * 8, 0);
		for (TextureArrayPtr& skyMap : m_skyMaps)
		{
			skyMap = m_device.CreateTextureArray(skyMapWidth, skyMapHeight, 1, TextureArrayFormat::RGBA16F, true, false);
			if (skyMap)
			{
				skyMap->Upload(0, emptySky.data(), emptySky.size());
			}
		}

		SamplerDesc wrap;
		wrap.filter = SamplerFilter::Anisotropic;
		wrap.address = SamplerAddress::Wrap;
		wrap.maxAnisotropy = 8;
		m_wrapSampler = m_device.CreateSamplerState(wrap);

		SamplerDesc clamp;
		clamp.filter = SamplerFilter::Linear;
		clamp.address = SamplerAddress::Clamp;
		m_clampSampler = m_device.CreateSamplerState(clamp);

		const OceanGrid grid = BuildOceanGrid(gridSegments, gridInnerRadius, gridOuterRadius);
		m_gridVertices = m_device.CreateVertexBuffer(grid.vertices.size() / 3, sizeof(float) * 3, BufferUsage::Static, grid.vertices.data());
		m_gridIndices = m_device.CreateIndexBuffer(grid.indices.size(), IndexBufferSize::Index_32, BufferUsage::Static, grid.indices.data());
		m_gridIndexCount = static_cast<uint32>(grid.indices.size());
		m_gridAngularStep = grid.angularStep;

		if (!IsSupported())
		{
			WLOG("FFT ocean is not supported by this graphics device; terrain ocean water stays meshed");
		}
	}

	void OceanPass::SetSettings(const OceanSettings& settings)
	{
		m_settings = settings;
		m_waves.SetSettings(settings);
	}

	void OceanPass::SetSurfaceState(const OceanSurfaceState& state)
	{
		m_surface = state;
	}

	void OceanPass::UploadMask(const std::vector<uint8>& texels, const uint32 texelsPerSide)
	{
		if (texels.empty() || texelsPerSide == 0)
		{
			m_mask.reset();
			m_maskTexelsPerSide = 0;
			return;
		}

		ASSERT(texels.size() == static_cast<size_t>(texelsPerSide) * texelsPerSide * 4);
		if (!m_mask || m_maskTexelsPerSide != texelsPerSide)
		{
			m_mask = m_device.CreateTextureArray(static_cast<uint16>(texelsPerSide), static_cast<uint16>(texelsPerSide), 1, TextureArrayFormat::RGBA8, false, false);
			m_maskTexelsPerSide = m_mask ? texelsPerSide : 0;
		}

		if (m_mask)
		{
			m_mask->Upload(0, texels.data(), texels.size());
		}
	}

	void OceanPass::Simulate()
	{
		if (uint64 visiblePixels = 0; m_visibleQuery && m_visibleQuery->TryGetResult(visiblePixels))
		{
			m_hidden = visiblePixels == 0;
		}

		if (!IsActive() || m_hidden)
		{
			m_waves.Pause();
			return;
		}

		m_waves.Advance();
	}

	void OceanPass::CaptureSky(Camera& camera, Texture& sceneColor, Texture& sceneDepth)
	{
		if (!IsActive() || !m_skyMaps[0] || !m_skyMaps[1])
		{
			return;
		}

		m_device.BeginGpuScope("GPU: Ocean sky capture");

		OceanSkyCaptureConstants constants {};
		constants.viewProj = camera.GetProjectionMatrix() * camera.GetViewMatrix();
		const Vector3 position = camera.GetDerivedPosition();
		constants.cameraPosition[0] = position.x;
		constants.cameraPosition[1] = position.y;
		constants.cameraPosition[2] = position.z;
		constants.blendWeight = skyCaptureBlend;
		constants.maxRadiance = skyCaptureMaxRadiance;
		m_skyCaptureBuffer->Update(&constants);

		const uint32 previous = m_skyMapIndex;
		m_skyMapIndex = 1 - m_skyMapIndex;

		m_skyCaptureCs->Set();
		m_skyCaptureBuffer->BindToStage(ShaderType::ComputeShader, 0);
		m_skyMaps[previous]->Bind(ShaderType::ComputeShader, 0);
		sceneColor.Bind(ShaderType::ComputeShader, 1);
		sceneDepth.Bind(ShaderType::ComputeShader, 2);
		m_skyMaps[m_skyMapIndex]->BindWritable(0);
		m_device.Dispatch(1, 1, 1);
		m_device.ClearComputeBindings();

		m_device.EndGpuScope();
	}

	void OceanPass::Render(Camera& camera, ConstantBuffer& cameraBuffer, const float exposure)
	{
		if (!IsActive())
		{
			return;
		}

		m_device.BeginGpuScope("GPU: Ocean surface");

		const float hs = ocean_spectrum::SignificantWaveHeight(m_settings.windSpeed, m_settings.fetch) * m_settings.waveScale;
		const bool masked = m_mask != nullptr && m_maskTexelsPerSide > 0;

		OceanRenderConstants constants {};
		for (uint32 i = 0; i < OceanCascadeCount; ++i)
		{
			constants.cascadeSize[i] = m_settings.cascadeSizes[i];
			constants.cascadeWaveNumber[i] = 2.0f * ocean_spectrum::Pi / std::max(m_settings.cascadeSizes[i], 0.01f);
		}
		constants.seaLevel = m_surface.seaLevel;
		constants.gridAngularStep = m_gridAngularStep;
		constants.shallowDepth = m_settings.shallowDepth;
		constants.maskEnabled = masked ? 1.0f : 0.0f;
		constants.maskOrigin[0] = m_surface.maskOriginX;
		constants.maskOrigin[1] = m_surface.maskOriginZ;
		constants.maskInvExtent = masked ? 1.0f / (m_surface.maskTexelSize * static_cast<float>(m_maskTexelsPerSide)) : 0.0f;
		constants.refractionStrength = m_settings.refractionStrength;
		copyVector(m_settings.absorption, constants.absorption);
		constants.subsurfaceStrength = m_settings.subsurfaceStrength;
		copyVector(m_settings.troughColor, constants.troughColor);
		constants.subsurfaceAnisotropy = m_settings.subsurfaceAnisotropy;
		copyVector(m_settings.crestColor, constants.crestColor);
		constants.ambientScatter = m_settings.ambientScatter;

		GlobalShaderParameters& globals = GlobalShaderParameters::Get();
		Vector4 horizon(0.62f, 0.76f, 0.94f, 1.0f);
		Vector4 zenith(0.24f, 0.45f, 0.82f, 1.0f);
		globals.GetVector("SkyHorizonColor", horizon);
		globals.GetVector("SkyZenithColor", zenith);
		// Display-referred: the shader blends the gradient first and inverts the tonemap after, as
		// the sky material does. Blending inverted colours let a dawn horizon at display 1.0 (about
		// 100x brighter in HDR than the zenith) turn the whole reflected sky gold.
		copyVector(Vector3(std::clamp(horizon.x, 0.0f, 1.0f), std::clamp(horizon.y, 0.0f, 1.0f), std::clamp(horizon.z, 0.0f, 1.0f)), constants.skyHorizon);
		copyVector(Vector3(std::clamp(zenith.x, 0.0f, 1.0f), std::clamp(zenith.y, 0.0f, 1.0f), std::clamp(zenith.z, 0.0f, 1.0f)), constants.skyZenith);
		constants.inverseExposure = 1.0f / std::max(exposure, 1e-4f);

		constants.roughness = m_settings.roughness;
		constants.reflectionStrength = m_settings.reflectionStrength;
		constants.sunSpecularStrength = m_settings.sunSpecularStrength;
		constants.foamBrightness = m_settings.foamBrightness;
		constants.shoreFoamStrength = m_settings.shoreFoamStrength;
		constants.shoreFoamWidth = m_settings.shoreFoamWidth;
		constants.crestHeightScale = 1.0f / std::max(hs * 0.5f, 0.05f);
		constants.oceanTime = static_cast<float>(m_waves.GetTime());
		constants.waveFadeStart = waveFadeStart;
		constants.waveFadeInverseRange = 1.0f / waveFadeRange;
		m_renderBuffer->Update(&constants);

		m_device.SetTransformMatrix(World, Matrix4::Identity);
		m_device.SetTransformMatrix(View, camera.GetViewMatrix());
		m_device.SetTransformMatrix(Projection, camera.GetProjectionMatrix());

		m_device.SetBlendMode(BlendMode::Opaque);
		m_device.SetDepthEnabled(true);
		m_device.SetDepthWriteEnabled(true);
		m_device.SetDepthTestComparison(DepthTestMethod::LessEqual);
		m_device.SetFillMode(FillMode::Solid);
		m_device.SetFaceCullMode(FaceCullMode::None);

		// SetVertexFormat installs the format's default vertex shader, so the ocean's comes after it.
		m_device.SetVertexFormat(VertexFormat::Pos);
		m_device.SetTopologyType(TopologyType::TriangleList);
		m_surfaceVs->Set();
		m_surfacePs->Set();

		cameraBuffer.BindToStage(ShaderType::VertexShader, 1);
		cameraBuffer.BindToStage(ShaderType::PixelShader, 1);
		m_renderBuffer->BindToStage(ShaderType::VertexShader, 4);
		m_renderBuffer->BindToStage(ShaderType::PixelShader, 4);

		m_waves.GetDisplacement().Bind(ShaderType::VertexShader, 0);
		m_waves.GetSurface().Bind(ShaderType::PixelShader, 2);
		if (m_skyMaps[m_skyMapIndex])
		{
			m_skyMaps[m_skyMapIndex]->Bind(ShaderType::PixelShader, 3);
		}
		if (masked)
		{
			m_mask->Bind(ShaderType::VertexShader, 1);
			m_mask->Bind(ShaderType::PixelShader, 1);
		}

		m_wrapSampler->Bind(ShaderType::VertexShader, 2);
		m_wrapSampler->Bind(ShaderType::PixelShader, 2);
		m_clampSampler->Bind(ShaderType::VertexShader, 3);
		m_clampSampler->Bind(ShaderType::PixelShader, 3);

		m_gridVertices->Set(0);
		m_gridIndices->Set(0);

		if (!m_visibleQuery)
		{
			m_visibleQuery = m_device.CreateOcclusionQuery();
		}
		const bool counting = m_visibleQuery && !m_visibleQuery->HasPendingResult();
		if (counting)
		{
			m_visibleQuery->Begin();
		}
		m_device.DrawIndexed(0, m_gridIndexCount);
		if (counting)
		{
			m_visibleQuery->End();
		}

		// The displacement and surface arrays are compute targets next frame.
		m_waves.GetDisplacement().Unbind(ShaderType::VertexShader, 0);
		m_waves.GetSurface().Unbind(ShaderType::PixelShader, 2);
		if (m_skyMaps[m_skyMapIndex])
		{
			m_skyMaps[m_skyMapIndex]->Unbind(ShaderType::PixelShader, 3);
		}

		// The ocean replaced textures, samplers and constant buffers a material may consider its own;
		// make the next material draw rebind everything.
		m_device.InvalidateBoundMaterial();

		m_device.EndGpuScope();
	}
}
