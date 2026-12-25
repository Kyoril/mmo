// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "character_workers.h"

namespace mmo
{
	void CharacterWorkers::Set(const uint64 character, const WorkerId worker)
	{
		m_workers[character] = worker;
	}

	std::optional<WorkerId> CharacterWorkers::Find(const uint64 character) const
	{
		const auto it = m_workers.find(character);
		return it != m_workers.end() ? std::make_optional(it->second) : std::nullopt;
	}

	std::vector<uint64> CharacterWorkers::GetOf(const WorkerId worker) const
	{
		std::vector<uint64> characters;
		for (const auto& [character, owner] : m_workers)
		{
			if (owner == worker)
			{
				characters.push_back(character);
			}
		}
		return characters;
	}
}
