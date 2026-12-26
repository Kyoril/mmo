// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "pcg/river_template.h"

using namespace mmo;
using namespace mmo::pcg;

namespace
{
	RiverTemplate MakeTemplate()
	{
		RiverTemplate t;
		t.name = "Test";
		t.cover = 0.5f;
		t.bedTexture = "Bed.htex";
		RiverModule run;
		run.name = "run";
		run.depth = 0.1f;
		run.length = RiverRange{ 20.0f, 30.0f };
		run.places = river_place::Bend | river_place::Junction;
		RiverScatter weed;
		weed.name = "weed";
		weed.meshes.push_back(RiverMesh{ "Weed.hmsh", 2.0f, 1.5f, 0.7f });
		weed.fitDepth = RiverRange{ 0.4f, 0.8f };
		weed.foliage = false;
		weed.collides = true;
		run.scatter.push_back(weed);
		t.modules.push_back(run);
		return t;
	}
}

TEST_CASE("A river template survives writing and reading", "[river_template]")
{
	const String text = WriteRiverTemplate(MakeTemplate());
	RiverTemplate read;
	String error;
	REQUIRE(ReadRiverTemplate(text, read, error));
	CHECK(error.empty());

	// Readable numbers, and nothing that only repeats a default.
	CHECK(text.find("0.10000") == String::npos);
	CHECK(text.find("bankSlope") == String::npos);

	CHECK(read.cover == 0.5f);
	CHECK(read.bedTexture == "Bed.htex");
	REQUIRE(read.modules.size() == 1);
	CHECK(read.modules[0].depth == 0.1f);
	CHECK(read.modules[0].length == RiverRange{ 20.0f, 30.0f });
	CHECK(read.modules[0].places == (river_place::Bend | river_place::Junction));
	REQUIRE(read.modules[0].scatter.size() == 1);
	CHECK(read.modules[0].scatter[0].meshes[0].height == 1.5f);
	CHECK(read.modules[0].scatter[0].meshes[0].radius == 0.7f);
	CHECK_FALSE(read.modules[0].scatter[0].foliage);
	CHECK(read.modules[0].scatter[0].collides);
	CHECK(WriteRiverTemplate(read) == text);
}

TEST_CASE("A river template with a mistake is refused with its place", "[river_template]")
{
	RiverTemplate read;
	String error;
	const auto refused = [&read, &error](const String& text, const String& part)
	{
		CHECK_FALSE(ReadRiverTemplate(text, read, error));
		CHECK(error.find(part) != String::npos);
	};
	refused("{", "JSON");
	refused(R"({"version": 1, "name": "x", "modules": []})", "needs a module");
	refused(R"({"version": 1, "name": "x", "modules": [{"name": "run", "dept": 1}]})", "'dept'");
	refused(R"({"version": 1, "name": "x", "modules": [{"name": "run", "depth": 99}]})", "'depth'");
	refused(R"({"version": 1, "name": "x", "modules": [{"name": "run", "length": [30, 20]}]})", "'length'");
	refused(R"({"version": 1, "name": "x", "modules": [{"name": "run", "places": ["bridge"]}]})", "bridge");
	refused(R"({"version": 1, "name": "x", "modules": [{"name": "run"}, {"name": "run"}]})", "unique");
	refused(R"({"version": 1, "name": "x", "modules": [{"name": "run", "scatter": [{"name": "a", "meshes": []}]}]})", "scatter 'a'");
	refused(R"({"version": 1, "name": "x", "modules": [{"name": "run", "scatter": [{"name": "a", "around": "b", "meshes": [{"asset": "m", "height": 1}]}]}]})", "'around'");
}
