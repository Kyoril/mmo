// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

namespace mmo
{
	/// What happened to a frame that may be heard. Together with the frame's "SoundSet" property this
	/// names the sound: set "Bag" and event Show play the sound catalog entry UI_BAG_SHOW.
	namespace frame_sound_event
	{
		enum Type
		{
			/// The cursor moved onto a button.
			Hover,

			/// The cursor moved off a button.
			HoverEnd,

			/// A button was clicked.
			Click,

			/// A window was opened.
			Show,

			/// A window was closed.
			Hide
		};
	}

	typedef frame_sound_event::Type FrameSoundEvent;
}
