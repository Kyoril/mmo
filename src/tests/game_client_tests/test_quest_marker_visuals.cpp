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
