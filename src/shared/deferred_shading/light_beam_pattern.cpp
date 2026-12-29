// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "light_beam_pattern.h"

#include "light_beam_math.h"

#include <algorithm>
#include <cmath>

namespace mmo
{
	namespace
	{
		constexpr float FullCircle = 6.28318531f;

		/// Attempts to place a gap. Most fail: they land in closed canopy or on another gap.
		constexpr uint32 PlacementAttempts = 5000;

		/// Radius of the smallest gaps in beam widths.
		constexpr float SmallestRadius = 0.38f;

		/// Small deterministic generator, so the pattern is the same on every platform.
		class PatternRandom final
		{
		public:
			explicit PatternRandom(const uint32 seed)
				: m_state(seed * 0x9E3779B1u + 0x7F4A7C15u)
			{
			}

			/// Uniform in [0, 1).
			float Next()
			{
				m_state += 0x6D2B79F5u;
				uint32 h = m_state;
				h = (h ^ (h >> 15)) * (h | 1u);
				h ^= h + (h ^ (h >> 7)) * (h | 61u);
				return static_cast<float>((h ^ (h >> 14)) & 0xFFFFFFu) / static_cast<float>(0x1000000u);
			}

		private:
			uint32 m_state;
		};

		struct Gap
		{
			float x;
			float y;
			float radius;
		};

		/// Shortest signed distance on an axis that repeats every PatternTileWidths.
		float wrapDelta(const float delta)
		{
			return delta - light_beams::PatternTileWidths * std::round(delta / light_beams::PatternTileWidths);
		}
	}

	std::vector<uint8> GenerateLightBeamPattern(const uint32 size, const uint32 seed)
	{
		constexpr float tile = light_beams::PatternTileWidths;

		PatternRandom random(seed);
		std::vector<uint8> pattern(static_cast<size_t>(size) * size, 0);
		std::vector<Gap> gaps;

		// Where the canopy is open: a few waves with whole periods per tile, so the groups repeat with it.
		struct Wave { float x; float y; float phase; };
		std::vector<Wave> waves;
		for (int i = 0; i < 5; ++i)
		{
			const float angle = random.Next() * FullCircle;
			const float frequency = 2.0f + 3.0f * random.Next();
			waves.push_back({ std::round(std::cos(angle) * frequency), std::round(std::sin(angle) * frequency), random.Next() * FullCircle });
		}

		for (uint32 attempt = 0; attempt < PlacementAttempts; ++attempt)
		{
			const float x = random.Next() * tile;
			const float y = random.Next() * tile;
			const float sizeRoll = random.Next();
			const float brightnessRoll = random.Next();
			const float chance = random.Next();
			const float stretchAngle = random.Next() * FullCircle;
			const float lobePhase = random.Next() * FullCircle;

			float openness = 0.0f;
			for (const Wave& wave : waves)
			{
				openness += std::cos((wave.x * x + wave.y * y) * FullCircle / tile + wave.phase);
			}
			if (chance > light_beams::SmoothRamp(-1.5f, 1.6f, openness))
			{
				continue;
			}

			// Many small, dim gaps and a few up to five times as wide, which carry the picture
			const float radius = SmallestRadius / std::sqrt(1.0f - 0.96f * sizeRoll);
			const float brightness = 0.45f + 0.4f * light_beams::SmoothRamp(SmallestRadius, 1.2f, radius) + 0.15f * brightnessRoll;
			const float aspect = 1.0f + 0.3f * chance;

			// Closed canopy of at least the gaps' own size stays between them, or beams merge into one veil
			const bool blocked = std::any_of(gaps.begin(), gaps.end(), [&](const Gap& other)
			{
				const float dx = wrapDelta(other.x - x);
				const float dy = wrapDelta(other.y - y);
				const float distance = (other.radius + radius) * 1.2f + 0.35f;
				return dx * dx + dy * dy < distance * distance;
			});
			if (blocked)
			{
				continue;
			}
			gaps.push_back({ x, y, radius });

			// Paint the gap, wrapping around the edges
			const float texelsPerUnit = static_cast<float>(size) / tile;
			const int reach = static_cast<int>(std::ceil(radius * 1.6f * texelsPerUnit)) + 1;
			const int centerX = static_cast<int>(std::floor(x * texelsPerUnit));
			const int centerY = static_cast<int>(std::floor(y * texelsPerUnit));
			const float axisX = std::cos(stretchAngle);
			const float axisY = std::sin(stretchAngle);
			for (int offsetY = -reach; offsetY <= reach; ++offsetY)
			{
				for (int offsetX = -reach; offsetX <= reach; ++offsetX)
				{
					const float dx = (static_cast<float>(centerX + offsetX) + 0.5f) / texelsPerUnit - x;
					const float dy = (static_cast<float>(centerY + offsetY) + 0.5f) / texelsPerUnit - y;

					// An ellipse with a slightly wavy outline
					const float alongAxis = (dx * axisX + dy * axisY) / aspect;
					const float acrossAxis = (dy * axisX - dx * axisY) * aspect;
					const float around = std::atan2(acrossAxis, alongAxis);
					const float outline = 1.0f + 0.07f * std::cos(3.0f * around + lobePhase) + 0.05f * std::cos(5.0f * around - 2.0f * lobePhase);
					const float distance = std::sqrt(alongAxis * alongAxis + acrossAxis * acrossAxis) / (radius * outline);
					const float value = brightness * (1.0f - light_beams::SmoothRamp(0.25f, 1.1f, distance));

					const int wrap = static_cast<int>(size);
					const int texelX = ((centerX + offsetX) % wrap + wrap) % wrap;
					const int texelY = ((centerY + offsetY) % wrap + wrap) % wrap;
					uint8& texel = pattern[static_cast<size_t>(texelY) * size + texelX];
					texel = std::max(texel, static_cast<uint8>(value * 255.0f + 0.5f));
				}
			}
		}

		return pattern;
	}
}
