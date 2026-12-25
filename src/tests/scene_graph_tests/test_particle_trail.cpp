// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "scene_graph/particle_trail.h"

#include <vector>

using namespace mmo;

namespace
{
	std::vector<Vector3> Points(const ParticleTrailPool& pool, const uint32 slot)
	{
		std::vector<Vector3> points(pool.GetSegments());
		pool.GetPoints(slot, points.data());
		return points;
	}

	/// Moves a trail along +X at 2 units per second.
	void MoveStraight(ParticleTrailPool& pool, const uint32 slot, float& time, const float step, const int steps)
	{
		for (int i = 0; i < steps; ++i)
		{
			time += step;
			pool.Advance(slot, Vector3(2.0f * time, 0.0f, 0.0f), step);
		}
	}
}

TEST_CASE("A trail reaches back its full duration at an even spacing", "[particle_trail]")
{
	ParticleTrailPool pool;
	pool.Configure(4, 11, 0.5f);

	const uint32 slot = pool.Acquire(Vector3::Zero);
	float time = 0.0f;
	MoveStraight(pool, slot, time, 0.013f, 100);

	const auto points = Points(pool, slot);
	CHECK(points.front().x == Approx(2.0f * time));
	CHECK(points.back().x == Approx(2.0f * (time - 0.5f)).margin(0.001f));

	// Between the head and the end every point is one interval (0.05 s) behind the one before it.
	for (size_t i = 2; i + 1 < points.size(); ++i)
	{
		CHECK(points[i - 1].x - points[i].x == Approx(0.1f).margin(0.001f));
	}
}

TEST_CASE("A trail does not depend on the frame rate", "[particle_trail]")
{
	ParticleTrailPool pool;
	pool.Configure(2, 9, 0.4f);

	const uint32 smooth = pool.Acquire(Vector3::Zero);
	const uint32 choppy = pool.Acquire(Vector3::Zero);

	float smoothTime = 0.0f;
	float choppyTime = 0.0f;
	MoveStraight(pool, smooth, smoothTime, 0.01f, 100);
	MoveStraight(pool, choppy, choppyTime, 0.1f, 10);

	const auto smoothPoints = Points(pool, smooth);
	const auto choppyPoints = Points(pool, choppy);
	for (size_t i = 0; i < smoothPoints.size(); ++i)
	{
		CHECK(smoothPoints[i].x == Approx(choppyPoints[i].x).margin(0.01f));
	}
}

TEST_CASE("A young trail ends where its particle was spawned", "[particle_trail]")
{
	ParticleTrailPool pool;
	pool.Configure(1, 16, 1.0f);

	const uint32 slot = pool.Acquire(Vector3(5.0f, 1.0f, 0.0f));
	CHECK(pool.GetFill(slot) == 0.0f);
	pool.Advance(slot, Vector3(5.2f, 1.0f, 0.0f), 0.1f);
	CHECK(pool.GetFill(slot) == Approx(0.1f).margin(0.001f));

	const auto points = Points(pool, slot);
	CHECK(points.front().x == Approx(5.2f));
	CHECK(points.back().x == Approx(5.0f));
}

TEST_CASE("A reused trail knows nothing of the particle before", "[particle_trail]")
{
	ParticleTrailPool pool;
	pool.Configure(1, 8, 0.2f);

	const uint32 first = pool.Acquire(Vector3::Zero);
	float time = 0.0f;
	MoveStraight(pool, first, time, 0.05f, 10);
	pool.Release(first);

	const uint32 second = pool.Acquire(Vector3(0.0f, 50.0f, 0.0f));
	REQUIRE(second != ParticleTrailPool::InvalidSlot);
	for (const Vector3& point : Points(pool, second))
	{
		CHECK(point.y == Approx(50.0f));
	}
}

TEST_CASE("A teleported particle does not draw a line across the world", "[particle_trail]")
{
	ParticleTrailPool pool;
	pool.Configure(1, 8, 0.5f);

	const uint32 slot = pool.Acquire(Vector3::Zero);
	pool.Advance(slot, Vector3(0.1f, 0.0f, 0.0f), 0.016f);
	pool.Advance(slot, Vector3(3000.0f, 0.0f, 0.0f), 0.016f);

	for (const Vector3& point : Points(pool, slot))
	{
		CHECK(point.x == Approx(3000.0f));
	}
}

TEST_CASE("A full trail pool refuses another trail until one is released", "[particle_trail]")
{
	ParticleTrailPool pool;
	pool.Configure(2, 4, 0.5f);

	const uint32 first = pool.Acquire(Vector3::Zero);
	pool.Acquire(Vector3::Zero);
	CHECK(pool.GetActiveCount() == 2);
	CHECK(pool.Acquire(Vector3::Zero) == ParticleTrailPool::InvalidSlot);

	pool.Release(first);
	CHECK(pool.Acquire(Vector3::Zero) == first);

	pool.Clear();
	CHECK(pool.GetActiveCount() == 0);
}

TEST_CASE("A trail with fewer points runs along the same path", "[particle_trail]")
{
	ParticleTrailPool pool;
	pool.Configure(1, 17, 0.5f);

	const uint32 slot = pool.Acquire(Vector3::Zero);
	float time = 0.0f;
	MoveStraight(pool, slot, time, 0.013f, 100);

	const auto all = Points(pool, slot);
	std::vector<Vector3> some(5);
	pool.GetPoints(slot, some.data(), 5);
	CHECK(some.front() == all.front());
	CHECK(some.back().IsNearlyEqual(all.back()));
	for (size_t i = 0; i < some.size(); ++i)
	{
		CHECK(some[i].IsNearlyEqual(all[i * 4]));
	}
}
