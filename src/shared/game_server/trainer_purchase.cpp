// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "trainer_purchase.h"

#include "objects/game_player_s.h"
#include "objects/game_unit_s.h"
#include "base/utilities.h"
#include "log/default_log_levels.h"
#include "proto_data/project.h"

namespace mmo
{
	bool IsTrainerClassAllowed(const proto::TrainerEntry& trainer, const GamePlayerS& player)
	{
		if (trainer.type() != proto::TrainerEntry_TrainerType_CLASS_TRAINER)
		{
			return true;
		}

		// Note: class id 0 is a valid class (Mage), so "no class configured" must be checked via
		// has_classid() instead of comparing the id against 0.
		if (!trainer.has_classid())
		{
			return true;
		}

		return trainer.classid() == player.Get<uint32>(object_fields::Class);
	}

	TrainerPurchaseResult BuyTrainerSpell(GamePlayerS& player, GameUnitS& trainerUnit, const proto::TrainerEntry& trainer, const uint32 spellId)
	{
		if (player.HasSpell(spellId))
		{
			ELOG("Player already knows that spell!");
			return {};
		}

		// A class trainer only sells to players whose active class matches its class.
		if (!IsTrainerClassAllowed(trainer, player))
		{
			return { false, trainer_result::FailedWrongClass };
		}

		for (const auto& trainerSpellEntry : trainer.spells())
		{
			if (trainerSpellEntry.spell() != spellId)
			{
				continue;
			}

			const proto::SpellEntry* spellEntry = player.GetProject().spells.getById(spellId);
			if (!spellEntry)
			{
				ELOG("Unknown spell " << spellId << " offered by trainer id " << log_hex_digit(trainer.id()) << ", can't buy spell!");
				return {};
			}

			// Follow-up ranks of a talent spell need the talent. The client never asks for this (its
			// trainer list shows the rank locked), so no error code is sent. Checked before any money
			// is taken: a dormant rank the player already owns must not be sold twice.
			if (!player.IsTalentGateSatisfied(*spellEntry))
			{
				WLOG("Player " << log_hex_digit(player.GetGuid()) << " tried to buy spell " << spellId << " without its required talent");
				return {};
			}

			// Class trainers gate their spells by the player's CLASS level (so a fresh class
			// has to be leveled up first); other trainer types keep using the character level.
			const bool useClassLevel = trainer.type() == proto::TrainerEntry_TrainerType_CLASS_TRAINER;
			const uint32 effectiveLevel = useClassLevel ? player.GetActiveClassLevel() : player.GetLevel();
			if (effectiveLevel < trainerSpellEntry.reqlevel())
			{
				return { false, trainer_result::FailedLevelTooLow };
			}

			if (trainerSpellEntry.reqskill() != 0)
			{
				const TradeSkillData* skill = player.GetTradeSkills().Get(trainerSpellEntry.reqskill());
				if (!skill || skill->value < trainerSpellEntry.reqskillval())
				{
					return { false, trainer_result::FailedSkillTooLow };
				}
			}

			if (!player.ConsumeMoney(trainerSpellEntry.spellcost()))
			{
				return { false, trainer_result::FailedNotEnoughMoney };
			}

			player.AddSpell(spellId);

			trainerUnit.NotifyPlaySpellVisual(TrainerSpellLearnedVisualId, static_cast<uint8>(proto::CAST_SUCCEEDED));
			player.NotifyPlaySpellVisual(TrainerSpellLearnedVisualId, static_cast<uint8>(proto::IMPACT));
			return { true, std::nullopt };
		}

		return {};
	}
}
