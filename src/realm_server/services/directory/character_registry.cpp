// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "character_registry.h"

#include <algorithm>
#include <utility>

namespace mmo
{
	CharacterRegistry::CharacterRegistry(Raise raise)
		: m_raise(std::move(raise))
	{
	}

	void CharacterRegistry::Claim(const uint64 character, const WorkerId worker, const uint64 claim, Answer answer)
	{
		std::deque<Claimant>& claims = m_claims[character];
		claims.push_back({ worker, claim, std::move(answer) });
		if (claims.size() == 1)
		{
			Grant(character);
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
			answer(std::nullopt);
		}

		if (released->isRaising)
		{
			released->isReleased = true;
		}
		else if (released == claims.begin())
		{
			RemoveFirst(character);
		}
		else
		{
			claims.erase(released);
		}
	}

	void CharacterRegistry::Grant(const uint64 character)
	{
		m_claims.at(character).front().isRaising = true;
		m_raise(character, [this, character](const std::optional<uint64> session) { OnRaised(character, session); });
	}

	void CharacterRegistry::OnRaised(const uint64 character, const std::optional<uint64> session)
	{
		Claimant& first = m_claims.at(character).front();
		first.isRaising = false;
		if (first.isReleased)
		{
			RemoveFirst(character);
			return;
		}

		// Whoever is refused still releases the claim.
		std::exchange(first.answer, nullptr)(session);
	}

	void CharacterRegistry::RemoveFirst(const uint64 character)
	{
		const auto it = m_claims.find(character);
		it->second.pop_front();
		if (it->second.empty())
		{
			m_claims.erase(it);
			return;
		}
		Grant(character);
	}
}
