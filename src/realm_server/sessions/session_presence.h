// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "messaging/message_bus.h"
#include "services/directory/directory_messages.h"

#include <unordered_map>

namespace mmo
{
	/// Numbers the sessions of a worker and tells the directory which characters they play.
	class SessionPresence final : public NonCopyable
	{
	public:
		/// @param worker The worker that has the sessions.
		explicit SessionPresence(MessageBus& bus, WorkerId worker);

	public:
		/// Gets the number of a new session. It is never 0 and never used again.
		[[nodiscard]] uint64 AddSession() { return m_nextSession++; }

		/// The session plays this character now, instead of any other.
		void SetCharacter(uint64 session, uint64 character, const CharacterProfile& profile);

		/// The character of the session entered the world.
		void ReachWorld(uint64 session);

		/// The character of the session has this level now.
		void SetLevel(uint64 session, uint8 level);

		/// The session plays no character now.
		void ClearCharacter(uint64 session);

		/// The session is over.
		void RemoveSession(const uint64 session) { ClearCharacter(session); }

	private:
		struct PlayedCharacter
		{
			uint64 character = 0;
			uint8 level = 0;
		};

	private:
		MessageBus& m_bus;
		Endpoint m_worker;
		uint64 m_nextSession = 1;

		/// What the directory knows, by session.
		std::unordered_map<uint64, PlayedCharacter> m_characters;
	};
}
