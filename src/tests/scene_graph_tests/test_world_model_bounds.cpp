// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "scene_graph/world_model.h"
#include "scene_graph/world_model_bounds.h"

#include <map>

using namespace mmo;

namespace
{
	void AddRoom(WorldModel& model, const Vector3& min, const Vector3& max)
	{
		model.AddGroup().SetBoundingBox(AABB(min, max));
	}
}

TEST_CASE("The bounds of a world model cover all its groups and visible child models", "[world_model_bounds]")
{
	// Like after loading: the groups know their bounds, the model itself does not
	WorldModel town;
	AddRoom(town, Vector3(-10.0f, 0.0f, -10.0f), Vector3(10.0f, 5.0f, 10.0f));
	AddRoom(town, Vector3(-300.0f, -3.0f, 600.0f), Vector3(300.0f, 25.0f, 630.0f));
	town.AddGroup();
	REQUIRE(town.GetBoundingBox().IsNull());

	WorldModelChildRef keep;
	keep.wmoPath = "Keep.hwmo";
	keep.position = Vector3(0.0f, 0.0f, -50.0f);
	town.AddChildRef(keep);

	WorldModelChildRef hidden = keep;
	hidden.position = Vector3(5000.0f, 0.0f, 0.0f);
	hidden.visible = false;
	town.AddChildRef(hidden);

	WorldModelChildRef missing;
	missing.wmoPath = "Missing.hwmo";
	town.AddChildRef(missing);

	WorldModel keepModel;
	AddRoom(keepModel, Vector3(-20.0f, 0.0f, -20.0f), Vector3(20.0f, 49.0f, 20.0f));

	const std::map<String, const WorldModel*> models{ { "Town.hwmo", &town }, { "Keep.hwmo", &keepModel } };
	const auto find = [&models](const String& path) -> const WorldModel*
	{
		const auto it = models.find(path);
		return it != models.end() ? it->second : nullptr;
	};

	const AABB bounds = GetWorldModelBounds("Town.hwmo", find);
	CHECK(bounds.min == Vector3(-300.0f, -3.0f, -70.0f));
	CHECK(bounds.max == Vector3(300.0f, 49.0f, 630.0f));

	CHECK(GetWorldModelBounds("Missing.hwmo", find).IsNull());
}
