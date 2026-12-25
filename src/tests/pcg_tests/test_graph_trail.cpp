// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "fake_terrain.h"
#include "graph_node_test_util.h"

#include "pcg/graph/node_registry.h"
#include "pcg/graph/terrain_compose.h"
#include "pcg/graph/trail_paint.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

using namespace mmo;
using namespace mmo::pcg;
using namespace mmo::pcg::graph;

namespace
{
	TrailShape Shape()
	{
		TrailShape shape;
		shape.seed = 77;
		REQUIRE(SanitizeTrailShape(shape));
		return shape;
	}

	/// A trail with two even tracks that keeps to its line.
	TrailShape EvenShape()
	{
		TrailShape shape = Shape();
		shape.wander = 0.0f;
		shape.variation = 0.0f;
		return shape;
	}

	/// A position beside a trail along the x axis, far from its ends.
	TrailPlace Place(const float x, const float z, const float toEnd = 100.0f)
	{
		return { x, z, z, x, 0.0f, toEnd };
	}

	/// The weights beside a trail along the x axis.
	TrailWeights At(const TrailShape& shape, const float x, const float z)
	{
		const TrailPlace place = Place(x, z);
		return EvaluateTrail(shape, x, z, EvaluateTracks(shape, place), TrailInside(shape, place));
	}

	/// Middle of the worn ground on one side of the trail's middle; quiet NaN where nothing is worn.
	float WornMiddle(const TrailShape& shape, const float x, const float from, const float to)
	{
		float sum = 0.0f;
		float weight = 0.0f;
		for (float z = from; z <= to; z += 0.1f)
		{
			const float worn = EvaluateTracks(shape, Place(x, z)).worn;
			sum += worn * z;
			weight += worn;
		}
		return weight > 0.5f ? sum / weight : std::numeric_limits<float>::quiet_NaN();
	}

	DataItem Line(const float x0, const float z0, const float x1, const float z1)
	{
		DataItem item = MakeSplineItem({ { x0, z0 }, { x1, z1 } }, false);
		item.sourceId = 42;
		item.pointIds = { 11, 12 };
		return item;
	}

	AttributeSet Textures()
	{
		return { { "groundTexture", String("Grass.htex") }, { "trailTexture", String("Dirt.htex") }, { "wornTexture", String("Dry.htex") } };
	}

	/// The lines through the PaintTrail node into a prepared terrain (region -500..500, no border fade).
	PreparedTerrain Compose(const AttributeSet& settings, const std::vector<DataItem>& lines)
	{
		std::map<String, Collection> inputs;
		inputs["In"].assign(lines.begin(), lines.end());
		const NodeOutput out = ExecNode("PaintTrail", settings, inputs, EvalContext(), 1234);
		REQUIRE(out.error.empty());

		std::vector<TerrainOpInput> ops;
		for (const DataItem& item : out.pins.at("Terrain"))
		{
			TerrainOpInput in;
			in.op = item.op;
			in.op.order = 5;
			in.spline = item.spline;
			in.pointIds = item.pointIds;
			in.sourceId = item.sourceId;
			ops.push_back(in);
		}
		PathSpline region;
		region.closed = true;
		for (const auto& p : { std::make_pair(-500.0f, -500.0f), std::make_pair(500.0f, -500.0f), std::make_pair(500.0f, 500.0f), std::make_pair(-500.0f, 500.0f) })
		{
			SplinePoint point;
			point.x = p.first;
			point.z = p.second;
			region.points.push_back(point);
		}
		PreparedTerrain terrain;
		String error;
		REQUIRE(terrain.Prepare(ops, [](float, float) { return 7.0f; }, {}, region, 0.0f, error));
		return terrain;
	}

	/// Grass is layer 0, dirt layer 1, dry dirt layer 2.
	int8 AllLayers(float, float, const String& key)
	{
		return static_cast<int8>(key == "Grass.htex" ? 0 : key == "Dirt.htex" ? 1 : key == "Dry.htex" ? 2 : -1);
	}
}

TEST_CASE("trail weights always add up to one", "[graph_trail]")
{
	const TrailShape shape = Shape();
	for (float x = 0.0f; x < 80.0f; x += 0.7f)
	{
		for (float z = -9.0f; z <= 9.0f; z += 0.45f)
		{
			const TrailWeights w = At(shape, x, z);
			CHECK(w.ground + w.trail + w.worn == Approx(1.0f).margin(1e-4));
			CHECK(std::min({ w.ground, w.trail, w.worn }) >= 0.0f);
		}
	}
}

TEST_CASE("a trail is earth inside and ground outside its wandering edge", "[graph_trail]")
{
	TrailShape shape = EvenShape();
	shape.islands = 0.0f;
	shape.growth = 0.0f;
	float narrowest = 100.0f;
	float widest = 0.0f;
	for (float x = 0.0f; x < 200.0f; x += 0.5f)
	{
		CHECK(At(shape, x, shape.width - shape.wobble - shape.edge * 0.5f).ground == Approx(0.0f).margin(1e-4));
		CHECK(At(shape, x, shape.width + shape.wobble + shape.edge * 0.5f).ground == Approx(1.0f).margin(1e-4));
		float edge = 0.0f;
		while (At(shape, x, edge).ground < 0.5f)
		{
			edge += 0.05f;
		}
		narrowest = std::min(narrowest, edge);
		widest = std::max(widest, edge);
	}
	// It has to be seen: at least half of the possible range is used.
	CHECK(widest - narrowest > shape.wobble);
	CHECK(narrowest >= shape.width - shape.wobble - 0.06f);
	CHECK(widest <= shape.width + shape.wobble + 0.06f);
}

TEST_CASE("islands show the ground beside the tracks only", "[graph_trail]")
{
	TrailShape shape = Shape();
	shape.islands = 0.35f;
	shape.growth = 0.0f;
	const float innermost = shape.width - shape.wobble - shape.wander - shape.edge * 0.5f;
	int inside = 0;
	int green = 0;
	for (float x = 0.0f; x < 300.0f; x += 0.5f)
	{
		for (float z = 0.0f; z < innermost; z += 0.25f)
		{
			++inside;
			green += At(shape, x, z).ground > 0.4f ? 1 : 0;
		}
	}
	CHECK(green > inside / 50);
	CHECK(green < inside / 2);

	// Somewhere across every cross section a walker finds a track without grass.
	for (float x = 0.0f; x < 300.0f; x += 0.5f)
	{
		float least = 1.0f;
		for (float z = -shape.width; z < shape.width; z += 0.1f)
		{
			least = std::min(least, At(shape, x, z).ground);
		}
		CHECK(least < 0.1f);
	}
}

TEST_CASE("islands and bays together never cut a trail", "[graph_trail]")
{
	TrailShape shape = Shape();
	shape.islands = 0.5f;
	shape.growth = 0.0f;
	shape.wobble = shape.width * 0.5f;
	for (float x = 0.0f; x < 600.0f; x += 0.5f)
	{
		float earth = 0.0f;
		for (float z = -12.0f; z < 12.0f; z += 0.1f)
		{
			earth += At(shape, x, z).ground < 0.5f ? 0.1f : 0.0f;
		}
		CHECK(earth > shape.width * 0.6f);
	}
}

TEST_CASE("a thin cover makes the tracks stand out", "[graph_trail]")
{
	TrailShape shape = EvenShape();
	shape.islands = 0.0f;
	shape.growth = 0.5f;
	float onTrack = 0.0f;
	float between = 0.0f;
	float most = 0.0f;
	int samples = 0;
	for (float x = 0.0f; x < 300.0f; x += 0.5f)
	{
		onTrack += At(shape, x, shape.trackOffset).ground;
		between += At(shape, x, 0.0f).ground;
		most = std::max(most, At(shape, x, 0.0f).ground);
		++samples;
	}
	CHECK(onTrack / samples < 0.08f);
	CHECK(between / samples > 0.15f);
	CHECK(most <= shape.growth + 1e-4f);
}

TEST_CASE("a trail covers its verge fully and fades at the ends", "[graph_trail]")
{
	const TrailShape shape = Shape();
	CHECK(TrailCoverage(shape, Place(3.0f, 0.0f)) == 1.0f);
	CHECK(TrailCoverage(shape, Place(3.0f, -(shape.width + shape.wobble + shape.wander + shape.verge * 0.5f))) == 1.0f);
	CHECK(TrailCoverage(shape, Place(3.0f, -TrailReach(shape))) == 0.0f);
	CHECK(TrailCoverage(shape, Place(3.0f, TrailReach(shape))) == 0.0f);
	CHECK(TrailCoverage(shape, Place(3.0f, 0.0f, 0.0f)) == 0.0f);
	const float half = TrailCoverage(shape, Place(3.0f, 0.0f, shape.endFade * 0.5f));
	CHECK(half > 0.3f);
	CHECK(half < 0.7f);
}

TEST_CASE("unusable trail settings are brought into range", "[graph_trail]")
{
	TrailShape shape;
	shape.width = -3.0f;
	CHECK_FALSE(SanitizeTrailShape(shape));

	shape = TrailShape();
	shape.wobble = std::numeric_limits<float>::quiet_NaN();
	shape.wobbleLength = 0.0f;
	shape.edge = 0.0f;
	shape.falloff = 0.0f;
	shape.trackWidth = 0.0f;
	shape.islandSize = -1.0f;
	shape.islands = 9.0f;
	shape.wander = -4.0f;
	shape.wanderLength = 0.0f;
	shape.variation = 7.0f;
	shape.shade = std::numeric_limits<float>::infinity();
	shape.bumpLength = 0.0f;
	REQUIRE(SanitizeTrailShape(shape));
	for (float z = 0.0f; z < 9.0f; z += 0.3f)
	{
		const TrailWeights w = At(shape, 3.0f, z);
		CHECK(std::isfinite(w.ground));
		CHECK(std::isfinite(TrailShade(shape, 3.0f, z, 2.0f)[2]));
		CHECK(std::isfinite(TrailRelief(shape, 3.0f, z, 2.0f)));
		CHECK(w.ground + w.trail + w.worn == Approx(1.0f).margin(1e-4));
	}
}

TEST_CASE("the two tracks of an uneven trail go their own ways", "[graph_trail]")
{
	TrailShape shape = Shape();
	shape.wander = 0.0f;
	shape.variation = 1.0f;
	std::vector<float> left;
	std::vector<float> right;
	int leftGone = 0;
	int rightGone = 0;
	int bothGone = 0;
	for (float x = 0.0f; x < 400.0f; x += 1.0f)
	{
		const float a = WornMiddle(shape, x, -3.5f, 0.0f);
		const float b = WornMiddle(shape, x, 0.0f, 3.5f);
		leftGone += std::isnan(a) ? 1 : 0;
		rightGone += std::isnan(b) ? 1 : 0;
		bothGone += std::isnan(a) && std::isnan(b) ? 1 : 0;
		if (!std::isnan(a) && !std::isnan(b))
		{
			left.push_back(-a);
			right.push_back(b);
		}
	}
	// Each of them is grown over somewhere, but somebody always walks here.
	CHECK(leftGone > 0);
	CHECK(rightGone > 0);
	CHECK(bothGone == 0);

	REQUIRE(left.size() > 100);
	const auto mean = [](const std::vector<float>& v)
	{
		float sum = 0.0f;
		for (const float value : v)
		{
			sum += value;
		}
		return sum / static_cast<float>(v.size());
	};
	const float meanLeft = mean(left);
	const float meanRight = mean(right);
	float both = 0.0f;
	float varLeft = 0.0f;
	float varRight = 0.0f;
	for (size_t i = 0; i < left.size(); ++i)
	{
		both += (left[i] - meanLeft) * (right[i] - meanRight);
		varLeft += (left[i] - meanLeft) * (left[i] - meanLeft);
		varRight += (right[i] - meanRight) * (right[i] - meanRight);
	}
	// They swing visibly, and one is no mirror image of the other.
	CHECK(std::sqrt(varLeft / left.size()) > 0.25f);
	CHECK(std::sqrt(varRight / right.size()) > 0.25f);
	CHECK(both / std::sqrt(varLeft * varRight) < 0.7f);
}

TEST_CASE("a wandering trail swings beside its line and stays within its reach", "[graph_trail]")
{
	TrailShape shape = EvenShape();
	shape.wander = 1.5f;
	float lowest = 100.0f;
	float highest = -100.0f;
	for (float x = 0.0f; x < 300.0f; x += 1.0f)
	{
		float from = 100.0f;
		float to = -100.0f;
		const float reach = TrailReach(shape);
		for (float z = -reach; z <= reach; z += 0.1f)
		{
			if (TrailInside(shape, Place(x, z)) > 0.0f)
			{
				from = std::min(from, z);
				to = std::max(to, z);
			}
		}
		lowest = std::min(lowest, (from + to) * 0.5f);
		highest = std::max(highest, (from + to) * 0.5f);
		CHECK(At(shape, x, reach - shape.verge + 0.01f).ground == Approx(1.0f).margin(1e-4));
		CHECK(At(shape, x, -reach + shape.verge - 0.01f).ground == Approx(1.0f).margin(1e-4));
	}
	CHECK(lowest < -0.6f);
	CHECK(highest > 0.6f);
}

TEST_CASE("a trail shades the ground a little and only near itself", "[graph_trail]")
{
	TrailShape shape = Shape();
	shape.shade = 0.1f;
	float darkest = 2.0f;
	float brightest = 0.0f;
	float middle = 0.0f;
	int samples = 0;
	for (float x = 0.0f; x < 400.0f; x += 1.0f)
	{
		const std::array<float, 3> f = TrailShade(shape, x, 0.0f, shape.width);
		for (const float value : f)
		{
			CHECK(std::abs(value - 1.0f) <= shape.shade * 1.25f + 1e-5f);
		}
		// Darker ground is warmer: it loses more blue than red.
		CHECK((f[1] >= 1.0f || f[2] < f[0]));
		darkest = std::min(darkest, f[1]);
		brightest = std::max(brightest, f[1]);
		middle += f[1];
		++samples;
	}
	CHECK(brightest - darkest > shape.shade * 0.5f);
	CHECK(middle / samples < 1.0f);

	shape.shade = 0.0f;
	CHECK(TrailShade(shape, 5.0f, 0.0f, shape.width) == std::array<float, 3>{ 1.0f, 1.0f, 1.0f });
}

TEST_CASE("a trail is trodden into the ground and level at its edge", "[graph_trail]")
{
	TrailShape shape = Shape();
	shape.sink = 0.2f;
	shape.bumps = 0.1f;
	float deepest = 0.0f;
	float highest = -10.0f;
	for (float x = 0.0f; x < 300.0f; x += 0.5f)
	{
		const float relief = TrailRelief(shape, x, 0.0f, shape.width);
		CHECK(relief >= -0.3001f);
		CHECK(relief <= 0.1f - 0.2f + 1e-4f);
		deepest = std::min(deepest, relief);
		highest = std::max(highest, relief);
		CHECK(TrailRelief(shape, x, 0.0f, -0.5f) == 0.0f);
	}
	CHECK(highest - deepest > 0.12f);
}

TEST_CASE("PaintTrail shades and sinks the trail, not the land around it", "[graph_trail]")
{
	AttributeSet settings = Textures();
	settings["sink"] = 0.2f;
	settings["bumps"] = 0.0f;
	settings["shade"] = 0.1f;
	const PreparedTerrain terrain = Compose(settings, { Line(-60, 0, 60, 0) });

	const TerrainTarget middle = terrain.Evaluate(0.0f, 0.0f, 7.0f, AllLayers);
	CHECK(middle.heightWeight == Approx(1.0f));
	CHECK(middle.height == Approx(6.8f).margin(0.01f));
	CHECK(middle.shade[1] != 1.0f);

	for (const float z : { 30.0f, -30.0f })
	{
		const TerrainTarget away = terrain.Evaluate(0.0f, z, 7.0f, AllLayers);
		CHECK(away.heightWeight == 0.0f);
		CHECK(away.shade == std::array<float, 3>{ 1.0f, 1.0f, 1.0f });
	}
	// Each pass fills its own channel only.
	CHECK(terrain.Evaluate(0.0f, 0.0f, 7.0f, AllLayers, nullptr, terrain_channel::Heights).shade[1] == 1.0f);
	const TerrainTarget colors = terrain.Evaluate(0.0f, 0.0f, 7.0f, AllLayers, nullptr, terrain_channel::Colors);
	CHECK(colors.shade == middle.shade);
	CHECK(colors.heightWeight == 0.0f);
	CHECK(colors.splatWeight == 0.0f);
}

TEST_CASE("PaintTrail repaints the ground beside the path and can leave heights and colours alone", "[graph_trail]")
{
	AttributeSet settings = Textures();
	for (const char* name : { "wander", "variation", "sink", "bumps", "shade" })
	{
		settings[name] = 0.0f;
	}
	const PreparedTerrain terrain = Compose(settings, { Line(-60, 0, 60, 0) });
	CHECK(terrain.GetWarnings().empty());

	const TrailShape defaults;
	const TerrainTarget verge = terrain.Evaluate(0.0f, defaults.width + defaults.wobble + defaults.edge * 0.5f + 0.2f, 7.0f, AllLayers);
	CHECK(verge.heightWeight == 0.0f);
	CHECK(verge.shade == std::array<float, 3>{ 1.0f, 1.0f, 1.0f });
	CHECK(verge.splatWeight == Approx(1.0f));
	CHECK(verge.splat[0] == 255);

	const TerrainTarget track = terrain.Evaluate(0.0f, defaults.trackOffset, 7.0f, AllLayers);
	CHECK(track.heightWeight == 0.0f);
	CHECK(track.splatWeight == Approx(1.0f));
	CHECK(track.splat[0] < 60);
	CHECK(static_cast<int>(track.splat[1]) + track.splat[2] > 195);

	CHECK(terrain.Evaluate(0.0f, 30.0f, 7.0f, AllLayers).splatWeight == 0.0f);
	CHECK(terrain.Evaluate(-60.0f, 0.0f, 7.0f, AllLayers).splatWeight == 0.0f);
}

TEST_CASE("a trail without a verge leaves the ground around and between its tracks as it is", "[graph_trail]")
{
	AttributeSet settings = Textures();
	settings["verge"] = 0.0f;
	settings["islands"] = 0.4f;
	settings["growth"] = 0.8f;
	const PreparedTerrain terrain = Compose(settings, { Line(-60, 0, 60, 0) });
	CHECK(terrain.GetWarnings().empty());

	const TrailShape defaults;
	float strongest = 0.0f;
	float weakestInside = 1.0f;
	for (float x = -40.0f; x <= 40.0f; x += 0.5f)
	{
		for (float z = -8.0f; z <= 8.0f; z += 0.25f)
		{
			const TerrainTarget target = terrain.Evaluate(x, z, 7.0f, AllLayers);
			// A yard of bare earth must not get grass from the trail that crosses it.
			CHECK(target.splat[0] == 0);
			strongest = std::max(strongest, target.splatWeight);
			if (std::abs(z) < defaults.width * 0.5f)
			{
				weakestInside = std::min(weakestInside, target.splatWeight);
			}
		}
	}
	CHECK(strongest > 0.95f);
	CHECK(weakestInside < 0.8f);
}

TEST_CASE("trails of one node keep their junction open", "[graph_trail]")
{
	AttributeSet settings = Textures();
	settings["islands"] = 0.0f;
	settings["growth"] = 0.0f;
	settings["wander"] = 0.0f;
	// The branch starts on the main trail and leaves it at a right angle; either order of the lines must work.
	const DataItem main = Line(-60, 0, 60, 0);
	const DataItem branch = Line(0, 0, 0, 60);
	for (const std::vector<DataItem>& lines : { std::vector<DataItem>{ main, branch }, std::vector<DataItem>{ branch, main } })
	{
		const PreparedTerrain terrain = Compose(settings, lines);
		for (float z = 0.0f; z < 40.0f; z += 0.5f)
		{
			const TerrainTarget target = terrain.Evaluate(0.0f, z, 7.0f, AllLayers);
			CHECK(target.splatWeight == Approx(1.0f));
			CHECK(target.splat[0] == 0);
		}
	}
}

TEST_CASE("the tracks of a side trail run into the other one", "[graph_trail]")
{
	AttributeSet settings = Textures();
	settings["islands"] = 0.0f;
	settings["growth"] = 1.0f;
	settings["wander"] = 0.0f;
	settings["variation"] = 0.0f;
	const DataItem main = Line(-60, 0, 60, 0);
	const PreparedTerrain alone = Compose(settings, { main });
	const PreparedTerrain joined = Compose(settings, { main, Line(0, -6, 0, 60) });
	// Between the track of the main trail and its edge: grass on the main trail alone, trodden at the turning.
	int before = 0;
	int after = 0;
	for (float z = 2.4f; z <= 3.4f; z += 0.1f)
	{
		for (const float x : { -1.3f, 1.3f })
		{
			before += alone.Evaluate(x, z, 7.0f, AllLayers).splat[0];
			after += joined.Evaluate(x, z, 7.0f, AllLayers).splat[0];
		}
	}
	CHECK(before > 0);
	CHECK(after * 2 < before);
}

TEST_CASE("a tile without the worn layer shows the trail there and says so", "[graph_trail]")
{
	const PreparedTerrain terrain = Compose(Textures(), { Line(-60, 0, 60, 0) });
	const TextureLayerLookup noDryDirt = [](float x, float z, const String& key) { return key == "Dry.htex" ? static_cast<int8>(-1) : AllLayers(x, z, key); };
	TerrainEvaluateNotes notes;
	for (float x = -40.0f; x < 40.0f; x += 1.0f)
	{
		const TerrainTarget full = terrain.Evaluate(x, 1.3f, 7.0f, AllLayers);
		const TerrainTarget target = terrain.Evaluate(x, 1.3f, 7.0f, noDryDirt, &notes);
		CHECK(target.splat[2] == 0);
		CHECK(std::abs(static_cast<int>(target.splat[1]) - (static_cast<int>(full.splat[1]) + full.splat[2])) <= 1);
	}
	std::vector<String> warnings;
	terrain.DescribeNotes(notes, warnings);
	REQUIRE(warnings.size() == 1);
	CHECK(warnings[0].find("Dry.htex") != String::npos);
}

TEST_CASE("a trail switches the tiles it reaches to its material", "[graph_trail]")
{
	AttributeSet settings = Textures();
	settings["tileMaterial"] = String("Trail.hmi");
	PreparedTerrain terrain = Compose(settings, { Line(-60, 4, 60, 4) });
	terrain.ResolveTileMaterials(FakeTerrain().GetLayout(), WorldRect{ 0.0f, 0.0f, 16.0f, 16.0f });
	// 8 m tiles: the default reach of 7.9 m around z = 4 meets both rows.
	CHECK(terrain.GetTileMaterials().size() == 4);
	CHECK(terrain.IsTileMaterialPaint(0.0f, 4.0f));
	CHECK_FALSE(terrain.IsTileMaterialPaint(0.0f, 15.0f));
}

TEST_CASE("PaintTrail skips closed and widthless trails with a warning", "[graph_trail]")
{
	std::map<String, Collection> inputs;
	inputs["In"].push_back(MakeSplineItem({ { 0, 0 }, { 40, 0 }, { 40, 40 } }, true));
	const NodeOutput loop = ExecNode("PaintTrail", Textures(), inputs, EvalContext());
	CHECK(loop.pins.at("Terrain").empty());
	CHECK(loop.warnings.size() == 1);

	AttributeSet settings = Textures();
	settings["width"] = 0.0f;
	const PreparedTerrain narrow = Compose(settings, { Line(-60, 0, 60, 0) });
	CHECK(narrow.IsEmpty());
	CHECK(narrow.GetWarnings().size() == 1);
}

TEST_CASE("a trail takes its look from the control and the node seed", "[graph_trail]")
{
	std::map<String, Collection> inputs;
	DataItem line = Line(0, 0, 40, 0);
	line.attributes["width"] = 2.0f;
	inputs["In"].push_back(line);
	const NodeOutput a = ExecNode("PaintTrail", Textures(), inputs, EvalContext(), 1);
	const NodeOutput b = ExecNode("PaintTrail", Textures(), inputs, EvalContext(), 2);
	const AttributeSet& params = a.pins.at("Terrain")[0].op.params;
	CHECK(std::get<float>(params.at("width")) == 2.0f);
	CHECK(std::get<String>(params.at("trailTexture")) == "Dirt.htex");
	CHECK(params.count("tileMaterial") == 0);
	CHECK(std::get<int64>(params.at("seed")) == 1);
	CHECK(std::get<int64>(b.pins.at("Terrain")[0].op.params.at("seed")) == 2);
}
