// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "kept_characters.h"

#include <algorithm>

namespace mmo
{
	void KeptCharacters::OnLinked(const NodeId node, const WorkerId worker, const uint64 link)
	{
		// If it is new here, the ones before are reported.
		m_open[worker].try_emplace(node, Links{ 0, link - 1 }).first->second.current = link;
	}

	void KeptCharacters::OnReport(const NodeId node, const WorkerId worker, const uint64 link, const std::vector<std::pair<uint64, CharacterStay>>& characters)
	{
		for (const auto& [character, stay] : characters)
		{
			m_kept[character].insert({ stay, node });
		}

		const auto open = m_open.find(worker);
		if (open == m_open.end())
		{
			return;
		}
		if (const auto links = open->second.find(node); links != open->second.end())
		{
			links->second.reported = std::max(links->second.reported, link);
			if (links->second.reported >= links->second.current)
			{
				open->second.erase(links);
			}
		}
		if (open->second.empty())
		{
			m_open.erase(open);
		}
	}

	void KeptCharacters::OnNodeLost(const NodeId node)
	{
		std::erase_if(m_open, [node](auto& entry)
		{
			entry.second.erase(node);
			return entry.second.empty();
		});
		std::erase_if(m_kept, [node](auto& entry)
		{
			std::erase_if(entry.second, [node](const NodeStay& kept) { return kept.node == node; });
			return entry.second.empty();
		});
	}

	bool KeptCharacters::IsSettled(const WorkerId worker, const NodeId node, const uint64 link) const
	{
		const auto open = m_open.find(worker);
		if (open == m_open.end())
		{
			return true;
		}
		const auto links = open->second.find(node);
		return links == open->second.end() || links->second.reported >= link;
	}

	bool KeptCharacters::IsSettled(const WorkerId worker) const
	{
		return !m_open.contains(worker);
	}

	std::optional<NodeStay> KeptCharacters::GetNext(const uint64 character) const
	{
		const auto it = m_kept.find(character);
		return it != m_kept.end() ? std::optional(*it->second.begin()) : std::nullopt;
	}

	void KeptCharacters::Remove(const uint64 character, const NodeStay& kept)
	{
		const auto it = m_kept.find(character);
		if (it == m_kept.end())
		{
			return;
		}

		it->second.erase(kept);
		if (it->second.empty())
		{
			m_kept.erase(it);
		}
	}

	std::vector<NodeStay> KeptCharacters::Get(const uint64 character) const
	{
		const auto it = m_kept.find(character);
		return it != m_kept.end() ? std::vector<NodeStay>(it->second.begin(), it->second.end()) : std::vector<NodeStay>();
	}
}
