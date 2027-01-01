// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "math/vector3.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace mmo
{
	/// @brief Sorts the lights of a frame into screen tiles and distance slices, so that the lighting pass
	///        only evaluates the lights that can reach a pixel instead of every light in view.
	/// @details Every tile and every slice holds one bit per light. A pixel takes the lights whose bit is
	///          set in both its tile and its slice. Both are conservative, so the lit picture is the same as
	///          with a loop over all lights. Built on the processor: a few hundred lights take microseconds,
	///          and every graphics backend can read the result.
	/// @remark The layout and GetSlice are mirrored in PS_DeferredLighting.hlsl - change both together.
	///         Depends on math only, so the test suite can compile it without a graphics device.
	class LightTiles final
	{
	public:
		/// Number of tiles across the screen.
		static constexpr uint32 TilesX = 32;
		/// Number of tiles down the screen.
		static constexpr uint32 TilesY = 18;
		/// Number of distance slices.
		static constexpr uint32 SliceCount = 32;
		/// Most lights a frame can have.
		static constexpr uint32 MaxLights = 256;
		/// Number of 32 bit words that hold one bit per light.
		static constexpr uint32 WordCount = MaxLights / 32;
		/// Elements of the buffer: all tiles, row by row, followed by all slices.
		static constexpr uint32 ElementCount = TilesX * TilesY + SliceCount;

		/// @brief One bit per light. An element of the structured buffer the shader reads.
		struct LightMask
		{
			std::array<uint32, WordCount> words;
		};
		static_assert(sizeof(LightMask) == 32, "Must match LightMask in PS_DeferredLighting.hlsl");

	public:
		LightTiles()
			: m_masks(ElementCount)
		{
		}

		/// @brief Forgets all lights of the last frame.
		/// @param projectionScaleX First diagonal element of the projection matrix.
		/// @param projectionScaleY Second diagonal element of the projection matrix.
		void Begin(const float projectionScaleX, const float projectionScaleY)
		{
			m_scaleX = projectionScaleX;
			m_scaleY = projectionScaleY;
			std::fill(m_masks.begin(), m_masks.end(), LightMask{});
		}

		/// @brief Adds a light that reaches every pixel (directional lights).
		/// @param index Index of the light in the buffer of the frame's lights.
		void AddEverywhere(const uint32 index)
		{
			for (LightMask& mask : m_masks)
			{
				SetBit(mask, index);
			}
		}

		/// @brief Adds a point or spot light.
		/// @param index Index of the light in the buffer of the frame's lights.
		/// @param viewPosition Position of the light in view space (the camera looks down -Z).
		/// @param range Distance at which the light ends.
		void AddSphere(const uint32 index, const Vector3& viewPosition, const float range)
		{
			uint32 left, right, top, bottom;
			if (!GetTileSpan(viewPosition.x, -viewPosition.z, range, m_scaleX, TilesX, left, right)
				|| !GetTileSpan(-viewPosition.y, -viewPosition.z, range, m_scaleY, TilesY, top, bottom))
			{
				return;
			}

			for (uint32 y = top; y <= bottom; ++y)
			{
				for (uint32 x = left; x <= right; ++x)
				{
					SetBit(m_masks[y * TilesX + x], index);
				}
			}

			// The shader calculates the distance with its own rounding, hence the margin.
			const float distance = viewPosition.GetLength();
			const float margin = 0.01f + distance * 1e-4f;
			const uint32 firstSlice = GetSlice(std::max(0.0f, distance - range - margin));
			const uint32 lastSlice = GetSlice(distance + range + margin);
			for (uint32 slice = firstSlice; slice <= lastSlice; ++slice)
			{
				SetBit(m_masks[TilesX * TilesY + slice], index);
			}
		}

		/// @brief Returns the slice of a distance from the camera: about three per doubling, so that near
		///        slices are thin and the last one is open-ended.
		[[nodiscard]] static uint32 GetSlice(const float distance)
		{
			return std::min(SliceCount - 1, static_cast<uint32>(std::log2(1.0f + distance) * 3.2f));
		}

		/// @brief Whether the light is evaluated for pixels at the given place.
		/// @param index Index of the light.
		/// @param u Horizontal screen position, 0 (left) to 1 (right).
		/// @param v Vertical screen position, 0 (top) to 1 (bottom).
		/// @param distance Distance from the camera.
		[[nodiscard]] bool Contains(const uint32 index, const float u, const float v, const float distance) const
		{
			const uint32 x = std::min(TilesX - 1, static_cast<uint32>(u * static_cast<float>(TilesX)));
			const uint32 y = std::min(TilesY - 1, static_cast<uint32>(v * static_cast<float>(TilesY)));
			return HasBit(m_masks[y * TilesX + x], index) && HasBit(m_masks[TilesX * TilesY + GetSlice(distance)], index);
		}

		/// @brief Returns the content of the buffer, ElementCount elements.
		[[nodiscard]] const std::vector<LightMask>& GetMasks() const { return m_masks; }

	private:
		static void SetBit(LightMask& mask, const uint32 index)
		{
			mask.words[index / 32] |= 1u << (index % 32);
		}

		[[nodiscard]] static bool HasBit(const LightMask& mask, const uint32 index)
		{
			return (mask.words[index / 32] & (1u << (index % 32))) != 0;
		}

		/// @brief Calculates the tiles a sphere covers along one screen axis, from the angles of the two lines
		///        through the camera that touch it.
		/// @param side Position along the axis, in the direction of increasing tiles.
		/// @param depth Distance in front of the camera, negative behind it.
		/// @return False if the sphere lies outside the screen on this axis.
		static bool GetTileSpan(const float side, const float depth, const float radius, const float scale, const uint32 count, uint32& first, uint32& last)
		{
			constexpr float HalfPi = 1.57079632679f;

			float low = -1.0f;
			float high = 1.0f;

			const float distance = std::sqrt(side * side + depth * depth);
			if (distance > radius)
			{
				// Distances below are on a plane, so the sphere is a circle there. Never more than half a turn wide.
				const float angle = std::atan2(side, depth);
				const float halfWidth = std::asin(radius / distance);
				if (angle - halfWidth >= HalfPi || angle + halfWidth <= -HalfPi)
				{
					return false;
				}

				if (angle - halfWidth > -HalfPi)
				{
					low = std::tan(angle - halfWidth) * scale;
				}
				if (angle + halfWidth < HalfPi)
				{
					high = std::tan(angle + halfWidth) * scale;
				}
				if (low > 1.0f || high < -1.0f)
				{
					return false;
				}
			}

			// A small margin for the rounding of the shader at the border of two tiles.
			const float tiles = static_cast<float>(count);
			const float lowTile = (std::clamp(low, -1.0f, 1.0f) * 0.5f + 0.5f) * tiles - 0.01f;
			const float highTile = (std::clamp(high, -1.0f, 1.0f) * 0.5f + 0.5f) * tiles + 0.01f;
			first = static_cast<uint32>(std::clamp(lowTile, 0.0f, tiles - 1.0f));
			last = static_cast<uint32>(std::clamp(highTile, 0.0f, tiles - 1.0f));
			return true;
		}

	private:
		std::vector<LightMask> m_masks;
		float m_scaleX = 1.0f;
		float m_scaleY = 1.0f;
	};
}
