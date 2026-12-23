// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "session_presence.h"

#include "services/directory/directory_messages.h"

namespace mmo
{
	SessionPresence::SessionPresence(MessageBus& bus, const WorkerId worker)
		: m_bus(bus)
		, m_worker(Endpoint::Worker(worker))
	{
	}

	void SessionPresence::SetCharacter(const uint64 session, const uint64 character, const String& name)
	{
		if (const auto it = m_characters.find(session); it != m_characters.end())
		{
			if (it->second == character)
			{
				return;
			}

			ClearCharacter(session);
		}

		m_characters[session] = character;
		m_bus.Send(m_worker, Endpoint::Service(ServiceId::Directory), CharacterEntered{ character, session, name });
	}

	void SessionPresence::ClearCharacter(const uint64 session)
	{
		const auto it = m_characters.find(session);
		if (it == m_characters.end())
		{
			return;
		}

		m_bus.Send(m_worker, Endpoint::Service(ServiceId::Directory), CharacterLeft{ it->second, session });
		m_characters.erase(it);
	}
}
