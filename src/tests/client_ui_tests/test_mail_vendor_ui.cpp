// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// The attachment buttons of the mail window and the prices of the vendor window.

#include "catch.hpp"

#include <string>

#include "lua/lua.hpp"

namespace
{
	const char* g_stubs = R"lua(
		calls = "";
		function record(text) calls = calls .. text .. ";"; end

		local methods = {
			SetProperty = function(self, name, value) self.props[name] = value; end,
			GetProperty = function(self, name) return self.props[name]; end,
			SetText = function(self, text) self.text = text; end,
			SetTruncatedText = function(self, text) self.text = text; end,
			SetClickedHandler = function(self, handler) self.click = handler; end,
			GetChild = function() return NewFrame(); end,
			Clone = function() return NewFrame(); end,
			IsVisible = function() return true; end,
		};
		function NewFrame()
			return setmetatable({ id = 0, props = {} }, { __index = function(_, name)
				return methods[name] or (name:match("^%u") and function() end) or nil;
			end });
		end

		-- Frames come into being on first use, everything else that is missing stays nil.
		setmetatable(_G, { __index = function(globals, name)
			if name:match("^Mail%u") or name:match("^Vendor%u") or name == "GameTooltip" then
				local frame = NewFrame();
				rawset(globals, name, frame);
				return frame;
			end
		end });

		AnchorPoint = {};
		ItemQualityColors = {};
		function SidePanel_OnLoad() end
		function ActionButton_OnLeave() end
		function Localize(key) return key; end
		function CursorHasItem() return false; end
		function IsShiftKeyDown() return false; end
		function PickupContainerItem(slot) record("pickup " .. slot); end

		-- Slot 23 holds an item, the slot 0 of a frame without an id does not exist.
		function GetInventorySlotItem(unit, slot)
			return slot == 23 and { GetIcon = function() return "bag.htex"; end } or nil;
		end

		function GetNumMails() return 1; end
		function GetMailInfo() return { senderName = "", subject = "", body = "", money = 0, read = true }; end
		function MarkMailRead() end
		function GetMailNumAttachments() return 1; end
		function GetMailAttachmentItem() return { GetIcon = function() return "mail.htex"; end }; end
		function GetMailAttachmentCount() return 5; end
		function TakeMailItem(mail, attachment) record("take " .. mail .. " " .. attachment); end

		function RefreshMoneyFrame(name, money) record(name .. "=" .. money); end

		-- What the layout loader does with a frame: it takes over the scripts of the template the frame inherits.
		local function readFile(name)
			local file = assert(io.open(scriptDir .. "/" .. name, "rb"));
			local text = file:read("*a");
			file:close();
			return text;
		end
		function LoadScripts(frameName)
			local layouts = readFile("InventoryButton.xml") .. readFile("MailFrame.xml");
			local function add(name, scripts)
				local attributes, body = layouts:match('<Frame name="' .. name .. '"([^>]*)>(.-)</Frame>');
				assert(body, "no frame " .. name);
				local template = attributes:match('inherits="([^"]*)"');
				if template then
					add(template, scripts);
				end
				for event, code in body:gmatch("<(On%u%a*)>(.-)</On%a*>") do
					scripts[event] = assert(load(code))();
				end
				return scripts;
			end
			return add(frameName, {});
		end

		-- The client runs the handler of a window before those of its children, then updates every frame.
		function LoadMailFrame()
			local buttons = { MailTakeItemButton, MailSendAttachButton };
			local scripts = { LoadScripts("MailTakeItemButton"), LoadScripts("MailSendAttachButton") };
			MailFrame_Load(MailFrame);
			for i, button in ipairs(buttons) do
				if scripts[i].OnClick then button.click = scripts[i].OnClick; end
				if scripts[i].OnLoad then scripts[i].OnLoad(button); end
			end
			function Update()
				for i, button in ipairs(buttons) do
					if scripts[i].OnUpdate then scripts[i].OnUpdate(button, 0.1); end
				end
			end
		end
	)lua";

	/// Runs a chunk with the shipped scripts of the inventory buttons, the mail and the vendor window. The asserts of
	/// the chunk decide the result.
	/// @returns An empty string, or the first error.
	std::string Run(const char* chunk)
	{
		lua_State* state = luaL_newstate();
		REQUIRE(state != nullptr);
		luaL_openlibs(state);
		lua_pushstring(state, MMO_UI_SCRIPT_DIR);
		lua_setglobal(state, "scriptDir");

		bool failed = luaL_loadstring(state, g_stubs) != LUA_OK || lua_pcall(state, 0, 0, 0) != LUA_OK;
		for (const char* script : { "InventoryButton.lua", "MailFrame.lua", "VendorFrame.lua" })
		{
			const std::string path = std::string(MMO_UI_SCRIPT_DIR) + "/" + script;
			failed = failed || luaL_loadfile(state, path.c_str()) != LUA_OK || lua_pcall(state, 0, 0, 0) != LUA_OK;
		}
		failed = failed || luaL_loadstring(state, chunk) != LUA_OK || lua_pcall(state, 0, 0, 0) != LUA_OK;

		std::string error;
		if (failed)
		{
			error = lua_tostring(state, -1);
		}
		lua_close(state);
		return error;
	}
}

TEST_CASE("Mail_Click_On_Attachment_Takes_The_Item", "[mail]")
{
	CHECK(Run(R"lua(
		LoadMailFrame();
		MailFrame_ShowMailRead(0);
		MailTakeItemButton:click("LEFT");
		assert(calls == "take 0 0;", calls);
	)lua") == "");
}

TEST_CASE("Mail_Attachment_Of_A_Read_Mail_Keeps_Icon_And_Count", "[mail]")
{
	CHECK(Run(R"lua(
		LoadMailFrame();
		MailFrame_ShowMailRead(0);
		Update();
		assert(MailTakeItemButton.props.Icon == "mail.htex", tostring(MailTakeItemButton.props.Icon));
		assert(MailTakeItemButton.text == "5", tostring(MailTakeItemButton.text));
	)lua") == "");
}

TEST_CASE("Mail_Attachment_Of_A_Written_Mail_Shows_Until_Clicked", "[mail]")
{
	CHECK(Run(R"lua(
		LoadMailFrame();
		MailFrame_AttachItem(23);
		Update();
		assert(MailSendAttachButton.props.Icon == "bag.htex", tostring(MailSendAttachButton.props.Icon));

		MailSendAttachButton:click("LEFT");
		assert(MailSendAttachButton.props.Icon == "", tostring(MailSendAttachButton.props.Icon));
		assert(calls == "", calls);
	)lua") == "");
}

TEST_CASE("Vendor_Shows_The_Price_The_Server_Charges", "[vendor]")
{
	// The server sends the price of a whole buyback stack, but the price of a single item for its own stock.
	const char* setup = R"lua(
		local function info() return { name = "Cloth", quality = 1 }, "cloth.htex", 40, 20; end
		function GetVendorNumItems() return 1; end
		function GetVendorNumBuybackItems() return 1; end
		GetVendorItemInfo, GetVendorBuybackItemInfo = info, info;
	)lua";

	CHECK(Run((std::string(setup) + R"lua(
		VendorFrame_SetMode(VENDOR_MODE_BUYBACK);
		assert(calls == "VendorMoney1=40;", calls);
	)lua").c_str()) == "");

	CHECK(Run((std::string(setup) + R"lua(
		VendorFrame_SetMode(VENDOR_MODE_STOCK);
		assert(calls == "VendorMoney1=800;", calls);
	)lua").c_str()) == "");
}
