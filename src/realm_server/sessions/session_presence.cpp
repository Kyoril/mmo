// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "session_presence.h"

namespace mmo
{
	SessionPresence::SessionPresence(MessageBus& bus, const WorkerId worker)
		: m_bus(bus)
		, m_worker(Endpoint::Worker(worker))
	{
	}

	void SessionPresence::SetCharacter(const uint64 session, const uint64 character, const CharacterProfile& profile)
	{
		if (const auto it = m_characters.find(session); it != m_characters.end())
		{
			if (it->second.character == character)
			{
				return;
			}

			ClearCharacter(session);
		}

		m_characters[session] = { character, profile };
		m_bus.Send(m_worker, Endpoint::Service(ServiceId::Directory), CharacterEntered{ character, session, profile });
	}

	void SessionPresence::ReachWorld(const uint64 session)
	{
		if (const auto it = m_characters.find(session); it != m_characters.end())
		{
			it->second.isInWorld = true;
			m_bus.Send(m_worker, Endpoint::Service(ServiceId::Directory), CharacterReachedWorld{ it->second.character, session });
		}
	}

	void SessionPresence::SetLevel(const uint64 session, const uint8 level)
	{
		const auto it = m_characters.find(session);
		if (it == m_characters.end() || it->second.profile.level == level)
		{
			return;
		}

		it->second.profile.level = level;
		m_bus.Send(m_worker, Endpoint::Service(ServiceId::Directory), CharacterLeveled{ it->second.character, session, level });
	}

	void SessionPresence::Report() const
	{
		std::vector<CharactersReturned::Entry> characters;
		characters.reserve(m_characters.size());
		for (const auto& [session, played] : m_characters)
		{
			characters.push_back({ played.character, session, played.profile, played.isInWorld });
		}
		ForEachPart(characters, [this](std::vector<CharactersReturned::Entry> part) { m_bus.Send(m_worker, Endpoint::Service(ServiceId::Directory), CharactersReturned{ std::move(part) }); });
	}

	void SessionPresence::ClearCharacter(const uint64 session)
	{
		const auto it = m_characters.find(session);
		if (it == m_characters.end())
		{
			return;
		}

		m_bus.Send(m_worker, Endpoint::Service(ServiceId::Directory), CharacterLeft{ it->second.character, session });
		m_characters.erase(it);
	}
}
