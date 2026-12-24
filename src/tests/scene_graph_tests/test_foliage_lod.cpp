// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "scene_graph/foliage_lod_builder.h"
#include "scene_graph/foliage_lod_group.h"

#include <algorithm>
#include <cmath>
#include <numbers>

using namespace mmo;

namespace
{
	/// 1000 loose quads of one unit in a block of ten units.
	void MakeCards(std::vector<Vector3>& positions, std::vector<uint32>& indices)
	{
		for (int i = 0; i < 1000; ++i)
		{
			const Vector3 corner(static_cast<float>(i % 10) * 1.5f, static_cast<float>(i / 10 % 10) * 1.5f, static_cast<float>(i / 100) * 1.5f);
			const uint32 first = static_cast<uint32>(positions.size());
			positions.insert(positions.end(), { corner, corner + Vector3(1.0f, 0.0f, 0.0f), corner + Vector3(1.0f, 1.0f, 0.0f), corner + Vector3(0.0f, 1.0f, 0.0f) });
			for (const uint32 offset : { 0u, 1u, 2u, 0u, 2u, 3u })
			{
				indices.push_back(first + offset);
			}
		}
	}

	/// An upright trunk of 16 sides and 40 rings with a texture seam, 10 units high, radius 1.
	void MakeTrunk(std::vector<Vector3>& positions, std::vector<uint32>& indices)
	{
		for (int ring = 0; ring <= 40; ++ring)
		{
			for (int side = 0; side <= 16; ++side)
			{
				const float angle = static_cast<float>(side % 16) / 8.0f * std::numbers::pi_v<float>;
				positions.emplace_back(std::cos(angle), static_cast<float>(ring) * 0.25f, std::sin(angle));
			}
		}
		for (uint32 ring = 0; ring < 40; ++ring)
		{
			for (uint32 side = 0; side < 16; ++side)
			{
				const uint32 a = ring * 17 + side;
				for (const uint32 index : { a, a + 17, a + 1, a + 1, a + 17, a + 18 })
				{
					indices.push_back(index);
				}
			}
		}
	}
}

TEST_CASE("Thinned out leaf cards keep the shape and density of the crown", "[foliage_lod]")
{
	std::vector<Vector3> positions;
	std::vector<uint32> indices;
	MakeCards(positions, indices);

	const FoliageLodGeometry lod = ThinOutCards(positions, indices, 0.25f);
	REQUIRE(lod.indices.size() % 6 == 0);
	CHECK(std::abs(static_cast<int>(lod.indices.size() / 6) - 250) <= 2);
	CHECK(lod.sourceVertices.size() == lod.positions.size());

	// A quarter of the cards at four times the area each
	float area = 0.0f;
	Vector3 minimum = lod.positions[0], maximum = lod.positions[0];
	for (size_t i = 0; i < lod.indices.size(); i += 3)
	{
		const Vector3& a = lod.positions[lod.indices[i]];
		area += (lod.positions[lod.indices[i + 1]] - a).Cross(lod.positions[lod.indices[i + 2]] - a).GetLength() * 0.5f;
	}
	CHECK(area == Approx(1000.0f).epsilon(0.02));

	for (const Vector3& p : lod.positions)
	{
		minimum = Vector3(std::min(minimum.x, p.x), std::min(minimum.y, p.y), std::min(minimum.z, p.z));
		maximum = Vector3(std::max(maximum.x, p.x), std::max(maximum.y, p.y), std::max(maximum.z, p.z));
	}
	CHECK(maximum.x - minimum.x == Approx(14.5f).margin(2.0f));
	CHECK(maximum.z - minimum.z == Approx(13.5f).margin(2.0f));
}

TEST_CASE("A simplified trunk stays closed around its axis and keeps its height", "[foliage_lod]")
{
	std::vector<Vector3> positions;
	std::vector<uint32> indices;
	MakeTrunk(positions, indices);

	const FoliageLodGeometry lod = SimplifySurface(positions, indices, 0.1f);
	CHECK(lod.indices.size() / 3 <= 128);
	CHECK(lod.indices.size() / 3 >= 16);

	float lowest = 100.0f, highest = -100.0f, area = 0.0f;
	for (const Vector3& p : lod.positions)
	{
		lowest = std::min(lowest, p.y);
		highest = std::max(highest, p.y);
		CHECK(std::hypot(p.x, p.z) == Approx(1.0f).margin(0.01f));
	}
	for (size_t i = 0; i < lod.indices.size(); i += 3)
	{
		const Vector3& a = lod.positions[lod.indices[i]];
		area += (lod.positions[lod.indices[i + 1]] - a).Cross(lod.positions[lod.indices[i + 2]] - a).GetLength() * 0.5f;
	}
	CHECK(lowest == Approx(0.0f));
	CHECK(highest == Approx(10.0f));
	CHECK(area == Approx(2.0f * std::numbers::pi_v<float> * 10.0f).epsilon(0.1));
}

TEST_CASE("Every plant is drawn with exactly one level that fits its distance", "[foliage_lod]")
{
	const float near1 = FoliageLodGroup::GetLevelDistance(1, 5.0f);
	const float near2 = FoliageLodGroup::GetLevelDistance(2, 5.0f);
	REQUIRE(near1 < near2);

	FoliageLodGroup group({ Vector4(0.0f, 0.0f, 0.0f, 5.0f), Vector4(near1 + 5.0f, 0.0f, 0.0f, 5.0f), Vector4(near2 + 5.0f, 0.0f, 0.0f, 5.0f) }, 3);
	CHECK(group.HoldsAll(0));

	group.Update({ Vector3::Zero }, 1.0f);
	CHECK(group.GetInstances(0) == std::vector<uint32>{ 0 });
	CHECK(group.GetInstances(1) == std::vector<uint32>{ 1 });
	CHECK(group.GetInstances(2) == std::vector<uint32>{ 2 });
	CHECK(group.IsCoarsest(2));

	SECTION("a small step back and forth over the border changes nothing")
	{
		group.Update({ Vector3(7.0f, 0.0f, 0.0f) }, 1.0f);
		CHECK(group.GetInstances(1) == std::vector<uint32>{ 1 });
		CHECK(group.GetInstances(2) == std::vector<uint32>{ 2 });
	}

	SECTION("walking up brings the detail back")
	{
		group.Update({ Vector3(near2, 0.0f, 0.0f) }, 1.0f);
		CHECK(group.GetInstances(0).size() == 1);
		CHECK(group.GetInstances(0)[0] == 2);
	}

	SECTION("the nearest of several viewpoints counts")
	{
		group.Update({ Vector3::Zero, Vector3(near2 + 5.0f, 0.0f, 0.0f), Vector3(near1 + 5.0f, 0.0f, 0.0f) }, 1.0f);
		CHECK(group.HoldsAll(0));
	}

	SECTION("factor 0 switches the levels off")
	{
		group.Update({ Vector3::Zero }, 0.0f);
		CHECK(group.HoldsAll(0));
	}
}
