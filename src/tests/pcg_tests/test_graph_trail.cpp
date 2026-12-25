// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "fake_terrain.h"
#include "graph_node_test_util.h"

#include "pcg/graph/node_registry.h"
#include "pcg/graph/terrain_compose.h"
#include "pcg/graph/trail_paint.h"

#include <algorithm>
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

	/// The weights beside a trail along the x axis.
	TrailWeights At(const TrailShape& shape, const float x, const float z)
	{
		const float distance = std::abs(z);
		return EvaluateTrail(shape, x, z, TrailTrack(shape, x, z, distance), TrailInside(shape, x, z, distance));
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
	TrailShape shape = Shape();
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
	const float innermost = shape.width - shape.wobble - shape.edge * 0.5f;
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
		for (float z = 0.0f; z < innermost; z += 0.1f)
		{
			least = std::min(least, At(shape, x, z).ground);
		}
		CHECK(least < 0.1f);
	}
}

TEST_CASE("a thin cover makes the tracks stand out", "[graph_trail]")
{
	TrailShape shape = Shape();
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
	CHECK(TrailCoverage(shape, 0.0f, 100.0f) == 1.0f);
	CHECK(TrailCoverage(shape, shape.width + shape.wobble + shape.verge * 0.5f, 100.0f) == 1.0f);
	CHECK(TrailCoverage(shape, TrailReach(shape), 100.0f) == 0.0f);
	CHECK(TrailCoverage(shape, 0.0f, 0.0f) == 0.0f);
	const float half = TrailCoverage(shape, 0.0f, shape.endFade * 0.5f);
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
	REQUIRE(SanitizeTrailShape(shape));
	for (float z = 0.0f; z < 9.0f; z += 0.3f)
	{
		const TrailWeights w = At(shape, 3.0f, z);
		CHECK(std::isfinite(w.ground));
		CHECK(w.ground + w.trail + w.worn == Approx(1.0f).margin(1e-4));
	}
}

TEST_CASE("PaintTrail repaints the ground beside the path and leaves heights alone", "[graph_trail]")
{
	const PreparedTerrain terrain = Compose(Textures(), { Line(-60, 0, 60, 0) });
	CHECK(terrain.GetWarnings().empty());

	const TrailShape defaults;
	const TerrainTarget verge = terrain.Evaluate(0.0f, defaults.width + defaults.wobble + defaults.edge * 0.5f + 0.2f, 7.0f, AllLayers);
	CHECK(verge.heightWeight == 0.0f);
	CHECK(verge.splatWeight == Approx(1.0f));
	CHECK(verge.splat[0] == 255);

	const TerrainTarget track = terrain.Evaluate(0.0f, defaults.trackOffset, 7.0f, AllLayers);
	CHECK(track.splatWeight == Approx(1.0f));
	CHECK(track.splat[0] < 60);
	CHECK(static_cast<int>(track.splat[1]) + track.splat[2] > 195);

	CHECK(terrain.Evaluate(0.0f, 30.0f, 7.0f, AllLayers).splatWeight == 0.0f);
	CHECK(terrain.Evaluate(-60.0f, 0.0f, 7.0f, AllLayers).splatWeight == 0.0f);
}

TEST_CASE("trails of one node keep their junction open", "[graph_trail]")
{
	AttributeSet settings = Textures();
	settings["islands"] = 0.0f;
	settings["growth"] = 0.0f;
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
	// 8 m tiles: the default reach of 7.1 m around z = 4 meets both rows.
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
