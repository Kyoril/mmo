// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "load_schedule.h"

namespace mmo
{
	const char* GetName(const LoadAction action)
	{
		switch (action)
		{
		case LoadAction::Save: return "save";
		case LoadAction::GroupUpdate: return "group-update";
		case LoadAction::Whisper: return "whisper";
		case LoadAction::GroupChat: return "group-chat";
		case LoadAction::ChannelChat: return "channel-chat";
		case LoadAction::MapChange: return "map-change";
		case LoadAction::Relog: return "relog";
		default: return "unknown";
		}
	}

	LoadSchedule::LoadSchedule(const LoadProfile& profile, const uint32 clients, const uint32 seed)
		: m_profile(profile)
		, m_random(seed)
		, m_generations(clients, 0)
	{
	}

	void LoadSchedule::Start(const uint32 client, const GameTime now)
	{
		const uint32 generation = ++m_generations.at(client);
		for (size_t i = 0; i < m_profile.intervals.size(); ++i)
		{
			const GameTime interval = m_profile.intervals[i];
			if (interval == 0)
			{
				continue;
			}

			const GameTime offset = std::uniform_int_distribution<GameTime>(1, interval)(m_random);
			m_entries.push({ now + offset, client, generation, static_cast<LoadAction>(i) });
		}
	}

	void LoadSchedule::Stop(const uint32 client)
	{
		++m_generations.at(client);
	}

	std::vector<LoadSchedule::Due> LoadSchedule::TakeDue(const GameTime now)
	{
		std::vector<Due> due;
		while (!m_entries.empty() && m_entries.top().time <= now)
		{
			Entry entry = m_entries.top();
			m_entries.pop();
			if (entry.generation != m_generations[entry.client])
			{
				continue;
			}

			due.push_back({ entry.client, entry.action, entry.time });

			const GameTime interval = m_profile[entry.action];
			entry.time += ((now - entry.time) / interval + 1) * interval;
			m_entries.push(entry);
		}
		return due;
	}
}
