// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "light_beams.h"

#include "light_beam_math.h"
#include "light_beam_pattern.h"

#include "graphics/graphics_device.h"
#include "math/vector4.h"

#include <algorithm>
#include <vector>

namespace mmo
{
	namespace
	{
		constexpr uint16 patternSize = 512;
		constexpr uint32 patternSeed = 7;

		/// @brief In-scattering per metre of a beam at strength 1.
		constexpr float beamScatteringPerMetre = 0.02f;

		/// @brief Share of the sunlight that reaches the ground through a gap at strength 1. More strength does not
		///        make the ground brighter than open ground.
		constexpr float patchShare = 0.75f;

		/// @brief Mirrors LightBeamBuffer in LightBeamCommon.hlsli (b4).
		struct alignas(16) LightBeamConstants
		{
			Vector4 rowU[2];
			Vector4 rowV[2];

			Matrix4 shadowViewProj;

			float levelBlend;
			float beamScattering;
			float patchStrength;
			float range;

			Vector3 hazeColor;
			float hazeDensity;

			float shadowTexel;
			float shadowTexelMetres;
			float shadowDepthPerMetre;
			float padding;
		};

		static_assert(sizeof(LightBeamConstants) == 176, "LightBeamConstants must match the HLSL layout");
	}

	LightBeams::LightBeams(GraphicsDevice& device)
		: m_device(device)
	{
		m_buffer = m_device.CreateConstantBuffer(sizeof(LightBeamConstants), nullptr);

		SamplerDesc sampler;
		sampler.filter = SamplerFilter::Anisotropic;
		sampler.address = SamplerAddress::Wrap;
		sampler.maxAnisotropy = 16;
		m_sampler = m_device.CreateSamplerState(sampler);

		m_pattern = m_device.CreateTextureArray(patternSize, patternSize, 1, TextureArrayFormat::RG8, false, true);
		if (m_pattern)
		{
			// The smallest texture array format has two channels; the shaders read the first one
			const std::vector<uint8> gaps = GenerateLightBeamPattern(patternSize, patternSeed);
			std::vector<uint8> texels(gaps.size() * 2);
			for (size_t i = 0; i < gaps.size(); ++i)
			{
				texels[i * 2] = gaps[i];
				texels[i * 2 + 1] = gaps[i];
			}

			m_pattern->Upload(0, texels.data(), texels.size());
			m_pattern->GenerateMips();
		}
	}

	void LightBeams::Update(const Matrix4& shadowViewProj, const uint32 shadowMapSize, const Vector3& towardSun, const Vector3& cameraPosition, const float range)
	{
		if (!m_enabled || !m_pattern || !m_sampler || !m_buffer || shadowMapSize == 0)
		{
			UpdateInactive();
			return;
		}

		const light_beams::Projection projection = light_beams::ComputeProjection(towardSun, cameraPosition, m_parameters.width);

		LightBeamConstants constants{};
		for (int i = 0; i < 2; ++i)
		{
			constants.rowU[i] = projection.rowU[i];
			constants.rowV[i] = projection.rowV[i];
		}
		constants.shadowViewProj = shadowViewProj;
		constants.levelBlend = projection.levelBlend;
		constants.beamScattering = beamScatteringPerMetre * m_parameters.strength * projection.sunFade;
		constants.patchStrength = std::min(m_parameters.patchStrength * patchShare, 1.0f) * projection.sunFade;
		constants.range = range;
		constants.hazeColor = m_parameters.hazeColor;

		// The haze follows the canopies' shadows, which race across the land while the sun is close to the horizon and
		// change sides when sun and moon swap.
		constants.hazeDensity = m_parameters.hazeDensity * projection.sunFade;

		// Rows of an orthographic view-projection: how far a metre in the world moves in the map
		const float widthPerMetre = Vector3(shadowViewProj[0][0], shadowViewProj[0][1], shadowViewProj[0][2]).GetLength();
		constants.shadowTexel = 1.0f / static_cast<float>(shadowMapSize);
		constants.shadowTexelMetres = 2.0f * constants.shadowTexel / std::max(widthPerMetre, 1e-6f);
		constants.shadowDepthPerMetre = Vector3(shadowViewProj[2][0], shadowViewProj[2][1], shadowViewProj[2][2]).GetLength();
		m_buffer->Update(&constants);
		m_visibleInFog = constants.beamScattering > 0.0f || constants.hazeDensity > 0.0f;
	}

	void LightBeams::UpdateInactive()
	{
		m_visibleInFog = false;
		if (m_buffer)
		{
			// All strengths zero: the shaders skip every lookup
			LightBeamConstants constants{};
			m_buffer->Update(&constants);
		}
	}

	void LightBeams::Bind(const ShaderType stage, const uint32 patternSlot)
	{
		if (m_buffer)
		{
			m_buffer->BindToStage(stage, 4);
		}
		if (m_pattern)
		{
			m_pattern->Bind(stage, patternSlot);
		}
		if (m_sampler)
		{
			m_sampler->Bind(stage, 2);
		}
	}
}
