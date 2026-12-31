// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Runs the shipped tutorial scripts, which touch no frames, with nothing but stand-ins for the client API.

#pragma once

#include "catch.hpp"

#include <string>

#include "lua/lua.hpp"

namespace mmo
{
	/// The client functions the engine and the lessons read, driven by the `world` table, and helpers to
	/// let time pass. Lesson completions go into world.done like the client applies them locally.
	inline const char* g_tutorialStubs = R"lua(
		world = {
			stateKnown = true, enabled = true, introRewarded = false, done = {},
			level = 1, alive = true, class = 1, attributePoints = 0, combat = false,
			x = 0, y = 0, z = 0, quests = {}, kills = 0, inArea = false, hostileTarget = false,
			talentPoints = 0, health = 100, sitting = false, gliding = false, instance = false,
			professions = false, partySize = 0, known = {}, auras = {}, spells = {}, bar = {},
			items = {}, equipped = {}, bags = {}, realmBag = 0,
		};

		function IsTutorialStateKnown() return world.stateKnown; end
		function IsTutorialEnabled() return world.stateKnown and world.enabled; end
		function IsTutorialIntroQuestRewarded() return world.introRewarded; end
		function IsTutorialLessonDone(id) return world.done[id] == true; end
		function CompleteTutorialLesson(id)
			assert(world.stateKnown, "lesson completed before the state was known");
			assert(not world.done[id], "lesson " .. id .. " completed twice");
			world.done[id] = true;
		end
		function SetTutorialEnabled(enabled)
			world.enabled = enabled;
			TutorialEngine.OnEvent("TUTORIAL_STATE_CHANGED");
		end

		function GetPlayerPosition() return world.x, world.y, world.z; end
		function IsInQuestArea(id) return id == 1 and world.inArea; end
		function GetQuestKillProgress(id) return id == 1 and world.kills or 0; end
		function IsPlayerInCombat() return world.combat; end
		function GetActiveClassId() return world.class; end
		function GetNumQuestLogEntries() return #world.quests; end
		function GetQuestLogEntry(index) return world.quests[index + 1]; end
		function GetUnit(name)
			if name == "player" then
				if world.level == nil then
					return nil;
				end
				return {
					GetLevel = function() return world.level; end,
					IsAlive = function() return world.alive; end,
					GetAvailableAttributePoints = function() return world.attributePoints; end,
					GetTalentPoints = function() return world.talentPoints; end,
					GetHealth = function() return world.health; end,
					GetMaxHealth = function() return 100; end,
					HasProficiency = function(_, id) return id ~= 99; end,
					GetAuraCount = function() return #world.auras; end,
					GetAura = function(_, index)
						local id = world.auras[index + 1];
						return id and { GetSpell = function() return { id = id }; end } or nil;
					end,
				};
			end
			if name == "target" and world.hostileTarget then
				return {
					IsHostile = function() return true; end,
					IsAlive = function() return true; end,
				};
			end
			return nil;
		end

		function IsPlayerSitting() return world.sitting; end
		function IsPlayerGliding() return world.gliding; end
		function IsInInstance() return world.instance; end
		function IsPlayerSpellKnown(id) return world.known[id] == true; end
		function HasProfessions() return world.professions; end
		function HasPartyMember(index) return index <= world.partySize; end

		function GetSpell(index) return world.spells[index + 1]; end
		function IsPassiveSpell(spell) return spell.passive == true; end
		function IsActionButtonSpell(index) return world.bar[index] ~= nil; end
		function GetActionButtonSpell(index) return world.bar[index]; end
		function Spell(id, name, kind)
			return { id = id, name = name, passive = kind == "passive",
				IsAbility = function() return kind ~= "tradeskill"; end };
		end
		function Learn(spell)
			table.insert(world.spells, spell);
			TutorialEngine.OnEvent("SPELL_LEARNED", spell.name);
		end

		-- Backpack slots count from 100, the slots of bag 0 to 3 from 256 * (19 + bag), those of the realm bag from 256 * 91.
		BAG_SLOT_CHARACTER, BAG_SLOT_REALM = 0, 1;
		function InventoryFrame_GetItemSlots(section)
			local slots = {};
			for index = 0, section == BAG_SLOT_CHARACTER and 15 or -1 do table.insert(slots, 100 + index); end
			for bag = 0, section == BAG_SLOT_CHARACTER and 3 or -1 do
				for index = 0, (world.bags[bag] or 0) - 1 do table.insert(slots, (19 + bag) * 256 + index); end
			end
			for index = 0, section == BAG_SLOT_REALM and world.realmBag - 1 or -1 do table.insert(slots, 91 * 256 + index); end
			return slots;
		end
		SLOTS = {
			HEAD = { 1 }, CHEST = { 2 }, FINGER = { 3, 4 }, WEAPON = { 5, 6 }, TWO_HANDED_WEAPON = { 5 },
			SHIELD = { 6 }, GLIDER = { 7 },
		};
		function GetComparisonInventorySlot(kind, index)
			return SLOTS[kind] and SLOTS[kind][index + 1] or -1;
		end
		function GetInventorySlotItem(unit, slot)
			return world.equipped[slot] or world.items[slot];
		end
		function Item(kind, values)
			values = values or {};
			return {
				GetInventoryType = function() return kind; end,
				GetArmor = function() return values.armor or 0; end,
				GetDps = function() return values.dps or 0; end,
				GetProficiency = function() return values.proficiency or 0; end,
				GetRequiredLevel = function() return values.level or 0; end,
				IsUsable = function() return true; end,
			};
		end

		QUEST_COMPLETE, QUEST_INCOMPLETE = 1, 3;
		function AddQuest(status, data)
			world.quests = { { id = 1, quest = data, status = status or QUEST_INCOMPLETE } };
		end

		now = 1000;
		function Tick(ms, blocked)
			now = now + (ms or 100);
			TutorialEngine.Update(now, blocked == true);
		end

		-- Lets time pass in small steps, as frames do.
		function Pass(ms, blocked)
			for _ = 1, ms / 100 do
				Tick(100, blocked);
			end
		end

		function Enter()
			TutorialEngine.OnEvent("PLAYER_ENTER_WORLD");
			Tick();
		end

		function Id()
			local current = TutorialEngine.GetCurrent();
			return current and current.id or nil;
		end

		function Step()
			local current = TutorialEngine.GetCurrent();
			return current and current.step or nil;
		end

		function Same(actual, expected)
			if actual ~= expected then
				error("expected " .. tostring(expected) .. ", got " .. tostring(actual), 2);
			end
		end

		-- A character past the guided start.
		function SkipGuidedStart()
			world.done[1] = true;
			world.introRewarded = true;
		end
	)lua";

	/// Runs a chunk and returns an empty string, or the Lua error it raised.
	inline std::string RunChunk(lua_State* state, const char* chunk)
	{
		if (luaL_loadstring(state, chunk) != LUA_OK || lua_pcall(state, 0, 0, 0) != LUA_OK)
		{
			return lua_tostring(state, -1);
		}

		return {};
	}

	/// Loads the stubs and the tutorial scripts and runs the test chunk. Returns "ok" or the first error.
	inline std::string RunTutorial(const char* test)
	{
		lua_State* state = luaL_newstate();
		REQUIRE(state != nullptr);
		luaL_openlibs(state);

		std::string result = RunChunk(state, g_tutorialStubs);
		lua_pushstring(state, (std::string(MMO_UI_SCRIPT_DIR) + "/ArrivalFrame.lua").c_str());
		lua_setglobal(state, "ARRIVAL_SCRIPT");
		for (const char* script : { "Tutorial/TutorialLessons.lua", "Tutorial/TutorialEngine.lua" })
		{
			const std::string path = std::string(MMO_UI_SCRIPT_DIR) + "/" + script;
			if (result.empty() && (luaL_loadfile(state, path.c_str()) != LUA_OK || lua_pcall(state, 0, 0, 0) != LUA_OK))
			{
				result = lua_tostring(state, -1);
			}
		}

		if (result.empty())
		{
			result = RunChunk(state, test);
		}

		lua_close(state);
		return result.empty() ? "ok" : result;
	}
}
