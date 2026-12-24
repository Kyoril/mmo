// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "math/vector3.h"

#include <algorithm>
#include <vector>

namespace mmo
{
	/// @brief Remembers where the particles of one emitter have been, so that they can be drawn as ribbons.
	/// @details Holds a fixed number of trails, each a ring of samples taken at a fixed interval. The interval does
	///          not depend on the frame rate: a long frame adds several samples between the last and the new
	///          position, so a trail keeps its shape when frames drop.
	/// @remark Plain CPU data without locks. One pool belongs to one emitter and is advanced by whichever thread
	///         simulates that emitter.
	class ParticleTrailPool
	{
	public:
		/// @brief Returned by Acquire when every trail is in use.
		static constexpr uint32 InvalidSlot = 0xffffffff;

		/// @brief Fewest points a trail can have.
		static constexpr uint32 MinSegments = 2;

		/// @brief Most points a trail can have.
		static constexpr uint32 MaxSegments = 64;

		/// @brief A particle that moves faster than this (units per second) was teleported together with its emitter.
		///        Its trail starts over instead of drawing a line across the world.
		static constexpr float MaxSpeed = 200.0f;

	public:
		/// @brief Sets the pool up and drops all trails.
		/// @param maxTrails Number of trails that can exist at the same time.
		/// @param segments Points per trail, the head included. Clamped to [MinSegments, MaxSegments].
		/// @param duration Time in seconds between a trail's head and its end.
		void Configure(const size_t maxTrails, const uint32 segments, const float duration)
		{
			m_segments = std::clamp(segments, MinSegments, MaxSegments);
			m_interval = std::max(duration, 0.001f) / static_cast<float>(m_segments - 1);
			m_samples.assign(maxTrails * m_segments, Vector3::Zero);
			m_trails.assign(maxTrails, Trail());
			Clear();
		}

		/// @brief Drops all trails.
		void Clear()
		{
			m_free.resize(m_trails.size());
			for (size_t i = 0; i < m_free.size(); ++i)
			{
				m_free[i] = static_cast<uint32>(m_free.size() - 1 - i);
			}
		}

		/// @brief Starts a new trail.
		/// @param position Where the particle is spawned.
		/// @return The trail's slot, or InvalidSlot if every trail is in use.
		uint32 Acquire(const Vector3& position)
		{
			if (m_free.empty())
			{
				return InvalidSlot;
			}

			const uint32 slot = m_free.back();
			m_free.pop_back();
			Restart(slot, position);
			return slot;
		}

		/// @brief Gives a trail back, once its particle has died.
		void Release(const uint32 slot)
		{
			if (slot < m_trails.size())
			{
				m_free.push_back(slot);
			}
		}

		/// @brief Moves a trail's particle on.
		/// @param slot The trail.
		/// @param position The particle's new position.
		/// @param deltaTime Time in seconds since the last call.
		void Advance(const uint32 slot, const Vector3& position, const float deltaTime)
		{
			if (slot >= m_trails.size() || deltaTime <= 0.0f)
			{
				return;
			}

			Trail& trail = m_trails[slot];
			const Vector3 from = trail.last;
			const Vector3 step = position - from;

			const float farthest = MaxSpeed * deltaTime;
			if (step.GetSquaredLength() > farthest * farthest)
			{
				Restart(slot, position);
				return;
			}

			// Samples lie on the way between the two positions, at the times they are due.
			float due = m_interval - trail.sinceSample;
			while (due <= deltaTime)
			{
				trail.newest = (trail.newest + 1) % m_segments;
				trail.count = std::min(trail.count + 1, m_segments);
				Sample(slot, trail.newest) = from + step * (due / deltaTime);
				due += m_interval;
			}

			trail.sinceSample = deltaTime - (due - m_interval);
			trail.last = position;
		}

		/// @brief Gets a trail's points from the particle back to the trail's end.
		/// @param slot The trail.
		/// @param out Receives GetSegments points. The first is the particle's current position. A trail that has not
		///            reached its full length yet repeats its last point.
		void GetPoints(const uint32 slot, Vector3* out) const
		{
			const Trail& trail = m_trails[slot];
			out[0] = trail.last;

			for (uint32 i = 1; i < m_segments; ++i)
			{
				out[i] = GetSample(slot, i - 1);
			}

			// The newest sample falls behind the head step by step. Letting the end follow at the same pace keeps
			// the length constant, otherwise the end would jump each time a sample is taken.
			if (trail.count >= m_segments)
			{
				const float progress = std::clamp(trail.sinceSample / m_interval, 0.0f, 1.0f);
				const Vector3 oldest = GetSample(slot, m_segments - 1);
				out[m_segments - 1] = oldest + (out[m_segments - 1] - oldest) * progress;
			}
		}

		/// @brief Gets a trail with fewer points than it has, spread evenly over its length.
		/// @param slot The trail.
		/// @param out Receives the points.
		/// @param count Number of points, from 2 to GetSegments.
		void GetPoints(const uint32 slot, Vector3* out, const uint32 count) const
		{
			if (count >= m_segments)
			{
				GetPoints(slot, out);
				return;
			}

			Vector3 points[MaxSegments];
			GetPoints(slot, points);

			const float step = static_cast<float>(m_segments - 1) / static_cast<float>(count - 1);
			for (uint32 i = 0; i < count; ++i)
			{
				const float at = static_cast<float>(i) * step;
				const uint32 before = std::min(static_cast<uint32>(at), m_segments - 1);
				const uint32 after = std::min(before + 1, m_segments - 1);
				out[i] = points[before] + (points[after] - points[before]) * (at - static_cast<float>(before));
			}
		}

		/// @brief Gets how much of its full length a trail has reached, from 0 right after the spawn to 1.
		[[nodiscard]] float GetFill(const uint32 slot) const
		{
			const Trail& trail = m_trails[slot];
			const float steps = static_cast<float>(trail.count - 1) + trail.sinceSample / m_interval;
			return std::clamp(steps / static_cast<float>(m_segments - 1), 0.0f, 1.0f);
		}

		/// @brief Points per trail, the head included.
		[[nodiscard]] uint32 GetSegments() const { return m_segments; }

		/// @brief Number of trails in use.
		[[nodiscard]] size_t GetActiveCount() const { return m_trails.size() - m_free.size(); }

	private:
		struct Trail
		{
			Vector3 last { Vector3::Zero };	///< The particle's position after the last step
			float sinceSample { 0.0f };		///< Time since the newest sample was taken
			uint32 newest { 0 };			///< Index of the newest sample in the ring
			uint32 count { 0 };				///< Number of valid samples
		};

	private:
		void Restart(const uint32 slot, const Vector3& position)
		{
			Trail& trail = m_trails[slot];
			trail.last = position;
			trail.sinceSample = 0.0f;
			trail.newest = 0;
			trail.count = 1;
			Sample(slot, 0) = position;
		}

		[[nodiscard]] Vector3& Sample(const uint32 slot, const uint32 index)
		{
			return m_samples[static_cast<size_t>(slot) * m_segments + index];
		}

		/// @brief Gets a sample by age, 0 being the newest. Ages past the oldest sample return the oldest one.
		[[nodiscard]] const Vector3& GetSample(const uint32 slot, const uint32 age) const
		{
			const Trail& trail = m_trails[slot];
			const uint32 clamped = std::min(age, trail.count - 1);
			const uint32 index = (trail.newest + m_segments - clamped) % m_segments;
			return m_samples[static_cast<size_t>(slot) * m_segments + index];
		}

	private:
		uint32 m_segments { MinSegments };
		float m_interval { 0.05f };
		std::vector<Vector3> m_samples;	///< All trails' rings, one after the other
		std::vector<Trail> m_trails;
		std::vector<uint32> m_free;
	};
}
