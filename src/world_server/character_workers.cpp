// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "character_workers.h"

namespace mmo
{
	void CharacterWorkers::Set(const uint64 character, const WorkerId worker, const uint32 stay)
	{
		m_workers[character] = { worker, stay };
	}

	std::optional<WorkerId> CharacterWorkers::Find(const uint64 character) const
	{
		const auto it = m_workers.find(character);
		return it != m_workers.end() ? std::make_optional(it->second.worker) : std::nullopt;
	}

	uint32 CharacterWorkers::GetStay(const uint64 character) const
	{
		const auto it = m_workers.find(character);
		return it != m_workers.end() ? it->second.number : 0;
	}

	std::vector<uint64> CharacterWorkers::GetOf(const WorkerId worker) const
	{
		std::vector<uint64> characters;
		for (const auto& [character, stay] : m_workers)
		{
			if (stay.worker == worker)
			{
				characters.push_back(character);
			}
		}
		return characters;
	}
}
