// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "character_workers.h"

namespace mmo
{
	void CharacterWorkers::Set(const uint64 character, const WorkerId worker, const CharacterStay& stay)
	{
		m_workers[character] = { worker, stay };
	}

	std::optional<WorkerId> CharacterWorkers::Find(const uint64 character) const
	{
		const auto it = m_workers.find(character);
		return it != m_workers.end() ? std::make_optional(it->second.worker) : std::nullopt;
	}

	CharacterStay CharacterWorkers::GetStay(const uint64 character) const
	{
		const auto it = m_workers.find(character);
		return it != m_workers.end() ? it->second.stay : CharacterStay();
	}

	std::vector<NodeReport::Character> CharacterWorkers::GetAll() const
	{
		std::vector<NodeReport::Character> characters;
		characters.reserve(m_workers.size());
		for (const auto& [character, owner] : m_workers)
		{
			characters.push_back({ character, owner.worker, owner.stay });
		}
		return characters;
	}

	std::vector<uint64> CharacterWorkers::GetOf(const WorkerId worker) const
	{
		std::vector<uint64> characters;
		for (const auto& [character, owner] : m_workers)
		{
			if (owner.worker == worker)
			{
				characters.push_back(character);
			}
		}
		return characters;
	}
}
