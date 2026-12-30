// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "pcg/graph/river_network.h"

#include <cmath>
#include <map>
#include <set>

using namespace mmo;
using namespace mmo::pcg;
using namespace mmo::pcg::graph;

namespace
{
	typedef std::function<float(float, float)> Ground;

	/// Falls 2 % towards +x, 20 m at x = 0.
	float Slope(const float x, float)
	{
		return 20.0f - 0.02f * x;
	}

	RiverTemplate PlainTemplate()
	{
		RiverTemplate t;
		t.name = "Plain";
		t.wander = 0.0f;
		t.bedTexture = "Bed";
		t.shoreTexture = "Shore";
		t.tileMaterial = "River.hmi";
		t.waterMaterial = "Water.hmi";
		RiverModule run;
		run.name = "run";
		run.roughness = 0.0f;
		run.silt = 0.0f;
		t.modules.push_back(run);
		return t;
	}

	RiverCourseInput MakeCourse(const RiverTemplate& look, const std::vector<std::pair<float, float>>& points, const uint64 id, const float width = 8.0f,
		const Ground& ground = Slope)
	{
		RiverCourseInput course;
		for (const auto& [x, z] : points)
		{
			SplinePoint p;
			p.x = x;
			p.z = z;
			p.y = ground(x, z);
			course.spline.points.push_back(p);
		}
		course.look = &look;
		course.sourceId = id;
		course.label = "River " + std::to_string(id);
		course.width = width;
		course.depth = 2.0f;
		course.seed = id;
		return course;
	}

	struct Solved
	{
		RiverNetwork network;
		std::vector<String> warnings;

		Solved(const std::vector<RiverCourseInput>& courses, const Ground& ground = Slope, const RiverBaseWaterFunction& water = {})
		{
			String error;
			REQUIRE(network.Prepare(courses, RiverNetworkSettings(), ground, water, {}, warnings, error));
			CHECK(error.empty());
		}

		bool HasWarning(const String& part) const
		{
			for (const String& w : warnings)
			{
				if (w.find(part) != String::npos)
				{
					return true;
				}
			}
			return false;
		}

		float Height(const float x, const float z, const Ground& ground = Slope) const
		{
			float h = ground(x, z);
			network.EvaluateHeight(x, z, h, h);
			return h;
		}

		/// Water depth at a position; REQUIREs water there.
		float Depth(const float x, const float z, const Ground& ground = Slope) const
		{
			uint8 type = 0;
			float level = 0.0f;
			REQUIRE(network.EvaluateWater(x, z, type, level));
			CHECK(type == 1);
			return level - Height(x, z, ground);
		}
	};

	void CheckNeverClimbs(const RiverCourseOutline& course)
	{
		float highest = course.surface.front().y;
		for (const Vector3& p : course.surface)
		{
			CHECK(p.y <= highest + 1e-4f);
			highest = std::min(highest, p.y);
		}
	}

	/// Follows a course and checks that no ground stands in its water and the banks hold it.
	void CheckOpenChannel(const Solved& solved, const RiverCourseOutline& course, const size_t from = 25)
	{
		for (size_t i = from; i + from < course.surface.size(); i += 3)
		{
			const Vector3& p = course.surface[i];
			CHECK(p.y - solved.Height(p.x, p.z) > 0.8f);
		}
	}
}

TEST_CASE("A single river has a deep middle, open water and dry banks", "[river_network]")
{
	const RiverTemplate look = PlainTemplate();
	const Solved solved({ MakeCourse(look, { { 0.0f, 0.0f }, { 300.0f, 0.0f } }, 1) });
	const RiverCourseOutline course = solved.network.GetOutlines()[0];
	CheckNeverClimbs(course);
	CheckOpenChannel(solved, course, 70);

	CHECK(solved.Depth(200.0f, 0.0f) == Approx(2.0f).margin(0.2f));
	CHECK(solved.Depth(200.0f, 6.0f) < 1.2f);
	CHECK(solved.Depth(200.0f, 6.0f) > 0.2f);
	// Beside the water the ground stands above it, on both sides, and far away it is untouched.
	for (const float z : { -11.0f, 11.0f })
	{
		CHECK(solved.Depth(200.0f, z) < 0.0f);
	}
	CHECK(solved.Height(200.0f, 40.0f) == Slope(200.0f, 40.0f));
	CHECK(solved.HasWarning("dry ground"));
	CHECK(solved.network.GetWaterMaterial() == "Water.hmi");
}

TEST_CASE("A river drawn uphill runs downhill", "[river_network]")
{
	const RiverTemplate look = PlainTemplate();
	const Solved solved({ MakeCourse(look, { { 300.0f, 0.0f }, { 0.0f, 0.0f } }, 1) });
	const RiverCourseOutline course = solved.network.GetOutlines()[0];
	CHECK(course.reversed);
	CHECK(course.surface.front().x == Approx(0.0f));
	CheckNeverClimbs(course);
}

TEST_CASE("Two streams join without a dam between them", "[river_network]")
{
	const RiverTemplate look = PlainTemplate();
	// The tributary ends beside the main river's water, 3 m short of it.
	const Solved solved({ MakeCourse(look, { { 40.0f, -120.0f }, { 200.0f, -11.0f } }, 2, 5.0f), MakeCourse(look, { { 0.0f, 0.0f }, { 400.0f, 0.0f } }, 1) });
	const std::vector<RiverCourseOutline> courses = solved.network.GetOutlines();
	CHECK(courses[0].joins);
	CHECK_FALSE(courses[0].forks);
	CHECK_FALSE(courses[1].joins);

	// Its water ends on the main river's centre line, downstream of the drawn end, at the main river's level.
	const Vector3 mouth = courses[0].surface.back();
	CHECK(mouth.z == Approx(0.0f).margin(0.1f));
	CHECK(mouth.x > 200.0f);
	uint8 type = 0;
	float level = 0.0f;
	REQUIRE(solved.network.EvaluateWater(mouth.x, mouth.z, type, level));
	CHECK(mouth.y == Approx(level).margin(0.03f));

	CheckNeverClimbs(courses[0]);
	CheckOpenChannel(solved, courses[0], 40);
	CheckOpenChannel(solved, courses[1], 70);
	// All the way into the main river.
	for (size_t i = courses[0].surface.size() - 40; i < courses[0].surface.size(); ++i)
	{
		const Vector3& p = courses[0].surface[i];
		CHECK(p.y - solved.Height(p.x, p.z) > 0.8f);
	}
}

TEST_CASE("A brook down a steep hillside follows the ground to the river it joins", "[river_network]")
{
	const RiverTemplate look = PlainTemplate();
	// Level valley along x, a hillside that rises by 15 % behind it.
	const Ground hillside = [](const float, const float z)
	{
		return 20.0f + 0.15f * std::max(0.0f, -z - 10.0f);
	};
	const Solved solved({ MakeCourse(look, { { 100.0f, -310.0f }, { 100.0f, -160.0f }, { 104.0f, -4.0f } }, 2, 5.0f, hillside), MakeCourse(look, { { 0.0f, 0.0f }, { 400.0f, 0.0f } }, 1, 8.0f, hillside) }, hillside);
	const std::vector<RiverCourseOutline> courses = solved.network.GetOutlines();
	REQUIRE(courses[0].joins);
	CheckNeverClimbs(courses[0]);

	// The junction holds its level, but it does not pull the brook into a gorge further up.
	for (const Vector3& p : courses[0].surface)
	{
		CHECK(hillside(p.x, p.z) - p.y < 3.0f);
	}
}

TEST_CASE("A river forks and an arm comes back around an island", "[river_network]")
{
	const RiverTemplate look = PlainTemplate();
	const Solved solved({ MakeCourse(look, { { 0.0f, 0.0f }, { 400.0f, 0.0f } }, 1),
		MakeCourse(look, { { 120.0f, 0.0f }, { 160.0f, 40.0f }, { 240.0f, 45.0f }, { 290.0f, 2.0f } }, 2, 6.0f),
		MakeCourse(look, { { 330.0f, -6.0f }, { 380.0f, -90.0f } }, 3, 5.0f) });
	const std::vector<RiverCourseOutline> courses = solved.network.GetOutlines();
	CHECK(courses[1].forks);
	CHECK(courses[1].joins);
	CHECK(courses[2].forks);
	CHECK_FALSE(courses[2].joins);
	for (const RiverCourseOutline& course : courses)
	{
		CheckNeverClimbs(course);
	}
	CheckOpenChannel(solved, courses[1], 0);

	// The island between the arms stays dry.
	CHECK(solved.Height(200.0f, 22.0f) > courses[0].surface[200].y);
	// Where they part, the levels are the same.
	CHECK(courses[1].surface.front().y == Approx(solved.network.GetOutlines()[0].surface[120].y).margin(0.05f));
}

TEST_CASE("Rivers that hang on each other in a circle are cut open", "[river_network]")
{
	const RiverTemplate look = PlainTemplate();
	const Solved solved({ MakeCourse(look, { { 100.0f, 0.0f }, { 200.0f, 60.0f } }, 1), MakeCourse(look, { { 150.0f, 28.0f }, { 180.0f, 90.0f }, { 150.0f, 34.0f } }, 2) });
	CHECK(solved.network.GetOutlines().size() == 2);

	const Solved circle({ MakeCourse(look, { { 0.0f, 0.0f }, { 100.0f, 0.0f } }, 1), MakeCourse(look, { { 95.0f, -50.0f }, { 95.0f, 50.0f } }, 2),
		MakeCourse(look, { { 95.0f, 48.0f }, { 50.0f, 60.0f }, { 50.0f, 0.0f } }, 3) });
	for (const RiverCourseOutline& course : circle.network.GetOutlines())
	{
		CheckNeverClimbs(course);
	}
}

TEST_CASE("A river that meets a lake takes its level and leaves its water alone", "[river_network]")
{
	// Falls to a lake bed at x > 300; the lake stands at 13.5 m and its tiles begin at x = 280.
	const auto ground = [](const float x, float)
	{
		return x < 300.0f ? 20.0f - 0.02f * x : std::max(8.0f, 14.0f - 0.1f * (x - 300.0f));
	};
	const auto water = [](const float x, float)
	{
		RiverBaseWater w;
		w.wet = x > 305.0f;
		w.level = 13.5f;
		w.tileType = x > 280.0f ? 2 : 0;
		return w;
	};
	RiverTemplate look = PlainTemplate();
	const std::vector<std::pair<float, float>> points{ { 0.0f, 0.0f }, { 290.0f, 0.0f }, { 360.0f, 0.0f } };
	const Solved solved({ MakeCourse(look, points, 1, 8.0f, ground) }, ground, water);
	CHECK_FALSE(solved.HasWarning("dry ground"));
	const RiverCourseOutline course = solved.network.GetOutlines()[0];
	CHECK(course.surface.back().y == Approx(13.5f).margin(1e-3f));
	CheckNeverClimbs(course);

	uint8 type = 0;
	float level = 0.0f;
	CHECK_FALSE(solved.network.EvaluateWater(320.0f, 0.0f, type, level));
	// A dry spot of a lake tile gets the lake's water type.
	REQUIRE(solved.network.EvaluateWater(302.0f, 0.0f, type, level));
	CHECK(type == 2);
	CHECK(level == Approx(13.5f));

	// So does the whole tile, although the ground is up to 0.9 m higher there: a tile has one water type, and river
	// water in it would turn the lake's water into river water. Beyond it the river is itself.
	for (float x = 281.0f; x < 304.0f; x += 2.0f)
	{
		for (const float z : { -8.0f, 0.0f, 8.0f })
		{
			REQUIRE(solved.network.EvaluateWater(x, z, type, level));
			CHECK(type == 2);
			CHECK(level == Approx(13.5f));
		}
	}
	REQUIRE(solved.network.EvaluateWater(230.0f, 0.0f, type, level));
	CHECK(type == 1);
	CHECK(level > 14.0f);

	// The lake bed is never raised.
	for (float x = 310.0f; x < 380.0f; x += 3.0f)
	{
		CHECK(solved.Height(x, 12.0f, ground) <= ground(x, 12.0f));
	}

	// A flared mouth opens like a funnel on that stretch, and nowhere else.
	look.mouthFlare = 2.0f;
	const Solved flared({ MakeCourse(look, points, 1, 8.0f, ground) }, ground, water);
	CHECK(solved.Height(303.0f, 18.0f, ground) > 13.5f);
	CHECK(flared.Height(303.0f, 18.0f, ground) < 13.0f);
	CHECK(flared.Height(303.0f, -18.0f, ground) < 13.0f);
	for (float x = 40.0f; x < 270.0f; x += 9.0f)
	{
		CHECK(flared.Height(x, 9.0f, ground) == solved.Height(x, 9.0f, ground));
	}
}

TEST_CASE("Mounds, ridges and bumps never reach the surface", "[river_network]")
{
	RiverTemplate look = PlainTemplate();
	look.cover = 0.5f;
	look.modules[0].mounds = 40.0f;
	look.modules[0].moundHeight = RiverRange{ 0.8f, 1.0f };
	look.modules[0].dunes = 1.0f;
	look.modules[0].roughness = 1.0f;
	look.modules[0].bar = 0.9f;
	const Solved solved({ MakeCourse(look, { { 0.0f, 0.0f }, { 400.0f, 0.0f } }, 1) });
	const RiverCourseOutline course = solved.network.GetOutlines()[0];
	float shallowest = 10.0f;
	float deepest = 0.0f;
	for (size_t i = 80; i < 380; i += 2)
	{
		for (float across = -4.5f; across <= 4.5f; across += 1.5f)
		{
			const float depth = course.surface[i].y - solved.Height(course.surface[i].x, across);
			shallowest = std::min(shallowest, depth);
			deepest = std::max(deepest, depth);
		}
	}
	CHECK(shallowest >= 0.45f);
	// And they are there.
	CHECK(shallowest < 0.7f);
	CHECK(deepest > 2.0f);
}

TEST_CASE("Modules follow the seed, the order that is given and their places", "[river_network]")
{
	RiverTemplate look = PlainTemplate();
	look.modules[0].length = RiverRange{ 20.0f, 30.0f };
	look.modules.push_back(look.modules[0]);
	look.modules[1].name = "pool";
	look.modules[1].depth = 2.0f;
	look.modules.push_back(look.modules[0]);
	look.modules[2].name = "spring";
	look.modules[2].places = river_place::Source;
	look.modules.push_back(look.modules[0]);
	look.modules[3].name = "delta";
	look.modules[3].places = river_place::Mouth;

	const auto names = [&look](const uint64 seed, const String& sequence)
	{
		RiverCourseInput course = MakeCourse(look, { { 0.0f, 0.0f }, { 400.0f, 0.0f } }, 1);
		course.seed = seed;
		course.sequence = sequence;
		return Solved({ course }).network.GetOutlines()[0].modules;
	};
	const auto a = names(1, "");
	CHECK(a == names(1, ""));
	CHECK(a != names(2, ""));
	CHECK(a.front().first == "spring");
	CHECK(a.back().first == "delta");
	for (size_t i = 1; i + 1 < a.size(); ++i)
	{
		CHECK((a[i].first == "run" || a[i].first == "pool"));
	}

	const auto given = names(1, "pool, run");
	for (size_t i = 0; i < given.size(); ++i)
	{
		CHECK(given[i].first == (i % 2 == 0 ? "pool" : "run"));
	}
}

TEST_CASE("Scatter keeps its depth, stays under water and out of each other's way", "[river_network]")
{
	RiverTemplate look = PlainTemplate();
	RiverScatter stone;
	stone.name = "stone";
	stone.meshes.push_back(RiverMesh{ "Stone.hmsh", 1.0f, 2.0f });
	stone.foliage = false;
	stone.collides = true;
	stone.density = 3.0f;
	stone.spacing = 1.5f;
	stone.cover = 0.4f;
	stone.sink = 0.2f;
	stone.scale = RiverRange{ 0.3f, 2.0f };
	RiverScatter weed;
	weed.name = "weed";
	weed.meshes.push_back(RiverMesh{ "Weed.hmsh", 1.0f, 1.0f });
	weed.density = 40.0f;
	weed.depth = RiverRange{ 0.8f, 5.0f };
	weed.fitDepth = RiverRange{ 0.5f, 0.9f };
	weed.scale = RiverRange{ 0.2f, 4.0f };
	weed.cover = 0.1f;
	RiverScatter reed;
	reed.name = "reed";
	reed.meshes.push_back(RiverMesh{ "Reed.hmsh", 1.0f, 2.0f });
	reed.density = 30.0f;
	reed.depth = RiverRange{ -0.5f, 0.4f };
	reed.shore = RiverRange{ -2.0f, 2.0f };
	reed.cover = -10.0f;
	look.scatter = { weed, stone, reed };

	const std::vector<RiverCourseInput> courses{ MakeCourse(look, { { 0.0f, 0.0f }, { 400.0f, 0.0f } }, 1), MakeCourse(look, { { 40.0f, -120.0f }, { 200.0f, -11.0f } }, 2, 5.0f) };
	const Solved solved(courses);
	const auto ground = [&solved](const float x, const float z) { return solved.Height(x, z); };
	std::vector<Placement> placements;
	solved.network.BuildPlacements(ground, placements);

	std::map<String, size_t> counts;
	std::set<uint64> keys;
	std::vector<const Placement*> stones;
	for (const Placement& p : placements)
	{
		++counts[p.asset];
		keys.insert(p.key);
		uint8 type = 0;
		float level = 0.0f;
		REQUIRE(solved.network.EvaluateWater(p.position.x, p.position.z, type, level));
		if (p.asset == "Stone.hmsh")
		{
			CHECK(p.kind == PlacementKind::Entity);
			CHECK(p.collides);
			CHECK(p.position.y + 2.0f * p.scale.y < level - 0.3f);
			stones.push_back(&p);
		}
		else if (p.asset == "Weed.hmsh")
		{
			CHECK(p.kind == PlacementKind::Foliage);
			CHECK(p.position.y + p.scale.y < level);
			CHECK(level - p.position.y > 0.7f);
		}
	}
	CHECK(keys.size() == placements.size());
	CHECK(counts["Stone.hmsh"] > 20);
	CHECK(counts["Weed.hmsh"] > 300);
	CHECK(counts["Reed.hmsh"] > 50);
	for (size_t i = 0; i < stones.size(); ++i)
	{
		for (size_t j = i + 1; j < stones.size(); ++j)
		{
			const float distance = std::hypot(stones[i]->position.x - stones[j]->position.x, stones[i]->position.z - stones[j]->position.z);
			CHECK(distance >= 1.5f * (stones[i]->scale.x + stones[j]->scale.x) - 1e-3f);
		}
	}

	// The same input gives the same output, and moving the far end leaves the near end alone.
	std::vector<Placement> again;
	Solved(courses).network.BuildPlacements(ground, again);
	REQUIRE(again.size() == placements.size());
	CHECK(again.front().key == placements.front().key);
	CHECK(again.back().position.x == placements.back().position.x);
}

TEST_CASE("The bed is painted, the ground beside it is not, and its tiles change material", "[river_network]")
{
	const RiverTemplate look = PlainTemplate();
	const Solved solved({ MakeCourse(look, { { 0.0f, 0.0f }, { 300.0f, 0.0f } }, 1) });
	std::array<RiverPaint, 3> paint;
	REQUIRE(solved.network.EvaluatePaint(200.0f, 0.0f, paint) == 2);
	CHECK(*paint[0].texture == "Shore");
	CHECK(paint[0].weight == 1.0f);
	CHECK(*paint[1].texture == "Bed");
	CHECK(paint[1].weight == 1.0f);
	CHECK(solved.network.EvaluatePaint(200.0f, 14.0f, paint) == 0);

	// No grass goes on below the water: the shore covers the waterline on both banks, however narrow it is (upstream the river is narrower).
	for (float x = 120.0f; x < 280.0f; x += 1.3f)
	{
		REQUIRE(solved.network.EvaluatePaint(x, 7.95f, paint) > 0);
		REQUIRE(paint[0].weight == Approx(1.0f));
		REQUIRE(solved.network.EvaluatePaint(x, -7.95f, paint) > 0);
		REQUIRE(paint[0].weight == Approx(1.0f));
	}

	// Every painted spot lies on a tile that asks for the material.
	for (float x = -20.0f; x < 330.0f; x += 1.7f)
	{
		for (float z = -20.0f; z < 20.0f; z += 0.9f)
		{
			if (solved.network.EvaluatePaint(x, z, paint) > 0)
			{
				REQUIRE(solved.network.FindTileMaterial(WorldRect{ x, z, x, z }) != nullptr);
			}
		}
	}
	CHECK(solved.network.FindTileMaterial(WorldRect{ 100.0f, 40.0f, 130.0f, 70.0f }) == nullptr);
}

TEST_CASE("Every river of a network has a flow path that ends on the river it joins", "[river_network]")
{
	const RiverTemplate look = PlainTemplate();
	const Solved solved({ MakeCourse(look, { { 0.0f, 0.0f }, { 400.0f, 0.0f } }, 1), MakeCourse(look, { { 40.0f, -120.0f }, { 200.0f, -11.0f } }, 2, 5.0f) });
	std::vector<terrain_io::water_flow::FlowPath> paths;
	solved.network.GetFlowPaths([](float, float) { return true; }, paths);
	REQUIRE(paths.size() == 2);
	CHECK(paths[0].front().x < paths[0].back().x);
	CHECK(paths[1].back().z == Approx(0.0f).margin(0.1f));

	paths.clear();
	solved.network.GetFlowPaths([](const float x, float) { return x < 100.0f || x > 300.0f; }, paths);
	CHECK(paths.size() == 3);
}

TEST_CASE("Companions gather around their anchor, on the side they are told to", "[river_network]")
{
	RiverTemplate look = PlainTemplate();
	RiverScatter stone;
	stone.name = "stone";
	stone.meshes.push_back(RiverMesh{ "Stone.hmsh", 1.0f, 0.5f });
	stone.density = 0.6f;
	stone.spacing = 1.0f;
	stone.scale = RiverRange{ 1.0f, 1.0f };
	stone.depth = RiverRange{ 1.0f, 5.0f };
	RiverScatter weed;
	weed.name = "weed";
	weed.meshes.push_back(RiverMesh{ "Weed.hmsh", 1.0f, 0.3f });
	weed.around = "stone";
	weed.count = RiverRange{ 6.0f, 6.0f };
	weed.gap = RiverRange{ 0.2f, 2.0f };
	weed.lee = 1.0f;
	weed.taper = 0.6f;
	weed.scale = RiverRange{ 1.0f, 1.0f };
	look.scatter = { stone, weed };

	const Solved solved({ MakeCourse(look, { { 0.0f, 0.0f }, { 400.0f, 0.0f } }, 1) });
	std::vector<Placement> placements;
	solved.network.BuildPlacements([&solved](const float x, const float z) { return solved.Height(x, z); }, placements);

	std::vector<const Placement*> stones;
	for (const Placement& p : placements)
	{
		if (p.asset == "Stone.hmsh")
		{
			stones.push_back(&p);
		}
	}
	REQUIRE(stones.size() > 10);
	size_t weeds = 0;
	size_t downstream = 0;
	double closeSize = 0.0;
	double farSize = 0.0;
	size_t closeCount = 0;
	size_t farCount = 0;
	for (const Placement& p : placements)
	{
		if (p.asset != "Weed.hmsh")
		{
			continue;
		}
		++weeds;
		const Placement* nearest = stones.front();
		float best = 1e9f;
		for (const Placement* s : stones)
		{
			const float distance = std::hypot(s->position.x - p.position.x, s->position.z - p.position.z);
			nearest = distance < best ? s : nearest;
			best = std::min(best, distance);
		}
		CHECK(best > 1.0f);
		CHECK(best < 3.1f);
		// The river runs towards +x.
		downstream += p.position.x > nearest->position.x ? 1 : 0;
		(best < 1.6f ? closeSize : farSize) += p.scale.x;
		++(best < 1.6f ? closeCount : farCount);
	}
	CHECK(weeds > 4 * stones.size());
	CHECK(downstream > weeds * 9 / 10);
	REQUIRE(closeCount > 0);
	REQUIRE(farCount > 0);
	CHECK(closeSize / static_cast<double>(closeCount) > farSize / static_cast<double>(farCount) + 0.1);
}

TEST_CASE("Stones lie on the slope of the bed, plants stand upright", "[river_network]")
{
	RiverTemplate look = PlainTemplate();
	RiverScatter stone;
	stone.name = "stone";
	stone.meshes.push_back(RiverMesh{ "Stone.hmsh", 1.0f, 0.3f });
	stone.density = 40.0f;
	stone.slope = 1.0f;
	stone.depth = RiverRange{ 0.0f, 9.0f };
	stone.cover = 0.0f;
	RiverScatter weed = stone;
	weed.name = "weed";
	weed.meshes.front().asset = "Weed.hmsh";
	weed.slope = 0.0f;
	look.scatter = { stone, weed };
	const Solved solved({ MakeCourse(look, { { 0.0f, 0.0f }, { 300.0f, 60.0f } }, 1) });
	std::vector<Placement> placements;
	solved.network.BuildPlacements([&solved](const float x, const float z) { return solved.Height(x, z); }, placements);

	size_t steep = 0;
	for (const Placement& p : placements)
	{
		const Vector3 up = p.rotation * Vector3::UnitY;
		if (p.asset == "Weed.hmsh")
		{
			CHECK(up.y > 0.9999f);
			continue;
		}
		const float x = p.position.x;
		const float z = p.position.z;
		const float reach = 0.4f;
		const Vector3 normal = Vector3(solved.Height(x - reach, z) - solved.Height(x + reach, z), 2.0f * reach, solved.Height(x, z - reach) - solved.Height(x, z + reach)).NormalizedCopy();
		CHECK(up.Dot(normal) > 0.999f);
		steep += normal.y < 0.97f ? 1 : 0;
	}
	CHECK(steep > 20);
}

TEST_CASE("A wide group of stones does not lie across an edge of the bed", "[river_network]")
{
	RiverTemplate look = PlainTemplate();
	RiverScatter stones;
	stones.name = "stones";
	stones.meshes.push_back(RiverMesh{ "Stones.hmsh", 1.0f, 0.25f, 1.5f });
	stones.density = 30.0f;
	stones.slope = 1.0f;
	stones.sink = 0.3f;
	stones.tilt = 0.0f;
	stones.scale = RiverRange{ 1.0f, 1.0f };
	stones.depth = RiverRange{ -50.0f, 50.0f };
	stones.cover = -50.0f;
	look.scatter = { stones };
	const Solved solved({ MakeCourse(look, { { 0.0f, 0.0f }, { 300.0f, 0.0f } }, 1) });
	// Ridges across the river, every 10 m.
	const auto ridges = [](const float x, float)
	{
		return -0.4f * std::abs(x - 10.0f * std::round(x / 10.0f));
	};
	std::vector<Placement> placements;
	solved.network.BuildPlacements(ridges, placements);

	CHECK(placements.size() > 50);
	for (const Placement& p : placements)
	{
		// The group is buried by 7 cm, so no stone at its rim hangs in the water.
		for (int i = 0; i < 16; ++i)
		{
			const float angle = 6.2831853f * static_cast<float>(i) / 16.0f;
			const Vector3 rim = p.position + p.rotation * Vector3(1.2f * std::cos(angle), 0.0f, 1.2f * std::sin(angle));
			CHECK(rim.y < ridges(rim.x, rim.z) + 0.03f);
		}
	}
}

TEST_CASE("Patches cover the share they are given and lie along the current", "[river_network]")
{
	RiverTemplate look = PlainTemplate();
	RiverScatter weed;
	weed.name = "weed";
	weed.meshes.push_back(RiverMesh{ "Weed.hmsh", 1.0f, 0.3f });
	weed.density = 100.0f;
	weed.depth = RiverRange{ 0.0f, 9.0f };
	weed.shore = RiverRange{ 2.0f, 100.0f };
	weed.clumpSize = 6.0f;
	const std::vector<std::pair<float, float>> line{ { 0.0f, 0.0f }, { 900.0f, 0.0f } };

	const auto grow = [&](const float clump, const float stretch)
	{
		weed.clump = clump;
		weed.stretch = stretch;
		look.scatter = { weed };
		const Solved solved({ MakeCourse(look, line, 1, 20.0f) });
		std::vector<Placement> placements;
		solved.network.BuildPlacements([&solved](const float x, const float z) { return solved.Height(x, z); }, placements);
		return placements;
	};
	// The share of 1 m cells next to a plant that hold one too, along and across the river.
	const auto neighbours = [](const std::vector<Placement>& placements, const int dx, const int dz)
	{
		std::set<std::pair<int, int>> cells;
		for (const Placement& p : placements)
		{
			cells.insert({ static_cast<int>(std::floor(p.position.x)), static_cast<int>(std::floor(p.position.z)) });
		}
		size_t both = 0;
		for (const auto& [x, z] : cells)
		{
			both += cells.count({ x + dx, z + dz });
		}
		return static_cast<float>(both) / static_cast<float>(cells.size());
	};

	const float full = static_cast<float>(grow(0.0f, 1.0f).size());
	for (const float stretch : { 1.0f, 2.0f, 4.0f, 8.0f })
	{
		for (const float clump : { 0.3f, 0.5f, 0.7f })
		{
			CAPTURE(stretch, clump);
			CHECK(std::abs(static_cast<float>(grow(clump, stretch).size()) / full - (1.0f - clump)) < 0.12f);
		}
	}
	const std::vector<Placement> streaks = grow(0.6f, 5.0f);
	CHECK(neighbours(streaks, 5, 0) > neighbours(streaks, 0, 5) + 0.12f);
}

TEST_CASE("Banks, plants and silt tell the inside of a bend from the outside", "[river_network]")
{
	RiverTemplate look = PlainTemplate();
	look.siltTexture = "Silt";
	look.modules[0].silt = 0.5f;
	look.modules[0].current = 0.7f;
	look.pointBar = 3.0f;
	const auto bush = [](const String& name, const float lo, const float hi)
	{
		RiverScatter rule;
		rule.name = name;
		rule.meshes.push_back(RiverMesh{ name + ".hmsh", 1.0f, 1.0f });
		rule.density = 30.0f;
		rule.depth = RiverRange{ -20.0f, 0.0f };
		rule.shore = RiverRange{ -6.0f, -1.0f };
		rule.cover = -20.0f;
		rule.bend = RiverRange{ lo, hi };
		rule.lean = 20.0f;
		return rule;
	};
	look.scatter = { bush("Outer", -1.0f, -0.3f), bush("Inner", 0.3f, 1.0f) };

	// A half circle around (150, 0) that is open towards -z.
	std::vector<std::pair<float, float>> arc;
	for (int i = 0; i <= 12; ++i)
	{
		const float w = 3.14159265f * static_cast<float>(i) / 12.0f;
		arc.push_back({ 150.0f - 45.0f * std::cos(w), 45.0f * std::sin(w) });
	}
	const Solved solved({ MakeCourse(look, arc, 1) });
	std::vector<Placement> placements;
	solved.network.BuildPlacements([&solved](const float x, const float z) { return solved.Height(x, z); }, placements);

	std::map<String, size_t> counts;
	for (const Placement& p : placements)
	{
		++counts[p.asset];
		const float radius = std::hypot(p.position.x - 150.0f, p.position.z);
		CHECK((p.asset == "Outer.hmsh") == (radius > 45.0f));
		// They lean over the water.
		const Vector3 up = p.rotation * Vector3::UnitY;
		const float outwards = (up.x * (p.position.x - 150.0f) + up.z * p.position.z) / radius;
		CHECK((radius > 45.0f ? -outwards : outwards) > 0.1f);
	}
	CHECK(counts["Outer.hmsh"] > 30);
	CHECK(counts["Inner.hmsh"] > 30);

	// Silt lies inside, gravel reaches out of the water there and only there.
	const auto weightOf = [&solved](const String& texture, const float radius)
	{
		float sum = 0.0f;
		for (int i = 3; i <= 9; ++i)
		{
			const float w = 3.14159265f * static_cast<float>(i) / 12.0f;
			std::array<RiverPaint, 3> paint;
			const size_t count = solved.network.EvaluatePaint(150.0f - radius * std::cos(w), radius * std::sin(w), paint);
			for (size_t n = 0; n < count; ++n)
			{
				sum += *paint[n].texture == texture ? paint[n].weight / 7.0f : 0.0f;
			}
		}
		return sum;
	};
	CHECK(weightOf("Silt", 41.0f) > weightOf("Silt", 49.0f) + 0.3f);
	CHECK(weightOf("Shore", 45.0f - 9.0f) > weightOf("Shore", 45.0f + 9.0f) + 0.3f);
	CHECK(weightOf("Bed", 45.0f - 9.0f) < 0.1f);
}

namespace
{
	float Flat(float, float)
	{
		return 10.0f;
	}

	/// A round lake; `turns` = -1 draws its shore the other way round.
	RiverCourseInput MakeLake(const RiverTemplate& look, const float x, const float z, const float radius, const uint64 id, const float turns = 1.0f,
		const Ground& ground = Flat)
	{
		std::vector<std::pair<float, float>> points;
		for (int i = 0; i < 12; ++i)
		{
			const float angle = turns * 6.2831853f * static_cast<float>(i) / 12.0f;
			points.emplace_back(x + radius * std::cos(angle), z + radius * std::sin(angle));
		}
		RiverCourseInput lake = MakeCourse(look, points, id, 10.0f, ground);
		lake.spline.closed = true;
		return lake;
	}
}

TEST_CASE("A closed line is the shore of a lake", "[river_network]")
{
	const RiverTemplate look = PlainTemplate();
	for (const float turns : { 1.0f, -1.0f })
	{
		const Solved solved({ MakeLake(look, 0.0f, 0.0f, 50.0f, 1, turns) }, Flat);
		CHECK(solved.warnings.empty());

		// Full depth from the end of the shelf to the middle, and an even slope up to the shore.
		for (const float r : { 0.0f, 15.0f, 30.0f, 39.0f })
		{
			CHECK(solved.Depth(r, 0.0f, Flat) == Approx(2.0f).margin(0.15f));
			CHECK(solved.Depth(0.0f, -r, Flat) == Approx(2.0f).margin(0.15f));
		}
		CHECK(solved.Depth(47.0f, 0.0f, Flat) < 1.3f);
		CHECK(solved.Depth(47.0f, 0.0f, Flat) > 0.3f);
		uint8 type = 0;
		float level = 0.0f;
		REQUIRE(solved.network.EvaluateWater(0.0f, 0.0f, type, level));
		CHECK(level == Approx(9.5f));

		// Dry around it, and untouched further out.
		for (float angle = 0.0f; angle < 6.28f; angle += 0.1f)
		{
			CHECK(solved.Height(53.0f * std::cos(angle), 53.0f * std::sin(angle), Flat) > 9.5f);
			CHECK(solved.Height(100.0f * std::cos(angle), 100.0f * std::sin(angle), Flat) == 10.0f);
			CHECK_FALSE(solved.network.EvaluateWater(100.0f * std::cos(angle), 100.0f * std::sin(angle), type, level));
		}

		// Its bed is painted everywhere, its tiles change material, and nothing flows.
		std::array<RiverPaint, 3> paint;
		REQUIRE(solved.network.EvaluatePaint(5.0f, 5.0f, paint) == 2);
		CHECK(*paint[1].texture == "Bed");
		CHECK(paint[1].weight == Approx(1.0f));
		CHECK(solved.network.EvaluatePaint(70.0f, 0.0f, paint) == 0);
		const String* bed = nullptr;
		const String* const material = solved.network.FindTileMaterial(WorldRect{ -4.0f, -4.0f, 4.0f, 4.0f }, &bed);
		REQUIRE(material != nullptr);
		CHECK(*material == "River.hmi");
		REQUIRE(bed != nullptr);
		CHECK(*bed == "Bed");
		CHECK(solved.network.FindTileMaterial(WorldRect{ 90.0f, 90.0f, 98.0f, 98.0f }) == nullptr);
		std::vector<terrain_io::water_flow::FlowPath> flow;
		solved.network.GetFlowPaths([](float, float) { return true; }, flow);
		CHECK(flow.empty());
		const RiverCourseOutline outline = solved.network.GetOutlines()[0];
		CHECK(outline.isLake);
	}
}

TEST_CASE("The bed of a lake has no seam where its shore line closes", "[river_network]")
{
	RiverTemplate look = PlainTemplate();
	RiverModule deep = look.modules[0];
	deep.name = "deep";
	deep.depth = 2.0f;
	deep.width = 1.6f;
	look.modules.push_back(deep);
	RiverCourseInput lake = MakeLake(look, 0.0f, 0.0f, 60.0f, 3);
	lake.sequence = "run, deep";
	const Solved solved({ lake }, Flat);
	float steepest = 0.0f;
	const auto step = [&solved](const float angle)
	{
		return std::abs(solved.Height(50.0f * std::cos(angle), 50.0f * std::sin(angle), Flat) - solved.Height(50.0f * std::cos(angle + 0.01f), 50.0f * std::sin(angle + 0.01f), Flat));
	};
	for (float angle = 0.2f; angle < 6.0f; angle += 0.01f)
	{
		steepest = std::max(steepest, step(angle));
	}
	for (float angle = -0.1f; angle < 0.1f; angle += 0.01f)
	{
		CHECK(step(angle) <= steepest + 0.03f);
	}
}

TEST_CASE("A lake takes a given level and fills the hole it is drawn over", "[river_network]")
{
	// An old basin, 14 m deep, that is wider than the new lake needs.
	const auto ground = [](const float x, const float z)
	{
		return std::hypot(x, z) < 45.0f ? -14.0f : 0.0f;
	};
	const RiverTemplate look = PlainTemplate();
	RiverCourseInput lake = MakeLake(look, 0.0f, 0.0f, 50.0f, 1, 1.0f, ground);
	lake.fixedLevel = true;
	lake.level = -0.8f;
	const Solved solved({ lake }, ground);
	CHECK(solved.Height(0.0f, 0.0f, ground) == Approx(-2.8f).margin(0.15f));
	CHECK(solved.Height(43.0f, 0.0f, ground) == Approx(solved.Height(-43.0f, 0.0f, ground)).margin(0.2f));
	uint8 type = 0;
	float level = 0.0f;
	REQUIRE(solved.network.EvaluateWater(10.0f, 10.0f, type, level));
	CHECK(level == Approx(-0.8f));
}

TEST_CASE("Rivers end and begin in a lake of their network", "[river_network]")
{
	const RiverTemplate look = PlainTemplate();
	const std::vector<RiverCourseInput> courses{ MakeCourse(look, { { -250.0f, 0.0f }, { -100.0f, 0.0f }, { -20.0f, 0.0f } }, 1, 7.0f, Flat),
		MakeLake(look, 0.0f, 0.0f, 50.0f, 2), MakeCourse(look, { { 20.0f, 0.0f }, { 120.0f, 0.0f }, { 260.0f, 0.0f } }, 3, 7.0f, Flat) };
	const Solved solved(courses, Flat);
	CHECK_FALSE(solved.HasWarning("River 1"));
	const std::vector<RiverCourseOutline> outlines = solved.network.GetOutlines();
	REQUIRE(outlines.size() == 3);
	CHECK_FALSE(outlines[0].isLake);
	CHECK(outlines[1].isLake);

	// One sheet of water from the river through the lake into the other river, without a dam on the way.
	for (float x = -200.0f; x < 90.0f; x += 1.0f)
	{
		uint8 type = 0;
		float level = 0.0f;
		if (std::abs(x) < 75.0f)
		{
			REQUIRE(solved.network.EvaluateWater(x, 0.0f, type, level));
			CHECK(type == 1);
			CHECK(level == Approx(9.5f).margin(1e-3f));
		}
	}
	for (float x = -60.0f; x <= 60.0f; x += 1.0f)
	{
		INFO(x);
		CHECK(9.5f - solved.Height(x, 0.0f, Flat) > 1.0f);
	}

	// The bed goes on under the mouth: no strip of grass where the river dissolves.
	std::array<RiverPaint, 3> paint;
	for (float x = -60.0f; x <= 60.0f; x += 1.0f)
	{
		REQUIRE(solved.network.EvaluatePaint(x, 0.0f, paint) >= 2);
		CHECK(paint[1].weight > 0.95f);
	}

	std::vector<terrain_io::water_flow::FlowPath> flow;
	solved.network.GetFlowPaths([](float, float) { return true; }, flow);
	CHECK(flow.size() == 2);
}

TEST_CASE("A lake may dress water that is there already and leave it as it is", "[river_network]")
{
	const auto ground = [](const float x, const float z)
	{
		return std::hypot(x, z) < 50.0f ? -3.0f : 1.0f;
	};
	const auto water = [](const float x, const float z)
	{
		RiverBaseWater w;
		w.wet = std::hypot(x, z) < 50.0f;
		w.level = -0.5f;
		w.tileType = 2;
		return w;
	};
	RiverTemplate look = PlainTemplate();
	RiverScatter stones;
	stones.name = "stones";
	stones.meshes.push_back(RiverMesh{ "Stone.hmsh" });
	stones.density = 5.0f;
	look.scatter.push_back(stones);
	RiverCourseInput harbour = MakeLake(look, 0.0f, 0.0f, 50.0f, 1, 1.0f, ground);
	harbour.keepGround = true;
	const Solved solved({ harbour }, ground, water);
	uint8 type = 0;
	float level = 0.0f;
	for (float x = -80.0f; x < 80.0f; x += 7.0f)
	{
		CHECK(solved.Height(x, 5.0f, ground) == ground(x, 5.0f));
		CHECK_FALSE(solved.network.EvaluateWater(x, 5.0f, type, level));
	}
	std::array<RiverPaint, 3> paint;
	CHECK(solved.network.EvaluatePaint(0.0f, 0.0f, paint) == 2);
	std::vector<Placement> placements;
	solved.network.BuildPlacements(ground, placements);
	CHECK(placements.size() > 100);
	for (const Placement& p : placements)
	{
		CHECK(std::hypot(p.position.x, p.position.z) < 51.0f);
		CHECK(p.position.y < -2.5f);
	}
}
