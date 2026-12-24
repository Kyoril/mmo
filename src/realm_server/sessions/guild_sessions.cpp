// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "guild_sessions.h"

#include <memory>

namespace mmo
{
	void GuildSessions::Begin(const uint64 session, const uint64 character)
	{
		Remove(session);
		m_sessions[session].character = character;
	}

	void GuildSessions::SetGuild(const uint64 session, const uint64 character, const uint64 guild)
	{
		const auto it = m_sessions.find(session);
		if (it == m_sessions.end() || it->second.character != character)
		{
			return;
		}

		if (it->second.guild != guild)
		{
			LeaveGuild(session, it->second);
			it->second.guild = guild;
			if (guild != 0)
			{
				m_guilds[guild].sessions.insert(session);
			}
		}
	}

	void GuildSessions::Remove(const uint64 session)
	{
		const auto it = m_sessions.find(session);
		if (it == m_sessions.end())
		{
			return;
		}

		LeaveGuild(session, it->second);
		m_sessions.erase(it);
	}

	void GuildSessions::SetWorkers(const uint64 guild, std::vector<WorkerId> workers)
	{
		if (const auto it = m_guilds.find(guild); it != m_guilds.end())
		{
			it->second.workers = std::move(workers);
		}
	}

	std::optional<uint64> GuildSessions::GetGuild(const uint64 session) const
	{
		const auto it = m_sessions.find(session);
		return it != m_sessions.end() ? it->second.guild : std::nullopt;
	}

	std::set<uint64> GuildSessions::GetMembers(const uint64 guild) const
	{
		std::set<uint64> members;
		if (const auto it = m_guilds.find(guild); it != m_guilds.end())
		{
			for (const uint64 session : it->second.sessions)
			{
				members.insert(m_sessions.at(session).character);
			}
		}
		return members;
	}

	std::vector<WorkerId> GuildSessions::GetWorkers(const uint64 guild) const
	{
		const auto it = m_guilds.find(guild);
		return it != m_guilds.end() ? it->second.workers : std::vector<WorkerId>();
	}

	void GuildSessions::LeaveGuild(const uint64 session, const Session& entry)
	{
		const auto it = m_guilds.find(entry.guild.value_or(0));
		if (it == m_guilds.end())
		{
			return;
		}

		it->second.sessions.erase(session);
		if (it->second.sessions.empty())
		{
			m_guilds.erase(it);
		}
	}

	void GatherGuildPositions(MessageBus& bus, const Endpoint worker, const std::vector<WorkerId>& workers, const FindGuildPositions& request, std::function<void(std::vector<GuildPosition>)> completed)
	{
		if (workers.empty())
		{
			completed({});
			return;
		}

		struct Gathering
		{
			size_t missing = 0;
			std::vector<GuildPosition> positions;
			std::function<void(std::vector<GuildPosition>)> completed;
		};

		const auto gathering = std::make_shared<Gathering>();
		gathering->missing = workers.size();
		gathering->completed = std::move(completed);
		for (const WorkerId other : workers)
		{
			bus.Request(worker, Endpoint::Worker(other), request, [gathering](const std::optional<GuildPositions>& answer)
			{
				if (answer)
				{
					gathering->positions.insert(gathering->positions.end(), answer->positions.begin(), answer->positions.end());
				}

				if (--gathering->missing == 0)
				{
					gathering->completed(std::move(gathering->positions));
				}
			});
		}
	}
}
