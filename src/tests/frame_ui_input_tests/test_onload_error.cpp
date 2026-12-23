// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"
#include "frame_ui/frame.h"
#include "frame_ui/frame_mgr.h"
#include "frame_ui/localization.h"
#include "graphics/graphics_device.h"

#include "lua.hpp"

using namespace mmo;

namespace
{
	/// Owns a Lua state and a FrameManager for the duration of a test.
	struct FrameManagerFixture
	{
		FrameManagerFixture()
		{
			if (!GraphicsDevice::HasInstance())
			{
				GraphicsDevice::CreateNull(GraphicsDeviceDesc());
			}

			lua = luaL_newstate();
			luaL_openlibs(lua);
			luabind::open(lua);
			FrameManager::Initialize(lua, localization);
		}

		~FrameManagerFixture()
		{
			FrameManager::Get().ResetTopFrame();
			FrameManager::Destroy();
			lua_close(lua);
		}

		lua_State* lua = nullptr;
		Localization localization;
	};
}

// A frame that inherits a template gets the template's OnLoad script and runs it as soon as it is
// added to its parent, which during loading is before the script files of its own XML have run.
// A function that does not exist yet must fail that one handler, not the client.
TEST_CASE("A Lua error in OnLoad does not escape AddChild", "[frame_ui][onload]")
{
	FrameManagerFixture fixture;
	auto& manager = FrameManager::Get();

	const auto parent = manager.Create("Frame", "OnLoadErrorParent");
	const auto child = manager.Create("Frame", "OnLoadErrorChild");
	REQUIRE(parent != nullptr);
	REQUIRE(child != nullptr);

	const luabind::object onLoad = manager.CompileFunction("OnLoadErrorChild:OnLoad", "return function(this) Missing_Function(this) end");
	REQUIRE(onLoad.is_valid());
	child->SetOnLoad(onLoad);

	REQUIRE_NOTHROW(parent->AddChild(child));

	// The frame is added all the same, and loading goes on with the frames after it.
	REQUIRE(parent->GetChildCount() == 1);
	REQUIRE_NOTHROW(parent->OnLoad());
}

TEST_CASE("OnLoad runs when a frame is added to its parent", "[frame_ui][onload]")
{
	FrameManagerFixture fixture;
	auto& manager = FrameManager::Get();

	const auto parent = manager.Create("Frame", "OnLoadRunParent");
	const auto child = manager.Create("Frame", "OnLoadRunChild");
	REQUIRE(parent != nullptr);
	REQUIRE(child != nullptr);

	const luabind::object onLoad = manager.CompileFunction("OnLoadRunChild:OnLoad", "return function(this) onLoadRuns = (onLoadRuns or 0) + 1 end");
	REQUIRE(onLoad.is_valid());
	child->SetOnLoad(onLoad);

	parent->AddChild(child);

	lua_getglobal(fixture.lua, "onLoadRuns");
	REQUIRE(lua_tointeger(fixture.lua, -1) == 1);
	lua_pop(fixture.lua, 1);
}
