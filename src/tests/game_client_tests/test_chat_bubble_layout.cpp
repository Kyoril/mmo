// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"
#include "mmo_client/ui/chat_bubble_layout.h"

using namespace mmo;

// A nameplate and a chat bubble both hang above the head of the same unit. The nameplate hugs
// the head, so the bubble has to move up when the speaker shows one - otherwise the name and the
// health bar are drawn on top of the bubble's last line.

TEST_CASE("Chat bubble sits above the speaker's head without a nameplate", "[chat_bubble_layout]")
{
	const float bubbleHeight = 100.0f;
	const float top = GetChatBubbleTop(500.0f, bubbleHeight, std::nullopt);

	CHECK(top + bubbleHeight + ChatBubbleTailHeight == Approx(500.0f - ChatBubbleMargin));
}

TEST_CASE("Chat bubble and its tail stay above the speaker's nameplate", "[chat_bubble_layout]")
{
	const float bubbleHeight = 100.0f;
	const float nameplateTop = 438.0f;
	const float top = GetChatBubbleTop(500.0f, bubbleHeight, nameplateTop);

	CHECK(top + bubbleHeight + ChatBubbleTailHeight == Approx(nameplateTop - ChatBubbleNameplateGap));
}

TEST_CASE("A nameplate never pulls the chat bubble down", "[chat_bubble_layout]")
{
	const float withoutPlate = GetChatBubbleTop(500.0f, 100.0f, std::nullopt);

	CHECK(GetChatBubbleTop(500.0f, 100.0f, 600.0f) == Approx(withoutPlate));
}
