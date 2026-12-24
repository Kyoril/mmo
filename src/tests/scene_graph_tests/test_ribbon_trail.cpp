// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "scene_graph/ribbon_trail.h"

#include <cmath>

using namespace mmo;

namespace
{
	RibbonSegment MakeSegment(const Vector3& position, const float age)
	{
		RibbonSegment segment;
		segment.position = position;
		segment.direction = Vector3::UnitX;
		segment.age = age;
		return segment;
	}
}

TEST_CASE("A swing that a few frames sample becomes a round arc", "[ribbon_trail]")
{
	// A blade that covers 40 degrees per frame.
	constexpr float radius = 1.5f;
	std::deque<RibbonSegment> swing;
	for (int frame = 0; frame < 5; ++frame)
	{
		const float angle = 0.7f * static_cast<float>(frame);
		swing.push_back(MakeSegment(Vector3(std::cos(angle), std::sin(angle), 0.0f) * radius, 0.033f * static_cast<float>(frame)));
	}

	const std::vector<RibbonSegment> arc = RoundRibbonSegments(swing);
	REQUIRE(arc.size() > swing.size() * 3);
	CHECK(arc.front().position.IsNearlyEqual(swing.front().position));
	CHECK(arc.back().position.IsNearlyEqual(swing.back().position));

	for (size_t i = 0; i < arc.size(); ++i)
	{
		CHECK(arc[i].position.GetLength() == Approx(radius).epsilon(0.03));
		if (i > 0)
		{
			CHECK(arc[i].age > arc[i - 1].age);

			// All of them look down the ribbon, otherwise its edges would swap sides and it would twist.
			CHECK(arc[i].direction.Dot((arc[i].position - arc[i - 1].position).NormalizedCopy()) > 0.95f);
		}
	}
}

TEST_CASE("A straight trail needs no additional segments", "[ribbon_trail]")
{
	std::deque<RibbonSegment> flight;
	for (int frame = 0; frame < 6; ++frame)
	{
		// The projectile accelerates, so the distances differ.
		flight.push_back(MakeSegment(Vector3(static_cast<float>(frame * frame), 2.0f, 0.0f), 0.05f * static_cast<float>(frame)));
	}

	CHECK(RoundRibbonSegments(flight).size() == flight.size());
	CHECK(RoundRibbonSegments({}).empty());
	CHECK(RoundRibbonSegments({ MakeSegment(Vector3::UnitY, 0.0f) }).size() == 1);

	// A trail that stands still has no direction at all.
	const RibbonSegment still = MakeSegment(Vector3::UnitY, 0.0f);
	for (const RibbonSegment& segment : RoundRibbonSegments({ still, still, still }))
	{
		CHECK(segment.position.IsNearlyEqual(Vector3::UnitY));
	}
}
