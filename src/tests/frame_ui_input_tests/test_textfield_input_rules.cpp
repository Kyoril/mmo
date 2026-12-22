// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"
#include "frame_ui/font_image.h"
#include "frame_ui/frame_mgr.h"
#include "frame_ui/localization.h"
#include "frame_ui/textfield.h"
#include "graphics/graphics_device.h"

#include "lua.hpp"

using namespace mmo;

namespace
{
	/// Owns a Lua state and a FrameManager for the duration of a test, as text fields need the
	/// frame manager to exist.
	struct InputRulesFixture
	{
		InputRulesFixture()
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

		~InputRulesFixture()
		{
			FrameManager::Get().SetCaptureWindow(nullptr);
			FrameManager::Get().ResetTopFrame();
			FrameManager::Destroy();
			lua_close(lua);
		}

		lua_State* lua = nullptr;
		Localization localization;
	};
}

namespace
{
	void Type(TextField& field, const std::u16string& text)
	{
		for (const char16_t character : text)
		{
			field.OnKeyChar(static_cast<uint16>(character));
		}
	}
}

TEST_CASE("A text field takes only allowed characters up to its maximum length", "[frame_input][textfield_rules]")
{
	InputRulesFixture fixture;

	const auto field = std::make_shared<TextField>("TextField", "NameRulesField");
	field->SetProperty("MaxLength", "5");
	field->SetProperty("AllowedCharacters", "abcR\xC3\xBC");		// ü is two bytes but one character

	Type(*field, u"a 1|b\u00E4");
	CHECK(field->GetText() == "ab");

	Type(*field, u"R\u00FC");
	CHECK(field->GetText() == "abR\xC3\xBC");

	// The fifth character still fits, the sixth does not
	Type(*field, u"cc");
	CHECK(field->GetText() == "abR\xC3\xBC" "c");

	// Deleting makes room again
	field->OnKeyDown(0x08);
	Type(*field, u"b");
	CHECK(field->GetText() == "abR\xC3\xBC" "b");
}

TEST_CASE("The input rules survive copying and do not limit an ordinary field", "[frame_input][textfield_rules]")
{
	InputRulesFixture fixture;

	const auto field = std::make_shared<TextField>("TextField", "CopyRulesSource");
	field->SetProperty("MaxLength", "2");
	field->SetProperty("AllowedCharacters", "xyz");
	const auto copy = std::make_shared<TextField>("TextField", "CopyRulesTarget");
	field->Copy(*copy);
	Type(*copy, u"axyz");
	CHECK(copy->GetText() == "xy");

	const auto plain = std::make_shared<TextField>("TextField", "PlainField");
	Type(*plain, u"any 1 text!");
	CHECK(plain->GetText() == "any 1 text!");
}

TEST_CASE("Glyphs are cut at the borders of the text area without being distorted", "[frame_input][textfield_rules]")
{
	const HorizontalClip clip{ 100.0f, 200.0f };

	// Half of a 20 px wide glyph sticks out on the left
	Rect src(Point(10.0f, 0.0f), Size(40.0f, 8.0f));
	Rect dst(Point(90.0f, 0.0f), Size(20.0f, 4.0f));
	REQUIRE(ClipHorizontally(src, dst, clip));
	CHECK(dst.left == Approx(100.0f));
	CHECK(dst.right == Approx(110.0f));
	CHECK(src.left == Approx(30.0f));
	CHECK(src.right == Approx(50.0f));

	// A quarter sticks out on the right
	src = Rect(Point(10.0f, 0.0f), Size(40.0f, 8.0f));
	dst = Rect(Point(185.0f, 0.0f), Size(20.0f, 4.0f));
	REQUIRE(ClipHorizontally(src, dst, clip));
	CHECK(dst.left == Approx(185.0f));
	CHECK(dst.right == Approx(200.0f));
	CHECK(src.left == Approx(10.0f));
	CHECK(src.right == Approx(40.0f));

	// Entirely outside
	src = Rect(Point(10.0f, 0.0f), Size(40.0f, 8.0f));
	dst = Rect(Point(70.0f, 0.0f), Size(20.0f, 4.0f));
	CHECK_FALSE(ClipHorizontally(src, dst, clip));
}
