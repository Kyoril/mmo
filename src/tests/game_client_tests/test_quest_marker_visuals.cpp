// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Quest marker area triggers (the ribbons of First Flight) are drawn while the player still needs
// them: the quest is in the log, incomplete, and the marker's objective has no credit yet.

#include "catch.hpp"

#include "game/quest.h"
#include "game_client/quest_marker_visuals.h"

using namespace mmo;

TEST_CASE("A quest marker shows while its objective still needs credit", "[quest_marker]")
{
	CHECK(IsQuestMarkerVisible(quest_status::Incomplete, 0));
	CHECK_FALSE(IsQuestMarkerVisible(quest_status::Incomplete, 1));
	CHECK_FALSE(IsQuestMarkerVisible(quest_status::Complete, 0));
	CHECK_FALSE(IsQuestMarkerVisible(quest_status::Rewarded, 0));
}

TEST_CASE("A quest marker is found in the quest log by quest id and objective", "[quest_marker]")
{
	QuestField log[3];
	log[1].questId = 98;
	log[1].status = quest_status::Incomplete;
	log[1].counters[0] = 1;
	log[1].counters[1] = 0;

	CHECK_FALSE(IsQuestMarkerVisibleInLog(log, 3, 98, 0));
	CHECK(IsQuestMarkerVisibleInLog(log, 3, 98, 1));
	CHECK_FALSE(IsQuestMarkerVisibleInLog(log, 3, 99, 1));
	CHECK_FALSE(IsQuestMarkerVisibleInLog(log, 3, 98, 7));
}

TEST_CASE("A box quest marker is drawn as a gate across its shorter horizontal axis", "[quest_marker]")
{
	UpdraftVolume volume;
	volume.halfExtents = Vector3(6.0f, 8.5f, 10.0f);

	const std::vector<QuestMarkerGateEdge> edges = GetQuestMarkerGateEdges(volume);
	REQUIRE(edges.size() == 3);

	// Two posts on the gate's sides (across the flight, which runs along local x), streaming up.
	CHECK(edges[0].offset.z == Approx(-10.0f));
	CHECK(edges[1].offset.z == Approx(10.0f));
	CHECK(edges[0].extents.y == Approx(17.0f));
	CHECK(edges[0].direction.y > 0.0f);

	// The lintel along the top, streaming across.
	CHECK(edges[2].offset.y == Approx(8.5f));
	CHECK(edges[2].extents.z == Approx(20.0f));
	CHECK(edges[2].direction.z != 0.0f);
	CHECK(edges[2].extents.x < 1.0f);
}

TEST_CASE("A gate across a flight along z has its posts on the x sides", "[quest_marker]")
{
	UpdraftVolume volume;
	volume.halfExtents = Vector3(10.0f, 5.0f, 3.0f);

	const std::vector<QuestMarkerGateEdge> edges = GetQuestMarkerGateEdges(volume);
	REQUIRE(edges.size() == 3);
	CHECK(edges[0].offset.x == Approx(-10.0f));
	CHECK(edges[1].offset.x == Approx(10.0f));
	CHECK(edges[2].extents.x == Approx(20.0f));
}
