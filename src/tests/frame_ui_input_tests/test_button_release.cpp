// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "frame_ui/button.h"
#include "frame_ui/frame_mgr.h"
#include "frame_ui/localization.h"
#include "graphics/graphics_device.h"

#include "lua.hpp"

using namespace mmo;

namespace
{
	/// Button with ready made screen bounds, so no window or layout manager is needed.
	class TestButton final
		: public Button
	{
	public:
		explicit TestButton(const std::string& name)
			: Button("Button", name)
		{
		}

		/// Supplies already-computed screen bounds.
		void SetTestBounds(const Rect& rect)
		{
			m_absRectCache = rect;
			m_needsLayout = false;
		}
	};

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

TEST_CASE("A button is no longer pushed after the release, whichever mouse button it was", "[frame_input][button_release]")
{
	FrameManagerFixture fixture;

	auto root = std::make_shared<TestButton>("Root");
	auto slot = std::make_shared<TestButton>("Slot");
	root->AddChild(slot);
	root->SetTestBounds(Rect(0, 0, 200, 200));
	slot->SetTestBounds(Rect(20, 20, 60, 60));

	FrameManager& frames = FrameManager::Get();
	frames.SetTopFrame(root);

	// An inventory slot is used with a right click. The pushed look stayed on it, also when the slot was empty afterwards.
	const MouseButton button = GENERATE(MouseButton::Left, MouseButton::Right, MouseButton::Middle);
	const Point inside(40, 40), outside(120, 120);

	frames.NotifyMouseMoved(inside);
	frames.NotifyMouseDown(button, inside);
	REQUIRE(slot->GetButtonState() == ButtonState::Pushed);

	SECTION("Released on the button")
	{
		frames.NotifyMouseUp(button, inside);
		CHECK(slot->GetButtonState() == ButtonState::Hovered);

		frames.NotifyMouseMoved(outside);
		CHECK(slot->GetButtonState() == ButtonState::Normal);
	}

	SECTION("Released somewhere else")
	{
		frames.NotifyMouseMoved(outside);
		frames.NotifyMouseUp(button, outside);
		CHECK(slot->GetButtonState() == ButtonState::Normal);
	}
}
