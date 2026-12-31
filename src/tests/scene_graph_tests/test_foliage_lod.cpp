// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "scene_graph/foliage_lod_builder.h"
#include "scene_graph/foliage_lod_group.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <numeric>
#include <utility>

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

	/// A tree like a fir: ten tiers of five long branches, each a strip of eight quads that hangs down in an arc.
	void MakeBranches(std::vector<Vector3>& positions, std::vector<Vector2>& texCoords, std::vector<uint32>& indices)
	{
		for (int branch = 0; branch < 50; ++branch)
		{
			const float angle = static_cast<float>(branch) * 2.4f;
			const float height = 2.0f + static_cast<float>(branch / 5);
			const float length = 3.0f - 0.25f * static_cast<float>(branch / 5);
			const Vector3 outwards(std::cos(angle), 0.0f, std::sin(angle));
			const Vector3 side(-outwards.z, 0.0f, outwards.x);
			const uint32 first = static_cast<uint32>(positions.size());
			for (int step = 0; step <= 8; ++step)
			{
				const float along = static_cast<float>(step) / 8.0f;
				const Vector3 middle = outwards * (0.2f + length * along) + Vector3(0.0f, height - along * along, 0.0f);
				positions.insert(positions.end(), { middle - side * 0.4f, middle + side * 0.4f });
				texCoords.insert(texCoords.end(), { Vector2(along, 0.0f), Vector2(along, 1.0f) });
			}
			for (uint32 step = 0; step < 8; ++step)
			{
				const uint32 a = first + step * 2;
				for (const uint32 index : { a, a + 1, a + 2, a + 2, a + 1, a + 3 })
				{
					indices.push_back(index);
				}
			}
		}
	}

	/// The box around the vertices.
	std::pair<Vector3, Vector3> GetExtent(const std::vector<Vector3>& positions)
	{
		Vector3 minimum = positions[0], maximum = positions[0];
		for (const Vector3& p : positions)
		{
			minimum = Vector3(std::min(minimum.x, p.x), std::min(minimum.y, p.y), std::min(minimum.z, p.z));
			maximum = Vector3(std::max(maximum.x, p.x), std::max(maximum.y, p.y), std::max(maximum.z, p.z));
		}
		return { minimum, maximum };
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

TEST_CASE("A tree of few large branches keeps every one of them", "[foliage_lod]")
{
	std::vector<Vector3> positions;
	std::vector<Vector2> texCoords;
	std::vector<uint32> indices;
	MakeBranches(positions, texCoords, indices);

	const float tolerance = GENERATE(0.04f, 0.15f);
	const FoliageLodGeometry lod = SimplifyCards(positions, texCoords, indices, tolerance);
	CHECK(CountPieces(lod) == 50);
	CHECK(lod.indices.size() <= indices.size() / 2);
	CHECK(EstimateCoverage(lod.positions, lod.indices) == Approx(EstimateCoverage(positions, indices)).epsilon(0.06));

	const auto [oldMinimum, oldMaximum] = GetExtent(positions);
	const auto [minimum, maximum] = GetExtent(lod.positions);
	CHECK((minimum - oldMinimum).GetLength() <= tolerance * 2.0f);
	CHECK((maximum - oldMaximum).GetLength() <= tolerance * 2.0f);
}

TEST_CASE("The picture on a flat card keeps its place", "[foliage_lod]")
{
	// Four points in a row on each long side; the texture is stretched on the first third
	const std::vector<Vector3> positions = { { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 2.0f, 0.0f, 0.0f }, { 3.0f, 0.0f, 0.0f },
		{ 0.0f, 1.0f, 0.0f }, { 1.0f, 1.0f, 0.0f }, { 2.0f, 1.0f, 0.0f }, { 3.0f, 1.0f, 0.0f } };
	const std::vector<Vector2> texCoords = { { 0.0f, 0.0f }, { 0.1f, 0.0f }, { 0.55f, 0.0f }, { 1.0f, 0.0f },
		{ 0.0f, 1.0f }, { 0.1f, 1.0f }, { 0.55f, 1.0f }, { 1.0f, 1.0f } };
	std::vector<uint32> indices;
	for (const uint32 a : { 0u, 1u, 2u })
	{
		indices.insert(indices.end(), { a, a + 1, a + 4, a + 4, a + 1, a + 5 });
	}

	const FoliageLodGeometry lod = SimplifyCards(positions, texCoords, indices, 0.05f);
	CHECK(lod.indices.size() == 12);
	CHECK(std::count(lod.sourceVertices.begin(), lod.sourceVertices.end(), 1u) == 1);
	CHECK(std::count(lod.sourceVertices.begin(), lod.sourceVertices.end(), 2u) == 0);

	// However far it may move, a card is still there
	CHECK(SimplifyCards(positions, texCoords, indices, 100.0f).indices.size() == 6);
}

TEST_CASE("Thinned out leaf cards keep the outline and density of the crown", "[foliage_lod]")
{
	FoliageLodGeometry crown;
	MakeCards(crown.positions, crown.indices);
	crown.sourceVertices.resize(crown.positions.size());
	std::iota(crown.sourceVertices.begin(), crown.sourceVertices.end(), 0);

	const FoliageLodGeometry lod = ThinOutCards(crown, 0.5f);
	CHECK(std::abs(static_cast<int>(CountPieces(lod)) - 500) <= 2);
	CHECK(lod.sourceVertices.size() == lod.positions.size());
	CHECK(EstimateCoverage(lod.positions, lod.indices) == Approx(EstimateCoverage(crown.positions, crown.indices)).epsilon(0.02));

	const auto [oldMinimum, oldMaximum] = GetExtent(crown.positions);
	const auto [minimum, maximum] = GetExtent(lod.positions);
	for (const float overhang : { oldMinimum.x - minimum.x, oldMinimum.y - minimum.y, oldMinimum.z - minimum.z,
		maximum.x - oldMaximum.x, maximum.y - oldMaximum.y, maximum.z - oldMaximum.z })
	{
		CHECK(overhang <= 0.15f);
		CHECK(overhang >= -1.0f);
	}
}

TEST_CASE("A simplified trunk stays closed around its axis and keeps its height", "[foliage_lod]")
{
	std::vector<Vector3> positions;
	std::vector<uint32> indices;
	MakeTrunk(positions, indices);

	// A twig beside the trunk, thinner than wanted
	const uint32 twig = static_cast<uint32>(positions.size());
	positions.insert(positions.end(), { { 3.0f, 5.0f, 0.0f }, { 4.0f, 5.0f, 0.0f }, { 3.0f, 5.01f, 0.0f } });
	indices.insert(indices.end(), { twig, twig + 1, twig + 2 });

	const FoliageLodGeometry lod = SimplifySurface(positions, indices, 0.1f, 0.05f);
	CHECK(lod.indices.size() / 3 <= 160);
	CHECK(lod.indices.size() / 3 >= 10);
	CHECK(CountPieces(lod) == 1);

	float area = 0.0f;
	for (const Vector3& p : lod.positions)
	{
		CHECK(std::hypot(p.x, p.z) == Approx(1.0f).margin(0.01f));
	}
	for (size_t i = 0; i < lod.indices.size(); i += 3)
	{
		const Vector3& a = lod.positions[lod.indices[i]];
		area += (lod.positions[lod.indices[i + 1]] - a).Cross(lod.positions[lod.indices[i + 2]] - a).GetLength() * 0.5f;
	}
	const auto [minimum, maximum] = GetExtent(lod.positions);
	CHECK(minimum.y == Approx(0.0f).margin(0.1f));
	CHECK(maximum.y == Approx(10.0f).margin(0.1f));
	CHECK(area == Approx(2.0f * std::numbers::pi_v<float> * 10.0f).epsilon(0.1));
}

TEST_CASE("A thin trunk keeps its thickness however coarse the level is", "[foliage_lod]")
{
	std::vector<Vector3> positions;
	std::vector<uint32> indices;
	MakeTrunk(positions, indices);

	const FoliageLodGeometry lod = SimplifySurface(positions, indices, 3.0f, 0.0f);
	CHECK(lod.indices.size() / 3 <= 40);
	CHECK(EstimateCoverage(lod.positions, lod.indices) >= 0.85f * EstimateCoverage(positions, indices));

	// Its foot does not end in a point
	const auto isOnGround = [](const Vector3& p) { return p.y < 0.01f; };
	CHECK(std::count_if(lod.positions.begin(), lod.positions.end(), isOnGround) >= 3);
}

TEST_CASE("Every plant is drawn with the level that fits its distance", "[foliage_lod]")
{
	constexpr float LongEnough = FoliageLodGroup::FadeSeconds * 1.1f;
	const float near1 = FoliageLodGroup::GetLevelDistance(1, 5.0f);
	const float near2 = FoliageLodGroup::GetLevelDistance(2, 5.0f);
	REQUIRE(near1 < near2);

	FoliageLodGroup group({ Vector4(0.0f, 0.0f, 0.0f, 5.0f), Vector4(near1 + 5.0f, 0.0f, 0.0f, 5.0f), Vector4(near2 + 5.0f, 0.0f, 0.0f, 5.0f) }, 3);
	CHECK(group.HoldsAll(0));

	// The first decision comes without a transition
	group.Update({ Vector3::Zero }, 1.0f, 0.0f);
	CHECK(!group.IsFading());
	CHECK(group.GetInstances(0) == std::vector<uint32>{ 0 });
	CHECK(group.GetInstances(1) == std::vector<uint32>{ 1 });
	CHECK(group.GetInstances(2) == std::vector<uint32>{ 2 });
	CHECK(group.IsCoarsest(2));

	SECTION("a mesh with one more level is drawn with it far away")
	{
		const float near3 = FoliageLodGroup::GetLevelDistance(3, 5.0f);
		REQUIRE(near2 < near3);

		FoliageLodGroup farGroup({ Vector4(near2 + 5.0f, 0.0f, 0.0f, 5.0f), Vector4(near3 + 5.0f, 0.0f, 0.0f, 5.0f) }, 4);
		farGroup.Update({ Vector3::Zero }, 1.0f, 0.0f);
		CHECK(farGroup.GetInstances(2) == std::vector<uint32>{ 0 });
		CHECK(farGroup.GetInstances(3) == std::vector<uint32>{ 1 });
	}

	SECTION("a small step back and forth over the border changes nothing")
	{
		group.Update({ Vector3(7.0f, 0.0f, 0.0f) }, 1.0f, LongEnough);
		CHECK(!group.IsFading());
		CHECK(group.GetInstances(1) == std::vector<uint32>{ 1 });
		CHECK(group.GetInstances(2) == std::vector<uint32>{ 2 });
	}

	SECTION("a leap of the viewer changes the levels at once")
	{
		group.Update({ Vector3(near2, 0.0f, 0.0f) }, 1.0f, 0.01f);
		CHECK(!group.IsFading());
		CHECK(group.GetInstances(0) == std::vector<uint32>{ 2 });
	}

	SECTION("the nearest of several viewpoints counts")
	{
		group.Update({ Vector3::Zero, Vector3(near2 + 5.0f, 0.0f, 0.0f), Vector3(near1 + 5.0f, 0.0f, 0.0f) }, 1.0f, 0.01f);
		CHECK(group.HoldsAll(0));
	}

	SECTION("factor 0 switches the levels off")
	{
		group.Update({ Vector3::Zero }, 0.0f, 0.01f);
		group.Update({ Vector3::Zero }, 0.0f, LongEnough);
		CHECK(group.HoldsAll(0));
	}
}

TEST_CASE("A level is needed while plants are drawn with it, the coarsest always", "[foliage_lod]")
{
	const float border = FoliageLodGroup::GetLevelDistance(1, 5.0f);
	FoliageLodGroup group({ Vector4(border - 2.0f, 0.0f, 0.0f, 5.0f) }, 3);
	CHECK(group.Update({ Vector3::Zero }, 1.0f, 0.0f));
	CHECK(group.IsNeeded(0));
	CHECK_FALSE(group.IsNeeded(1));
	CHECK(group.IsNeeded(2)); // The shadow map of the fog draws every plant with it

	// Nothing to look at again while the viewer stands still
	CHECK_FALSE(group.Update({ Vector3::Zero }, 1.0f, 0.01f));

	// Both levels during the transition
	CHECK(group.Update({ Vector3(-3.0f, 0.0f, 0.0f) }, 1.0f, 0.01f));
	CHECK(group.IsNeeded(0));
	CHECK(group.IsNeeded(1));
	CHECK_FALSE(group.Update({ Vector3(-3.0f, 0.0f, 0.0f) }, 1.0f, FoliageLodGroup::FadeSeconds * 0.5f));

	CHECK(group.Update({ Vector3(-3.0f, 0.0f, 0.0f) }, 1.0f, FoliageLodGroup::FadeSeconds));
	CHECK_FALSE(group.IsNeeded(0));
	CHECK(group.IsNeeded(1));
}

TEST_CASE("A plant changes its level in a smooth transition", "[foliage_lod]")
{
	const float border = FoliageLodGroup::GetLevelDistance(1, 5.0f);
	FoliageLodGroup group({ Vector4(border - 2.0f, 0.0f, 0.0f, 5.0f) }, 2);
	group.Update({ Vector3::Zero }, 1.0f, 0.0f);
	REQUIRE(group.HoldsAll(0));

	group.Update({ Vector3(-3.0f, 0.0f, 0.0f) }, 1.0f, 0.01f);
	REQUIRE(group.IsFading());
	CHECK(group.GetInstances(0) == std::vector<uint32>{ 0 });
	CHECK(group.GetInstances(1) == std::vector<uint32>{ 0 });
	CHECK(!group.HoldsAll(0));
	CHECK(!group.HoldsAll(1));

	// The viewer stands still, the transition goes on
	group.Update({ Vector3(-3.0f, 0.0f, 0.0f) }, 1.0f, FoliageLodGroup::FadeSeconds * 0.25f);
	CHECK(group.GetCoverage(1, 0) == Approx(0.25f));
	CHECK(group.GetCoverage(0, 0) == Approx(-0.75f));

	SECTION("and ends with the new level alone")
	{
		group.Update({ Vector3(-3.0f, 0.0f, 0.0f) }, 1.0f, FoliageLodGroup::FadeSeconds);
		CHECK(group.HoldsAll(1));
		CHECK(group.GetInstances(0).empty());
		CHECK(group.GetCoverage(1, 0) == 1.0f);
	}

	SECTION("a viewer who turns back meanwhile gets the detail back afterwards")
	{
		group.Update({ Vector3(15.0f, 0.0f, 0.0f) }, 1.0f, 0.01f);
		CHECK(group.GetCoverage(1, 0) > 0.0f);
		group.Update({ Vector3(15.0f, 0.0f, 0.0f) }, 1.0f, FoliageLodGroup::FadeSeconds);
		CHECK(group.GetCoverage(0, 0) == Approx(0.0f));
		group.Update({ Vector3(15.0f, 0.0f, 0.0f) }, 1.0f, FoliageLodGroup::FadeSeconds * 1.1f);
		CHECK(group.HoldsAll(0));
	}
}

TEST_CASE("A plant too small to see is not drawn", "[foliage_lod]")
{
	const float border = FoliageLodGroup::GetVanishDistance(1.0f);
	const uint8 levelCount = GENERATE(as<uint8>{}, 1, 3);
	const uint8 coarsest = levelCount - 1;
	FoliageLodGroup group({ Vector4(border - 5.0f, 0.0f, 0.0f, 1.0f), Vector4(border + 5.0f, 0.0f, 0.0f, 1.0f), Vector4(border + 5.0f, 0.0f, 0.0f, 10.0f) }, levelCount);
	group.Update({ Vector3::Zero }, 1.0f, 0.0f);

	// The large one behind the border is still there
	CHECK(!group.IsFading());
	CHECK(group.GetInstances(coarsest) == std::vector<uint32>{ 0, 2 });

	SECTION("it disappears in a transition")
	{
		for (int step = 1; step <= 3; ++step)
		{
			group.Update({ Vector3(-6.0f * static_cast<float>(step), 0.0f, 0.0f) }, 1.0f, 0.01f);
		}
		REQUIRE(group.IsFading());
		CHECK(group.GetInstances(coarsest) == std::vector<uint32>{ 0, 2 });
		CHECK(group.GetCoverage(coarsest, 0) < 0.0f);
		CHECK(group.GetCoverage(coarsest, 2) == 1.0f);

		group.Update({ Vector3(-18.0f, 0.0f, 0.0f) }, 1.0f, FoliageLodGroup::FadeSeconds);
		CHECK(group.GetInstances(coarsest) == std::vector<uint32>{ 2 });
	}

	SECTION("it is back as soon as the viewer stands closer")
	{
		group.Update({ Vector3(border * 0.5f, 0.0f, 0.0f) }, 1.0f, 0.01f);
		CHECK(group.GetInstances(coarsest).size() == 3);
	}

	SECTION("factor 0 draws every plant")
	{
		group.Update({ Vector3::Zero }, 0.0f, 0.01f);
		group.Update({ Vector3::Zero }, 0.0f, FoliageLodGroup::FadeSeconds * 1.1f);
		CHECK(group.HoldsAll(0));
	}
}

TEST_CASE("Plants vanish long after their last change of detail", "[foliage_lod]")
{
	for (const float radius : { 0.5f, 1.0f, 2.0f, 15.0f, 40.0f })
	{
		CHECK(FoliageLodGroup::GetVanishDistance(radius) > FoliageLodGroup::GetLevelDistance(FoliageLodGroup::MaxLevels - 1, radius));
	}
}
