// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "character_ownership.h"

#include <utility>

namespace mmo
{
	void CharacterOwnership::Acquire(const uint64 characterGuid, const NodeId node)
	{
		m_owners.insert_or_assign(characterGuid, node);
	}

	void CharacterOwnership::Release(const uint64 characterGuid, const NodeId node)
	{
		const auto it = m_owners.find(characterGuid);
		if (it == m_owners.end() || it->second != node)
		{
			return;
		}

		m_owners.erase(it);
		NotifyReleased(characterGuid);
	}

	void CharacterOwnership::ReleaseNode(const NodeId node)
	{
		std::vector<uint64> released;
		for (const auto& [characterGuid, owner] : m_owners)
		{
			if (owner == node)
			{
				released.push_back(characterGuid);
			}
		}

		for (const uint64 characterGuid : released)
		{
			Release(characterGuid, node);
		}
	}

	void CharacterOwnership::WhenReleased(const uint64 characterGuid, std::function<void()> released)
	{
		if (!m_owners.contains(characterGuid))
		{
			released();
			return;
		}

		m_waiting[characterGuid].push_back(std::move(released));
	}

	std::optional<NodeId> CharacterOwnership::GetOwner(const uint64 characterGuid) const
	{
		const auto it = m_owners.find(characterGuid);
		if (it == m_owners.end())
		{
			return std::nullopt;
		}

		return it->second;
	}

	void CharacterOwnership::NotifyReleased(const uint64 characterGuid)
	{
		const auto it = m_waiting.find(characterGuid);
		if (it == m_waiting.end())
		{
			return;
		}

		// Moved out first: a callback may take the character over and somebody else may wait again.
		const std::vector<std::function<void()>> callbacks = std::move(it->second);
		m_waiting.erase(it);
		for (const auto& callback : callbacks)
		{
			callback();
		}
	}
}
