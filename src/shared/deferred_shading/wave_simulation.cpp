// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "wave_simulation.h"

#include "ocean_spectrum.h"

#include "base/render_clock.h"
#include "log/default_log_levels.h"

#include <algorithm>
#include <cmath>

// --- Shader bytecode seam ---------------------------------------------------------------
// Mirrors the seam in volumetric_fog_pass.cpp; the Metal build generates the same symbols from the HLSL (hlsl2msl).
#if defined(_WIN32) || defined(__APPLE__)
#	ifdef _WIN32
#		include <Windows.h>
#		include "shaders/CS_OceanSpectrum.h"
#		include "shaders/CS_OceanEvolve.h"
#		include "shaders/CS_OceanFft.h"
#		include "shaders/CS_OceanAssemble.h"
#	else
#		include "CS_OceanSpectrum.metal.h"
#		include "CS_OceanEvolve.metal.h"
#		include "CS_OceanFft.metal.h"
#		include "CS_OceanAssemble.metal.h"
#	endif
#	define MMO_WAVE_SHADER(name) g_##name, std::size(g_##name)
#	define MMO_WAVE_HAS_SHADERS 1
#else
#	define MMO_WAVE_SHADER(name) nullptr, 0
#	define MMO_WAVE_HAS_SHADERS 0
#endif
// ---------------------------------------------------------------------------------------

namespace mmo
{
	namespace
	{
		constexpr uint32 threadGroupSize = 8;
		constexpr uint32 spectrumSeed = 20261023;

		/// @brief Mirrors OceanSimConstants in OceanSimCommon.hlsli (b0).
		struct alignas(16) OceanSimConstants
		{
			float cascadeSize[4];
			float bandLow[4];
			float bandHigh[4];

			float windDirection[2];
			float jonswapAlpha;
			float peakOmega;

			float jonswapGamma;
			float spreadExponent;
			float spreadNorm;
			float amplitudeScale;

			float simTime;
			float deltaTime;
			float choppiness;
			float repeatOmega;

			float foamThreshold;
			float foamGrowth;
			float foamDecay;
			uint32 fftPass;

			uint32 seed;
			float shortWaveLength;
			float padding[2];

			float cascadeWeight[4];
		};
		static_assert(sizeof(OceanSimConstants) == 144, "OceanSimConstants must match OceanSimCommon.hlsli");

		uint32 groupCount(const uint32 cells)
		{
			return (cells + threadGroupSize - 1) / threadGroupSize;
		}

		bool sameWaves(const OceanSettings& a, const OceanSettings& b)
		{
			return a.windSpeed == b.windSpeed && a.windDirection == b.windDirection && a.fetch == b.fetch
				&& a.spread == b.spread && a.waveScale == b.waveScale && a.cascadeSizes == b.cascadeSizes
				&& a.cascadeWeights == b.cascadeWeights && a.cascadeHandoverCycles == b.cascadeHandoverCycles
				&& a.shortWaveLength == b.shortWaveLength;
		}
	}

	WaveSimulation::WaveSimulation(GraphicsDevice& device, const uint32 cascadeCount, const char* gpuScopeName)
		: m_device(device)
		, m_cascadeCount(std::clamp(cascadeCount, 1u, OceanCascadeCount))
		, m_gpuScopeName(gpuScopeName)
	{
		if (MMO_WAVE_HAS_SHADERS)
		{
			CreateResources();
		}
	}

	bool WaveSimulation::IsSupported() const
	{
		return m_spectrumCs && m_evolveCs && m_fftCs && m_assembleCs && m_simulationBuffer
			&& m_spectrum && m_fftPing && m_fftPong && m_displacement && m_surfaceTexture && m_foamState;
	}

	void WaveSimulation::CreateResources()
	{
		m_spectrumCs = m_device.CreateShader(ShaderType::ComputeShader, MMO_WAVE_SHADER(CS_OceanSpectrum));
		m_evolveCs = m_device.CreateShader(ShaderType::ComputeShader, MMO_WAVE_SHADER(CS_OceanEvolve));
		m_fftCs = m_device.CreateShader(ShaderType::ComputeShader, MMO_WAVE_SHADER(CS_OceanFft));
		m_assembleCs = m_device.CreateShader(ShaderType::ComputeShader, MMO_WAVE_SHADER(CS_OceanAssemble));
		m_simulationBuffer = m_device.CreateConstantBuffer(sizeof(OceanSimConstants), nullptr);

		constexpr uint16 n = OceanFftResolution;
		const uint16 cascades = static_cast<uint16>(m_cascadeCount);
		m_spectrum = m_device.CreateTextureArray(n, n, cascades, TextureArrayFormat::RGBA32F, true, false);
		m_fftPing = m_device.CreateTextureArray(n, n, cascades * 2, TextureArrayFormat::RGBA32F, true, false);
		m_fftPong = m_device.CreateTextureArray(n, n, cascades * 2, TextureArrayFormat::RGBA32F, true, false);
		m_displacement = m_device.CreateTextureArray(n, n, cascades, TextureArrayFormat::RGBA16F, true, false);
		m_surfaceTexture = m_device.CreateTextureArray(n, n, cascades, TextureArrayFormat::RGBA16F, true, true);
		m_foamState = m_device.CreateTextureArray(n, n, cascades, TextureArrayFormat::R32F, true, false);
	}

	void WaveSimulation::SetSettings(const OceanSettings& settings)
	{
		if (!sameWaves(settings, m_settings))
		{
			m_spectrumDirty = true;
		}

		m_settings = settings;
	}

	void WaveSimulation::UpdateSimulationConstants(const uint32 fftPass)
	{
		const ocean_spectrum::JonswapParameters jonswap = ocean_spectrum::ComputeJonswap(m_settings.windSpeed, m_settings.fetch);
		const auto bands = ocean_spectrum::ComputeCascadeBands(m_settings.cascadeSizes, m_settings.cascadeHandoverCycles);
		const float windRadians = m_settings.windDirection * ocean_spectrum::Pi / 180.0f;

		OceanSimConstants constants {};
		for (uint32 i = 0; i < OceanCascadeCount; ++i)
		{
			constants.cascadeSize[i] = m_settings.cascadeSizes[i];
			constants.bandLow[i] = bands[i].low;
			constants.bandHigh[i] = bands[i].high;
		}
		constants.windDirection[0] = std::cos(windRadians);
		constants.windDirection[1] = std::sin(windRadians);
		constants.jonswapAlpha = jonswap.alpha;
		constants.peakOmega = jonswap.peakOmega;
		constants.jonswapGamma = ocean_spectrum::JonswapGamma;
		constants.spreadExponent = m_settings.spread;
		constants.spreadNorm = ocean_spectrum::SpreadNormalization(m_settings.spread);
		constants.amplitudeScale = m_settings.waveScale;
		constants.simTime = static_cast<float>(m_time);
		constants.deltaTime = m_deltaTime;
		constants.choppiness = m_settings.choppiness;
		constants.repeatOmega = 2.0f * ocean_spectrum::Pi / ocean_spectrum::RepeatPeriod;
		constants.foamThreshold = 0.5f + m_settings.foamCoverage;
		constants.foamGrowth = m_settings.foamGrowth;
		constants.foamDecay = m_settings.foamDecay;
		constants.fftPass = fftPass;
		constants.seed = spectrumSeed;
		constants.shortWaveLength = m_settings.shortWaveLength;
		for (uint32 i = 0; i < OceanCascadeCount; ++i)
		{
			constants.cascadeWeight[i] = m_settings.cascadeWeights[i];
		}
		m_simulationBuffer->Update(&constants);
	}

	void WaveSimulation::BuildSpectrum()
	{
		UpdateSimulationConstants(0);
		m_simulationBuffer->BindToStage(ShaderType::ComputeShader, 0);

		m_spectrumCs->Set();
		m_spectrum->BindWritable(0);
		m_device.Dispatch(groupCount(OceanFftResolution), groupCount(OceanFftResolution), m_cascadeCount);
		m_device.ClearComputeBindings();

		m_spectrumDirty = false;
	}

	void WaveSimulation::Advance()
	{
		if (!IsSupported())
		{
			return;
		}

		const auto now = RenderClock::Now();
		m_deltaTime = m_hasLastTick ? std::chrono::duration<float>(now - m_lastTick).count() : 0.0f;
		m_deltaTime = std::clamp(m_deltaTime, 0.0f, 0.1f);
		m_lastTick = now;
		m_hasLastTick = true;

		// Wrap at the repeat period: the dispersion is quantised to it, so the sea is identical there
		// and the phase never needs a large time value.
		m_time = std::fmod(m_time + static_cast<double>(m_deltaTime) * m_settings.timeScale, static_cast<double>(ocean_spectrum::RepeatPeriod));

		m_device.BeginGpuScope(m_gpuScopeName);

		if (m_spectrumDirty)
		{
			BuildSpectrum();
		}

		const uint32 groups = groupCount(OceanFftResolution);
		const uint32 fftLayers = m_cascadeCount * 2;

		UpdateSimulationConstants(0);
		m_simulationBuffer->BindToStage(ShaderType::ComputeShader, 0);

		m_evolveCs->Set();
		m_spectrum->Bind(ShaderType::ComputeShader, 0);
		m_fftPing->BindWritable(0);
		m_device.Dispatch(groups, groups, m_cascadeCount);
		m_device.ClearComputeBindings();

		// Rows: ping -> pong.
		m_fftCs->Set();
		m_fftPing->Bind(ShaderType::ComputeShader, 0);
		m_fftPong->BindWritable(0);
		m_device.Dispatch(1, OceanFftResolution, fftLayers);
		m_device.ClearComputeBindings();

		// Columns: pong -> ping.
		UpdateSimulationConstants(1);
		m_fftCs->Set();
		m_fftPong->Bind(ShaderType::ComputeShader, 0);
		m_fftPing->BindWritable(0);
		m_device.Dispatch(1, OceanFftResolution, fftLayers);
		m_device.ClearComputeBindings();

		m_assembleCs->Set();
		m_fftPing->Bind(ShaderType::ComputeShader, 0);
		m_displacement->BindWritable(0);
		m_surfaceTexture->BindWritable(1);
		m_foamState->BindWritable(2);
		m_device.Dispatch(groups, groups, m_cascadeCount);
		m_device.ClearComputeBindings();

		m_surfaceTexture->GenerateMips();

		m_device.EndGpuScope();
	}
}
