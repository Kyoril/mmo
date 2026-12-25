// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

// Heights of the points nav::Map::FindPath puts between the corners of a path, on the real mesh of the
// Oakenshire town hall. Under its floor lies a piece of mesh that nothing connects to the rest, less than
// two yards below the stairs. Whoever is led down there never finds a way out again.

#include "catch.hpp"

#include "assets/asset_registry.h"
#include "nav_mesh/map.h"

#include <filesystem>
#include <utility>
#include <vector>

using namespace mmo;

namespace
{
	/// The nav data folder of data/editor as the only asset folder for the lifetime of the object.
	class RealNavData final
	{
	public:
		RealNavData()
		{
			AssetRegistry::Initialize(MMO_TEST_NAV_DIR, {});
		}

		~RealNavData()
		{
			AssetRegistry::Destroy();
		}
	};
}

TEST_CASE("Every point of a path over stairs is on the way to its end", "[nav_mesh][path_heights]")
{
	if (!std::filesystem::exists(std::filesystem::path(MMO_TEST_NAV_DIR) / "Development.map"))
	{
		WARN("data/editor/nav is not checked out, skipping");
		return;
	}

	const RealNavData data;
	nav::Map map("Development");
	REQUIRE(map.IsValid());

	// The pages of the town and the town hall
	REQUIRE(map.LoadPage(32, 32));
	REQUIRE(map.LoadPage(32, 33));

	// Up and down the stairs of the town hall
	const std::pair<Vector3, Vector3> routes[] = {
		{ Vector3(294.01f, 3.78f, 569.16f), Vector3(345.29f, 15.98f, 556.63f) },
		{ Vector3(315.52f, 4.19f, 585.93f), Vector3(342.53f, 15.98f, 555.01f) },
		{ Vector3(348.44f, 11.98f, 557.81f), Vector3(296.40f, 4.19f, 497.12f) },
	};

	for (const auto& [start, end] : routes)
	{
		std::vector<Vector3> path;
		REQUIRE(map.FindPath(start, end, path));
		REQUIRE(path.size() > 10);

		for (const Vector3& point : path)
		{
			INFO("Point (" << point.x << ", " << point.y << ", " << point.z << ")");
			std::vector<Vector3> rest;
			CHECK(map.FindPath(point, end, rest));
		}
	}
}
