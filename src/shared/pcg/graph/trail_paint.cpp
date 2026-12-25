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
		constexpr int64 kSwingNoise = 7;
		constexpr int64 kWidthNoise = 8;
		constexpr int64 kGapNoise = 9;
		constexpr int64 kCloseNoise = 10;
		constexpr int64 kCrossNoise = 11;
		constexpr int64 kShadeNoise = 12;
		constexpr int64 kFineShadeNoise = 13;
		constexpr int64 kReliefNoise = 14;
		constexpr int64 kPatchNoise = 15;
		constexpr int64 kBareNoise = 16;
		/// Per track (two channels each).
		constexpr int64 kTrackSwingNoise = 20;
		constexpr int64 kTrackWidthNoise = 22;

		/// Shortest wavelength (m) of any noise.
		constexpr float kMinWavelength = 0.5f;

		/// Largest length (m) of any setting.
		constexpr float kMaxLength = 200.0f;

		/// Wavelength (m) over which the tracks fade in and out.
		constexpr float kTrackLength = 14.0f;

		/// Share of the edge's wandering that comes from long, wide bays.
		constexpr float kWideBays = 0.35f;

		/// How far the edge gives way inwards, as a share of how far it wanders outwards. Feet widen a trail more than
		/// grass closes it, and bays on both sides must not cut it.
		constexpr float kInwards = 0.55f;

		/// Wavelength (m) of the thin cover beside the tracks.
		constexpr float kGrowthLength = 5.0f;

		/// Size (m) of the bare patches beside the trail, their share of the ground there and how far from the edge they reach.
		constexpr float kBareSize = 1.7f;
		constexpr float kBareShare = 0.3f;
		constexpr float kBareReach = 2.0f;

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

		float Noise(const TrailShape& shape, const int64 channel, const float x, const float z, const float wavelength, const uint32 octaves,
			const float persistence = 0.5f)
		{
			return FractalNoise(Hash(shape.seed, channel), x, z, 1.0f / std::max(kMinWavelength, wavelength), octaves, persistence);
		}

		/// Noise that uses its whole range: plain noise gathers around 0.
		float WideNoise(const TrailShape& shape, const int64 channel, const float x, const float z, const float wavelength, const uint32 octaves,
			const float persistence = 0.5f)
		{
			return Clamp(1.7f * Noise(shape, channel, x, z, wavelength, octaves, persistence), -1.0f, 1.0f);
		}

		/// Metres the middle of the trail lies beside the centre line. The same all across the trail.
		float Swing(const TrailShape& shape, const TrailPlace& place)
		{
			return shape.wander > 0.0f ? shape.wander * WideNoise(shape, kSwingNoise, place.footX, place.footZ, shape.wanderLength, 2) : 0.0f;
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
			{ "wander", &TrailShape::wander, "Largest distance (m) the whole trail swings beside its line", 20.0f },
			{ "wanderLength", &TrailShape::wanderLength, "Wavelength (m) of that swinging", 200.0f },
			{ "verge", &TrailShape::verge, "Strip (m) beside the trail repainted with the ground texture; covers older paint. 0 = the ground stays as it is", 50.0f },
			{ "falloff", &TrailShape::falloff, "Distance (m) over which that strip fades out", 20.0f },
			{ "trackOffset", &TrailShape::trackOffset, "Mean distance (m) of the two trodden tracks from the middle of the trail", 20.0f },
			{ "trackWidth", &TrailShape::trackWidth, "Width (m) of one track", 20.0f },
			{ "tracks", &TrailShape::tracks, "Strength (0..1) of the tracks; 0 = none", 1.0f },
			{ "variation", &TrailShape::variation, "How unevenly (0..1) the tracks run: own swing, width and gaps, and a footpath between them", 1.0f },
			{ "spots", &TrailShape::spots, "Share (0..1) of the trail covered by dry spots", 1.0f },
			{ "spotSize", &TrailShape::spotSize, "Size (m) of a dry spot", 100.0f },
			{ "islands", &TrailShape::islands, "Share (0..1) of the trail beside the tracks where the ground shows through", 1.0f },
			{ "islandSize", &TrailShape::islandSize, "Size (m) of such an island", 100.0f },
			{ "growth", &TrailShape::growth, "Strength (0..1) of the thin cover of the ground texture beside the tracks", 1.0f },
			{ "endFade", &TrailShape::endFade, "Distance (m) over which both ends fade out; 0 = round ends", 100.0f },
			{ "shade", &TrailShape::shade, "Largest share (0..1) the vertex colours darken or lighten the ground; 0 = leave them alone", 0.5f },
			{ "sink", &TrailShape::sink, "Depth (m) to which the trail is trodden into the ground", 5.0f },
			{ "bumps", &TrailShape::bumps, "Largest height (m) of the gentle bumps and dips along the trail", 5.0f },
			{ "bumpLength", &TrailShape::bumpLength, "Wavelength (m) of those bumps", 100.0f },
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
		length(shape.wander, defaults.wander);
		length(shape.wanderLength, defaults.wanderLength);
		length(shape.verge, defaults.verge);
		length(shape.falloff, defaults.falloff);
		length(shape.trackOffset, defaults.trackOffset);
		length(shape.trackWidth, defaults.trackWidth);
		length(shape.spotSize, defaults.spotSize);
		length(shape.islandSize, defaults.islandSize);
		length(shape.endFade, defaults.endFade);
		length(shape.sink, defaults.sink);
		length(shape.bumps, defaults.bumps);
		length(shape.bumpLength, defaults.bumpLength);
		share(shape.tracks, defaults.tracks);
		share(shape.variation, defaults.variation);
		share(shape.spots, defaults.spots);
		share(shape.islands, defaults.islands);
		share(shape.growth, defaults.growth);
		share(shape.shade, defaults.shade);

		// An edge that wanders farther in than the trail is wide would cut the trail.
		shape.wobble = std::min(shape.wobble, shape.width * 0.75f);
		return shape.width > 0.0f;
	}

	float TrailReach(const TrailShape& shape)
	{
		return shape.width + shape.wobble + shape.wander + shape.edge * 0.5f + shape.verge;
	}

	float TrailInside(const TrailShape& shape, const TrailPlace& place)
	{
		// Bays and tongues of every size, the smallest about a splat pixel wide.
		const float bays = Noise(shape, kWidthNoise, place.x, place.z, shape.wobbleLength * 3.0f, 1);
		const float edge = Noise(shape, kEdgeNoise, place.x, place.z, shape.wobbleLength, 4, 0.75f);
		const float wobble = shape.wobble * Clamp(1.8f * (kWideBays * bays + (1.0f - kWideBays) * edge), -kInwards, 1.0f);
		return shape.width + wobble - std::abs(place.side - Swing(shape, place));
	}

	float TrailCoverage(const TrailShape& shape, const TrailPlace& place)
	{
		const float across = Smooth(0.0f, shape.falloff, TrailReach(shape) - std::abs(place.side));
		const float along = shape.endFade > 0.0f ? Smooth(0.0f, shape.endFade, place.toEnd) : 1.0f;
		return across * along;
	}

	TrailTracks EvaluateTracks(const TrailShape& shape, const TrailPlace& place)
	{
		TrailTracks out;
		if (!(shape.tracks > 0.0f) || !(shape.trackWidth > 0.0f))
		{
			return out;
		}

		const float side = place.side - Swing(shape, place);
		const float uneven = shape.variation;
		const auto along = [&](const int64 channel, const float wavelength)
		{
			return WideNoise(shape, channel, place.footX, place.footZ, wavelength, 2);
		};
		const auto add = [&](const float middle, const float halfWidth, const float walked, const float worn)
		{
			const float across = 1.0f - Smooth(halfWidth * 0.5f, halfWidth * 1.5f, std::abs(side - middle));
			out.walked = std::max(out.walked, across * walked);
			out.worn = 1.0f - (1.0f - out.worn) * (1.0f - across * worn);
		};

		// The flanks of a track are ragged, not drawn with a ruler.
		const float ragged = uneven * shape.trackWidth * 0.5f * Noise(shape, kTrackNoise, place.x, place.z, 3.5f, 3, 0.7f);
		// Where the way gets narrow both tracks close up to one.
		const float close = 1.0f - 0.6f * uneven * Smooth(0.1f, 0.9f, along(kCloseNoise, 34.0f));
		// One track may be grown over, never both at the same place.
		const float gap = along(kGapNoise, kTrackLength * 1.4f);
		for (int64 i = 0; i < 2; ++i)
		{
			const float sign = i == 0 ? -1.0f : 1.0f;
			const float swing = 0.6f * uneven * shape.trackOffset * along(kTrackSwingNoise + i, 17.0f);
			const float halfWidth = shape.trackWidth * 0.5f * (1.0f + 0.5f * uneven * along(kTrackWidthNoise + i, 9.0f));
			const float open = 1.0f - uneven * Smooth(0.25f, 0.85f, sign * gap);
			add(sign * shape.trackOffset * close + swing + ragged, halfWidth, open, open);
		}
		if (uneven > 0.0f)
		{
			// A footpath that changes sides.
			add(1.7f * shape.trackOffset * along(kCrossNoise, 24.0f) - ragged, shape.trackWidth * 0.32f, uneven, 0.75f * uneven);
		}
		// Trodden ground is patchy: here loose earth lies on it, there it is bare.
		out.worn *= 1.0f - 0.55f * uneven * Smooth(-0.05f, 0.45f, Noise(shape, kPatchNoise, place.x, place.z, 4.0f, 3, 0.65f));
		return out;
	}

	TrailWeights EvaluateTrail(const TrailShape& shape, const float x, const float z, const TrailTracks& tracks, const float inside)
	{
		TrailWeights out;
		float body = Smooth(-shape.edge * 0.5f, shape.edge * 0.5f, inside);
		if (body < 1.0f && shape.variation > 0.0f && inside > -kBareReach)
		{
			// Somebody steps aside now and then: bare patches in the grass along the edge.
			const float bare = Blobs(shape, kBareNoise, x, z, kBareSize, kBareShare) * Smooth(-kBareReach, -kBareReach * 0.3f, inside);
			body = std::max(body, bare * Smooth(0.0f, 0.5f, shape.variation));
		}
		if (body <= 0.0f)
		{
			return out;
		}

		// The tracks are worn unevenly along the way.
		const float wear = 0.65f + 0.35f * Clamp(1.6f * Noise(shape, kWearNoise, x, z, kTrackLength * 0.5f, 3, 0.6f), -1.0f, 1.0f);

		// Grass grows where nobody walks. The tracks stay free of it even where they are painted faintly. An island keeps
		// away from the edge: grown together with a bay it would cut the trail.
		const float room = Smooth(shape.width * 0.25f, shape.width * 0.6f, inside);
		const float island = Blobs(shape, kIslandNoise, x, z, shape.islandSize, shape.islands) * kIslandGround * room;
		const float cover = shape.growth * Clamp(0.5f + 1.2f * Noise(shape, kGrowthNoise, x, z, kGrowthLength, 4, 0.7f), 0.0f, 1.0f);
		const float earth = body * (1.0f - std::max(island, cover) * (1.0f - tracks.walked));

		const float spot = Blobs(shape, kSpotNoise, x, z, shape.spotSize, shape.spots);
		const float worn = 1.0f - (1.0f - tracks.worn * shape.tracks * wear) * (1.0f - 0.6f * spot);

		out.worn = earth * worn;
		out.trail = earth - out.worn;
		out.ground = 1.0f - earth;
		return out;
	}

	std::array<float, 3> TrailShade(const TrailShape& shape, const float x, const float z, const float inside)
	{
		if (!(shape.shade > 0.0f))
		{
			return { 1.0f, 1.0f, 1.0f };
		}
		// Vertices lie metres apart, so only soft, wide changes: the trodden middle, and dry and damp ground.
		const float trodden = Smooth(-2.0f, shape.width * 0.6f, inside);
		const float patches = WideNoise(shape, kShadeNoise, x, z, 17.0f, 2);
		const float fine = Noise(shape, kFineShadeNoise, x, z, 7.0f, 1);
		const float light = shape.shade * Clamp(0.12f - 0.4f * trodden + 0.6f * patches + 0.35f * fine, -1.0f, 1.0f);
		// Damp earth is warmer, dry earth paler.
		return { 1.0f + light * 0.9f, 1.0f + light, 1.0f + light * (light < 0.0f ? 1.25f : 0.8f) };
	}

	float TrailRelief(const TrailShape& shape, const float x, const float z, const float inside)
	{
		// Wide flanks: a vertex every few metres cannot draw a steep one.
		const float hollow = Smooth(-0.5f, 2.5f, inside);
		if (hollow <= 0.0f || !(shape.sink > 0.0f || shape.bumps > 0.0f))
		{
			return 0.0f;
		}
		return hollow * (shape.bumps * WideNoise(shape, kReliefNoise, x, z, shape.bumpLength, 2) - shape.sink);
	}
}
