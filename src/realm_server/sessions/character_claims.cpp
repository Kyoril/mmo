// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "character_claims.h"

#include "services/directory/directory_messages.h"

#include "base/utilities.h"
#include "log/default_log_levels.h"

#include <iterator>
#include <utility>

namespace mmo
{
	CharacterClaims::CharacterClaims(MessageBus& bus, const WorkerId worker)
		: m_bus(bus)
		, m_worker(Endpoint::Worker(worker))
	{
	}

	void CharacterClaims::Claim(const uint64 character, Completed completed)
	{
		const uint64 claim = m_nextClaim++;
		m_bus.Request(m_worker, Endpoint::Service(ServiceId::Directory), ClaimCharacter{ character, claim },
			[this, character, claim, completed = std::move(completed)](const std::optional<CharacterClaimed>& answer)
			{
				if (!answer || !answer->isGranted)
				{
					// The directory may grant it later, and nobody would use it.
					Release(character, claim);
					completed(std::nullopt);
					return;
				}

				m_held.insert_or_assign(character, Held{ claim });
				completed(claim);
			}, WaitLimit);
	}

	void CharacterClaims::EndUse(const uint64 character, const uint64 claim)
	{
		if (const auto it = m_held.find(character); it != m_held.end() && it->second.claim == claim)
		{
			it->second.isUsed = false;
			GiveBackUnneeded(it);
		}
	}

	void CharacterClaims::SetNode(const uint64 character, const NodeId node)
	{
		const auto it = m_held.find(character);
		if (it == m_held.end())
		{
			ELOG("Character " << log_hex_digit(character) << " is sent to a world node without having been claimed");
			return;
		}

		it->second.node = node;
	}

	bool CharacterClaims::RemoveNode(const uint64 character, const NodeId node)
	{
		const auto it = m_held.find(character);
		if (it == m_held.end() || it->second.node != node)
		{
			return false;
		}

		it->second.node.reset();
		GiveBackUnneeded(it);
		return true;
	}

	void CharacterClaims::RemoveNode(const NodeId node)
	{
		for (auto it = m_held.begin(); it != m_held.end();)
		{
			if (it->second.node == node)
			{
				it->second.node.reset();
				it = GiveBackUnneeded(it);
			}
			else
			{
				++it;
			}
		}
	}

	std::optional<NodeId> CharacterClaims::GetNode(const uint64 character) const
	{
		const auto it = m_held.find(character);
		return it != m_held.end() ? it->second.node : std::nullopt;
	}

	CharacterClaims::HeldCharacters::iterator CharacterClaims::GiveBackUnneeded(const HeldCharacters::iterator held)
	{
		if (held->second.isUsed || held->second.node)
		{
			return std::next(held);
		}

		Release(held->first, held->second.claim);
		return m_held.erase(held);
	}

	void CharacterClaims::Release(const uint64 character, const uint64 claim)
	{
		m_bus.Send(m_worker, Endpoint::Service(ServiceId::Directory), ReleaseCharacter{ character, claim });
	}
}
