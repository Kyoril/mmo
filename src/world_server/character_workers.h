// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "realm_link/character_stay.h"
#include "realm_link/node_report.h"
#include "realm_link/worker_id.h"

#include <optional>
#include <unordered_map>
#include <vector>

namespace mmo
{
	/// Knows for which worker of the realm this node simulates a character. Everything about the character goes there.
	class CharacterWorkers final
	{
	public:
		/// A worker has sent the character. It replaces an earlier one.
		void Set(uint64 character, WorkerId worker, const CharacterStay& stay);

		/// Gets the worker of a character, or nothing if it is not on this node.
		[[nodiscard]] std::optional<WorkerId> Find(uint64 character) const;

		/// Gets the stay of a character as the worker named it, or an empty one if it is not on this node.
		[[nodiscard]] CharacterStay GetStay(uint64 character) const;

		/// Whether the character is here for this worker.
		[[nodiscard]] bool Owns(WorkerId worker, uint64 character) const { return Find(character) == worker; }

		/// The character has left this node.
		void Remove(const uint64 character) { m_workers.erase(character); }

		/// Gets every character with its worker, for a new hub.
		[[nodiscard]] std::vector<NodeReport::Character> GetAll() const;

		/// Gets the characters of a worker.
		[[nodiscard]] std::vector<uint64> GetOf(WorkerId worker) const;

	private:
		struct Owner
		{
			WorkerId worker = 0;
			CharacterStay stay;
		};

		/// By character.
		std::unordered_map<uint64, Owner> m_workers;
	};
}
