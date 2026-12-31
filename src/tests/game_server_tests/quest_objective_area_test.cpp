// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// The objective area of a quest is a circle on the minimap and the world map (see quests.proto). For a
// creature that patrols it has to enclose the whole patrol, not just the place where the creature spawns:
// "The Alpha of the Herd" sent players to Grimtusk's spawn while he was walking up to 130 m away from it.

#include "real_data_fixture.h"

#include "shared/proto_data/project.h"

#include <algorithm>
#include <cmath>

using namespace mmo;

namespace
{
	// data/editor quests.data and units.data
	constexpr uint32 AlphaOfTheHerdQuest = 6;
	constexpr uint32 GrimtuskUnitId = 21;

	bool spawnsUnit(const proto::UnitSpawnEntry& spawn, const uint32 unitId)
	{
		return spawn.unitentry() == unitId ||
			std::any_of(spawn.unitentries().begin(), spawn.unitentries().end(), [unitId](const auto& entry)
				{
					return entry.unitentry() == unitId;
				});
	}
}

TEST_CASE("The objective area of The Alpha of the Herd encloses Grimtusk's whole patrol", "[quest][objective_area]")
{
	proto::Project project;
	if (!std::filesystem::is_regular_file(real_data::EditorDataDir() / "quests.data"))
	{
		WARN("Skipped: editor data not found at " << real_data::EditorDataDir().string());
		return;
	}

	REQUIRE(real_data::LoadManager(project.quests, "quests.data"));
	REQUIRE(real_data::LoadManager(project.maps, "maps.data"));

	const auto* quest = project.quests.getById(AlphaOfTheHerdQuest);
	REQUIRE(quest);

	const auto* map = project.maps.getById(quest->pointmapid());
	REQUIRE(map);

	const auto distanceToCentre = [quest](const float x, const float z)
		{
			return std::hypot(x - quest->pointx(), z - quest->pointy());
		};

	const float radius = static_cast<float>(quest->pointopt());
	uint32 spawnCount = 0;
	for (const auto& spawn : map->unitspawns())
	{
		if (!spawnsUnit(spawn, GrimtuskUnitId))
		{
			continue;
		}

		++spawnCount;
		INFO("spawn at " << spawn.positionx() << ", " << spawn.positionz());
		CHECK(distanceToCentre(spawn.positionx(), spawn.positionz()) <= radius);

		CHECK(spawn.waypoints_size() > 0);
		for (const auto& waypoint : spawn.waypoints())
		{
			INFO("waypoint at " << waypoint.positionx() << ", " << waypoint.positionz());
			CHECK(distanceToCentre(waypoint.positionx(), waypoint.positionz()) <= radius);
		}
	}

	CHECK(spawnCount > 0);
}
