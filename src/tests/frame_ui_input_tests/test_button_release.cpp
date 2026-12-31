// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"
#include "frame_ui/button.h"
#include "frame_ui/frame.h"
#include "frame_ui/frame_mgr.h"
#include "frame_ui/localization.h"
#include "graphics/graphics_device.h"

#include "lua.hpp"

using namespace mmo;

namespace
{
	/// Top frame with ready made screen bounds, so no window or layout manager is needed.
	class RootFrame final
		: public Frame
	{
	public:
		explicit RootFrame(const Rect& rect)
			: Frame("Frame", "TopGameFrame")
		{
			m_absRectCache = rect;
			m_needsLayout = false;
		}
	};

	/// Button with ready made screen bounds.
	class SlotButton final
		: public Button
	{
	public:
		explicit SlotButton(const Rect& rect)
			: Button("Button", "InventorySlot")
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

TEST_CASE("A button leaves its pushed state when the mouse button which pushed it is released", "[frame_input][button_release]")
{
	FrameManagerFixture fixture;

	auto root = std::make_shared<RootFrame>(Rect(0, 0, 200, 200));
	auto slot = std::make_shared<SlotButton>(Rect(20, 20, 60, 60));
	slot->SetCheckable(true);
	root->AddChild(slot);
	FrameManager::Get().SetTopFrame(root);

	const MouseButton mouseButton = GENERATE(MouseButton::Left, MouseButton::Right, MouseButton::Middle);
	CAPTURE(static_cast<int32>(mouseButton));

	FrameManager::Get().NotifyMouseMoved(Point(40, 40));
	REQUIRE(slot->GetButtonState() == ButtonState::Hovered);

	FrameManager::Get().NotifyMouseDown(mouseButton, Point(40, 40));
	REQUIRE(slot->GetButtonState() == ButtonState::Pushed);

	SECTION("Released over the button it is hovered, and normal once the cursor leaves")
	{
		FrameManager::Get().NotifyMouseUp(mouseButton, Point(40, 40));
		CHECK(slot->GetButtonState() == ButtonState::Hovered);

		// Only the left mouse button toggles a checkable button.
		CHECK(slot->IsChecked() == (mouseButton == MouseButton::Left));

		FrameManager::Get().NotifyMouseMoved(Point(150, 150));
		CHECK(slot->GetButtonState() == ButtonState::Normal);
	}

	SECTION("Released outside of the button it is normal")
	{
		FrameManager::Get().NotifyMouseMoved(Point(150, 150));
		FrameManager::Get().NotifyMouseUp(mouseButton, Point(150, 150));
		CHECK(slot->GetButtonState() == ButtonState::Normal);
	}
}
