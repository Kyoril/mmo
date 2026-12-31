// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

/**
 * @file i_player_validator_context.h
 *
 * @brief Interface for player state access in validation context.
 *
 * Defines the minimal interface required by ItemValidator to validate
 * item operations. This abstraction enables testing without full game
 * world dependencies and follows the Dependency Inversion Principle.
 */

#pragma once

#include "base/typedefs.h"

namespace mmo
{
	/**
	 * @brief Interface providing player state for item validation.
	 *
	 * This interface defines only the properties required by ItemValidator,
	 * allowing it to remain decoupled from the full GamePlayerS implementation.
	 * This enables:
	 * - Testing with lightweight mocks
	 * - Clear contract of validation dependencies
	 * - Separation of concerns between domain logic and infrastructure
	 *
	 * Implementation note: This is a pure interface with no virtual destructor
	 * by design, as it's not meant to be deleted through a pointer to this type.
	 * Implementations should provide their own lifetime management.
	 */
	class IPlayerValidatorContext
	{
	public:
		/**
		 * @brief Gets the player's current level.
		 * @return Level value (typically 1-60 or similar range).
		 */
		virtual uint32 GetLevel() const noexcept = 0;

		/**
		 * @brief Checks if the player has a specific proficiency.
		 * @param proficiencyId The ID of the proficiency to check (from proficiencies.proto).
		 * @return true if player has the proficiency, false otherwise.
		 */
		virtual bool HasProficiency(uint32 proficiencyId) const noexcept = 0;

		/**
		 * @brief Checks if the player is alive.
		 * @return true if health > 0, false otherwise.
		 */
		virtual bool IsAlive() const noexcept = 0;

		/**
		 * @brief Checks if the player is in combat.
		 * @return true if currently engaged in combat, false otherwise.
		 */
		virtual bool IsInCombat() const noexcept = 0;

		/**
		 * @brief Checks if the player can dual wield weapons.
		 * @return true if has dual wield capability, false otherwise.
		 */
		virtual bool CanDualWield() const noexcept = 0;

		/**
		 * @brief Gets the number of bank bag slots the player has purchased.
		 *
		 * Defaults to 0 so that only contexts which support bank access
		 * (players) need to override this.
		 *
		 * @return Number of usable bank bag slots (0 to player_bank_bag_slots::Count_).
		 */
		virtual uint8 GetBankBagSlotCount() const noexcept
		{
			return 0;
		}

		/**
		 * @brief Gets the number of unlocked additional bag slots of the character.
		 * @return Number of usable slots (0 to player_extra_bag_slots::Count_).
		 */
		virtual uint8 GetExtraBagSlotCount() const noexcept
		{
			return 0;
		}

		/**
		 * @brief Gets the number of unlocked realm bag slots of the account.
		 * @return Number of usable slots (0 to player_realm_bag_slots::Count_).
		 */
		virtual uint8 GetRealmBagSlotCount() const noexcept
		{
			return 0;
		}

	protected:
		// Protected non-virtual destructor to prevent deletion through interface pointer
		// while allowing derived classes to be deleted normally
		~IPlayerValidatorContext() = default;
	};
}
