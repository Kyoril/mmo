// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "game/vendor.h"

#include <optional>

namespace mmo
{
	class GamePlayerS;
	class GameUnitS;

	namespace proto
	{
		class TrainerEntry;
	}

	/// Id of the spell visualization "Trainer - Spell Learned". Its CAST_SUCCEEDED event holds the kits of the
	/// trainer, its IMPACT event the ones of the student.
	constexpr uint32 TrainerSpellLearnedVisualId = 198;

	/// Outcome of an attempt to buy a spell from a trainer.
	struct TrainerPurchaseResult
	{
		/// Whether the spell was paid for and learned.
		bool learned = false;

		/// Why the purchase was refused. Empty as well for refusals the client is not told about, because its
		/// trainer window never offers them (spell already known, not sold here, talent missing).
		std::optional<trainer_result::Type> error;
	};

	/// Whether a trainer teaches the player's active class. Class trainers with a configured class id only serve
	/// that class; all other trainers serve everyone.
	/// @param trainer The trainer data.
	/// @param player The player who wants to learn.
	[[nodiscard]] bool IsTrainerClassAllowed(const proto::TrainerEntry& trainer, const GamePlayerS& player);

	/// Buys a spell from a trainer: checks the requirements, takes the money, teaches the spell and shows
	/// everyone in sight how it is taught. Whether the player can interact with the trainer is up to the caller.
	/// @param player The player who buys the spell.
	/// @param trainerUnit The trainer in the world.
	/// @param trainer The data of the trainer, with the spells on offer.
	/// @param spellId Id of the spell to buy.
	/// @returns Whether the spell was learned and, if not, the error to report.
	TrainerPurchaseResult BuyTrainerSpell(GamePlayerS& player, GameUnitS& trainerUnit, const proto::TrainerEntry& trainer, uint32 spellId);
}
