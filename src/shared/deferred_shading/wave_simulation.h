// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "ocean_settings.h"

#include "base/non_copyable.h"
#include "graphics/graphics_device.h"

#include <chrono>

namespace mmo
{
	/// @brief Simulates a wind sea on the GPU: up to OceanCascadeCount cascades of
	///        OceanFftResolution^2 waves, for the ocean as well as for lakes and rivers.
	///
	/// CS_OceanSpectrum builds h0(k) when the wave settings change; CS_OceanEvolve advances it to the
	/// current time; CS_OceanFft transforms rows then columns; CS_OceanAssemble writes the
	/// displacement, the mipmapped slope/foam texture and the persistent foam.
	class WaveSimulation final : public NonCopyable
	{
	public:
		/// @param device The device to simulate on.
		/// @param cascadeCount Number of cascades, at most OceanCascadeCount. Each one costs the same.
		/// @param gpuScopeName Name of the GPU timing scope. Must outlive the simulation (a literal).
		WaveSimulation(GraphicsDevice& device, uint32 cascadeCount, const char* gpuScopeName);
		~WaveSimulation() override = default;

	public:
		/// @brief Whether the device can run the simulation. All other methods need this to be true.
		[[nodiscard]] bool IsSupported() const;

		/// @brief Replaces the settings. Rebuilds the spectrum only if the waves changed.
		void SetSettings(const OceanSettings& settings);

		/// @brief Advances the waves to the current wall-clock time. Must not be called while one of
		///        the textures is bound for reading.
		void Advance();

		/// @brief Tells the simulation that it is not advanced this frame, so it does not count the
		///        pause as elapsed time later.
		void Pause() { m_hasLastTick = false; }

		/// @brief Simulated time in seconds, wrapped at ocean_spectrum::RepeatPeriod.
		[[nodiscard]] double GetTime() const { return m_time; }

		/// @brief Displacement per cascade: xyz = offset of the surface in metres.
		[[nodiscard]] TextureArray& GetDisplacement() const { return *m_displacement; }

		/// @brief Surface per cascade, mipmapped: xy = slope (dh/dx, dh/dz), z = squared slope, w = foam.
		[[nodiscard]] TextureArray& GetSurface() const { return *m_surfaceTexture; }

	private:
		void CreateResources();

		void BuildSpectrum();

		void UpdateSimulationConstants(uint32 fftPass);

	private:
		GraphicsDevice& m_device;
		uint32 m_cascadeCount;
		const char* m_gpuScopeName;
		OceanSettings m_settings;

		ShaderPtr m_spectrumCs;
		ShaderPtr m_evolveCs;
		ShaderPtr m_fftCs;
		ShaderPtr m_assembleCs;
		ConstantBufferPtr m_simulationBuffer;

		TextureArrayPtr m_spectrum;
		TextureArrayPtr m_fftPing;
		TextureArrayPtr m_fftPong;
		TextureArrayPtr m_displacement;
		TextureArrayPtr m_surfaceTexture;
		TextureArrayPtr m_foamState;

		bool m_spectrumDirty { true };
		double m_time { 0.0 };
		float m_deltaTime { 0.0f };
		bool m_hasLastTick { false };
		std::chrono::steady_clock::time_point m_lastTick;
	};
}
