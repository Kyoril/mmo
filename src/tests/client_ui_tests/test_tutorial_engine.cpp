// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// The tutorial engine decides which hint is shown.

#include "tutorial_lua.h"

using namespace mmo;

TEST_CASE("The guided start begins once state and character are there, in either order", "[tutorial]")
{
	CHECK(RunTutorial(R"lua(
		world.stateKnown = false;
		Enter();
		Pass(1000);
		Same(Id(), nil);
		world.stateKnown = true;
		TutorialEngine.OnEvent("TUTORIAL_STATE_CHANGED");
		Tick();
		Same(Id(), 1);
		Same(Step(), 1);
		Same(TutorialEngine.GetCurrent().stepCount, 6);
		Same(TutorialEngine.GetCurrent().button, "skip");
	)lua") == "ok");

	CHECK(RunTutorial(R"lua(
		TutorialEngine.OnEvent("TUTORIAL_STATE_CHANGED");
		Tick();
		Same(Id(), nil);
		Enter();
		Same(Step(), 1);
	)lua") == "ok");
}

TEST_CASE("Nothing is shown without a player", "[tutorial]")
{
	CHECK(RunTutorial(R"lua(
		world.level = nil;
		Enter();
		Same(Id(), nil);
	)lua") == "ok");
}

TEST_CASE("The guided start follows quest 1 from the first step to the reward", "[tutorial]")
{
	CHECK(RunTutorial(R"lua(
		Enter();
		world.x = 4;
		Tick();
		Same(Step(), 1);
		world.x = 5.5;
		Tick();
		Same(Step(), 2);
		TutorialEngine.OnEvent("WINDOW_SHOWN", "QuestFrame");
		Tick();
		Same(Step(), 3);
		Same(TutorialEngine.GetCurrent().textKey, "TUTORIAL_ACCEPT_TEXT");
		Same(TutorialEngine.GetCurrent().target, nil);
		AddQuest();
		Tick();
		Same(Step(), 3);
		Same(TutorialEngine.GetCurrent().textKey, "TUTORIAL_AREA_TEXT");
		Same(TutorialEngine.GetCurrent().target, "QuestTrackerFrame");
		TutorialEngine.OnEvent("WINDOW_SHOWN", "WorldMapFrame");
		Tick();
		Same(Step(), 4);
		world.kills = 1;
		Tick();
		Same(Step(), 5);
		TutorialEngine.OnEvent("LOOT_ITEM_RECEIVED", "Chunk of Boar Meat", 1, 1, 1);
		Tick();
		Same(Id(), nil);
		world.kills = 9;
		Tick();
		Same(Id(), nil);
		AddQuest(QUEST_COMPLETE);
		Tick();
		Same(Step(), 6);
		world.quests = {};
		world.introRewarded = true;
		Tick();
		Same(Id(), nil);
		Same(world.done[1], true);
	)lua") == "ok");
}

TEST_CASE("Reaching the quest area finds it without the map", "[tutorial]")
{
	CHECK(RunTutorial(R"lua(
		AddQuest();
		Enter();
		Same(Step(), 3);
		world.inArea = true;
		Tick();
		Same(Step(), 4);
		world.inArea = false;
		Tick();
		Same(Step(), 4);
	)lua") == "ok");
}

TEST_CASE("Opening the map before taking the quest does not count as finding the area", "[tutorial]")
{
	CHECK(RunTutorial(R"lua(
		Enter();
		TutorialEngine.OnEvent("WINDOW_SHOWN", "WorldMapFrame");
		TutorialEngine.OnEvent("WINDOW_HIDDEN", "WorldMapFrame");
		AddQuest();
		Tick();
		Same(Step(), 3);
	)lua") == "ok");
}

TEST_CASE("The guided start picks up where the character stands", "[tutorial]")
{
	CHECK(RunTutorial("AddQuest(); Enter(); Same(Step(), 3);") == "ok");
	CHECK(RunTutorial("AddQuest(QUEST_COMPLETE); world.kills = 10; Enter(); Same(Step(), 6);") == "ok");
	CHECK(RunTutorial("world.introRewarded = true; Enter(); Same(Id(), nil); Same(world.done[1], true);") == "ok");
	CHECK(RunTutorial("world.done[34] = true; world.level = 3; Enter(); Same(Id(), nil); Same(world.done[1], true);") == "ok");
	CHECK(RunTutorial("world.done[1] = true; Enter(); Same(Id(), nil);") == "ok");
}

TEST_CASE("A UI reload does not repeat guided steps", "[tutorial]")
{
	CHECK(RunTutorial(R"lua(
		AddQuest();
		world.kills = 2;
		Enter();
		TutorialEngine.Reset();
		Tick();
		Same(Step(), 5);
	)lua") == "ok");
}

TEST_CASE("Quest data that has not arrived yet does not break the guided start", "[tutorial]")
{
	CHECK(RunTutorial(R"lua(
		world.quests = { { id = 77, quest = nil, status = QUEST_COMPLETE } };
		Enter();
		world.x = 10;
		Tick();
		Same(Step(), 2);
		AddQuest(QUEST_INCOMPLETE, nil);
		Tick();
		Same(Step(), 3);
		AddQuest(QUEST_COMPLETE, nil);
		Tick();
		Same(Step(), 6);
	)lua") == "ok");
}

TEST_CASE("The hint to accept the quest goes with the quest window", "[tutorial]")
{
	CHECK(RunTutorial(R"lua(
		Enter();
		world.x = 10;
		Tick();
		Same(Step(), 2);
		TutorialEngine.OnEvent("WINDOW_SHOWN", "QuestFrame");
		Tick();
		Same(TutorialEngine.GetCurrent().textKey, "TUTORIAL_ACCEPT_TEXT");
		TutorialEngine.OnEvent("WINDOW_HIDDEN", "QuestFrame");
		Tick();
		Same(Step(), 2);
	)lua") == "ok");
}

TEST_CASE("Talking to the quest giver right away skips the hint about walking", "[tutorial]")
{
	CHECK(RunTutorial(R"lua(
		Enter();
		Same(Step(), 1);
		TutorialEngine.OnEvent("WINDOW_SHOWN", "QuestFrame");
		Tick();
		Same(TutorialEngine.GetCurrent().textKey, "TUTORIAL_ACCEPT_TEXT");
		TutorialEngine.OnEvent("WINDOW_HIDDEN", "QuestFrame");
		Tick();
		Same(Step(), 2);
	)lua") == "ok");
}

TEST_CASE("A hint names the simplest of several keys", "[tutorial]")
{
	CHECK(RunTutorial(R"lua(
		Same(TutorialEngine.PickKey({ "UP", "W" }), "W");
		Same(TutorialEngine.PickKey({ "W", "UP" }), "W");
		Same(TutorialEngine.PickKey({ "", "NUMPAD8" }), "NUMPAD8");
		Same(TutorialEngine.PickKey({ "" }), nil);
		Same(TutorialEngine.PickKey({}), nil);
		Same(TutorialEngine.PickKey(nil), nil);
	)lua") == "ok");
}

TEST_CASE("The hint to loot gives up when there was nothing to loot", "[tutorial]")
{
	CHECK(RunTutorial(R"lua(
		AddQuest();
		Enter();
		world.kills = 2;
		Tick();
		Same(Step(), 5);
		world.kills = 3;
		Tick();
		Same(Id(), nil);
	)lua") == "ok");
}

TEST_CASE("The arrival hint is left out only while the tutorial is on", "[tutorial]")
{
	CHECK(RunTutorial(R"lua(
		setmetatable(_G, { __index = function() return function() end end });
		dofile(ARRIVAL_SCRIPT);
		world.stateKnown = true; world.enabled = true; Same(ArrivalHint_IsWanted(), false);
		world.enabled = false; Same(ArrivalHint_IsWanted(), true);
		world.stateKnown = false; world.enabled = true; Same(ArrivalHint_IsWanted(), true);
	)lua") == "ok");
}

TEST_CASE("Kills by others do not leave a stale step", "[tutorial]")
{
	CHECK(RunTutorial(R"lua(
		AddQuest();
		world.inArea = true;
		Enter();
		Same(Step(), 4);
		world.kills = 1;
		Tick();
		Same(Step(), 5);
		AddQuest(QUEST_COMPLETE);
		world.kills = 10;
		Tick();
		Same(Step(), 6);
	)lua") == "ok");
}

TEST_CASE("Abandoning the quest returns to the quest giver", "[tutorial]")
{
	CHECK(RunTutorial(R"lua(
		Enter();
		AddQuest();
		world.kills = 3;
		TutorialEngine.OnEvent("LOOT_MONEY_NOTIFY", 5);
		Tick();
		Same(Id(), nil);
		world.quests = {};
		world.kills = 0;
		TutorialEngine.OnEvent("QUEST_ABANDONED", "The Boar Problem", 1);
		Tick();
		Same(Step(), 2);
		AddQuest();
		Tick();
		Same(Step(), 3);
	)lua") == "ok");
}

TEST_CASE("Skipping the tutorial hides it at once", "[tutorial]")
{
	CHECK(RunTutorial(R"lua(
		Enter();
		Same(Step(), 1);
		TutorialEngine.Skip();
		Same(Id(), nil);
		Same(world.enabled, false);
		Pass(1000);
		Same(Id(), nil);
		Same(next(world.done), nil);
	)lua") == "ok");
}

TEST_CASE("Hints are hidden while something else has the screen", "[tutorial]")
{
	CHECK(RunTutorial(R"lua(
		TutorialEngine.OnEvent("PLAYER_ENTER_WORLD");
		Tick(100, true);
		Same(Id(), nil);
		Tick();
		Same(Step(), 1);
		Tick(100, true);
		Same(Id(), nil);
	)lua") == "ok");
}

TEST_CASE("The fight step shows the text of the active class and teaches it", "[tutorial]")
{
	CHECK(RunTutorial(R"lua(
		AddQuest();
		world.inArea = true;
		Enter();
		Same(Step(), 4);
		Same(TutorialEngine.GetCurrent().textKey, "TUTORIAL_CLASS_1_TEXT");
		world.combat = true;
		Tick();
		Same(Step(), 4);
		world.kills = 1;
		Tick();
		Same(world.done[41], true);
		Same(world.done[40], nil);
		-- Looting is not about the fight, so it waits for the end of it.
		Same(Id(), nil);
		world.combat = false;
		Tick();
		Same(Step(), 5);
	)lua") == "ok");
}

TEST_CASE("Switching to another class explains its fighting", "[tutorial]")
{
	CHECK(RunTutorial(R"lua(
		SkipGuidedStart();
		world.done[41] = true;
		world.hostileTarget = true;
		Enter();
		Same(Id(), nil);
		world.class = 0;
		world.combat = true;
		Tick();
		Same(Id(), 40);
		Same(TutorialEngine.GetCurrent().button, "gotit");
		Same(TutorialEngine.GetCurrent().step, nil);
		TutorialEngine.OnEvent("PLAYER_SPELL_CAST_FINISH", true);
		Tick();
		Same(Id(), nil);
		Same(world.done[40], true);
	)lua") == "ok");
}

TEST_CASE("A failed cast does not count as fighting", "[tutorial]")
{
	CHECK(RunTutorial(R"lua(
		SkipGuidedStart();
		world.hostileTarget = true;
		Enter();
		Same(Id(), 41);
		TutorialEngine.OnEvent("PLAYER_SPELL_CAST_FINISH", false);
		Tick();
		Same(Id(), 41);
	)lua") == "ok");
}

TEST_CASE("An attribute point is explained until the character window opens", "[tutorial]")
{
	CHECK(RunTutorial(R"lua(
		SkipGuidedStart();
		Enter();
		Same(Id(), nil);
		world.attributePoints = 5;
		Tick();
		Same(Id(), 20);
		Same(TutorialEngine.GetCurrent().binding, "TOGGLECHARACTERWINDOW");
		Same(TutorialEngine.GetCurrent().noKeyTextKey, "TUTORIAL_ATTRIBUTES_TEXT_NOKEY");
		TutorialEngine.OnEvent("WINDOW_SHOWN", "CharacterWindow");
		Tick();
		Same(Id(), nil);
		Same(world.done[20], true);
	)lua") == "ok");
}

TEST_CASE("Acknowledging a hint completes it", "[tutorial]")
{
	CHECK(RunTutorial(R"lua(
		SkipGuidedStart();
		world.attributePoints = 5;
		Enter();
		Same(Id(), 20);
		TutorialEngine.Acknowledge();
		Same(Id(), nil);
		Same(world.done[20], true);
		Pass(1000);
		Same(Id(), nil);
	)lua") == "ok");
}

TEST_CASE("Acknowledging does nothing to a guided step", "[tutorial]")
{
	CHECK(RunTutorial(R"lua(
		Enter();
		TutorialEngine.Acknowledge();
		Same(Step(), 1);
		Same(next(world.done), nil);
	)lua") == "ok");
}

TEST_CASE("Two hints keep a distance of 20 seconds", "[tutorial]")
{
	const std::string setup = R"lua(
		TutorialLessons[#TutorialLessons + 1] = {
			id = 900, name = "OTHER", condition = function() return world.other; end };
		SkipGuidedStart();
		world.attributePoints = 5;
		world.other = true;
		Enter();
		Same(Id(), 20);
		TutorialEngine.Acknowledge();
		Pass(19000);
		Same(Id(), nil);
	)lua";
	CHECK(RunTutorial((setup + "Pass(1500); Same(Id(), 900);").c_str()) == "ok");
	CHECK(RunTutorial((setup + "world.other = false; Pass(5000); Same(Id(), nil); Same(world.done[900], nil);").c_str()) == "ok");
}

TEST_CASE("Hints wait for the end of a fight, except the one about death", "[tutorial]")
{
	CHECK(RunTutorial(R"lua(
		SkipGuidedStart();
		world.attributePoints = 5;
		world.combat = true;
		Enter();
		Same(Id(), nil);
		world.alive = false;
		Tick();
		Same(Id(), 24);
		world.alive = true;
		world.combat = false;
		Tick();
		Same(world.done[24], true);
		Pass(20500);
		Same(Id(), 20);
		world.combat = true;
		Tick();
		Same(Id(), nil);
		world.combat = false;
		Tick();
		Same(Id(), 20);
	)lua") == "ok");
}

TEST_CASE("Death interrupts any hint, which returns afterwards", "[tutorial]")
{
	CHECK(RunTutorial(R"lua(
		Enter();
		Same(Step(), 1);
		world.alive = false;
		Tick();
		Same(Id(), 24);
		world.alive = true;
		Tick();
		Same(Step(), 1);
	)lua") == "ok");
}

TEST_CASE("An ignored hint fades after 30 visible seconds and stays away", "[tutorial]")
{
	CHECK(RunTutorial(R"lua(
		SkipGuidedStart();
		world.attributePoints = 5;
		Enter();
		Pass(20000);
		Same(Id(), 20);
		-- Hidden time does not count.
		Pass(60000, true);
		Same(Id(), nil);
		Tick();
		Same(Id(), 20);
		Pass(9000);
		Same(Id(), 20);
		Pass(1500);
		Same(Id(), nil);
		Same(world.done[20], true);
		Pass(60000);
		Same(Id(), nil);
	)lua") == "ok");
}

TEST_CASE("A guided step does not fade", "[tutorial]")
{
	CHECK(RunTutorial("Enter(); Pass(120000); Same(Step(), 1);") == "ok");
}

TEST_CASE("Tutorial lesson ids are unique and storable", "[tutorial]")
{
	CHECK(RunTutorial(R"lua(
		local seen = { [1] = true };
		for _, lesson in ipairs(TutorialLessons) do
			assert(lesson.id >= 1 and lesson.id <= 1023, "id " .. lesson.id .. " out of range");
			assert(not seen[lesson.id], "id " .. lesson.id .. " used twice");
			seen[lesson.id] = true;
			assert(lesson.name and lesson.condition, "lesson " .. lesson.id .. " is incomplete");
		end
		Same(#TutorialGuidedSteps, 6);
	)lua") == "ok");
}
