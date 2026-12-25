// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"
#include "assets/asset_registry.h"
#include "frame_ui/button.h"
#include "frame_ui/frame.h"
#include "frame_ui/frame_mgr.h"
#include "frame_ui/localization.h"
#include "graphics/graphics_device.h"

#include "lua.hpp"

#include <utility>

using namespace mmo;

namespace
{
	/// Supplies already computed screen bounds, so that no layout is needed.
	template<class T>
	class PlacedFrame final : public T
	{
	public:
		PlacedFrame(const std::string& type, const std::string& name, const Rect& rect)
			: T(type, name)
		{
			this->m_absRectCache = rect;
			this->m_needsLayout = false;
		}
	};

	/// Owns a FrameManager with a root frame and writes down the sound events it raises.
	struct FrameSoundFixture
	{
		FrameSoundFixture()
		{
			if (!GraphicsDevice::HasInstance())
			{
				GraphicsDevice::CreateNull(GraphicsDeviceDesc());
			}

			lua = luaL_newstate();
			luaL_openlibs(lua);
			luabind::open(lua);
			FrameManager::Initialize(lua, localization);

			connection = FrameManager::Get().FrameSound.connect([this](const String& soundSet, const FrameSoundEvent event)
				{
					static const char* const names[] = { "Hover", "HoverEnd", "Click", "Show", "Hide" };
					heard.push_back(soundSet + ":" + names[event]);
				});

			root = std::make_shared<PlacedFrame<Frame>>("Frame", "Root", Rect(0, 0, 200, 200));
			FrameManager::Get().SetTopFrame(root);
		}

		~FrameSoundFixture()
		{
			root.reset();
			FrameManager::Get().ResetTopFrame();
			connection.disconnect();
			FrameManager::Destroy();
			lua_close(lua);
		}

		template<class T>
		std::shared_ptr<T> Add(const std::string& name, const Rect& rect, const FramePtr& parent = nullptr)
		{
			auto frame = std::make_shared<PlacedFrame<T>>(std::is_same_v<T, Button> ? "Button" : "Frame", name, rect);
			(parent ? parent : root)->AddChild(frame);
			return frame;
		}

		/// Returns what was heard since the last call.
		std::vector<String> Heard()
		{
			return std::exchange(heard, {});
		}

		static void Click(const Point& press, const Point& release)
		{
			FrameManager::Get().NotifyMouseMoved(press);
			FrameManager::Get().NotifyMouseDown(MouseButton::Left, press);
			FrameManager::Get().NotifyMouseMoved(release);
			FrameManager::Get().NotifyMouseUp(MouseButton::Left, release);
		}

		lua_State* lua = nullptr;
		Localization localization;
		scoped_connection connection;
		FramePtr root;
		std::vector<String> heard;
	};

	typedef std::vector<String> Names;
}

TEST_CASE("Buttons report hover and click", "[frame_sound]")
{
	FrameSoundFixture fixture;
	const auto button = fixture.Add<Button>("SoundButton", Rect(10, 10, 50, 50));

	SECTION("Hover, click and leave")
	{
		FrameManager::Get().NotifyMouseMoved(Point(20, 20));
		CHECK(fixture.Heard() == Names{ "Button:Hover" });

		FrameSoundFixture::Click(Point(20, 20), Point(20, 20));
		CHECK(fixture.Heard() == Names{ "Button:Click" });

		FrameManager::Get().NotifyMouseMoved(Point(100, 100));
		CHECK(fixture.Heard() == Names{ "Button:HoverEnd" });
	}

	SECTION("A press that is released elsewhere is no click")
	{
		FrameSoundFixture::Click(Point(20, 20), Point(100, 100));
		CHECK(fixture.Heard() == Names{ "Button:Hover", "Button:HoverEnd" });
	}

	SECTION("A disabled button stays silent")
	{
		button->SetEnabled(false);
		FrameSoundFixture::Click(Point(20, 20), Point(20, 20));
		FrameManager::Get().NotifyMouseMoved(Point(100, 100));
		CHECK(fixture.Heard().empty());
	}

	SECTION("A button that vanished under the cursor does not end its hover audibly")
	{
		FrameManager::Get().NotifyMouseMoved(Point(20, 20));
		button->SetProperty("SoundSet", "Slot");
		fixture.Heard();

		button->Hide();
		FrameManager::Get().NotifyMouseMoved(Point(21, 21));
		CHECK(fixture.Heard() == Names{ "Slot:Hide" });
	}

	SECTION("The sound set can be changed and switched off, and a copy keeps it")
	{
		button->SetProperty("SoundSet", "Slot");
		CHECK(button->Clone()->GetSoundSet() == "Slot");

		FrameManager::Get().NotifyMouseMoved(Point(20, 20));
		CHECK(fixture.Heard() == Names{ "Slot:Hover" });

		button->SetProperty("SoundSet", "none");
		FrameSoundFixture::Click(Point(20, 20), Point(20, 20));
		FrameManager::Get().NotifyMouseMoved(Point(100, 100));
		CHECK(fixture.Heard().empty());
	}
}

TEST_CASE("Windows report when they open and close", "[frame_sound]")
{
	FrameSoundFixture fixture;
	const auto window = fixture.Add<Frame>("SoundWindow", Rect(0, 0, 100, 100));
	const auto inner = fixture.Add<Frame>("SoundWindowInner", Rect(0, 0, 50, 50), window);
	window->SetProperty("SoundSet", "Window");
	inner->SetProperty("SoundSet", "Book");
	fixture.Heard();

	SECTION("Once, and not for what is inside")
	{
		window->Hide();
		window->Hide();
		CHECK(fixture.Heard() == Names{ "Window:Hide" });

		window->Show();
		window->Show();
		CHECK(fixture.Heard() == Names{ "Window:Show" });
	}

	SECTION("Nothing below a hidden window is heard")
	{
		window->Hide();
		fixture.Heard();

		inner->Hide();
		inner->Show();
		CHECK(fixture.Heard().empty());
	}

	SECTION("A frame without a sound set is silent")
	{
		const auto plain = fixture.Add<Frame>("PlainFrame", Rect(0, 0, 10, 10));
		plain->Hide();
		plain->Show();
		CHECK(fixture.Heard().empty());
	}

	SECTION("Nothing is heard while the ui is hidden, or when it is thrown away")
	{
		FrameManager::Get().SetUiHidden(true);
		window->Hide();
		window->Show();
		FrameManager::Get().SetUiHidden(false);
		CHECK(fixture.Heard().empty());

		fixture.root.reset();
		FrameManager::Get().ResetTopFrame();
		CHECK(fixture.Heard().empty());
	}
}

TEST_CASE("Loading the ui is silent", "[frame_sound]")
{
	FrameSoundFixture fixture;
	const auto window = fixture.Add<Frame>("LoadedWindow", Rect(0, 0, 100, 100));
	window->SetProperty("SoundSet", "Window");
	fixture.Heard();

	const luabind::object onLoad = FrameManager::Get().CompileFunction("LoadedWindow:OnLoad",
		"return function(this) this:Hide() loadedWindowHidden = true end");
	REQUIRE(onLoad.is_valid());
	window->SetOnLoad(onLoad);

	// The file does not exist, but the frames that are there get their OnLoad all the same.
	AssetRegistry::Initialize(MMO_TEST_CLIENT_DATA_DIR, {});
	FrameManager::Get().LoadUIFile("there_is_no_such_file.lua");
	AssetRegistry::Destroy();

	lua_getglobal(fixture.lua, "loadedWindowHidden");
	REQUIRE(lua_toboolean(fixture.lua, -1));
	lua_pop(fixture.lua, 1);
	CHECK(fixture.Heard().empty());

	window->Show();
	CHECK(fixture.Heard() == Names{ "Window:Show" });
}
