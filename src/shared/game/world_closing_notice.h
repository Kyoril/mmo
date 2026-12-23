// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

namespace mmo::game
{
	/// What a client is told about the shard its character is in. Values are wire values.
	namespace world_closing_notice
	{
		enum Type : uint8
		{
			/// The shard closes after the given time.
			Countdown,

			/// The switch the player asked for did not work. The countdown goes on.
			SwitchFailed,

			/// The shard stays open after all.
			StaysOpen,

			/// The named group member switches already. The countdown goes on.
			GroupSwitches,

			/// The character is somewhere else now, there is nothing left to tell.
			Ended,

			Count_
		};
	}
}
