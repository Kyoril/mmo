// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"
#include "frame_ui/frame_sound_queue.h"

using namespace mmo;

namespace
{
	typedef std::vector<String> Names;
}

TEST_CASE("Set and event name the interface sound", "[frame_sound]")
{
	FrameSoundQueue queue;
	queue.Push("Button", frame_sound_event::Hover);
	CHECK(queue.Flush(1000) == Names{ "BUTTON_HOVER" });

	queue.Push("Button", frame_sound_event::HoverEnd);
	CHECK(queue.Flush(2000) == Names{ "BUTTON_HOVEREND" });

	queue.Push("Bag", frame_sound_event::Show);
	CHECK(queue.Flush(3000) == Names{ "BAG_SHOW" });

	queue.PushNamed("friend_online");
	CHECK(queue.Flush(4000) == Names{ "FRIEND_ONLINE" });

	CHECK(queue.Flush(5000).empty());
}

TEST_CASE("One action is heard as one sound", "[frame_sound]")
{
	FrameSoundQueue queue;

	SECTION("Moving straight to the next button plays only the new hover")
	{
		queue.Push("Button", frame_sound_event::HoverEnd);
		queue.Push("Slot", frame_sound_event::Hover);
		CHECK(queue.Flush(1000) == Names{ "SLOT_HOVER" });
	}

	SECTION("A click that opens or closes a window plays only the window")
	{
		queue.Push("Button", frame_sound_event::Click);
		queue.Push("Bag", frame_sound_event::Show);
		CHECK(queue.Flush(1000) == Names{ "BAG_SHOW" });

		queue.Push("Button", frame_sound_event::Click);
		queue.Push("Bag", frame_sound_event::Hide);
		CHECK(queue.Flush(2000) == Names{ "BAG_HIDE" });
	}

	SECTION("A window that replaces another plays only the opening")
	{
		queue.Push("Book", frame_sound_event::Hide);
		queue.Push("Window", frame_sound_event::Show);
		CHECK(queue.Flush(1000) == Names{ "WINDOW_SHOW" });
	}

	SECTION("A click on a slot that picks something up plays only the pick up")
	{
		queue.PushNamed("ITEM_PICKUP");
		queue.Push("Slot", frame_sound_event::Click);
		CHECK(queue.Flush(1000) == Names{ "ITEM_PICKUP" });
	}

	SECTION("Swapping plays only the put down")
	{
		queue.PushNamed("SPELL_PICKUP");
		queue.PushNamed("SPELL_DROP");
		CHECK(queue.Flush(1000) == Names{ "SPELL_DROP" });
	}

	SECTION("An invitation plays without the dialog it opens")
	{
		queue.Push("Dialog", frame_sound_event::Show);
		queue.PushNamed("INVITE");
		CHECK(queue.Flush(1000) == Names{ "INVITE" });
	}

	SECTION("The same sound twice is heard once")
	{
		queue.Push("Window", frame_sound_event::Hide);
		queue.Push("window", frame_sound_event::Hide);
		CHECK(queue.Flush(1000) == Names{ "WINDOW_HIDE" });
	}
}

TEST_CASE("Repeated interface sounds keep a minimum gap", "[frame_sound]")
{
	FrameSoundQueue queue;

	SECTION("Sweeping over a row of slots does not rattle")
	{
		int heard = 0;
		for (GameTime now = 1000; now < 1200; now += 10)
		{
			queue.Push("Slot", frame_sound_event::Hover);
			heard += static_cast<int>(queue.Flush(now).size());
		}
		CHECK(heard == 5);
	}

	SECTION("A friend who is also a guild member pings once")
	{
		queue.PushNamed("FRIEND_ONLINE");
		CHECK(queue.Flush(1000).size() == 1);
		queue.PushNamed("FRIEND_ONLINE");
		CHECK(queue.Flush(1200).empty());

		// Somebody else shortly after is heard again, and a dropped sound does not prolong the gap.
		queue.PushNamed("FRIEND_ONLINE");
		CHECK(queue.Flush(2000).size() == 1);
	}

	SECTION("Different sounds do not hold each other back")
	{
		queue.PushNamed("LOOT_ITEM");
		CHECK(queue.Flush(1000).size() == 1);
		queue.PushNamed("ERROR");
		CHECK(queue.Flush(1000).size() == 1);
	}
}

TEST_CASE("A cleared queue is silent", "[frame_sound]")
{
	FrameSoundQueue queue;
	queue.Push("Window", frame_sound_event::Hide);
	queue.Clear();
	CHECK(queue.Flush(1000).empty());
}

TEST_CASE("Sounds that do not exist do not swallow others", "[frame_sound]")
{
	FrameSoundQueue queue([](const String& name) { return name == "BUTTON_CLICK" || name == "SLOT_HOVER"; });

	// The click opened a window that has no sound of its own.
	queue.Push("Button", frame_sound_event::Click);
	queue.Push("Tooltip", frame_sound_event::Show);
	CHECK(queue.Flush(1000) == Names{ "BUTTON_CLICK" });

	queue.Push("Slot", frame_sound_event::HoverEnd);
	CHECK(queue.Flush(2000).empty());
}
