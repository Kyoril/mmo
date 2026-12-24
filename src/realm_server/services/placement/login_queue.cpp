// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "login_queue.h"

#include <algorithm>

namespace mmo
{
	uint32 LoginQueue::Join(const uint64 characterGuid, const MapId mapId)
	{
		if (const auto it = m_lines.find(mapId); it != m_lines.end())
		{
			uint32 position = 0;
			for (const Entry& entry : it->second)
			{
				++position;
				if (entry.characterGuid == characterGuid)
				{
					return position;
				}
			}
		}

		Leave(characterGuid);

		std::list<Entry>& line = m_lines[mapId];
		const auto position = static_cast<uint32>(line.size() + 1);
		line.push_back(Entry{ characterGuid, position });
		return position;
	}

	bool LoginQueue::Leave(const uint64 characterGuid)
	{
		for (auto line = m_lines.begin(); line != m_lines.end(); ++line)
		{
			const size_t removed = std::erase_if(line->second, [characterGuid](const Entry& entry)
			{
				return entry.characterGuid == characterGuid;
			});
			if (removed > 0)
			{
				if (line->second.empty())
				{
					m_lines.erase(line);
				}
				return true;
			}
		}

		return false;
	}

	std::optional<uint64> LoginQueue::Front(const MapId mapId) const
	{
		const auto it = m_lines.find(mapId);
		if (it == m_lines.end())
		{
			return std::nullopt;
		}

		return it->second.front().characterGuid;
	}

	uint32 LoginQueue::GetPosition(const uint64 characterGuid) const
	{
		for (const auto& [mapId, line] : m_lines)
		{
			uint32 position = 0;
			for (const Entry& entry : line)
			{
				++position;
				if (entry.characterGuid == characterGuid)
				{
					return position;
				}
			}
		}

		return 0;
	}

	uint32 LoginQueue::GetLength(const MapId mapId) const
	{
		const auto it = m_lines.find(mapId);
		return it != m_lines.end() ? static_cast<uint32>(it->second.size()) : 0;
	}

	std::vector<MapId> LoginQueue::GetMaps() const
	{
		std::vector<MapId> maps;
		for (const auto& [mapId, line] : m_lines)
		{
			maps.push_back(mapId);
		}
		return maps;
	}

	std::vector<std::pair<uint64, uint32>> LoginQueue::TakeChangedPositions()
	{
		std::vector<std::pair<uint64, uint32>> changed;
		for (auto& [mapId, line] : m_lines)
		{
			uint32 position = 0;
			for (Entry& entry : line)
			{
				++position;
				if (entry.reportedPosition != position)
				{
					entry.reportedPosition = position;
					changed.emplace_back(entry.characterGuid, position);
				}
			}
		}
		return changed;
	}
}
