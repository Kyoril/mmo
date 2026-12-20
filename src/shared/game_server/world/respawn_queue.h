// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "respawn_pace.h"
#include "base/typedefs.h"

#include <optional>
#include <vector>

namespace mmo
{
	/// Remembers which creatures of a spawn point are missing and decides when each is replaced.
	/// Nothing is scheduled in advance: due times follow from the pace passed in, so a pace that changes
	/// while creatures are missing applies to them right away.
	class RespawnQueue final
	{
	public:
		/// With this many replaced corpses around, a creature is not replaced before its own corpse is
		/// gone. Keeps corpses nobody loots from piling up.
		static constexpr size_t MaxReplacedCorpses = 5;

	public:
		/// A creature of the spawn point died and left a corpse.
		void OnKilled(uint64 guid, GameTime now);

		/// A creature of the spawn point, dead or alive, left the world.
		void OnRemoved(uint64 guid, GameTime now);

		/// A creature of the spawn point is alive again, so it does not need to be replaced (any more).
		void OnRevived(uint64 guid);

		/// Restarts all delays, e.g. because respawning was switched off until now.
		void Rebase(GameTime now);

		/// Forgets everything.
		void Clear();

		/// Takes the creatures out of the queue which have to be replaced now.
		/// @param now The current time.
		/// @param baseDelay The authored respawn delay in milliseconds.
		/// @param pace The current pace.
		/// @return How many creatures have to spawn.
		[[nodiscard]] size_t TakeDue(GameTime now, GameTime baseDelay, const RespawnPace& pace);

		/// Gets when the next creature has to be replaced if the pace stays the same.
		/// @return The time, or nothing if no creature is missing or all of them wait for their corpse to go.
		[[nodiscard]] std::optional<GameTime> GetNextDue(GameTime baseDelay, const RespawnPace& pace) const;

		/// True if at least one creature is missing.
		[[nodiscard]] bool HasVacancies() const { return !m_vacancies.empty(); }

		/// Gets the creatures which have been replaced although their corpse is still around.
		[[nodiscard]] const std::vector<uint64>& GetReplacedCorpses() const { return m_replacedCorpses; }

	private:
		struct Vacancy
		{
			/// The corpse which is still around, or 0.
			uint64 corpse;

			/// When the creature died, or left the world alive.
			GameTime diedAt;

			/// When the creature left the world. Only valid without a corpse.
			GameTime removedAt;
		};

		/// Gets when a creature has to be replaced, or nothing if it has to wait for its corpse to go.
		[[nodiscard]] std::optional<GameTime> GetDue(const Vacancy& vacancy, GameTime baseDelay, const RespawnPace& pace) const;

		/// Gets whether a creature has been replaced already.
		[[nodiscard]] bool IsReplaced(uint64 guid) const;

	private:
		std::vector<Vacancy> m_vacancies;
		std::vector<uint64> m_replacedCorpses;
	};
}
