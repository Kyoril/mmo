// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// When each contextual tutorial hint appears, and what completes it.

#include "tutorial_lua.h"

using namespace mmo;

namespace
{
	/// Runs a chunk for a character past the guided start. Before it, no hint has a reason.
	std::string RunLesson(const std::string& test)
	{
		return RunTutorial(("SkipGuidedStart(); Enter(); Same(Id(), nil);" + test).c_str());
	}
}

TEST_CASE("Points left over from the last session are explained on entering the world", "[tutorial]")
{
	CHECK(RunTutorial("SkipGuidedStart(); world.attributePoints = 2; Enter(); Same(Id(), 20);") == "ok");
	CHECK(RunTutorial("SkipGuidedStart(); world.talentPoints = 1; Enter(); Same(Id(), 21);") == "ok");
}

TEST_CASE("A talent point is explained until the talent window opens", "[tutorial]")
{
	CHECK(RunLesson(R"lua(
		world.talentPoints = 1; Tick(); Same(Id(), 21);
		TutorialEngine.OnEvent("WINDOW_SHOWN", "TalentFrame"); Tick();
		Same(Id(), nil); Same(world.done[21], true);
	)lua") == "ok");
}

TEST_CASE("An item better than the worn one is explained until something is equipped", "[tutorial]")
{
	CHECK(RunLesson(R"lua(
		world.equipped[2] = Item("CHEST", { armor = 10 });
		world.items[103] = Item("CHEST", { armor = 10 });
		Pass(3000); Same(Id(), nil);
		world.items[104] = Item("CHEST", { armor = 11 });
		Pass(3000); Same(Id(), 22);
		TutorialEngine.OnEvent("EQUIPMENT_CHANGED"); Tick();
		Same(Id(), nil); Same(world.done[22], true);
	)lua") == "ok");
}

TEST_CASE("An empty slot, a stronger weapon and an item in a bag count as upgrades", "[tutorial]")
{
	CHECK(RunLesson("world.items[100] = Item('HEAD'); Pass(3000); Same(Id(), 22);") == "ok");
	CHECK(RunLesson("world.equipped[3] = Item('FINGER'); world.items[100] = Item('FINGER'); Pass(3000); Same(Id(), 22);") == "ok");
	CHECK(RunLesson("world.equipped[5] = Item('WEAPON', { dps = 3 }); world.items[100] = Item('WEAPON', { dps = 4 }); Pass(3000); Same(Id(), 22);") == "ok");
	CHECK(RunLesson("world.bags[3] = 6; world.items[(19 + 3) * 256 + 5] = Item('HEAD'); Pass(3000); Same(Id(), 22);") == "ok");
	CHECK(RunLesson("world.realmBag = 6; world.items[91 * 256 + 5] = Item('HEAD'); Pass(3000); Same(Id(), 22);") == "ok");
}

TEST_CASE("Items the character cannot or would not wear are no upgrade", "[tutorial]")
{
	// Missing proficiency, level too low, and things that are not worn.
	CHECK(RunLesson("world.items[100] = Item('HEAD', { armor = 50, proficiency = 99 }); Pass(3000); Same(Id(), nil);") == "ok");
	CHECK(RunLesson("world.items[100] = Item('HEAD', { armor = 50, level = 2 }); Pass(3000); Same(Id(), nil);") == "ok");
	CHECK(RunLesson("world.items[100] = Item('NON_EQUIP'); Pass(3000); Same(Id(), nil);") == "ok");

	// A weaker second weapon for the empty off hand, which most classes cannot use, and a shield beside
	// a two-hander.
	CHECK(RunLesson("world.equipped[5] = Item('WEAPON', { dps = 5 }); world.items[100] = Item('WEAPON', { dps = 4 }); Pass(3000); Same(Id(), nil);") == "ok");
	CHECK(RunLesson("world.equipped[5] = Item('TWO_HANDED_WEAPON', { dps = 5 }); world.items[100] = Item('SHIELD', { armor = 40 }); Pass(3000); Same(Id(), nil);") == "ok");
}

TEST_CASE("Resting is explained after a hard fight, not during it", "[tutorial]")
{
	CHECK(RunLesson(R"lua(
		world.health = 49; world.combat = true; Tick(); Same(Id(), nil);
		world.combat = false; Tick(); Same(Id(), 23);
		world.sitting = true; Tick(); Same(Id(), nil); Same(world.done[23], true);
	)lua") == "ok");
	CHECK(RunLesson("world.health = 50; Tick(); Same(Id(), nil);") == "ok");

	// A hint that had to wait is dropped, not completed, when its reason is gone.
	CHECK(RunLesson("world.combat = true; world.health = 49; Tick(); world.health = 90; Tick(); world.combat = false; Tick(); Same(Id(), nil); Same(world.done[23], nil);") == "ok");
}

TEST_CASE("Death is explained until the character lives again", "[tutorial]")
{
	CHECK(RunLesson(R"lua(
		world.alive = false; world.health = 0; Tick(); Same(Id(), 24);
		world.alive = true; world.health = 100; Tick(); Same(Id(), nil); Same(world.done[24], true);
	)lua") == "ok");
}

TEST_CASE("Other classes are mentioned from level 5 until the hint is acknowledged", "[tutorial]")
{
	CHECK(RunLesson(R"lua(
		world.done[34] = true;
		world.level = 4; Tick(); Same(Id(), nil);
		world.level = 5; Tick(); Same(Id(), 25); Same(TutorialEngine.GetCurrent().button, "gotit");
		TutorialEngine.Acknowledge(); Tick(); Same(Id(), nil); Same(world.done[25], true);
	)lua") == "ok");
}

TEST_CASE("A new ability that found no place on the action bar is explained", "[tutorial]")
{
	CHECK(RunLesson(R"lua(
		Learn(Spell(7, "Charge")); Tick(); Same(Id(), 26);
		TutorialEngine.OnEvent("WINDOW_SHOWN", "SpellBook"); Tick();
		Same(Id(), nil); Same(world.done[26], true);
	)lua") == "ok");
	CHECK(RunLesson("Learn(Spell(7, 'Charge')); Tick(); Same(Id(), 26); world.bar[13] = Spell(7, 'Charge'); Tick(); Same(Id(), nil); Same(world.done[26], true);") == "ok");
}

TEST_CASE("Spells that need no button do not lead to the spell book", "[tutorial]")
{
	CHECK(RunLesson("world.bar[3] = Spell(7, 'Charge'); Learn(Spell(7, 'Charge')); Tick(); Same(Id(), nil);") == "ok");
	CHECK(RunLesson("world.bar[3] = Spell(7, 'Charge'); Learn(Spell(8, 'Charge')); Tick(); Same(Id(), nil);") == "ok");
	CHECK(RunLesson("Learn(Spell(7, 'Toughness', 'passive')); Tick(); Same(Id(), nil);") == "ok");
	CHECK(RunLesson("Learn(Spell(7, 'Tailoring', 'tradeskill')); Tick(); Same(Id(), nil);") == "ok");
	CHECK(RunLesson("Learn(Spell(1437, 'Dash')); Tick(); Same(Id(), nil);") == "ok");

	// An ability the player took off the bar was not just learned.
	CHECK(RunLesson("table.insert(world.spells, Spell(7, 'Charge')); Tick(); Same(Id(), nil);") == "ok");
}

TEST_CASE("Vendor and trainer are explained while their window is open, without a pause before", "[tutorial]")
{
	for (const auto& [id, window] : { std::pair("27", "VendorFrame"), std::pair("28", "TrainerFrame") })
	{
		const std::string open = std::string("TutorialEngine.OnEvent('WINDOW_SHOWN', '") + window + "');";
		const std::string close = std::string("TutorialEngine.OnEvent('WINDOW_HIDDEN', '") + window + "');";
		CHECK(RunLesson("world.level = 5; Tick(); TutorialEngine.Acknowledge(); Tick(); Same(Id(), nil);"
			+ open + "Tick(); Same(Id(), " + id + "); Same(TutorialEngine.GetCurrent().target, '" + window + "');"
			+ close + "Tick(); Same(Id(), nil); Same(world.done[" + id + "], true);") == "ok");
	}
}

TEST_CASE("Professions are explained until their window opens", "[tutorial]")
{
	CHECK(RunLesson(R"lua(
		world.professions = true; Tick(); Same(Id(), 29);
		TutorialEngine.OnEvent("WINDOW_SHOWN", "CraftingFrame"); Tick();
		Same(Id(), nil); Same(world.done[29], true);
	)lua") == "ok");
}

TEST_CASE("Group and dungeon are explained when the character is in one", "[tutorial]")
{
	CHECK(RunLesson("world.partySize = 1; Tick(); Same(Id(), 30); Same(TutorialEngine.GetCurrent().target, 'PartyMember1');") == "ok");
	CHECK(RunLesson("world.instance = true; Tick(); Same(Id(), 31); Same(TutorialEngine.GetCurrent().target, nil);") == "ok");
}

TEST_CASE("Dash is explained until it is used", "[tutorial]")
{
	CHECK(RunLesson(R"lua(
		world.known[1437] = true; Tick(); Same(Id(), 32); Same(TutorialEngine.GetCurrent().binding, "DASH");
		world.auras = { 5 }; Tick(); Same(Id(), 32);
		world.auras = { 5, 1437 }; Tick(); Same(Id(), nil); Same(world.done[32], true);
	)lua") == "ok");
}

TEST_CASE("Gliding is explained once spell and glider are there", "[tutorial]")
{
	CHECK(RunLesson(R"lua(
		world.known[1436] = true; Tick(); Same(Id(), nil);
		world.equipped[7] = Item("GLIDER"); Tick(); Same(Id(), 33);
		world.gliding = true; Tick(); Same(Id(), nil); Same(world.done[33], true);
	)lua") == "ok");
	CHECK(RunLesson("world.equipped[7] = Item('GLIDER'); Tick(); Same(Id(), nil);") == "ok");
}

TEST_CASE("Bags and then realm bags are explained while the inventory is open", "[tutorial]")
{
	CHECK(RunLesson(R"lua(
		TutorialEngine.OnEvent("WINDOW_SHOWN", "InventoryFrame"); Tick(); Same(Id(), 36);
		Same(TutorialEngine.GetCurrent().target, "InventoryFrame");
		TutorialEngine.Acknowledge(); Tick();
		Same(world.done[36], true); Same(Id(), nil);
		Pass(21000); Same(Id(), 37);
		Same(TutorialEngine.GetCurrent().target, "InventoryFrame");
	)lua") == "ok");
}

TEST_CASE("Closing the inventory does not count as having read about bags", "[tutorial]")
{
	CHECK(RunLesson(R"lua(
		TutorialEngine.OnEvent("WINDOW_SHOWN", "InventoryFrame"); Tick(); Same(Id(), 36);
		TutorialEngine.OnEvent("WINDOW_HIDDEN", "InventoryFrame"); Tick();
		Same(Id(), nil); Same(world.done[36], nil);
		TutorialEngine.OnEvent("WINDOW_SHOWN", "InventoryFrame"); Tick(); Same(Id(), 36);
	)lua") == "ok");

	// The same for realm bags.
	CHECK(RunLesson(R"lua(
		world.done[36] = true;
		TutorialEngine.OnEvent("WINDOW_SHOWN", "InventoryFrame"); Tick(); Same(Id(), 37);
		TutorialEngine.OnEvent("WINDOW_HIDDEN", "InventoryFrame"); Tick();
		Same(Id(), nil); Same(world.done[37], nil);
		TutorialEngine.OnEvent("WINDOW_SHOWN", "InventoryFrame"); Tick(); Same(Id(), 37);
	)lua") == "ok");
}

TEST_CASE("An upgrade is explained before the bags, and bags before realm bags", "[tutorial]")
{
	CHECK(RunLesson(R"lua(
		world.items[100] = Item("HEAD"); Pass(3000); Same(Id(), 22);
		TutorialEngine.OnEvent("WINDOW_SHOWN", "InventoryFrame"); Tick(); Same(Id(), 22);
		TutorialEngine.OnEvent("EQUIPMENT_CHANGED"); Tick(); Same(Id(), 36);
		Pass(25000); Same(Id(), 36); Same(world.done[37], nil);
	)lua") == "ok");
}

TEST_CASE("Emotes are introduced from level 3 until their window opens", "[tutorial]")
{
	CHECK(RunLesson(R"lua(
		world.level = 2; Tick(); Same(Id(), nil);
		world.level = 3; Tick(); Same(Id(), 34); Same(TutorialEngine.GetCurrent().target, "MENUBAR_TOOLTIP_EMOTES");
		TutorialEngine.OnEvent("WINDOW_SHOWN", "EmoteList"); Tick();
		Same(world.done[34], true); Same(Id(), 35);
	)lua") == "ok");
}

TEST_CASE("The emote window explains the action bar once, and makes the hint at its button needless", "[tutorial]")
{
	CHECK(RunLesson(R"lua(
		TutorialEngine.OnEvent("WINDOW_SHOWN", "EmoteList"); Tick(); Same(Id(), 35);
		TutorialEngine.OnEvent("WINDOW_HIDDEN", "EmoteList"); Tick(); Same(Id(), nil); Same(world.done[35], true);
		world.level = 3; Pass(30000); Same(Id(), nil);
		TutorialEngine.OnEvent("WINDOW_SHOWN", "EmoteList"); Tick(); Same(Id(), nil);
	)lua") == "ok");
}
