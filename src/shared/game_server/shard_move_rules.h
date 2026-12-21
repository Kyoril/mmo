// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/clock.h"
#include "base/typedefs.h"

namespace mmo
{
	/// What a character is doing, as far as it matters for changing shards.
	struct ShardMoveState
	{
		bool alive = false;
		bool inCombat = false;
		bool trading = false;
		bool looting = false;
		bool inCutscene = false;

		/// Whether a mail with money or items of the character is on its way to the realm.
		bool mailPending = false;

		/// When the character last dealt with an npc or a mailbox, or 0.
		GameTime lastNpcInteraction = 0;

		/// Whether that npc or mailbox is still close by.
		bool npcInRange = false;
	};

	/// How long after dealing with an npc a character that stays close is considered busy.
	constexpr GameTime ShardMoveNpcPause = constants::OneSecond * 30;

	/// Decides whether a character can be sent to another shard without being torn out of something.
	/// @param state What the character is doing.
	/// @param now The current time.
	inline bool CanChangeShard(const ShardMoveState& state, const GameTime now)
	{
		if (!state.alive || state.inCombat || state.trading || state.looting || state.inCutscene || state.mailPending)
		{
			return false;
		}

		return !state.npcInRange || now >= state.lastNpcInteraction + ShardMoveNpcPause;
	}
}
