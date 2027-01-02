// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "ocean_settings.h"
#include "ocean_shore_distance.h"

#include "base/task_system.h"
#include "math/vector3.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <memory>
#include <vector>

namespace mmo
{
	/// @brief Feeds the FFT ocean from a terrain once per frame: sea level, the camera-centred ocean
	///        mask and the ocean settings. Shared by the client and the world editor.
	///
	/// @tparam TTerrain terrain::Terrain. A template only so deferred_shading need not link the
	///         terrain library; it uses GetSeaLevel, GetOceanMaskRevision, BuildOceanMask and
	///         SetOceanRenderedExternally. The mask texel size (terrain::ocean_mask::TexelSize) is
	///         passed to the constructor for the same reason.
	template <typename TTerrain>
	class OceanFeed final
	{
	public:
		/// @brief Mask texels per side. One texel per water quad (~4.17 m): 768 cover 3.2 km.
		static constexpr uint32 MaskTexelsPerSide = 768;

		/// @brief Fraction of the window the camera may move before the window is re-centred.
		static constexpr float RecentreFraction = 0.125f;

		/// @brief Minimum time between two mask rebuilds caused by terrain changes (streaming).
		static constexpr std::chrono::milliseconds MinRebuildInterval { 250 };

	public:
		/// @brief Creates the feed.
		/// @param maskTexelSize World size of one ocean mask texel (terrain::ocean_mask::TexelSize).
		explicit OceanFeed(const float maskTexelSize)
			: m_maskTexelSize(maskTexelSize)
		{
		}

		/// @brief Updates the ocean for this frame. Hands ocean water to the pass (terrain stops
		///        meshing it) only while the pass is supported; otherwise the terrain keeps drawing it.
		/// @tparam TOceanPass OceanPass. A template only so the feed can be tested without a graphics device.
		/// @param ocean The renderer's ocean pass. It may be a different one than last frame (a ui
		///        reload recreates the renderer); a pass without a mask gets one right away.
		/// @param terrain The terrain, or nullptr when no world is loaded (the ocean is switched off).
		/// @param cameraPosition The camera's world position.
		/// @param settings Ocean settings for this frame (from the Ocean water profile).
		template<typename TOceanPass>
		void Update(TOceanPass& ocean, TTerrain* terrain, const Vector3& cameraPosition, const OceanSettings& settings)
		{
			OceanSurfaceState state = ocean.GetSurfaceState();
			if (!terrain || !ocean.IsSupported())
			{
				if (terrain)
				{
					terrain->SetOceanRenderedExternally(false);
				}

				state.enabled = false;
				ocean.SetSurfaceState(state);
				m_terrain = nullptr;
				return;
			}

			if (m_terrain != terrain)
			{
				// A different world: forget the old mask entirely.
				m_terrain = terrain;
				m_revision = ~0ull;
				m_hasWindow = false;
				m_isMeasuring = false;
			}

			terrain->SetOceanRenderedExternally(true);
			ocean.SetSettings(settings);

			const float texelSize = m_maskTexelSize;
			const float windowSize = texelSize * static_cast<float>(MaskTexelsPerSide);
			const bool needsWindow = !m_hasWindow
				|| !ocean.HasMask()
				|| std::abs(cameraPosition.x - m_windowCentreX) > windowSize * RecentreFraction
				|| std::abs(cameraPosition.z - m_windowCentreZ) > windowSize * RecentreFraction;

			const uint64 revision = terrain->GetOceanMaskRevision();
			const auto now = std::chrono::steady_clock::now();
			const bool terrainChanged = revision != m_revision && now - m_lastRebuild >= MinRebuildInterval;

			// A new mask takes longer than a frame has to spare: a worker measures the distances to the shore, and the
			// ocean keeps the previous mask until then. Only without one there is nothing to wait with.
			const bool atOnce = !m_hasWindow || !ocean.HasMask();
			if (atOnce || (!m_isMeasuring && (needsWindow || terrainChanged)))
			{
				if (!m_job || !m_job->isDone.load(std::memory_order_acquire))
				{
					m_job = std::make_shared<MaskJob>();
				}

				terrain->BuildOceanMask(cameraPosition.x, cameraPosition.z, MaskTexelsPerSide, m_job->texels, m_originX, m_originZ);
				m_windowCentreX = cameraPosition.x;
				m_windowCentreZ = cameraPosition.z;
				m_hasWindow = true;
				m_revision = revision;
				m_lastRebuild = now;

				if (atOnce)
				{
					MeasureShore(*m_job, texelSize);
					UploadMask(ocean, state);
				}
				else
				{
					m_isMeasuring = true;
					m_job->isDone.store(false, std::memory_order_relaxed);
					TaskSystem::Get().Dispatch([job = m_job, texelSize]()
						{
							MeasureShore(*job, texelSize);
							job->isDone.store(true, std::memory_order_release);
						});
				}
			}
			else if (m_isMeasuring && m_job->isDone.load(std::memory_order_acquire))
			{
				UploadMask(ocean, state);
			}

			state.enabled = true;
			state.seaLevel = terrain->GetSeaLevel();
			ocean.SetSurfaceState(state);
		}

	private:
		/// @brief A mask in the making. Shared with the worker, which may outlive the feed.
		struct MaskJob
		{
			std::vector<uint8> texels;
			std::vector<uint8> shaderTexels;
			std::atomic<bool> isDone { true };
		};

		/// @brief Makes the mask of the shader from the one of the terrain. Runs on any thread.
		static void MeasureShore(MaskJob& job, const float texelSize)
		{
			ocean_shore::BuildShaderMask(job.texels, MaskTexelsPerSide, texelSize, job.shaderTexels);
		}

		/// @brief Hands the finished mask to the ocean and places it in the world.
		template<typename TOceanPass>
		void UploadMask(TOceanPass& ocean, OceanSurfaceState& state)
		{
			ocean.UploadMask(m_job->shaderTexels, MaskTexelsPerSide);
			state.maskOriginX = m_originX;
			state.maskOriginZ = m_originZ;
			state.maskTexelSize = m_maskTexelSize;
			m_isMeasuring = false;
		}

	private:
		float m_maskTexelSize;
		TTerrain* m_terrain { nullptr };
		std::shared_ptr<MaskJob> m_job;
		bool m_isMeasuring { false };
		float m_originX { 0.0f };
		float m_originZ { 0.0f };
		float m_windowCentreX { 0.0f };
		float m_windowCentreZ { 0.0f };
		bool m_hasWindow { false };
		uint64 m_revision { ~0ull };
		std::chrono::steady_clock::time_point m_lastRebuild {};
	};
}
