// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include <algorithm>
#include <optional>

namespace mmo
{
	/// Gap (in ui units) between the tip of the bubble's tail and the speaker's head. Also the
	/// distance bubbles keep from the edges of the screen.
	constexpr float ChatBubbleMargin = 10.0f;

	/// Vertical room reserved below the bubble body for the tail so its tip points at the speaker.
	constexpr float ChatBubbleTailHeight = 20.0f;

	/// Gap (in ui units) between the tip of the bubble's tail and the speaker's nameplate.
	constexpr float ChatBubbleNameplateGap = 4.0f;

	/// Determines the vertical position of a chat bubble above its speaker.
	/// @param anchorY Vertical position of the speaker's head, in ui units (y grows downwards).
	/// @param bubbleHeight Height of the bubble body without its tail, in ui units.
	/// @param nameplateTop Top edge of the speaker's nameplate, or nullopt if none is shown.
	/// @return The top edge of the bubble body, before it is limited to the screen.
	[[nodiscard]] inline float GetChatBubbleTop(const float anchorY, const float bubbleHeight, const std::optional<float> nameplateTop)
	{
		float tailTip = anchorY - ChatBubbleMargin;
		if (nameplateTop)
		{
			tailTip = std::min(tailTip, *nameplateTop - ChatBubbleNameplateGap);
		}

		return tailTip - ChatBubbleTailHeight - bubbleHeight;
	}
}
