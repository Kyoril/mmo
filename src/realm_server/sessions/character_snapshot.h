// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

namespace mmo
{
	struct CharacterData;
	class GamePlayerS;
}

namespace mmo
{
	/// Copies the state a world node reported for a character into the realm's cached copy, which
	/// is what the next world node receives on a map transfer.
	///
	/// Not covered, because each has its own path: map and instance, the active class together with
	/// its action bar, the game master flag, quests and the guild.
	/// @param data The cached copy to update.
	/// @param character The character as reported by the world node.
	/// @param timePlayed Total played time in seconds, the running session included.
	void ApplyCharacterSnapshot(CharacterData& data, const GamePlayerS& character, uint32 timePlayed);
}
