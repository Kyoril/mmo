// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "messaging/message_bus.h"
#include "services/directory/directory_messages.h"

#include <map>

namespace mmo
{
	/// Tells the directory which characters the sessions of a worker play. A session is the number of its claim on the
	/// character, see CharacterClaims: every login has its own.
	class SessionPresence final : public NonCopyable
	{
	public:
		/// @param worker The worker that has the sessions.
		explicit SessionPresence(MessageBus& bus, WorkerId worker);

	public:
		/// The session plays this character now, instead of any other.
		void SetCharacter(uint64 session, uint64 character, const CharacterProfile& profile);

		/// The character of the session entered the world.
		void ReachWorld(uint64 session);

		/// The character of the session has this level now.
		void SetLevel(uint64 session, uint8 level);

		/// Tells a hub that has taken this worker over which characters are played.
		void Report() const;

		/// The session plays no character now, or is over.
		void ClearCharacter(uint64 session);

	private:
		struct PlayedCharacter
		{
			uint64 character = 0;
			CharacterProfile profile;
			bool isInWorld = false;
		};

	private:
		MessageBus& m_bus;
		Endpoint m_worker;

		/// What the directory knows, by session.
		std::map<uint64, PlayedCharacter> m_characters;
	};
}
