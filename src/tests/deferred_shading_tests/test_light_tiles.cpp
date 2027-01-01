// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "deferred_shading/light_tiles.h"

#include <random>

using namespace mmo;

namespace
{
	constexpr float ScaleX = 1.0f;
	constexpr float ScaleY = 1.7f;
}

TEST_CASE("No light is missing at a pixel it reaches", "[light_tiles]")
{
	std::mt19937 random(7);
	std::uniform_real_distribution<float> position(-60.0f, 60.0f);
	std::uniform_real_distribution<float> ranges(0.5f, 30.0f);
	std::uniform_real_distribution<float> unit(0.0f, 1.0f);

	struct Sphere
	{
		Vector3 center;
		float range;
	};

	LightTiles tiles;
	tiles.Begin(ScaleX, ScaleY);

	// In front of, beside, behind and around the camera
	std::vector<Sphere> spheres;
	for (uint32 i = 0; i < LightTiles::MaxLights; ++i)
	{
		spheres.push_back({ Vector3(position(random), position(random) * 0.3f, position(random)), ranges(random) });
		tiles.AddSphere(i, spheres.back().center, spheres.back().range);
	}

	uint32 reached = 0;
	uint32 missing = 0;
	for (uint32 i = 0; i < 20000; ++i)
	{
		const float u = unit(random);
		const float v = unit(random);
		const Vector3 ray((u * 2.0f - 1.0f) / ScaleX, (1.0f - v * 2.0f) / ScaleY, -1.0f);
		const float distance = unit(random) * 100.0f;
		const Vector3 point = ray * (distance / ray.GetLength());

		for (uint32 light = 0; light < LightTiles::MaxLights; ++light)
		{
			if ((point - spheres[light].center).GetLength() < spheres[light].range)
			{
				++reached;
				missing += tiles.Contains(light, u, v, distance) ? 0 : 1;
			}
		}
	}

	CHECK(reached > 10000);
	CHECK(missing == 0);
}

TEST_CASE("A small light far away is only evaluated around it", "[light_tiles]")
{
	LightTiles tiles;
	tiles.Begin(ScaleX, ScaleY);
	tiles.AddSphere(40, Vector3(0.0f, 0.0f, -50.0f), 2.0f);

	CHECK(tiles.Contains(40, 0.5f, 0.5f, 50.0f));
	CHECK_FALSE(tiles.Contains(40, 0.1f, 0.5f, 50.0f));
	CHECK_FALSE(tiles.Contains(40, 0.5f, 0.9f, 50.0f));
	CHECK_FALSE(tiles.Contains(40, 0.5f, 0.5f, 5.0f));
	CHECK_FALSE(tiles.Contains(40, 0.5f, 0.5f, 200.0f));
	CHECK_FALSE(tiles.Contains(41, 0.5f, 0.5f, 50.0f));
}

TEST_CASE("Directional lights reach every pixel and nothing stays from the last frame", "[light_tiles]")
{
	LightTiles tiles;
	tiles.Begin(ScaleX, ScaleY);
	tiles.AddEverywhere(0);
	CHECK(tiles.Contains(0, 0.0f, 0.0f, 0.0f));
	CHECK(tiles.Contains(0, 1.0f, 1.0f, 100000.0f));

	tiles.Begin(ScaleX, ScaleY);
	CHECK_FALSE(tiles.Contains(0, 0.0f, 0.0f, 0.0f));
}
