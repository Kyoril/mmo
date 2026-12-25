// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "trail_paint.h"

#include "pcg/pcg_random.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>

namespace mmo::pcg::graph
{
	namespace
	{
		constexpr int64 kEdgeNoise = 1;
		constexpr int64 kTrackNoise = 2;
		constexpr int64 kWearNoise = 3;
		constexpr int64 kSpotNoise = 4;
		constexpr int64 kIslandNoise = 5;
		constexpr int64 kGrowthNoise = 6;

		/// Shortest wavelength (m) of any noise.
		constexpr float kMinWavelength = 0.5f;

		/// Largest length (m) of any setting.
		constexpr float kMaxLength = 200.0f;

		/// The tracks wander sideways by this share of their width.
		constexpr float kTrackWander = 0.45f;

		/// Wavelength (m) over which the tracks wander and fade in and out.
		constexpr float kTrackLength = 14.0f;

		/// Wavelength (m) of the thin cover beside the tracks.
		constexpr float kGrowthLength = 5.0f;

		/// Largest share of the ground texture on an island: some earth always shows through.
		constexpr float kIslandGround = 0.8f;

		float Clamp(const float v, const float lo, const float hi)
		{
			return std::min(hi, std::max(lo, v));
		}

		/// 0 at `from`, 1 at `to` (which may be equal: a step).
		float Smooth(const float from, const float to, const float v)
		{
			if (!(to > from))
			{
				return v >= to ? 1.0f : 0.0f;
			}
			const float t = Clamp((v - from) / (to - from), 0.0f, 1.0f);
			return t * t * (3.0f - 2.0f * t);
		}

		float Noise(const TrailShape& shape, const int64 channel, const float x, const float z, const float wavelength, const uint32 octaves)
		{
			return FractalNoise(Hash(shape.seed, channel), x, z, 1.0f / std::max(kMinWavelength, wavelength), octaves, 0.5f);
		}

		/// Soft blobs of `size` metres that cover roughly `share` of the plane.
		float Blobs(const TrailShape& shape, const int64 channel, const float x, const float z, const float size, const float share)
		{
			if (share <= 0.0f)
			{
				return 0.0f;
			}
			// A blob is half a wave wide. The noise gathers around 0, so the threshold runs over the range it really uses.
			const float noise = Noise(shape, channel, x, z, size * 2.0f, 2);
			const float threshold = 0.62f - 1.24f * share;
			return Smooth(threshold - 0.12f, threshold + 0.12f, noise);
		}
	}

	const std::vector<TrailNumber>& TrailNumbers()
	{
		static const std::vector<TrailNumber> numbers = {
			{ "width", &TrailShape::width, "Mean half width (m) of the trodden ground, per side", 50.0f },
			{ "edge", &TrailShape::edge, "Distance (m) over which the ground blends into the trail", 20.0f },
			{ "wobble", &TrailShape::wobble, "Largest distance (m) the edge wanders in or out", 20.0f },
			{ "wobbleLength", &TrailShape::wobbleLength, "Wavelength (m) of that wandering", 100.0f },
			{ "verge", &TrailShape::verge, "Strip (m) beside the trail repainted with the ground texture; covers older paint", 50.0f },
			{ "falloff", &TrailShape::falloff, "Distance (m) over which that strip fades out", 20.0f },
			{ "trackOffset", &TrailShape::trackOffset, "Distance (m) of the two trodden tracks from the centre line", 20.0f },
			{ "trackWidth", &TrailShape::trackWidth, "Width (m) of one track", 20.0f },
			{ "tracks", &TrailShape::tracks, "Strength (0..1) of the tracks; 0 = none", 1.0f },
			{ "spots", &TrailShape::spots, "Share (0..1) of the trail covered by dry spots", 1.0f },
			{ "spotSize", &TrailShape::spotSize, "Size (m) of a dry spot", 100.0f },
			{ "islands", &TrailShape::islands, "Share (0..1) of the trail beside the tracks where the ground shows through", 1.0f },
			{ "islandSize", &TrailShape::islandSize, "Size (m) of such an island", 100.0f },
			{ "growth", &TrailShape::growth, "Strength (0..1) of the thin cover of the ground texture beside the tracks", 1.0f },
			{ "endFade", &TrailShape::endFade, "Distance (m) over which both ends fade out; 0 = round ends", 100.0f },
		};
		return numbers;
	}

	bool SanitizeTrailShape(TrailShape& shape)
	{
		const TrailShape defaults;
		const auto length = [](float& value, const float fallback)
		{
			value = std::isfinite(value) ? Clamp(value, 0.0f, kMaxLength) : fallback;
		};
		const auto share = [](float& value, const float fallback)
		{
			value = std::isfinite(value) ? Clamp(value, 0.0f, 1.0f) : fallback;
		};
		length(shape.width, defaults.width);
		length(shape.edge, defaults.edge);
		length(shape.wobble, defaults.wobble);
		length(shape.wobbleLength, defaults.wobbleLength);
		length(shape.verge, defaults.verge);
		length(shape.falloff, defaults.falloff);
		length(shape.trackOffset, defaults.trackOffset);
		length(shape.trackWidth, defaults.trackWidth);
		length(shape.spotSize, defaults.spotSize);
		length(shape.islandSize, defaults.islandSize);
		length(shape.endFade, defaults.endFade);
		share(shape.tracks, defaults.tracks);
		share(shape.spots, defaults.spots);
		share(shape.islands, defaults.islands);
		share(shape.growth, defaults.growth);

		// An edge that wanders farther in than the trail is wide would cut the trail.
		shape.wobble = std::min(shape.wobble, shape.width * 0.75f);
		return shape.width > 0.0f;
	}

	float TrailReach(const TrailShape& shape)
	{
		return shape.width + shape.wobble + shape.edge * 0.5f + shape.verge;
	}

	float TrailInside(const TrailShape& shape, const float x, const float z, const float distance)
	{
		return shape.width + shape.wobble * Noise(shape, kEdgeNoise, x, z, shape.wobbleLength, 3) - distance;
	}

	float TrailCoverage(const TrailShape& shape, const float distance, const float toEnd)
	{
		const float across = Smooth(0.0f, shape.falloff, TrailReach(shape) - distance);
		const float along = shape.endFade > 0.0f ? Smooth(0.0f, shape.endFade, toEnd) : 1.0f;
		return across * along;
	}

	float TrailTrack(const TrailShape& shape, const float x, const float z, const float distance)
	{
		if (!(shape.tracks > 0.0f) || !(shape.trackWidth > 0.0f))
		{
			return 0.0f;
		}
		// The track wanders a little beside the centre line.
		const float wander = shape.trackWidth * kTrackWander * Noise(shape, kTrackNoise, x, z, kTrackLength, 2);
		const float off = std::abs(distance - shape.trackOffset - wander);
		return 1.0f - Smooth(shape.trackWidth * 0.25f, shape.trackWidth * 0.75f, off);
	}

	TrailWeights EvaluateTrail(const TrailShape& shape, const float x, const float z, const float track, const float inside)
	{
		TrailWeights out;
		const float body = Smooth(-shape.edge * 0.5f, shape.edge * 0.5f, inside);
		if (body <= 0.0f)
		{
			return out;
		}

		// The tracks are worn unevenly along the way.
		const float wear = 0.65f + 0.35f * Clamp(1.6f * Noise(shape, kWearNoise, x, z, kTrackLength, 2), -1.0f, 1.0f);

		// Grass grows where nobody walks. The tracks stay free of it even where they are painted faintly.
		const float island = Blobs(shape, kIslandNoise, x, z, shape.islandSize, shape.islands) * kIslandGround;
		const float cover = shape.growth * Clamp(0.5f + 1.2f * Noise(shape, kGrowthNoise, x, z, kGrowthLength, 3), 0.0f, 1.0f);
		const float earth = body * (1.0f - std::max(island, cover) * (1.0f - track));

		const float spot = Blobs(shape, kSpotNoise, x, z, shape.spotSize, shape.spots);
		const float worn = 1.0f - (1.0f - track * shape.tracks * wear) * (1.0f - 0.6f * spot);

		out.worn = earth * worn;
		out.trail = earth - out.worn;
		out.ground = 1.0f - earth;
		return out;
	}
}
