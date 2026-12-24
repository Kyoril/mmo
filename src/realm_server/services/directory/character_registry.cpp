// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "character_registry.h"

#include <algorithm>
#include <utility>

namespace mmo
{
	void CharacterRegistry::Claim(const uint64 character, const WorkerId worker, const uint64 claim, Answer answer)
	{
		std::deque<Claimant>& claims = m_claims[character];
		claims.push_back({ worker, claim, std::move(answer) });
		if (claims.size() == 1)
		{
			std::exchange(claims.front().answer, nullptr)(true);
		}
	}

	void CharacterRegistry::Release(const uint64 character, const WorkerId worker, const uint64 claim)
	{
		const auto it = m_claims.find(character);
		if (it == m_claims.end())
		{
			return;
		}

		std::deque<Claimant>& claims = it->second;
		const auto released = std::ranges::find_if(claims, [&](const Claimant& claimant) { return claimant.worker == worker && claimant.claim == claim; });
		if (released == claims.end())
		{
			return;
		}

		if (const Answer answer = std::exchange(released->answer, nullptr))
		{
			answer(false);
		}

		claims.erase(released);
		if (claims.empty())
		{
			m_claims.erase(it);
		}
		else if (const Answer answer = std::exchange(claims.front().answer, nullptr))
		{
			answer(true);
		}
	}
}
