// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "scene_graph/light.h"
#include "scene_graph/light_math.h"

#include <algorithm>
#include <limits>

using namespace mmo;

TEST_CASE("Flicker stays within its amount and uses most of it", "[light]")
{
	float lowest = 1.0f;
	float highest = 0.0f;
	for (int i = 0; i < 6000; ++i)
	{
		const float factor = light_math::FlickerFactor(0.4f, 3.0f, static_cast<float>(i) * 0.016f);
		CHECK(factor >= 0.6f - 1e-4f);
		CHECK(factor <= 1.0f + 1e-4f);
		lowest = std::min(lowest, factor);
		highest = std::max(highest, factor);
	}

	CHECK(lowest < 0.66f);
	CHECK(highest > 0.94f);
}

TEST_CASE("A light is steady unless it is told to flicker", "[light]")
{
	Light light(LightType::Point);
	light.SetIntensity(2.5f);
	CHECK(light.GetFlicker() == Approx(0.0f));
	CHECK(light.GetFlickeredIntensity(0.1f) == Approx(2.5f));
	CHECK(light.GetFlickeredIntensity(1.7f) == Approx(2.5f));

	light.SetFlicker(0.5f);
	CHECK(light.GetFlickeredIntensity(0.1f) != Approx(light.GetFlickeredIntensity(0.4f)));

	light.SetFlicker(4.0f);
	CHECK(light.GetFlicker() == Approx(1.0f));
	light.SetFlicker(std::numeric_limits<float>::quiet_NaN());
	CHECK(light.GetFlicker() == Approx(1.0f));
	light.SetFlicker(-1.0f);
	CHECK(light.GetFlicker() == Approx(0.0f));
}
