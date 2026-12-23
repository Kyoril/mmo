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

		/// Whether the realm has not answered yet what the character took out of a mail.
		bool mailAnswerPending = false;

		/// Whether the character casts or channels a spell.
		bool casting = false;

		/// Whether the character jumps, falls or glides.
		bool airborne = false;

		/// Whether the server moves the character (charge, fear, knock back).
		bool movedByServer = false;

		/// Whether a creature follows the character.
		bool escorting = false;

		/// Whether the realm has not answered yet whether it created a pet the character tamed.
		bool petPending = false;

		/// Whether the character has a temporary pet that only lives for a limited time.
		bool hasTimedSummon = false;

		/// When the character last dealt with an npc or a mailbox, or 0.
		GameTime lastNpcInteraction = 0;

		/// Whether that npc or mailbox is still close by.
		bool npcInRange = false;
	};

	/// How long after dealing with an npc a character that stays close is considered busy.
	constexpr GameTime ShardMoveNpcPause = constants::OneSecond * 30;

	/// Decides whether a character can be sent to another shard with a loading screen without being
	/// torn out of something.
	/// @param state What the character is doing.
	/// @param now The current time.
	inline bool CanChangeShard(const ShardMoveState& state, const GameTime now)
	{
		if (!state.alive || state.inCombat || state.trading || state.looting || state.inCutscene ||
			state.mailPending || state.mailAnswerPending)
		{
			return false;
		}

		return !state.npcInRange || now >= state.lastNpcInteraction + ShardMoveNpcPause;
	}

	/// Decides whether a character can change shards without a loading screen, where the player must
	/// not notice anything. A loading screen would end more of what a character does.
	/// @copydetails CanChangeShard
	inline bool CanChangeShardSeamlessly(const ShardMoveState& state, const GameTime now)
	{
		return CanChangeShard(state, now) && !state.casting && !state.airborne && !state.movedByServer &&
			!state.escorting && !state.petPending && !state.hasTimedSummon;
	}

	/// What to do with a character whose shard has closed.
	enum class ForcedMove : uint8
	{
		Wait,

		/// Interrupt it and send it on.
		Go,

		/// It has been in the air for too long. A loading screen gets it out.
		ShowLoadingScreen
	};

	/// How long a character may take to land before a loading screen moves it.
	constexpr GameTime ForcedMoveLandingTime = constants::OneSecond * 30;

	/// Whether something of the character is on its way to the realm or back and would get lost.
	inline bool MustStayInShard(const ShardMoveState& state)
	{
		return state.mailPending || state.mailAnswerPending || state.petPending;
	}

	/// Decides how a character leaves a shard that has closed.
	/// @param state What the character is doing.
	/// @param waited How long it was supposed to go already.
	inline ForcedMove DecideForcedMove(const ShardMoveState& state, const GameTime waited)
	{
		if (MustStayInShard(state))
		{
			return ForcedMove::Wait;
		}
		if (state.airborne || state.movedByServer)
		{
			return waited < ForcedMoveLandingTime ? ForcedMove::Wait : ForcedMove::ShowLoadingScreen;
		}
		return ForcedMove::Go;
	}
}
