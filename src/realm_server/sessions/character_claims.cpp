// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "character_claims.h"

#include "services/directory/directory_messages.h"

#include "base/utilities.h"
#include "log/default_log_levels.h"

#include <iterator>
#include <utility>

namespace mmo
{
	CharacterClaims::CharacterClaims(MessageBus& bus, AfterWrites afterWrites, StoreNode storeNode)
		: m_bus(bus)
		, m_afterWrites(std::move(afterWrites))
		, m_storeNode(std::move(storeNode))
	{
	}

	void CharacterClaims::Report() const
	{
		std::vector<ClaimsReturned::Entry> claims;
		claims.reserve(m_held.size() + m_writing.size());
		for (const auto& [character, held] : m_held)
		{
			claims.push_back({ character, held.claim, held.session });
		}
		for (const auto& [claim, entry] : m_writing)
		{
			claims.push_back(entry);
		}
		ForEachPart(claims, [this](std::vector<ClaimsReturned::Entry> part) { m_bus.Send(m_bus.GetWorker(), Endpoint::Service(ServiceId::Directory), ClaimsReturned{ std::move(part) }); });
	}

	void CharacterClaims::Claim(const uint64 character, Completed completed)
	{
		const uint64 claim = m_nextClaim++;
		++m_asked;
		m_bus.Request(m_bus.GetWorker(), Endpoint::Service(ServiceId::Directory), ClaimCharacter{ character, claim },
			[this, character, claim, completed = std::move(completed)](const std::optional<CharacterClaimed>& answer)
			{
				--m_asked;
				if (!answer || !answer->isGranted)
				{
					// The directory may grant it later, and nobody would use it.
					Release(character, claim);
					completed(std::nullopt);
					return;
				}

				m_held.insert_or_assign(character, Held{ claim, answer->session });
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

	CharacterStay CharacterClaims::SetNode(const uint64 character, const NodeId node)
	{
		const auto it = m_held.find(character);
		if (it == m_held.end())
		{
			ELOG("Character " << log_hex_digit(character) << " is sent to a world node without having been claimed");
			return {};
		}

		// What the one before may keep is older than what the character starts with now.
		it->second.keeper = 0;
		it->second.node = node;
		m_storeNode(character, it->second.session, node);
		return { it->second.session, ++it->second.stays };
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

	void CharacterClaims::OnNodeLost(const NodeId node, const uint64 link)
	{
		for (auto it = m_held.begin(); it != m_held.end();)
		{
			if (it->second.node == node)
			{
				it->second.node.reset();
				it->second.keeper = node;
				it->second.link = link;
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

	std::optional<uint64> CharacterClaims::GetSession(const uint64 character) const
	{
		const auto it = m_held.find(character);
		return it != m_held.end() ? std::optional(it->second.session) : std::nullopt;
	}

	CharacterClaims::HeldCharacters::iterator CharacterClaims::GiveBackUnneeded(const HeldCharacters::iterator held)
	{
		if (held->second.isUsed || held->second.node)
		{
			return std::next(held);
		}

		// The next owner may be another worker, which would read the old data.
		if (held->second.stays > 0 && held->second.keeper == 0)
		{
			m_storeNode(held->first, held->second.session, 0);
		}
		m_writing.emplace(held->second.claim, ClaimsReturned::Entry{ held->first, held->second.claim, held->second.session });
		m_afterWrites(held->first, [this, character = held->first, claim = held->second.claim, keeper = held->second.keeper, link = held->second.link]()
		{
			m_writing.erase(claim);
			Release(character, claim, keeper, link);
		});
		return m_held.erase(held);
	}

	void CharacterClaims::Release(const uint64 character, const uint64 claim, const NodeId keeper, const uint64 link)
	{
		m_bus.Send(m_bus.GetWorker(), Endpoint::Service(ServiceId::Directory), ReleaseCharacter{ character, claim, keeper, link });
	}
}
