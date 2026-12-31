// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// The trainer window selects the next spell to learn once the server confirmed a purchase.

#include "catch.hpp"

#include <string>

#include "lua/lua.hpp"

namespace
{
	const char* g_stubs = R"lua(
		local methods = {
			SetText = function(self, text) self.text = text; end,
			SetEnabled = function(self, enabled) self.enabled = enabled; end,
			Enable = function(self) self.enabled = true; end,
			Disable = function(self) self.enabled = false; end,
			IsEnabled = function(self) return self.enabled; end,
			SetChecked = function(self, checked) self.checked = checked; end,
			IsChecked = function(self) return self.checked; end,
			SetClickedHandler = function(self, handler) self.click = handler; end,
			SetOnValueChangedHandler = function(self, handler) self.changed = handler; end,
			SetValue = function(self, value)
				if value ~= self.value then
					self.value = value;
					if self.changed then self.changed(self, value); end
				end
			end,
			GetValue = function(self) return self.value; end,
			GetChildCount = function() return 0; end,
			GetTextWidth = function() return 0; end,
			Show = function(self) self.visible = true; end,
			Hide = function(self) self.visible = false; end,
			RegisterEvent = function(self, event, handler) self.events[event] = handler; end,
		};

		-- Frames come into being on first use, everything else that is missing stays nil.
		setmetatable(_G, { __index = function(globals, name)
			if name:match("^Trainer%u") then
				local frame = setmetatable({ events = {} }, { __index = function(_, method)
					return methods[method] or (method:match("^%u") and function() end) or nil;
				end });
				rawset(globals, name, frame);
				return frame;
			end
		end });

		AnchorPoint = {};
		gameData = { spells = { GetById = function(_, id) return id; end } };
		function SidePanel_OnLoad() end
		function SidePanel_SetTitle() end
		function ShowUIPanel() end
		function HideUIPanel() end
		function UIErrorFrame_OnErrorMessage() end
		function RefreshMoneyFrame(name, money) moneyFrames[name] = money; end
		function Localize(key) return key; end
		function GetSpellDescription(spell) return "description " .. spell; end
		function GetTrainerTitle() return ""; end

		moneyFrames = {};
		money = 1000;
		classTrainer = true;
		skillValue = 0;
		bought = {};
		spells = {};

		local player = { GetActiveClassLevel = function() return 10; end, GetLevel = function() return 10; end };
		function GetUnit(name) return name == "player" and player or nil; end
		function UnitMoney() return money; end
		function IsTrainerClassTrainer() return classTrainer; end
		function GetTradeSkillValue() return skillValue, 75; end
		function GetNumTrainerSpells() return #spells; end
		function GetTrainerSpellInfo(index)
			local spell = spells[index + 1];
			return spell.id, "Spell " .. spell.id, "icon " .. spell.id, spell.cost or 10, spell.known or false;
		end
		function GetTrainerSpellReqLevel(index) return spells[index + 1].level or 1; end
		function GetTrainerSpellRequiredTalent(index) return spells[index + 1].talent or "", false; end
		function GetTrainerSpellReqSkill(index)
			local value = spells[index + 1].skill;
			return value and 7 or 0, value or 0, "";
		end
		function BuyTrainerSpell(index) table.insert(bought, spells[index + 1].id); end

		function Fire(event, ...)
			if TrainerFrame.events[event] then
				TrainerFrame.events[event](TrainerFrame, ...);
			end
		end

		-- Opens the window with these spells; a number n stands for n spells which can be learned.
		function Open(list)
			if type(list) == "number" then
				local count = list;
				list = {};
				for id = 1, count do list[id] = { id = id }; end
			end
			spells = list;
			Fire("TRAINER_SHOW");
		end
		function SetFilters(hideLearned, hideUnavailable)
			TrainerHideLearned:SetChecked(hideLearned);
			TrainerHideUnavailable:SetChecked(hideUnavailable);
			TrainerHideLearned.click();
		end

		function Row(id)
			for slot = 1, 5 do
				local row = _G["TrainerSpellButton" .. slot];
				if row.userData and row.userData.id == id then return row; end
			end
		end
		function Click(id) local row = assert(Row(id), "row not visible"); row.click(row); end
		function Learn()
			if TrainerBuyButton.enabled then TrainerBuyButton_OnClick(TrainerBuyButton); end
		end

		-- What the server sends for a purchase, in its order: the spell, the confirmation and, with
		-- the next world tick, the money.
		function ServerLearns(id)
			for _, spell in ipairs(spells) do
				if spell.id == id then spell.known = true; end
			end
			Fire("SPELL_LEARNED", "Spell " .. id);
			Fire("PLAYER_TALENT_UPDATE");
		end
		function ServerConfirms(id)
			Fire("TRAINER_BUY_SUCCEEDED", id);
			Fire("TRAINER_UPDATE");
		end
		function ServerTakes(amount)
			money = money - amount;
			Fire("MONEY_CHANGED");
		end
		function ServerSells(id)
			ServerLearns(id);
			ServerConfirms(id);
			ServerTakes(10);
		end
		function Buy(id) Click(id); Learn(); ServerSells(id); end

		function ExpectSelected(id)
			local selected = TrainerFrame.selectedSpellId;
			assert(selected == id, "selected " .. tostring(selected) .. ", expected " .. tostring(id));
			assert(TrainerSpellDescContent.visible == (id ~= nil), "preview");
			for slot = 1, 5 do
				local row = _G["TrainerSpellButton" .. slot];
				local entry = row.userData;
				assert(row.checked == (id ~= nil and entry ~= nil and entry.id == id), "mark of row " .. slot);
			end
			if id then
				assert(Row(id), "the selected row is not visible");
				assert(TrainerSpellPreviewName.text == "Spell " .. id, TrainerSpellPreviewName.text);
				assert(TrainerSpellDescriptionText.text == "description " .. id, TrainerSpellDescriptionText.text);
				assert(moneyFrames.TrainerSpellCostMoney == Row(id).userData.cost, "cost");
			else
				assert(not TrainerBuyButton.enabled, "nothing to learn, but the button is enabled");
			end
		end
	)lua";

	/// Runs a chunk with the shipped script of the trainer window. The asserts of the chunk decide the result.
	/// @returns An empty string, or the first error.
	std::string Run(const std::string& chunk)
	{
		lua_State* state = luaL_newstate();
		REQUIRE(state != nullptr);
		luaL_openlibs(state);

		const std::string path = std::string(MMO_UI_SCRIPT_DIR) + "/TrainerFrame.lua";
		const bool failed = luaL_loadstring(state, g_stubs) != LUA_OK || lua_pcall(state, 0, 0, 0) != LUA_OK
			|| luaL_loadfile(state, path.c_str()) != LUA_OK || lua_pcall(state, 0, 0, 0) != LUA_OK
			|| luaL_loadstring(state, "TrainerFrame_OnLoad(TrainerFrame);") != LUA_OK || lua_pcall(state, 0, 0, 0) != LUA_OK
			|| luaL_loadstring(state, chunk.c_str()) != LUA_OK || lua_pcall(state, 0, 0, 0) != LUA_OK;

		std::string error;
		if (failed)
		{
			error = lua_tostring(state, -1);
		}
		lua_close(state);
		return error;
	}
}

TEST_CASE("Trainer_Learns_Several_Spells_With_The_Learn_Button_Alone", "[trainer]")
{
	for (const char* hideLearned : { "true", "false" })
	{
		CAPTURE(hideLearned);
		CHECK(Run(std::string("SetFilters(") + hideLearned + R"lua(, false);
			Open(8);
			Click(1);
			for id = 1, 8 do
				ExpectSelected(id);
				Learn();
				assert(#bought == id and bought[id] == id, "every spell takes a click of its own");
				ServerSells(id);
			end
			ExpectSelected(nil);
			assert(#bought == 8, "bought without a click");
		)lua") == "");
	}
}

TEST_CASE("Trainer_Skips_Spells_That_Can_Not_Be_Learned", "[trainer]")
{
	for (const char* filters : { "true, false", "false, false", "true, true", "false, true" })
	{
		CAPTURE(filters);
		CHECK(Run(std::string("SetFilters(") + filters + R"lua();
			classTrainer = false;
			Open({ { id = 1 }, { id = 2 }, { id = 3, level = 11 }, { id = 4, talent = "Talent" }, { id = 5, skill = 5 },
				{ id = 6, cost = 5000 }, { id = 7, known = true }, { id = 8 } });
			Buy(2);
			ExpectSelected(8);
			-- Nothing is left below the last spell: the topmost one follows.
			Learn();
			ServerSells(8);
			ExpectSelected(1);
			Learn();
			ServerSells(1);
			ExpectSelected(nil);
		)lua") == "");
	}
}

TEST_CASE("Trainer_Next_Spell_Is_Affordable_After_The_Purchase", "[trainer]")
{
	// The confirmation arrives before the new amount of money does.
	CHECK(Run(R"lua(
		money = 100;
		Open({ { id = 1, cost = 60 }, { id = 2, cost = 50 }, { id = 3, cost = 40 } });
		Click(1);
		Learn();
		ServerLearns(1);
		ServerConfirms(1);
		ExpectSelected(3);
		ServerTakes(60);
		ExpectSelected(3);
		assert(TrainerBuyButton.enabled, "the last 40 are enough");
	)lua") == "");
}

TEST_CASE("Trainer_Next_Spell_Waits_For_The_Confirmation", "[trainer]")
{
	CHECK(Run(R"lua(
		Open(4);
		Click(2);
		Learn();
		ExpectSelected(2);
		ServerLearns(2);
		assert(TrainerFrame.selectedSpellIndex == nil and not TrainerBuyButton.enabled, "moved on too early");
		ServerConfirms(2);
		ExpectSelected(3);
		-- Later updates do not move the selection again.
		ServerTakes(10);
		Fire("TRAINER_UPDATE");
		ExpectSelected(3);
	)lua") == "");
}

TEST_CASE("Trainer_Keeps_The_Spell_The_Player_Selected_Meanwhile", "[trainer]")
{
	CHECK(Run(R"lua(
		Open(5);
		Click(1);
		Learn();
		Click(4);
		ServerSells(1);
		ExpectSelected(4);

		-- Two purchases under way: only the one of the selected spell moves on.
		Learn();
		Click(2);
		Learn();
		ServerSells(4);
		ExpectSelected(2);
		ServerSells(2);
		ExpectSelected(3);
	)lua") == "");
}

TEST_CASE("Trainer_Failed_Purchase_Keeps_The_Selection", "[trainer]")
{
	CHECK(Run(R"lua(
		Open(3);
		Click(2);
		Learn();
		Fire("TRAINER_BUY_ERROR", 1);
		Fire("TRAINER_UPDATE");
		ExpectSelected(2);

		-- The filter hides it once the money is gone. It does not come back selected.
		SetFilters(true, true);
		ServerTakes(995);
		ExpectSelected(nil);
		ServerTakes(-995);
		ExpectSelected(nil);
	)lua") == "");
}

TEST_CASE("Trainer_Selects_Nothing_On_Its_Own_Without_A_Purchase", "[trainer]")
{
	CHECK(Run(R"lua(
		Open(3);
		ExpectSelected(nil);
		SetFilters(false, true);
		ExpectSelected(nil);

		-- A selected spell which is learned elsewhere disappears, nothing takes its place.
		SetFilters(true, false);
		Click(1);
		ServerLearns(1);
		ExpectSelected(nil);
		SetFilters(false, false);
		ExpectSelected(nil);

		-- The window was opened again before the confirmation arrived.
		Click(2);
		Learn();
		Fire("TRAINER_CLOSED");
		Fire("TRAINER_SHOW");
		ServerSells(2);
		ExpectSelected(nil);
	)lua") == "");
}

TEST_CASE("Trainer_Scrolls_To_The_Next_Spell", "[trainer]")
{
	CHECK(Run(R"lua(
		SetFilters(false, false);
		Open({ { id = 1 }, { id = 2 }, { id = 3, level = 11 }, { id = 4, level = 11 }, { id = 5, level = 11 },
			{ id = 6, level = 11 }, { id = 7, level = 11 }, { id = 8 }, { id = 9, level = 11 } });
		Buy(2);
		ExpectSelected(8);
		assert(TrainerSpellListScrollBar.value == 3, "scrolled further than needed");
		-- And back up to the topmost one.
		Learn();
		ServerSells(8);
		ExpectSelected(1);
		assert(TrainerSpellListScrollBar.value == 0);
	)lua") == "");
}
