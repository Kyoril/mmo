// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "river_network.h"

#include "node_util.h"

#include "pcg/pcg_random.h"
#include "math/quaternion.h"
#include "math/radian.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <tuple>

namespace mmo::pcg::graph
{
	namespace
	{
		/// Distance between the samples of a course (m).
		constexpr float kStep = 1.0f;

		/// Longest course that is solved at kStep; the step doubles beyond.
		constexpr float kMaxSamples = 60000.0f;

		/// Widest bank (m); deeper cuts get steeper banks.
		constexpr float kMaxBank = 40.0f;

		/// The ground beside the water rises at least this far above it, so the water's edge is the bank and not the
		/// edge of the watered quads.
		constexpr float kFreeboard = 0.35f;

		/// A line that climbs by more than this (m) is turned around.
		constexpr float kClimbTolerance = 0.5f;

		/// Steepest water surface (m per m) next to a junction whose level is given by the other river.
		constexpr float kRapidSlope = 0.07f;

		/// Where the ground itself falls faster than that all the way to the junction, the water may fall this many times as
		/// fast as the ground does on average. Otherwise the junction would pull a mountain brook into a gorge.
		constexpr float kSteepGroundGain = 1.3f;

		/// How a river rises from a lake or the sea it flows into: level for the margin, then this slope for the length (m).
		constexpr float kBackwaterMargin = 6.0f;
		constexpr float kBackwaterLength = 40.0f;
		constexpr float kBackwaterSlope = 0.05f;

		/// The widest bare shore, as a multiple of the template's shore width.
		constexpr float kWidestShore = 2.6f;
		/// Width (m) of the shore where the grass reaches the water: just enough to cover the waterline.
		constexpr float kLeastShore = 0.4f;

		/// A bend with a radius of 2.5 * this many half widths already counts as a full one for banks, current and scatter.
		constexpr float kBendGain = 1.8f;

		/// The bare shore on the inside of a sharp bend, as a multiple of the one along a straight stretch.
		constexpr float kInnerShore = 1.7f;

		/// Edge length of the cells mounds are looked up in.
		constexpr float kMoundCell = 8.0f;

		/// Edge length of the cells the scatter walks.
		constexpr float kScatterCell = 8.0f;

		constexpr uint64 kWanderSalt = 0x3a11d0c4f5e61b27ull;
		constexpr uint64 kRoughSalt = 0x91b7c2de4406a35full;
		constexpr uint64 kSiltSalt = 0x5d20fe8a7713c9e1ull;
		constexpr uint64 kEdgeSalt = 0xc6a4a7935bd1e995ull;
		constexpr uint64 kModuleSalt = 0x1f83d9abfb41bd6bull;
		constexpr uint64 kMoundSalt = 0x5be0cd19137e2179ull;
		constexpr uint64 kScatterSalt = 0x428a2f98d728ae22ull;
		constexpr uint64 kBankSalt = 0x3956c25bf348b538ull;
		constexpr uint64 kCurrentSalt = 0x59f111f1b605d019ull;
		constexpr uint64 kSectionSalt = 0x7137449123ef65cdull;

		float Saturate(const float v)
		{
			return std::min(1.0f, std::max(0.0f, v));
		}

		float Smooth01(float t)
		{
			t = Saturate(t);
			return t * t * (3.0f - 2.0f * t);
		}

		float Lerp(const float a, const float b, const float t)
		{
			return a + (b - a) * t;
		}

		/// Minimum with a rounded corner of radius k; never above the minimum and at most k / 4 below it.
		float SmoothMin(const float a, const float b, const float k)
		{
			const float lower = std::min(a, b);
			if (!(k > 1e-5f))
			{
				return lower;
			}
			const float h = std::max(k - std::abs(a - b), 0.0f);
			return lower - h * h / (4.0f * k);
		}

		/// Value noise spread evenly over 0..1 (its raw values crowd in the middle).
		float EvenNoise(const uint64 seed, const float x, const float z, const float size)
		{
			return Smooth01(0.5f + 0.85f * FractalNoise(seed, x, z, 1.0f / std::max(0.1f, size), 2, 0.45f));
		}

		/// EvenNoise with patches that are `stretch` times as long along (dirX, dirZ) as across it: the mean of the noise
		/// along that direction, spread evenly over 0..1 again.
		float PatchNoise(const uint64 seed, const float x, const float z, const float dirX, const float dirZ, const float size, const float stretch)
		{
			if (!(stretch > 1.05f))
			{
				return EvenNoise(seed, x, z, size);
			}
			constexpr int taps = 7;
			float sum = 0.0f;
			for (int i = 0; i < taps; ++i)
			{
				const float offset = (static_cast<float>(i) / static_cast<float>(taps - 1) - 0.5f) * size * stretch;
				sum += FractalNoise(seed, x + dirX * offset, z + dirZ * offset, 1.0f / std::max(0.1f, size), 2, 0.45f);
			}
			// Means vary less the longer they are.
			return Smooth01(0.5f + 0.85f * std::sqrt(0.55f + 0.75f * stretch) * sum / static_cast<float>(taps));
		}

		/// FNV-1a over a text, so keys depend on names and not on list positions.
		uint64 HashText(const String& text)
		{
			uint64 h = 0xcbf29ce484222325ull;
			for (const char c : text)
			{
				h ^= static_cast<uint8>(c);
				h *= 0x100000001b3ull;
			}
			return h;
		}

		uint64 CellKey(const int32 x, const int32 z)
		{
			return (static_cast<uint64>(static_cast<uint32>(x)) << 32) | static_cast<uint32>(z);
		}

		int32 CellOf(const float v, const float size)
		{
			return static_cast<int32>(std::floor(v / size));
		}

		/// What a course is like at one sample. Everything is interpolated between samples.
		struct Section
		{
			float surface = 0.0f;
			float width = 0.0f;
			float depth = 0.0f;
			float shape = 2.0f;
			float shift = 0.0f;
			float roughness = 0.0f;
			float roughnessSize = 9.0f;
			float dunes = 0.0f;
			float duneLength = 14.0f;
			float bar = 0.0f;
			float silt = 0.0f;
			float current = 0.6f;
			float bank = 1.0f;
			/// Signed bend, -1..1: positive turns left.
			float curve = 0.0f;
			/// 1 where the river has become part of a lake or the sea.
			float lake = 0.0f;
		};

		constexpr std::array<float Section::*, 15> kSectionFields{ &Section::surface, &Section::width, &Section::depth, &Section::shape,
			&Section::shift, &Section::roughness, &Section::roughnessSize, &Section::dunes, &Section::duneLength, &Section::bar,
			&Section::silt, &Section::current, &Section::bank, &Section::curve, &Section::lake };

		/// Averages a list over +-radius entries, twice; beyond the ends it goes on with the end values.
		void Blur(std::vector<float>& values, const int radius)
		{
			const int count = static_cast<int>(values.size());
			if (radius < 1 || count < 3)
			{
				return;
			}
			std::vector<float> source;
			for (int pass = 0; pass < 2; ++pass)
			{
				source = values;
				double sum = 0.0;
				const auto at = [&source, count](const int i) { return static_cast<double>(source[std::min(count - 1, std::max(0, i))]); };
				for (int k = -radius; k <= radius; ++k)
				{
					sum += at(k);
				}
				for (int i = 0; i < count; ++i)
				{
					values[i] = static_cast<float>(sum / (2 * radius + 1));
					sum += at(i + radius + 1) - at(i - radius);
				}
			}
		}

		/// Blur for the values around a closed line, whose last entry repeats the first.
		void BlurClosed(std::vector<float>& values, const int radius)
		{
			const int count = static_cast<int>(values.size()) - 1;
			if (radius < 1 || count < 3)
			{
				return;
			}
			const int margin = 2 * radius;
			std::vector<float> around;
			around.reserve(static_cast<size_t>(count + 2 * margin));
			for (int i = -margin; i < count + margin; ++i)
			{
				around.push_back(values[static_cast<size_t>(((i % count) + count) % count)]);
			}
			Blur(around, radius);
			for (int i = 0; i <= count; ++i)
			{
				values[static_cast<size_t>(i)] = around[static_cast<size_t>(margin + i % count)];
			}
		}

		/// Sets the distances of a line anew and returns its length.
		float Measure(std::vector<SplineSample>& line)
		{
			float length = 0.0f;
			for (size_t i = 0; i < line.size(); ++i)
			{
				if (i > 0)
				{
					length += std::hypot(line[i].x - line[i - 1].x, line[i].z - line[i - 1].z);
				}
				line[i].distance = length;
			}
			return length;
		}

		/// The point of a line at a distance and the direction there.
		SplineSample PointAt(const std::vector<SplineSample>& line, const float distance, float& dirX, float& dirZ)
		{
			const auto upper = std::lower_bound(line.begin(), line.end(), distance, [](const SplineSample& s, const float d) { return s.distance < d; });
			const size_t b = std::min(line.size() - 1, std::max<size_t>(1, static_cast<size_t>(upper - line.begin())));
			const SplineSample& p = line[b - 1];
			const SplineSample& q = line[b];
			const float length = q.distance - p.distance;
			const float t = length > 0.0f ? Saturate((distance - p.distance) / length) : 0.0f;
			dirX = length > 0.0f ? (q.x - p.x) / length : 0.0f;
			dirZ = length > 0.0f ? (q.z - p.z) / length : 1.0f;
			SplineSample s;
			s.x = Lerp(p.x, q.x, t);
			s.z = Lerp(p.z, q.z, t);
			s.width = Lerp(p.width, q.width, t);
			s.y = Lerp(p.y, q.y, t);
			s.distance = Lerp(p.distance, q.distance, t);
			return s;
		}

		/// Splits "a, b" into names.
		std::vector<String> SplitNames(const String& text)
		{
			return SplitList(text);
		}
	}

	/// A point relative to a course.
	struct RiverNetwork::Location
	{
		/// Distance downstream.
		float along = 0.0f;
		/// Distance from the centre line and the signed distance across it (positive = left of the flow).
		float distance = 0.0f;
		float across = 0.0f;
		/// Whether the point lies beyond an end of the line.
		bool beyond = false;
		/// Distance from the waterline: positive in the water.
		float inside = 0.0f;
		/// Direction of the flow.
		float dirX = 0.0f;
		float dirZ = 1.0f;
		Section section;
	};

	struct RiverNetwork::Course
	{
		/// Which other course an end lies on.
		struct Attachment
		{
			int32 target = -1;
		};

		/// One module laid along the course.
		struct Stretch
		{
			size_t module = 0;
			float start = 0.0f;
			float end = 0.0f;
			uint64 seed = 0;
		};

		struct Mound
		{
			float x = 0.0f;
			float z = 0.0f;
			float dirX = 0.0f;
			float dirZ = 1.0f;
			float radius = 1.0f;
			/// Share of the depth it rises.
			float share = 0.0f;
		};

		RiverCourseInput input;
		std::shared_ptr<const RiverTemplate> look;
		/// A lake: the line is its shore, closed (the last sample repeats the first), with the water on its right.
		bool isLake = false;
		/// The drawn line, sampled; from Solve on the final one (turned and led to the rivers it joins).
		std::vector<SplineSample> line;
		float length = 0.0f;
		Attachment start;
		Attachment end;
		bool reversed = false;
		/// Ends in water of the base terrain, and its level there.
		bool startWet = false;
		bool endWet = false;
		float startLevel = 0.0f;
		float endLevel = 0.0f;
		std::vector<Section> sections;
		std::vector<Stretch> stretches;
		/// Copies of the hand-built sections of the modules (null = none), by module.
		std::vector<std::shared_ptr<const SectionAsset>> pieces;
		std::vector<Mound> mounds;
		std::unordered_map<uint64, std::vector<uint32>> moundCells;
		PolylineIndex index;
		float maxWidth = 0.0f;
		WorldRect bounds;

		/// The sections interpolated at a distance.
		Section SectionAt(const size_t a, const size_t b, const float t) const
		{
			Section out;
			for (float Section::* const field : kSectionFields)
			{
				out.*field = Lerp(sections[a].*field, sections[b].*field, t);
			}
			return out;
		}

		/// Lakes: distance from the drawn shore, positive in the water, and the nearest place on it.
		bool ShoreDistance(const float x, const float z, NearestHit& hit, float& inside) const
		{
			if (x < bounds.minX || x > bounds.maxX || z < bounds.minZ || z > bounds.maxZ || !index.Nearest(x, z, hit))
			{
				return false;
			}
			// The side of the nearest segment; at a corner the one of both segments that meet there.
			const size_t last = line.size() - 1;
			const auto side = [&](const size_t a)
			{
				const float dx = line[a + 1].x - line[a].x;
				const float dz = line[a + 1].z - line[a].z;
				const float length = std::max(1e-6f, std::hypot(dx, dz));
				return ((x - line[a].x) * dz - (z - line[a].z) * dx) / length;
			};
			const size_t a = std::min<size_t>(hit.a, last - 1);
			float sum = side(a);
			if (hit.t <= 0.0f)
			{
				sum += side(a > 0 ? a - 1 : last - 1);
			}
			else if (hit.t >= 1.0f)
			{
				sum += side(a + 1 < last ? a + 1 : 0);
			}
			inside = sum > 0.0f ? hit.distance : -hit.distance;
			return true;
		}

		float SurfaceAt(const float along) const
		{
			const auto upper = std::lower_bound(line.begin(), line.end(), along, [](const SplineSample& s, const float d) { return s.distance < d; });
			const size_t b = std::min(line.size() - 1, std::max<size_t>(1, static_cast<size_t>(upper - line.begin())));
			const float span = line[b].distance - line[b - 1].distance;
			const float t = span > 0.0f ? Saturate((along - line[b - 1].distance) / span) : 0.0f;
			return Lerp(sections[b - 1].surface, sections[b].surface, t);
		}

		/// The stretch at a distance.
		const Stretch& StretchAt(const float along) const
		{
			const auto next = std::upper_bound(stretches.begin(), stretches.end(), along, [](const float d, const Stretch& s) { return d < s.start; });
			return next == stretches.begin() ? stretches.front() : *(next - 1);
		}

		/// Turns the course around.
		void Reverse()
		{
			std::reverse(line.begin(), line.end());
			std::swap(start, end);
			std::swap(startWet, endWet);
			std::swap(startLevel, endLevel);
			length = Measure(line);
			reversed = !reversed;
		}
	};

	RiverNetwork::RiverNetwork() = default;
	RiverNetwork::~RiverNetwork() = default;

	namespace
	{
		/// Leads the end of a line in a curve onto the centre line of the river it joins. `downstream` is the direction the
		/// curve bends to on that river: +1 = with its flow, -1 = against it (a fork leaves the way the water comes from).
		void LeadOnto(std::vector<SplineSample>& line, const std::vector<SplineSample>& target, const float along, const float gap, const float downstream)
		{
			float dirX = 0.0f;
			float dirZ = 0.0f;
			const float width = PointAt(target, along, dirX, dirZ).width;
			const SplineSample last = line.back();
			if (gap < 0.75f)
			{
				const SplineSample on = PointAt(target, along, dirX, dirZ);
				line.back().x = on.x;
				line.back().z = on.z;
				return;
			}

			const float aim = std::min(target.back().distance, std::max(0.0f, along + downstream * std::min(gap, 1.5f * width)));
			const SplineSample to = PointAt(target, aim, dirX, dirZ);
			const SplineSample& before = line[line.size() >= 4 ? line.size() - 4 : 0];
			float outX = last.x - before.x;
			float outZ = last.z - before.z;
			const float outLength = std::hypot(outX, outZ);
			const float chord = std::hypot(to.x - last.x, to.z - last.z);
			if (!(outLength > 0.0f) || !(chord > 0.0f))
			{
				return;
			}
			outX *= chord / outLength;
			outZ *= chord / outLength;
			const float inX = dirX * downstream * chord;
			const float inZ = dirZ * downstream * chord;
			const int pieces = std::max(2, static_cast<int>(std::ceil(chord * 1.2f / kStep)));
			for (int i = 1; i <= pieces; ++i)
			{
				const float t = static_cast<float>(i) / static_cast<float>(pieces);
				const float t2 = t * t;
				const float t3 = t2 * t;
				SplineSample s = last;
				const float h00 = 2.0f * t3 - 3.0f * t2 + 1.0f;
				const float h10 = t3 - 2.0f * t2 + t;
				const float h01 = -2.0f * t3 + 3.0f * t2;
				const float h11 = t3 - t2;
				s.x = h00 * last.x + h10 * outX + h01 * to.x + h11 * inX;
				s.z = h00 * last.z + h10 * outZ + h01 * to.z + h11 * inZ;
				line.push_back(s);
			}
		}

		/// Distance of a point from a line and the distance along it.
		float NearestOn(const std::vector<SplineSample>& line, const float x, const float z, float& along)
		{
			float best = std::numeric_limits<float>::max();
			for (size_t i = 0; i + 1 < line.size(); ++i)
			{
				const SplineSample& a = line[i];
				const SplineSample& b = line[i + 1];
				const float dx = b.x - a.x;
				const float dz = b.z - a.z;
				const float square = dx * dx + dz * dz;
				const float t = square > 0.0f ? Saturate(((x - a.x) * dx + (z - a.z) * dz) / square) : 0.0f;
				const float d = std::hypot(x - (a.x + dx * t), z - (a.z + dz * t));
				if (d < best)
				{
					best = d;
					along = Lerp(a.distance, b.distance, t);
				}
			}
			return best;
		}
	}

	bool RiverNetwork::Prepare(const std::vector<RiverCourseInput>& courses, const RiverNetworkSettings& settings,
		const std::function<float(float, float)>& ground, const RiverBaseWaterFunction& water,
		const std::function<const SectionAsset*(const String& path, String& error)>& sections,
		std::vector<String>& warnings, String& error)
	{
		m_courses.clear();
		m_settings = settings;
		m_settings.waterMargin = std::max(3.0f, settings.waterMargin);
		m_settings.snap = std::max(0.0f, settings.snap);
		m_water = water;
		m_bounds = WorldRect{ 0.0f, 0.0f, 0.0f, 0.0f };
		m_waterMaterial.clear();

		// The water a river may flow into: that of the base terrain and the lakes of this network.
		std::vector<const Course*> lakes;
		const auto baseWater = [&water, &lakes](const float x, const float z)
		{
			RiverBaseWater found = water ? water(x, z) : RiverBaseWater();
			for (size_t i = 0; i < lakes.size() && !found.wet; ++i)
			{
				NearestHit hit;
				float inside = 0.0f;
				if (lakes[i]->ShoreDistance(x, z, hit, inside) && inside > 0.0f)
				{
					found.wet = true;
					found.level = lakes[i]->startLevel;
					found.tileType = 1;
				}
			}
			return found;
		};

		// The drawn lines, and one copy of every template and section asset in use.
		std::map<const RiverTemplate*, std::shared_ptr<const RiverTemplate>> looks;
		std::map<String, std::shared_ptr<const SectionAsset>> pieces;
		// Lakes first, so the rivers find them; the courses stay in the order of the input.
		std::vector<size_t> inputs;
		for (const bool closed : { true, false })
		{
			for (size_t i = 0; i < courses.size(); ++i)
			{
				if (courses[i].spline.closed == closed)
				{
					inputs.push_back(i);
				}
			}
		}
		std::vector<std::unique_ptr<Course>> byInput(courses.size());
		for (const size_t inputIndex : inputs)
		{
			const RiverCourseInput& input = courses[inputIndex];
			if (input.look == nullptr || input.look->modules.empty())
			{
				warnings.push_back(input.label + ": skipped, its template has no modules.");
				continue;
			}
			if (!(input.width > 0.0f) || !std::isfinite(input.width) || !(input.depth > 0.0f) || !std::isfinite(input.depth))
			{
				warnings.push_back(input.label + ": skipped, its width or depth is not positive.");
				continue;
			}

			PathSpline spline = input.spline;
			for (SplinePoint& point : spline.points)
			{
				point.width = point.width > 0.0f ? point.width : input.width;
			}
			const SampledPath path(spline, EvaluationStep(spline, 0.5f));
			const float length = path.GetLength();
			if (spline.points.size() < (spline.closed ? 3u : 2u) || !(length > (spline.closed ? 12.0f : 2.0f) * kStep))
			{
				warnings.push_back(input.label + ": skipped, its line is too short.");
				continue;
			}

			auto course = std::make_unique<Course>();
			course->input = input;
			course->input.spline = PathSpline();
			std::shared_ptr<const RiverTemplate>& look = looks[input.look];
			if (!look)
			{
				look = std::make_shared<const RiverTemplate>(*input.look);
			}
			course->look = look;
			course->input.look = look.get();
			course->isLake = spline.closed;

			course->pieces.resize(look->modules.size());
			for (size_t m = 0; m < look->modules.size(); ++m)
			{
				const String& name = look->modules[m].section;
				if (name.empty())
				{
					continue;
				}
				std::shared_ptr<const SectionAsset>& piece = pieces[name];
				if (!piece)
				{
					String reason;
					const SectionAsset* asset = sections ? sections(name, reason) : nullptr;
					if (asset == nullptr)
					{
						m_courses.clear();
						error = input.label + ": section asset '" + name + "' of module '" + look->modules[m].name + "' is not available"
							+ (reason.empty() ? "." : ": " + reason);
						return false;
					}
					piece = std::make_shared<const SectionAsset>(*asset);
				}
				course->pieces[m] = piece;
			}

			float step = kStep;
			while (length / step > kMaxSamples)
			{
				step *= 2.0f;
			}
			const size_t count = std::max<size_t>(2, static_cast<size_t>(std::lround(length / step)) + 1);
			for (size_t i = 0; i < count; ++i)
			{
				course->line.push_back(path.SampleAtDistance(length * static_cast<float>(i) / static_cast<float>(count - 1)));
			}
			course->length = Measure(course->line);
			if (course->isLake)
			{
				PrepareLake(*course, ground, baseWater);
				if (!course->input.keepGround)
				{
					lakes.push_back(course.get());
				}
				if (m_waterMaterial.empty())
				{
					m_waterMaterial = look->waterMaterial;
				}
				byInput[inputIndex] = std::move(course);
				continue;
			}

			const RiverBaseWater first = baseWater(course->line.front().x, course->line.front().z);
			const RiverBaseWater last = baseWater(course->line.back().x, course->line.back().z);
			course->startWet = first.wet;
			course->startLevel = first.level;
			course->endWet = last.wet;
			course->endLevel = last.level;
			if (m_waterMaterial.empty())
			{
				m_waterMaterial = look->waterMaterial;
			}
			byInput[inputIndex] = std::move(course);
		}
		for (std::unique_ptr<Course>& course : byInput)
		{
			if (course)
			{
				m_courses.push_back(std::move(course));
			}
		}
		if (m_courses.empty())
		{
			return true;
		}
		const int32 count = static_cast<int32>(m_courses.size());

		// Which ends lie on which river. Where two ends meet, the narrower river joins the wider one (then the shorter one,
		// then the later one).
		const auto ranksAbove = [this](const int32 a, const int32 b)
		{
			const Course& p = *m_courses[a];
			const Course& q = *m_courses[b];
			return std::make_tuple(-p.input.width, -p.length, a) < std::make_tuple(-q.input.width, -q.length, b);
		};
		for (int32 i = 0; i < count; ++i)
		{
			Course& course = *m_courses[i];
			for (int side = 0; side < 2 && !course.isLake; ++side)
			{
				const SplineSample& tip = side == 0 ? course.line.front() : course.line.back();
				float best = std::numeric_limits<float>::max();
				for (int32 j = 0; j < count; ++j)
				{
					if (j == i || m_courses[j]->isLake)
					{
						continue;
					}
					const Course& other = *m_courses[j];
					float along = 0.0f;
					const float distance = NearestOn(other.line, tip.x, tip.z, along);
					float dirX = 0.0f;
					float dirZ = 0.0f;
					const float beyond = distance - PointAt(other.line, along, dirX, dirZ).width;
					const bool atTheirEnd = along < 0.5f || along > other.length - 0.5f;
					if (beyond > m_settings.snap || beyond >= best || (atTheirEnd && !ranksAbove(j, i)))
					{
						continue;
					}
					best = beyond;
					(side == 0 ? course.start : course.end).target = j;
				}
			}
		}

		// Main rivers first. A circle (a river that hangs on itself through others) is cut at the end that closes it.
		std::vector<int32> order;
		std::vector<uint8> state(static_cast<size_t>(count), 0);
		const std::function<void(int32)> visit = [&](const int32 i)
		{
			state[i] = 1;
			for (Course::Attachment* attachment : { &m_courses[i]->start, &m_courses[i]->end })
			{
				if (attachment->target < 0)
				{
					continue;
				}
				if (state[attachment->target] == 1)
				{
					warnings.push_back(m_courses[i]->input.label + ": it and " + m_courses[attachment->target]->input.label
						+ " hang on each other; one junction was left out.");
					attachment->target = -1;
				}
				else if (state[attachment->target] == 0)
				{
					visit(attachment->target);
				}
			}
			state[i] = 2;
			order.push_back(i);
		};
		for (int32 i = 0; i < count; ++i)
		{
			if (state[i] == 0)
			{
				visit(i);
			}
		}

		for (const int32 i : order)
		{
			Course& course = *m_courses[i];
			const RiverTemplate& look = *course.look;
			const float offset = course.input.surfaceOffset;

			// Water level the ground would give at a sample: the lowest of the line and the ground across the river.
			const auto naturalLevel = [&](const std::vector<SplineSample>& line, const size_t at)
			{
				const SplineSample& s = line[at];
				const SplineSample& a = line[at > 0 ? at - 1 : 0];
				const SplineSample& b = line[std::min(line.size() - 1, at + 1)];
				const RiverBaseWater lake = baseWater(s.x, s.z);
				if (lake.wet)
				{
					return lake.level;
				}
				const float length = std::hypot(b.x - a.x, b.z - a.z);
				const float nx = length > 0.0f ? -(b.z - a.z) / length * s.width : 0.0f;
				const float nz = length > 0.0f ? (b.x - a.x) / length * s.width : 0.0f;
				const float lowest = std::min({ s.y, ground(s.x, s.z), ground(s.x + nx, s.z + nz), ground(s.x - nx, s.z - nz) });
				return lowest + offset;
			};

			// Which way the water runs.
			float startAlong = 0.0f;
			float endAlong = 0.0f;
			float startGap = 0.0f;
			float endGap = 0.0f;
			const auto findTargets = [&]()
			{
				if (course.start.target >= 0)
				{
					startGap = NearestOn(m_courses[course.start.target]->line, course.line.front().x, course.line.front().z, startAlong);
				}
				if (course.end.target >= 0)
				{
					endGap = NearestOn(m_courses[course.end.target]->line, course.line.back().x, course.line.back().z, endAlong);
				}
			};
			const bool lake = course.isLake;
			findTargets();
			const bool forks = course.start.target >= 0;
			const bool joins = course.end.target >= 0;
			const float first = forks ? m_courses[course.start.target]->SurfaceAt(startAlong) : naturalLevel(course.line, 0);
			const float last = joins ? m_courses[course.end.target]->SurfaceAt(endAlong) : naturalLevel(course.line, course.line.size() - 1);
			const bool climbs = lake ? false : forks && joins
				? (course.start.target == course.end.target ? startAlong > endAlong : last > first + 0.02f)
				: last > first + kClimbTolerance;
			if (climbs)
			{
				course.Reverse();
				findTargets();
			}

			// Lead the ends onto the rivers they meet.
			if (course.end.target >= 0)
			{
				LeadOnto(course.line, m_courses[course.end.target]->line, endAlong, endGap, 1.0f);
			}
			if (course.start.target >= 0)
			{
				std::reverse(course.line.begin(), course.line.end());
				LeadOnto(course.line, m_courses[course.start.target]->line, startAlong, startGap, -1.0f);
				std::reverse(course.line.begin(), course.line.end());
			}
			course.length = Measure(course.line);
			std::vector<SplineSample>& line = course.line;
			const size_t samples = line.size();
			const float length = course.length;
			course.sections.assign(samples, Section());

			// Bends: the turn over 5 m each way, measured against the width.
			std::vector<float> curve(samples, 0.0f);
			for (size_t k = 0; k < samples && !lake; ++k)
			{
				const size_t a = k >= 5 ? k - 5 : 0;
				const size_t b = std::min(samples - 1, k + 5);
				if (a == k || b == k)
				{
					continue;
				}
				const float ax = line[k].x - line[a].x;
				const float az = line[k].z - line[a].z;
				const float bx = line[b].x - line[k].x;
				const float bz = line[b].z - line[k].z;
				const float turn = std::atan2(ax * bz - az * bx, ax * bx + az * bz);
				const float run = 0.5f * (line[b].distance - line[a].distance);
				curve[k] = run > 0.0f ? std::max(-1.0f, std::min(1.0f, turn / run * line[k].width * 2.5f)) : 0.0f;
			}
			Blur(curve, 5);

			// Modules, from the source down.
			std::vector<std::pair<float, float>> junctions; // place and reach
			if (course.start.target >= 0)
			{
				junctions.emplace_back(0.0f, m_courses[course.start.target]->input.width + course.input.width);
			}
			if (course.end.target >= 0)
			{
				junctions.emplace_back(length, m_courses[course.end.target]->input.width + course.input.width);
			}
			for (int32 j = 0; j < count; ++j)
			{
				const Course& other = *m_courses[j];
				for (const auto& [target, tip] : { std::make_pair(other.start.target, &other.line.front()), std::make_pair(other.end.target, &other.line.back()) })
				{
					if (target == i)
					{
						float along = 0.0f;
						NearestOn(line, tip->x, tip->z, along);
						junctions.emplace_back(along, course.input.width + other.input.width);
					}
				}
			}
			const bool springs = !lake && course.start.target < 0 && !course.startWet;
			const uint64 courseSeed = course.input.seed;
			std::vector<size_t> sequence;
			for (const String& name : SplitNames(course.input.sequence))
			{
				size_t found = look.modules.size();
				for (size_t m = 0; m < look.modules.size(); ++m)
				{
					found = look.modules[m].name == name ? m : found;
				}
				if (found == look.modules.size())
				{
					warnings.push_back(course.input.label + ": its template has no module '" + name + "'.");
					continue;
				}
				sequence.push_back(found);
			}
			{
				float at = 0.0f;
				size_t previous = look.modules.size();
				for (uint32 n = 0; at < length; ++n)
				{
					size_t chosen = 0;
					if (!sequence.empty())
					{
						chosen = sequence[n % sequence.size()];
					}
					else
					{
						// What kind of place the next stretch starts in.
						const float probe = std::min(length, at + 14.0f);
						const size_t sample = std::min(samples - 1, static_cast<size_t>(probe / length * static_cast<float>(samples - 1)));
						uint8 place = std::abs(curve[sample]) > 0.22f ? river_place::Bend : river_place::Straight;
						if (springs && at <= 0.0f)
						{
							place |= river_place::Source;
						}
						if (!lake && course.end.target < 0 && length - probe < 30.0f)
						{
							place |= river_place::Mouth;
						}
						for (const auto& [junction, reach] : junctions)
						{
							if (std::abs(junction - probe) < reach + 10.0f)
							{
								place |= river_place::Junction;
							}
						}

						// A module made for a special place wins over the ones that go everywhere there.
						constexpr uint8 special = river_place::Source | river_place::Mouth | river_place::Junction;
						std::vector<float> weights(look.modules.size(), 0.0f);
						float total = 0.0f;
						for (int round = 0; round < 4 && !(total > 0.0f); ++round)
						{
							for (size_t m = 0; m < look.modules.size(); ++m)
							{
								const RiverModule& module = look.modules[m];
								const bool fits = module.places == river_place::Any || (module.places & place) != 0;
								const bool isSpecial = (module.places & place & special) != 0;
								// Rounds: special ones; then all but the last one again; then all that fit; then any.
								const bool take = round == 0 ? isSpecial && m != previous : (round == 1 ? fits && m != previous : (round == 2 ? fits : true));
								weights[m] = take ? std::max(0.0f, module.weight) : 0.0f;
								total += weights[m];
							}
						}
						float pick = HashToUnit(Hash(courseSeed, n, 0, kModuleSalt)) * total;
						for (size_t m = 0; m < weights.size(); ++m)
						{
							if (weights[m] > 0.0f)
							{
								chosen = m;
								if (pick < weights[m])
								{
									break;
								}
								pick -= weights[m];
							}
						}
					}

					const RiverModule& module = look.modules[chosen];
					Course::Stretch stretch;
					stretch.module = chosen;
					stretch.seed = Hash(courseSeed, n, 1, kModuleSalt);
					stretch.start = at;
					stretch.end = at + std::max(4.0f, HashRange(Hash(courseSeed, n, 2, kModuleSalt), module.length.min, module.length.max));
					// No stub at the end.
					if (length - stretch.end < 0.6f * module.length.min)
					{
						stretch.end = length;
					}
					course.stretches.push_back(stretch);
					at = stretch.end;
					previous = chosen;
				}
			}

			// The sections: module values, blended along the river, times what the river itself does.
			{
				size_t s = 0;
				for (size_t k = 0; k < samples; ++k)
				{
					while (s + 1 < course.stretches.size() && line[k].distance >= course.stretches[s].end)
					{
						++s;
					}
					const Course::Stretch& stretch = course.stretches[s];
					const RiverModule& module = look.modules[stretch.module];
					Section& section = course.sections[k];
					section.width = module.width;
					section.depth = module.depth;
					section.shape = module.shape;
					section.shift = lake ? 0.0f : (HashToUnit(Hash(stretch.seed, 7)) < 0.5f ? -1.0f : 1.0f) * module.shift;
					section.roughness = module.roughness;
					section.roughnessSize = module.roughnessSize;
					section.dunes = module.dunes;
					section.duneLength = module.duneLength;
					section.bar = lake ? 0.0f : module.bar;
					section.silt = module.silt;
					section.current = module.current;
					section.bank = module.bank;
				}
				const float spacing = length / static_cast<float>(samples - 1);
				const int radius = static_cast<int>(std::lround(0.5f * look.blend / spacing));
				std::vector<float> values(samples);
				for (float Section::* const field : kSectionFields)
				{
					for (size_t k = 0; k < samples; ++k)
					{
						values[k] = course.sections[k].*field;
					}
					lake ? BlurClosed(values, radius) : Blur(values, radius);
					for (size_t k = 0; k < samples; ++k)
					{
						course.sections[k].*field = values[k];
					}
				}
			}
			const float springLength = std::min(0.35f * length, 7.0f * course.input.width);
			course.maxWidth = 0.0f;
			for (size_t k = 0; k < samples; ++k)
			{
				Section& section = course.sections[k];
				const float along = line[k].distance;
				float taper = 1.0f;
				if (springs)
				{
					taper = Lerp(look.source, 1.0f, Smooth01(along / springLength));
				}
				section.width *= line[k].width * taper;
				section.depth *= course.input.depth * Lerp(0.4f, 1.0f, taper);
				section.curve = curve[k];
				// The deepest line swings to the outside of a bend; at the ends it is back in the middle.
				const float ends = Smooth01(std::min(along, length - along) / std::max(1.0f, 1.5f * section.width));
				section.shift = std::max(-0.7f, std::min(0.7f, section.shift - curve[k] * look.bendShift)) * ends;
				course.maxWidth = std::max(course.maxWidth, section.width);
			}

			// Where the river has reached a lake or the sea, it dissolves over 20 m.
			std::vector<uint8> wet(samples, 0);
			for (size_t k = 0; k < samples; ++k)
			{
				wet[k] = baseWater(line[k].x, line[k].z).wet ? 1 : 0;
			}
			if (!lake && course.end.target < 0 && course.endWet)
			{
				size_t k = samples;
				while (k > 0 && wet[k - 1])
				{
					--k;
				}
				for (size_t n = k; n < samples; ++n)
				{
					course.sections[n].lake = std::max(course.sections[n].lake, Smooth01((line[n].distance - line[k].distance) / 20.0f));
				}
			}
			if (!lake && course.start.target < 0 && course.startWet)
			{
				size_t k = 0;
				while (k + 1 < samples && wet[k + 1])
				{
					++k;
				}
				for (size_t n = 0; n <= k; ++n)
				{
					course.sections[n].lake = std::max(course.sections[n].lake, Smooth01((line[k].distance - line[n].distance) / 20.0f));
				}
			}

			// The water surface: never climbing, and at the level of the river or lake it meets.
			if (lake)
			{
				for (Section& section : course.sections)
				{
					section.surface = course.startLevel;
				}
			}
			else
			{
				const float from = course.start.target >= 0 ? m_courses[course.start.target]->SurfaceAt([&]()
				{
					float along = 0.0f;
					NearestOn(m_courses[course.start.target]->line, line.front().x, line.front().z, along);
					return along;
				}()) : 0.0f;
				const float to = course.end.target >= 0 ? m_courses[course.end.target]->SurfaceAt([&]()
				{
					float along = 0.0f;
					NearestOn(m_courses[course.end.target]->line, line.back().x, line.back().z, along);
					return along;
				}()) : course.endLevel;
				const bool fixedStart = course.start.target >= 0;
				const bool fixedEnd = course.end.target >= 0 || course.endWet;

				// A lake or the sea backs the river up: its level reaches as far inland as the terrain tiles that hold
				// some of its water. A tile has one water type, so a river standing higher there would turn a square of
				// the sea into river water. From there on the river rises gently.
				const bool backedUp = course.end.target < 0 && course.endWet;
				float levelFrom = length;
				if (backedUp)
				{
					for (size_t k = samples; k > 0; --k)
					{
						const float reach = course.sections[k - 1].width + m_settings.waterMargin;
						float dirX = 0.0f;
						float dirZ = 0.0f;
						const SplineSample s = PointAt(line, line[k - 1].distance, dirX, dirZ);
						const bool shared = baseWater(s.x, s.z).tileType != 0 ||
							baseWater(s.x - dirZ * reach, s.z + dirX * reach).tileType != 0 ||
							baseWater(s.x + dirZ * reach, s.z - dirX * reach).tileType != 0;
						if (!shared)
						{
							break;
						}
						levelFrom = line[k - 1].distance;
					}
					levelFrom = std::max(0.0f, levelFrom - kBackwaterMargin);
				}
				// The slope the junctions allow, see kRapidSlope and kSteepGroundGain.
				const float groundTop = fixedStart ? from : naturalLevel(line, 0);
				const float groundFoot = fixedEnd ? to : naturalLevel(line, samples - 1);
				const float rapidSlope = std::max(kRapidSlope, kSteepGroundGain * (groundTop - groundFoot) / std::max(1.0f, length));

				const auto highestBefore = [&](const float distance)
				{
					const float rest = std::max(0.0f, levelFrom - distance);
					const float gentle = backedUp ? std::min(rest, kBackwaterLength) : 0.0f;
					return kBackwaterSlope * gentle + rapidSlope * (rest - gentle);
				};
				std::vector<float> surface(samples);
				float climb = 0.0f;
				for (size_t k = 0; k < samples; ++k)
				{
					const float natural = naturalLevel(line, k);
					climb = k > 0 ? std::max(climb, natural - surface[k - 1]) : 0.0f;
					surface[k] = k > 0 ? std::min(surface[k - 1], natural) : (fixedStart ? std::min(natural, from) : natural);
				}
				const auto pin = [&]()
				{
					for (size_t k = 0; k < samples; ++k)
					{
						if (fixedStart)
						{
							surface[k] = std::min(from, std::max(surface[k], from - rapidSlope * line[k].distance));
						}
						if (fixedEnd)
						{
							surface[k] = std::min(std::max(surface[k], to), to + highestBefore(line[k].distance));
						}
						if (k > 0)
						{
							surface[k] = std::min(surface[k], surface[k - 1]);
						}
					}
				};
				pin();
				Blur(surface, 4);
				pin();
				if (fixedStart && fixedEnd && to > from + 0.05f)
				{
					warnings.push_back(course.input.label + ": the river it flows into stands higher than the one it leaves; its water cannot run.");
				}
				if (climb > 6.0f)
				{
					warnings.push_back(course.input.label + ": the ground climbs " + std::to_string(static_cast<int>(std::lround(climb)))
						+ " m above the water; the river cuts a gorge there.");
				}
				for (size_t k = 0; k < samples; ++k)
				{
					course.sections[k].surface = surface[k];
				}

				// The mouth opens like a funnel from there to the shore. This moves the shore back to where the type of
				// the water changes, instead of leaving a stretch of sea between two river banks.
				if (backedUp && look.mouthFlare > 0.0f)
				{
					size_t shore = samples;
					while (shore > 0 && wet[shore - 1])
					{
						--shore;
					}
					const float shoreAt = shore < samples ? line[shore].distance : length;
					for (size_t k = 0; k < samples; ++k)
					{
						Section& section = course.sections[k];
						section.width *= 1.0f + look.mouthFlare * Smooth01((line[k].distance - levelFrom) / std::max(1.0f, shoreAt - levelFrom));
						course.maxWidth = std::max(course.maxWidth, section.width);
					}
				}
			}
			if (course.end.target < 0 && !course.endWet)
			{
				warnings.push_back(course.input.label + ": it ends on dry ground, in a pool. Lead it to a lake, the sea or another river.");
			}

			// Mounds.
			for (const Course::Stretch& stretch : course.stretches)
			{
				const RiverModule& module = look.modules[stretch.module];
				const float expected = (stretch.end - stretch.start) * 0.01f * module.mounds;
				const uint32 number = static_cast<uint32>(expected + HashToUnit(Hash(stretch.seed, 0, 0, kMoundSalt)));
				for (uint32 n = 0; n < number; ++n)
				{
					const auto roll = [&stretch, n](const int64 what, const float lo, const float hi)
					{
						return HashRange(Hash(stretch.seed, n + 1, what, kMoundSalt), lo, hi);
					};
					Course::Mound mound;
					const float along = roll(1, stretch.start, stretch.end);
					const SplineSample s = PointAt(line, along, mound.dirX, mound.dirZ);
					const float width = s.width * module.width;
					// In a lake towards its middle, a little way past the slope of the shore.
					const float across = lake ? -roll(2, 0.35f, 1.7f) * width : roll(2, -0.6f, 0.6f) * width;
					mound.x = s.x - mound.dirZ * across;
					mound.z = s.z + mound.dirX * across;
					mound.radius = std::min(roll(3, module.moundRadius.min, module.moundRadius.max), std::max(1.5f, 0.6f * width));
					mound.share = roll(4, module.moundHeight.min, module.moundHeight.max);
					const uint32 index = static_cast<uint32>(course.mounds.size());
					const float reach = mound.radius * 1.5f;
					for (int32 cz = CellOf(mound.z - reach, kMoundCell); cz <= CellOf(mound.z + reach, kMoundCell); ++cz)
					{
						for (int32 cx = CellOf(mound.x - reach, kMoundCell); cx <= CellOf(mound.x + reach, kMoundCell); ++cx)
						{
							course.moundCells[CellKey(cx, cz)].push_back(index);
						}
					}
					course.mounds.push_back(mound);
				}
			}

			if (lake)
			{
				// PrepareLake has built the index and the bounds.
				continue;
			}
			const float reach = course.maxWidth + look.wander + std::max(kMaxBank, m_settings.waterMargin + look.bankWidth + 1.0f);
			course.index.Build(line, false, reach);
			course.bounds = WorldRect{ line.front().x, line.front().z, line.front().x, line.front().z };
			for (const SplineSample& s : line)
			{
				course.bounds.minX = std::min(course.bounds.minX, s.x - reach);
				course.bounds.minZ = std::min(course.bounds.minZ, s.z - reach);
				course.bounds.maxX = std::max(course.bounds.maxX, s.x + reach);
				course.bounds.maxZ = std::max(course.bounds.maxZ, s.z + reach);
			}
		}

		m_bounds = m_courses.front()->bounds;
		for (const auto& course : m_courses)
		{
			m_bounds.minX = std::min(m_bounds.minX, course->bounds.minX);
			m_bounds.minZ = std::min(m_bounds.minZ, course->bounds.minZ);
			m_bounds.maxX = std::max(m_bounds.maxX, course->bounds.maxX);
			m_bounds.maxZ = std::max(m_bounds.maxZ, course->bounds.maxZ);
		}
		return true;
	}

	void RiverNetwork::PrepareLake(Course& lake, const std::function<float(float, float)>& ground, const RiverBaseWaterFunction& water) const
	{
		// The water lies on the right of the line. For x to the right and z downwards that is a positive area.
		double area = 0.0;
		for (size_t i = 0; i < lake.line.size(); ++i)
		{
			const SplineSample& a = lake.line[i];
			const SplineSample& b = lake.line[(i + 1) % lake.line.size()];
			area += static_cast<double>(a.x) * b.z - static_cast<double>(b.x) * a.z;
		}
		if (area > 0.0)
		{
			std::reverse(lake.line.begin(), lake.line.end());
		}
		lake.length = Measure(lake.line);

		lake.bounds = WorldRect{ lake.line.front().x, lake.line.front().z, lake.line.front().x, lake.line.front().z };
		for (const SplineSample& s : lake.line)
		{
			lake.bounds.minX = std::min(lake.bounds.minX, s.x);
			lake.bounds.minZ = std::min(lake.bounds.minZ, s.z);
			lake.bounds.maxX = std::max(lake.bounds.maxX, s.x);
			lake.bounds.maxZ = std::max(lake.bounds.maxZ, s.z);
		}
		// Every point of the lake finds its shore: none is further from it than half the lake's shorter side.
		const float inner = 0.5f * std::min(lake.bounds.maxX - lake.bounds.minX, lake.bounds.maxZ - lake.bounds.minZ) + 1.0f;
		const float reach = lake.look->wander + std::max({ inner, kMaxBank, m_settings.waterMargin + lake.look->bankWidth + 1.0f });
		lake.index.Build(lake.line, false, reach);
		lake.bounds.minX -= reach;
		lake.bounds.minZ -= reach;
		lake.bounds.maxX += reach;
		lake.bounds.maxZ += reach;

		// The level: the one that is given, else that of water which is there already, else what the lowest place of the
		// shore can hold.
		float level = lake.input.level;
		if (!lake.input.fixedLevel)
		{
			float lowest = std::numeric_limits<float>::max();
			for (const SplineSample& s : lake.line)
			{
				lowest = std::min({ lowest, s.y, ground(s.x, s.z) });
			}
			level = lowest + lake.input.surfaceOffset;
			for (const SplineSample& s : lake.line)
			{
				const RiverBaseWater found = water(s.x, s.z);
				if (lake.input.keepGround && found.wet)
				{
					level = found.level;
					break;
				}
			}
		}
		lake.startWet = true;
		lake.endWet = true;
		lake.startLevel = level;
		lake.endLevel = level;
	}

	bool RiverNetwork::IsEmpty() const
	{
		return m_courses.empty();
	}

	bool RiverNetwork::Locate(const Course& course, const float x, const float z, Location& out) const
	{
		if (x < course.bounds.minX || x > course.bounds.maxX || z < course.bounds.minZ || z > course.bounds.maxZ)
		{
			return false;
		}
		NearestHit hit;
		float fromShore = 0.0f;
		if (course.isLake ? !course.ShoreDistance(x, z, hit, fromShore) : !course.index.Nearest(x, z, hit))
		{
			return false;
		}
		const SplineSample& a = course.line[hit.a];
		const SplineSample& b = course.line[hit.b];
		out.along = Lerp(a.distance, b.distance, hit.t);
		out.distance = hit.distance;
		const float length = std::hypot(b.x - a.x, b.z - a.z);
		out.dirX = length > 0.0f ? (b.x - a.x) / length : 0.0f;
		out.dirZ = length > 0.0f ? (b.z - a.z) / length : 1.0f;
		const float ox = x - Lerp(a.x, b.x, hit.t);
		const float oz = z - Lerp(a.z, b.z, hit.t);
		out.across = -ox * out.dirZ + oz * out.dirX;
		const float forward = ox * out.dirX + oz * out.dirZ;
		out.beyond = (hit.a == 0 && hit.t <= 0.0f && forward < -1e-3f)
			|| (static_cast<size_t>(hit.b) + 1 == course.line.size() && hit.t >= 1.0f && forward > 1e-3f);
		out.section = course.SectionAt(hit.a, hit.b, hit.t);

		float inside = out.section.width - hit.distance;
		if (course.isLake)
		{
			// The profile runs from the shore to `width` metres into the lake, which is flat from there on.
			inside = fromShore;
			out.across = out.section.width - std::min(fromShore, out.section.width);
			out.distance = out.across;
			out.beyond = false;
		}

		// The shoreline wanders. The noise is the same for all rivers, so it does not tear at junctions.
		const float wander = std::min(course.look->wander, 0.28f * out.section.width) * (1.0f - out.section.lake);
		out.inside = inside
			+ wander * (0.55f * ValueNoise(kWanderSalt, x, z, 1.0f / 13.0f) + 0.45f * ValueNoise(kWanderSalt + 1, x, z, 1.0f / 37.0f));
		return true;
	}

	float RiverNetwork::BendSide(const Location& at)
	{
		const float curve = std::max(-1.0f, std::min(1.0f, kBendGain * at.section.curve));
		return Saturate(at.distance / std::max(0.5f, 0.35f * at.section.width)) * (at.across < 0.0f ? -curve : curve);
	}

	float RiverNetwork::CurrentAt(const Location& at, const float x, const float z)
	{
		const float off = Smooth01(at.inside / std::min(6.0f, std::max(1.0f, 0.65f * at.section.width)));
		const float bend = 1.0f - 0.6f * BendSide(at);
		return Saturate(at.section.current * (0.3f + 0.7f * off) * bend + 0.13f * ValueNoise(kCurrentSalt, x, z, 1.0f / 9.0f));
	}

	float RiverNetwork::CourseHeight(const Course& course, const Location& at, const float x, const float z, const float ground) const
	{
		const RiverTemplate& look = *course.look;
		const Section& section = at.section;
		float height = ground;
		if (at.inside < 0.0f)
		{
			// Bank: leaves the water at its steepest and flattens towards the ground. The outer side of a bend is steeper.
			const float out = -at.inside;
			const float varied = 1.0f + look.bankVariation * 0.75f * ValueNoise(kBankSalt, x, z, 1.0f / 13.0f);
			const float slope = std::max(0.05f, look.bankSlope * section.bank * (1.0f - 0.6f * BendSide(at)) * varied);
			const float rise = ground - section.surface;
			if (rise > 0.0f)
			{
				const float width = std::min(kMaxBank, std::max(look.bankWidth, 2.0f * rise / slope));
				const float v = Saturate(out / width);
				height = section.surface + rise * v * (2.0f - v);
			}
		}
		else
		{
			const float width = std::max(0.5f, section.width);
			const float across = std::max(-1.0f, std::min(1.0f, at.across / width));
			const float middle = section.shift;
			float u = across < middle ? (middle - across) / (1.0f + middle) : (across - middle) / (1.0f - middle);
			if (at.beyond)
			{
				u = std::max(u, at.distance / width);
			}
			u = Saturate(u);

			// The plain channel: a floor, and next to the waterline an even slope the terrain grid can follow.
			const float floor = section.depth * (1.0f - std::pow(u, std::max(0.5f, section.shape)));
			const float beach = look.shoreSlope * at.inside;
			const float plain = SmoothMin(floor, beach, 0.6f * std::min(1.0f, std::min(floor, beach)));

			// What lies on it. Nothing of it reaches the shore or the surface.
			const float clear = Smooth01(at.inside / 3.5f);
			float depth = plain;
			if (section.bar > 0.0f)
			{
				const float v = across / 0.38f;
				depth -= plain * section.bar * std::exp(-v * v) * clear;
			}
			if (section.roughness > 0.0f)
			{
				depth += section.roughness * clear * FractalNoise(kRoughSalt, x, z, 1.0f / std::max(1.0f, section.roughnessSize), 2, 0.5f);
			}
			if (section.dunes > 0.0f)
			{
				const float bend = 0.35f * ValueNoise(kRoughSalt, x, z, 1.0f / 23.0f) + 0.18f * across * across;
				depth += section.dunes * clear * std::sin(6.2831853f * (at.along / std::max(1.0f, section.duneLength) + bend));
			}
			const auto cell = course.moundCells.find(CellKey(CellOf(x, kMoundCell), CellOf(z, kMoundCell)));
			if (cell != course.moundCells.end())
			{
				float top = 0.0f;
				for (const uint32 index : cell->second)
				{
					const Course::Mound& mound = course.mounds[index];
					const float ox = x - mound.x;
					const float oz = z - mound.z;
					const float forward = (ox * mound.dirX + oz * mound.dirZ) / (1.4f * mound.radius);
					const float side = (oz * mound.dirX - ox * mound.dirZ) / mound.radius;
					const float r = forward * forward + side * side;
					if (r < 1.0f)
					{
						top = std::max(top, mound.share * (1.0f - r) * (1.0f - r));
					}
				}
				depth -= plain * top * clear;
			}
			const Course::Stretch& stretch = course.StretchAt(at.along);
			if (const SectionAsset* piece = course.pieces[stretch.module].get())
			{
				if (!piece->variants.empty() && piece->length > 0.0f)
				{
					const SectionVariant& variant = piece->variants[Hash(stretch.seed, 0, 0, kSectionSalt) % piece->variants.size()];
					const float span = stretch.end - stretch.start;
					const float copies = std::max(1.0f, std::round(span / piece->length));
					const float place = (at.along - stretch.start) / span * copies;
					const float localZ = (place - std::floor(std::min(place, copies - 1e-3f))) * piece->length;
					const float edge = std::min({ at.along - stretch.start, stretch.end - at.along, piece->halfWidth + piece->sideFalloff - std::abs(at.across) });
					depth -= SampleHeight(variant.heights, -at.across, localZ) * clear * Smooth01(edge / 3.0f);
				}
			}
			height = section.surface - std::max(depth, std::min(look.cover, plain));
		}
		// In a lake the river only digs, and less and less.
		return std::min(ground, Lerp(height, ground, section.lake));
	}

	bool RiverNetwork::EvaluateHeight(const float x, const float z, const float ground, float& height) const
	{
		if (m_courses.empty() || x < m_bounds.minX || x > m_bounds.maxX || z < m_bounds.minZ || z > m_bounds.maxZ)
		{
			return false;
		}

		// First every river raises the ground it needs around it, then every river cuts into that. So the bank of one
		// never stands in the bed of another.
		// Kept between calls: this runs once per terrain vertex.
		static thread_local std::vector<std::pair<const Course*, Location>> near;
		near.clear();
		float raised = ground;
		for (const auto& course : m_courses)
		{
			Location at;
			if (course->input.keepGround || !Locate(*course, x, z, at))
			{
				continue;
			}
			const float top = at.section.surface + kFreeboard;
			if (ground < top)
			{
				// No banks in a lake: a few metres past its shore the river raises nothing any more.
				const float weight = (1.0f - Smooth01((-at.inside - m_settings.waterMargin) / course->look->bankWidth)) * (1.0f - Saturate(16.0f * at.section.lake));
				raised = std::max(raised, ground + (top - ground) * weight);
			}
			near.emplace_back(course.get(), at);
		}

		float result = raised;
		for (const auto& [course, at] : near)
		{
			const float cut = CourseHeight(*course, at, x, z, raised);
			if (cut < raised)
			{
				result = SmoothMin(result, cut, 0.8f * std::min(1.0f, std::min(raised - result, raised - cut)));
			}
		}
		height = result;
		return result != ground;
	}

	bool RiverNetwork::EvaluateWater(const float x, const float z, uint8& type, float& level) const
	{
		if (m_courses.empty() || x < m_bounds.minX || x > m_bounds.maxX || z < m_bounds.minZ || z > m_bounds.maxZ)
		{
			return false;
		}
		float weights = 0.0f;
		float sum = 0.0f;
		const Course* nearest = nullptr;
		float best = 0.0f;
		for (const auto& course : m_courses)
		{
			Location at;
			if (course->input.keepGround || !Locate(*course, x, z, at))
			{
				continue;
			}
			const float reach = at.inside + m_settings.waterMargin;
			if (!(reach > 0.0f) || at.section.lake >= 0.999f)
			{
				continue;
			}
			const float weight = reach * reach;
			weights += weight;
			sum += weight * at.section.surface;
			if (reach > best)
			{
				best = reach;
				nearest = course.get();
			}
		}
		if (nearest == nullptr)
		{
			return false;
		}

		const RiverBaseWater base = m_water ? m_water(x, z) : RiverBaseWater();
		if (base.wet)
		{
			return false;
		}
		level = sum / weights;
		type = 1;
		// The water type belongs to the whole terrain tile: beside a lake or the sea, dry spots at its level get its type
		// instead of turning its water into river water.
		if (base.tileType != 0 && nearest->endWet && nearest->end.target < 0 && std::abs(level - nearest->endLevel) < 0.2f)
		{
			type = base.tileType;
			level = nearest->endLevel;
		}
		return true;
	}

	const RiverNetwork::Course* RiverNetwork::FindOwner(const float x, const float z, Location& at, bool& inLake) const
	{
		const Course* owner = nullptr;
		float best = 0.0f;
		inLake = false;
		for (const auto& course : m_courses)
		{
			Location candidate;
			if (!Locate(*course, x, z, candidate))
			{
				continue;
			}
			inLake = inLake || (course->isLake && candidate.inside > 0.0f);
			// A river that dissolves in a lake gives way to it.
			const float rank = candidate.inside > 0.0f ? candidate.inside * (1.0f - candidate.section.lake) : candidate.inside;
			if (owner == nullptr || rank > best)
			{
				owner = course.get();
				at = candidate;
				best = rank;
			}
		}
		return owner;
	}

	size_t RiverNetwork::EvaluatePaint(const float x, const float z, std::array<RiverPaint, 3>& out) const
	{
		if (m_courses.empty() || x < m_bounds.minX || x > m_bounds.maxX || z < m_bounds.minZ || z > m_bounds.maxZ)
		{
			return 0;
		}
		Location at;
		bool inLake = false;
		const Course* const owner = FindOwner(x, z, at, inLake);
		if (owner == nullptr)
		{
			return 0;
		}

		const RiverTemplate& look = *owner->look;
		// Where a river ends in a lake of the network, its paint goes on until that of the lake takes over.
		const float dry = inLake ? 1.0f : 1.0f - at.section.lake;
		// The bare shore comes and goes: wide in places, elsewhere the grass reaches the water. Inside a bend the river
		// lays its gravel down, outside it undercuts the meadow.
		const float side = BendSide(at);
		const float bar = look.pointBar * std::max(0.0f, side) * (0.55f + 0.45f * ValueNoise(kEdgeSalt + 2, x, z, 1.0f / 7.0f));
		const float edge = bar + look.shoreWidth * kWidestShore * Lerp(1.0f, side > 0.0f ? kInnerShore : 0.35f, std::abs(side))
			* std::pow(EvenNoise(kEdgeSalt, x, z, 11.0f), 1.6f) * (0.6f + 0.4f * EvenNoise(kEdgeSalt + 1, x, z, 3.0f));
		// Grass never goes on below the water, where it would shine through as a bright rim.
		const float shore = Smooth01((at.inside + std::max(edge, kLeastShore)) / std::max(0.4f, 0.6f * edge)) * dry;
		if (!(shore > 0.0f))
		{
			return 0;
		}

		size_t count = 0;
		const auto add = [&out, &count](const String& texture, const float weight)
		{
			if (!texture.empty() && weight > 0.0f)
			{
				out[count].texture = &texture;
				out[count].weight = weight;
				++count;
			}
		};
		add(look.shoreTexture, shore);

		const float ragged = ValueNoise(kEdgeSalt, x, z, 1.0f / 3.5f);
		// The bed is made for the light under water: what lies dry, the gravel bars too, belongs to the shore. A template
		// without a shore of its own carries the bed up the bank instead.
		const float bed = Smooth01((at.inside + (look.shoreTexture.empty() ? bar + 0.2f : -0.35f) + 0.9f * ragged) / 1.3f) * dry;
		const Course::Stretch& stretch = owner->StretchAt(at.along + 5.0f * ValueNoise(kSiltSalt, x, z, 1.0f / 6.0f));
		const String& own = look.modules[stretch.module].bedTexture;
		add(own.empty() ? look.bedTexture : own, bed);

		// Silt settles where the water is slow: along the banks, inside the bends, in the pools.
		add(look.siltTexture, Smooth01((at.section.silt - CurrentAt(at, x, z)) / 0.2f + 0.5f) * Smooth01((at.inside - 0.8f) / 1.6f) * dry
			* Smooth01(at.section.silt / 0.05f));
		return count;
	}

	const String* RiverNetwork::FindTileMaterial(const WorldRect& rect, const String** const bed) const
	{
		const RiverTemplate* found = nullptr;
		float best = std::numeric_limits<float>::max();
		for (const auto& course : m_courses)
		{
			const RiverTemplate& look = *course->look;
			if (look.tileMaterial.empty())
			{
				continue;
			}
			// Everything EvaluatePaint may paint: the shore at its widest, plus half a sample step.
			const float extra = look.wander + kWidestShore * kInnerShore * look.shoreWidth + look.pointBar + 0.75f;
			if (course->isLake)
			{
				NearestHit hit;
				float inside = 0.0f;
				if (course->ShoreDistance(0.5f * (rect.minX + rect.maxX), 0.5f * (rect.minZ + rect.maxZ), hit, inside) && inside > 0.0f && -inside < best)
				{
					best = -inside;
					found = &look;
				}
			}
			for (size_t i = 0; i < course->line.size(); ++i)
			{
				if (course->sections[i].lake >= 0.999f)
				{
					continue;
				}
				const SplineSample& s = course->line[i];
				const float dx = std::max({ rect.minX - s.x, 0.0f, s.x - rect.maxX });
				const float dz = std::max({ rect.minZ - s.z, 0.0f, s.z - rect.maxZ });
				const float beyond = std::hypot(dx, dz) - (course->isLake ? 0.0f : course->sections[i].width);
				if (beyond < extra && beyond < best)
				{
					best = beyond;
					found = &look;
				}
			}
		}
		if (found != nullptr && bed != nullptr)
		{
			*bed = &found->bedTexture;
		}
		return found != nullptr ? &found->tileMaterial : nullptr;
	}

	void RiverNetwork::Scatter(const std::function<float(float, float)>& ground, std::vector<Placement>& out) const
	{
		// The rules in use: those of the templates and those of the modules that were laid.
		struct Rule
		{
			const RiverTemplate* look = nullptr;
			/// Module index, or -1 for a rule of the whole template.
			int32 module = -1;
			const RiverScatter* scatter = nullptr;
			uint64 seed = 0;
			/// Whether other rules gather around this one, and the rule this one gathers around.
			bool isAnchor = false;
			const Rule* anchor = nullptr;
		};
		std::vector<Rule> rules;
		{
			std::set<std::pair<const RiverTemplate*, int32>> seen;
			for (const auto& course : m_courses)
			{
				const RiverTemplate& look = *course->look;
				const auto add = [&](const int32 module, const std::vector<RiverScatter>& scatter, const String& name)
				{
					if (!seen.insert({ &look, module }).second)
					{
						return;
					}
					for (const RiverScatter& s : scatter)
					{
						if ((s.density > 0.0f || !s.around.empty()) && !s.meshes.empty())
						{
							rules.push_back(Rule{ &look, module, &s, Hash(HashText(look.name + "/" + name + "/" + s.name), m_settings.order, 0, kScatterSalt) });
						}
					}
				};
				add(-1, look.scatter, String());
				for (const Course::Stretch& stretch : course->stretches)
				{
					const RiverModule& module = look.modules[stretch.module];
					add(static_cast<int32>(stretch.module), module.scatter, module.name);
				}
			}
			// Large things first; what comes later keeps out of their way.
			std::stable_sort(rules.begin(), rules.end(), [](const Rule& a, const Rule& b) { return a.scatter->spacing > b.scatter->spacing; });

			// Companions come right after the rule they gather around, so nothing takes the room of a group.
			std::vector<Rule> ordered;
			ordered.reserve(rules.size());
			const std::function<void(const Rule&)> append = [&](const Rule& rule)
			{
				ordered.push_back(rule);
				const Rule* const self = &ordered.back();
				for (const Rule& other : rules)
				{
					if (other.look == rule.look && other.module == rule.module && other.scatter->around == rule.scatter->name)
					{
						ordered[static_cast<size_t>(self - ordered.data())].isAnchor = true;
						Rule companion = other;
						companion.anchor = self;
						append(companion);
					}
				}
			};
			for (const Rule& rule : rules)
			{
				if (rule.scatter->around.empty())
				{
					append(rule);
				}
			}
			rules = std::move(ordered);
		}
		if (rules.empty())
		{
			return;
		}

		// The cells the rivers and their banks touch.
		float shore = 0.0f;
		for (const Rule& rule : rules)
		{
			shore = std::max(shore, -rule.scatter->shore.min);
		}
		std::set<std::pair<int32, int32>> cells;
		for (const auto& course : m_courses)
		{
			if (course->isLake)
			{
				// Every cell that may hold water or a piece of the bank.
				const float reach = course->look->wander + shore + 3.0f + 0.75f * kScatterCell;
				for (int32 cz = CellOf(course->bounds.minZ, kScatterCell); cz <= CellOf(course->bounds.maxZ, kScatterCell); ++cz)
				{
					for (int32 cx = CellOf(course->bounds.minX, kScatterCell); cx <= CellOf(course->bounds.maxX, kScatterCell); ++cx)
					{
						NearestHit hit;
						float inside = 0.0f;
						if (course->ShoreDistance((static_cast<float>(cx) + 0.5f) * kScatterCell, (static_cast<float>(cz) + 0.5f) * kScatterCell, hit, inside)
							&& inside > -reach)
						{
							cells.insert({ cz, cx });
						}
					}
				}
				continue;
			}
			for (size_t i = 0; i < course->line.size(); i += 3)
			{
				const SplineSample& s = course->line[i];
				const float reach = course->sections[i].width + course->look->wander + shore + 3.0f;
				for (int32 cz = CellOf(s.z - reach, kScatterCell); cz <= CellOf(s.z + reach, kScatterCell); ++cz)
				{
					for (int32 cx = CellOf(s.x - reach, kScatterCell); cx <= CellOf(s.x + reach, kScatterCell); ++cx)
					{
						cells.insert({ cz, cx });
					}
				}
			}
		}

		// Room taken by what was placed: x, z, radius.
		constexpr float roomCell = 6.0f;
		std::unordered_map<uint64, std::vector<std::array<float, 3>>> rooms;
		float largest = 0.0f;
		const auto isFree = [&rooms, &largest](const float x, const float z, const float radius, const Vector3* const ignored)
		{
			const float reach = radius + largest;
			for (int32 cz = CellOf(z - reach, roomCell); cz <= CellOf(z + reach, roomCell); ++cz)
			{
				for (int32 cx = CellOf(x - reach, roomCell); cx <= CellOf(x + reach, roomCell); ++cx)
				{
					const auto room = rooms.find(CellKey(cx, cz));
					if (room == rooms.end())
					{
						continue;
					}
					for (const std::array<float, 3>& other : room->second)
					{
						if (ignored != nullptr && other[0] == ignored->x && other[1] == ignored->z)
						{
							continue;
						}
						const float distance = radius + other[2];
						const float dx = x - other[0];
						const float dz = z - other[1];
						if (dx * dx + dz * dz < distance * distance)
						{
							return false;
						}
					}
				}
			}
			return true;
		};

		// What a rule placed, for the rules that gather around it.
		struct Anchor
		{
			uint64 key = 0;
			float x = 0.0f;
			float z = 0.0f;
			float radius = 0.0f;
			float flow = 0.0f;
		};
		std::map<const Rule*, std::vector<Anchor>> anchors;

		// Places one mesh of a rule at a position if every condition is met there. `seed` makes its random numbers; a
		// candidate of a group comes with the position of its anchor and the share of its size (1 beside the anchor),
		// others grow in patches.
		const auto place = [&](const Rule& rule, const float x, const float z, const uint64 seed, const Vector3* const center, float size)
		{
			const bool grouped = center != nullptr;
			const RiverScatter& scatter = *rule.scatter;
			const auto roll = [seed](const int64 what)
			{
				return HashToUnit(Hash(seed, what));
			};

			Location at;
			bool inLake = false;
			const Course* const owner = FindOwner(x, z, at, inLake);
			if (owner == nullptr || owner->look.get() != rule.look || at.section.lake > 0.3f
				|| at.inside < scatter.shore.min || at.inside > scatter.shore.max)
			{
				return;
			}
			// Modules do not end on a line across the river. A group stays whole.
			if (!grouped && rule.module >= 0 && owner->StretchAt(at.along + 5.0f * (roll(3) - 0.5f)).module != static_cast<size_t>(rule.module))
			{
				return;
			}
			const float side = BendSide(at);
			if (side < scatter.bend.min || side > scatter.bend.max)
			{
				return;
			}
			const float current = CurrentAt(at, x, z);
			if (current < scatter.current.min || current > scatter.current.max)
			{
				return;
			}
			if (!grouped && scatter.clump > 0.0f)
			{
				const float patch = PatchNoise(rule.seed, x, z, at.dirX, at.dirZ, scatter.clumpSize, scatter.stretch);
				if (roll(4) >= Smooth01((patch - scatter.clump) / 0.18f + 0.5f))
				{
					return;
				}
				// Full size from a third of the way into the patch.
				size = Smooth01(0.15f + 2.6f * (patch - scatter.clump) / std::max(0.05f, 1.0f - scatter.clump));
			}

			const float base = ground(x, z);
			const float depth = at.section.surface - base;
			if (depth < scatter.depth.min || depth > scatter.depth.max)
			{
				return;
			}

			float weights = 0.0f;
			for (const RiverMesh& mesh : scatter.meshes)
			{
				weights += mesh.weight;
			}
			const RiverMesh* mesh = &scatter.meshes.back();
			float pick = roll(5) * weights;
			for (const RiverMesh& candidate : scatter.meshes)
			{
				if (pick < candidate.weight)
				{
					mesh = &candidate;
					break;
				}
				pick -= candidate.weight;
			}

			float scale = Lerp(scatter.scale.min, scatter.scale.max, roll(6));
			if (scatter.fitDepth.max > 0.0f && depth > 0.0f)
			{
				const float share = Lerp(scatter.fitDepth.min, scatter.fitDepth.max, roll(6));
				scale = std::max(scatter.scale.min, std::min(scatter.scale.max, share * depth / mesh->height));
			}
			scale *= 1.0f - scatter.taper * (1.0f - size);
			const float smallest = scatter.scale.min * (1.0f - scatter.taper);
			const float standing = mesh->height * (1.0f - scatter.sink);
			if (depth > 0.0f && standing * scale > depth - scatter.cover)
			{
				scale = standing > 0.0f ? (depth - scatter.cover) / standing : scale;
				if (scale < smallest)
				{
					return;
				}
			}

			const float radius = scatter.spacing * scale;
			if (!isFree(x, z, radius, center))
			{
				return;
			}

			// The slope below the mesh, not the one of a single bump.
			float riseX = 0.0f;
			float riseZ = 0.0f;
			if (scatter.slope > 0.0f)
			{
				const float reach = std::max(0.4f, mesh->radius > 0.0f ? 0.7f * mesh->radius * scale : 0.6f * radius);
				riseX = scatter.slope * (ground(x + reach, z) - ground(x - reach, z)) / (2.0f * reach);
				riseZ = scatter.slope * (ground(x, z + reach) - ground(x, z - reach)) / (2.0f * reach);
			}
			if (mesh->radius > 0.0f)
			{
				// Across an edge of the bed the rim of a wide mesh would hang in the water.
				const float rim = 0.8f * mesh->radius * scale;
				const float buried = scatter.sink * mesh->height * scale;
				for (int i = 0; i < 8; ++i)
				{
					const float angle = 0.78539816f * static_cast<float>(i);
					const float dx = rim * std::cos(angle);
					const float dz = rim * std::sin(angle);
					if (base + riseX * dx + riseZ * dz - buried > ground(x + dx, z + dz))
					{
						return;
					}
				}
			}
			if (radius > 0.0f)
			{
				rooms[CellKey(CellOf(x, roomCell), CellOf(z, roomCell))].push_back({ x, z, radius });
				largest = std::max(largest, radius);
			}

			const float flow = std::atan2(at.dirX, at.dirZ);
			// The direction to the middle of the river: right of the current on its left side.
			const float toMiddle = at.across > 0.0f ? -1.0f : 1.0f;
			const float middleX = -toMiddle * at.dirZ;
			const float middleZ = toMiddle * at.dirX;
			float heading = flow;
			if (scatter.turn != 0.0f)
			{
				const float angle = scatter.turn * 0.01745329f;
				heading = std::atan2(at.dirX * std::cos(angle) + middleX * std::sin(angle), at.dirZ * std::cos(angle) + middleZ * std::sin(angle));
			}
			const float yaw = heading + (1.0f - scatter.align) * 3.14159265f * (2.0f * roll(7) - 1.0f);
			Placement placement;
			placement.key = Hash(seed, 8);
			placement.kind = scatter.foliage ? PlacementKind::Foliage : PlacementKind::Entity;
			placement.asset = mesh->asset;
			placement.position = Vector3(x, base - scatter.sink * mesh->height * scale, z);
			placement.rotation = Quaternion(Radian(yaw), Vector3::UnitY);
			const float rise = std::sqrt(riseX * riseX + riseZ * riseZ);
			if (rise > 0.001f)
			{
				placement.rotation = Quaternion(Radian(std::atan(rise)), Vector3(-riseZ / rise, 0.0f, riseX / rise)) * placement.rotation;
			}
			if (scatter.tilt > 0.0f)
			{
				const float direction = 6.2831853f * roll(9);
				const float angle = scatter.tilt * 0.01745329f * roll(10);
				placement.rotation = Quaternion(Radian(angle), Vector3(std::cos(direction), 0.0f, std::sin(direction))) * placement.rotation;
			}
			if (scatter.lean != 0.0f)
			{
				const float angle = scatter.lean * 0.01745329f * (0.5f + 0.5f * roll(11));
				placement.rotation = Quaternion(Radian(angle), Vector3(middleZ, 0.0f, -middleX)) * placement.rotation;
			}
			placement.scale = Vector3(scale, scale, scale);
			placement.collides = scatter.collides;
			if (rule.isAnchor)
			{
				anchors[&rule].push_back(Anchor{ placement.key, x, z, radius, flow });
			}
			out.push_back(std::move(placement));
		};

		for (const Rule& rule : rules)
		{
			const RiverScatter& scatter = *rule.scatter;
			if (!scatter.around.empty())
			{
				const Rule* const anchor = rule.anchor;
				const auto placed = anchors.find(anchor);
				if (placed == anchors.end())
				{
					continue;
				}
				for (const Anchor& center : placed->second)
				{
					const Vector3 position(center.x, 0.0f, center.z);
					const uint64 group = Hash(rule.seed, static_cast<int64>(center.key), 0, 12);
					const uint32 count = static_cast<uint32>(Lerp(scatter.count.min, scatter.count.max, HashToUnit(group)) + 0.5f);
					for (uint32 n = 0; n < count; ++n)
					{
						const uint64 seed = Hash(group, n + 1, 0, 13);
						// Closer ones are more frequent and larger.
						const float share = HashToUnit(Hash(seed, 1));
						const float distance = center.radius + Lerp(scatter.gap.min, scatter.gap.max, share * std::sqrt(share));
						const float spread = 3.14159265f * (1.0f - 0.8f * std::abs(scatter.lee)) * (2.0f * HashToUnit(Hash(seed, 2)) - 1.0f);
						const float direction = center.flow + (scatter.lee < 0.0f ? 3.14159265f : 0.0f) + spread;
						place(rule, center.x + distance * std::sin(direction), center.z + distance * std::cos(direction), seed, &position, 1.0f - share);
					}
				}
				continue;
			}

			// One candidate per grid cell. The grid is fixed to the world, so changing one end of a river leaves the other.
			const float cell = std::sqrt(100.0f / scatter.density);
			const auto firstIndex = [cell](const int32 coarse)
			{
				return static_cast<int64>(std::ceil(static_cast<double>(coarse) * kScatterCell / cell));
			};
			for (const auto& [cz, cx] : cells)
			{
				for (int64 iz = firstIndex(cz); iz < firstIndex(cz + 1); ++iz)
				{
					for (int64 ix = firstIndex(cx); ix < firstIndex(cx + 1); ++ix)
					{
						const uint64 seed = Hash(rule.seed, ix, iz);
						const float x = (static_cast<float>(ix) + HashToUnit(Hash(seed, 1))) * cell;
						const float z = (static_cast<float>(iz) + HashToUnit(Hash(seed, 2))) * cell;
						place(rule, x, z, seed, nullptr, 1.0f);
					}
				}
			}
		}
	}

	void RiverNetwork::BuildPlacements(const std::function<float(float, float)>& ground, std::vector<Placement>& out) const
	{
		out.clear();
		Scatter(ground, out);

		// Props of hand-built sections.
		for (const auto& course : m_courses)
		{
			for (size_t s = 0; s < course->stretches.size() && !course->isLake; ++s)
			{
				const Course::Stretch& stretch = course->stretches[s];
				const SectionAsset* piece = course->pieces[stretch.module].get();
				if (piece == nullptr || piece->variants.empty() || !(piece->length > 0.0f))
				{
					continue;
				}
				const SectionVariant& variant = piece->variants[Hash(stretch.seed, 0, 0, kSectionSalt) % piece->variants.size()];
				const float span = stretch.end - stretch.start;
				const int copies = std::max(1, static_cast<int>(std::lround(span / piece->length)));
				const float stretchFactor = span / (static_cast<float>(copies) * piece->length);
				for (int copy = 0; copy < copies; ++copy)
				{
					for (const SectionPlacement& source : variant.placements)
					{
						const uint64 key = Hash(Hash(stretch.seed, copy, static_cast<int64>(source.placement.key), kSectionSalt),
							static_cast<int64>(course->input.sourceId), m_settings.order);
						float keep = 1.0f;
						for (const PropRule& rule : piece->rules)
						{
							keep = rule.asset == source.placement.asset ? rule.keepChance : keep;
						}
						if (HashToUnit(Hash(key, 1)) >= keep)
						{
							continue;
						}
						float dirX = 0.0f;
						float dirZ = 1.0f;
						const float along = stretch.start + (static_cast<float>(copy) * piece->length + source.placement.position.z) * stretchFactor;
						const SplineSample on = PointAt(course->line, along, dirX, dirZ);
						Placement placement = source.placement;
						placement.key = key;
						placement.position.x = on.x + dirZ * source.placement.position.x;
						placement.position.z = on.z - dirX * source.placement.position.x;
						placement.position.y = ground(placement.position.x, placement.position.z) + source.heightAboveTerrain;
						placement.rotation = Quaternion(Radian(std::atan2(dirX, dirZ)), Vector3::UnitY) * source.placement.rotation;
						out.push_back(std::move(placement));
					}
				}
			}
		}
		std::stable_sort(out.begin(), out.end(), [](const Placement& a, const Placement& b) { return a.key < b.key; });
		out.erase(std::unique(out.begin(), out.end(), [](const Placement& a, const Placement& b) { return a.key == b.key; }), out.end());
	}

	void RiverNetwork::GetFlowPaths(const std::function<bool(float, float)>& keep, std::vector<terrain_io::water_flow::FlowPath>& out) const
	{
		for (const auto& course : m_courses)
		{
			terrain_io::water_flow::FlowPath run;
			const auto flush = [&out, &run]()
			{
				if (run.size() >= 2)
				{
					out.push_back(run);
				}
				run.clear();
			};
			for (size_t i = 0; i < course->line.size() && !course->isLake; ++i)
			{
				if (i % 4 != 0 && i + 1 != course->line.size())
				{
					continue;
				}
				const SplineSample& s = course->line[i];
				if (course->sections[i].lake >= 0.999f || !keep(s.x, s.z))
				{
					flush();
					continue;
				}
				terrain_io::water_flow::FlowPoint point;
				point.x = s.x;
				point.z = s.z;
				point.halfWidth = course->sections[i].width + m_settings.waterMargin;
				run.push_back(point);
			}
			flush();
		}
	}

	std::vector<RiverCourseOutline> RiverNetwork::GetOutlines() const
	{
		std::vector<RiverCourseOutline> out;
		for (const auto& course : m_courses)
		{
			RiverCourseOutline outline;
			outline.sourceId = course->input.sourceId;
			outline.forks = course->start.target >= 0;
			outline.joins = course->end.target >= 0;
			outline.reversed = course->reversed;
			outline.isLake = course->isLake;
			for (size_t i = 0; i < course->line.size(); ++i)
			{
				const SplineSample& s = course->line[i];
				const Section& section = course->sections[i];
				float dirX = 0.0f;
				float dirZ = 1.0f;
				PointAt(course->line, s.distance, dirX, dirZ);
				outline.surface.emplace_back(s.x, section.surface, s.z);
				// A lake's line is its shore; the other one is where its bed gets flat.
				outline.shores[0].emplace_back(s.x - dirZ * (course->isLake ? 0.0f : section.width), section.surface, s.z + dirX * (course->isLake ? 0.0f : section.width));
				outline.shores[1].emplace_back(s.x + dirZ * section.width, section.surface, s.z - dirX * section.width);
			}
			for (const Course::Stretch& stretch : course->stretches)
			{
				outline.modules.emplace_back(course->look->modules[stretch.module].name, stretch.start);
			}
			out.push_back(std::move(outline));
		}
		return out;
	}
}
