// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "directory_messages.h"

#include <unordered_map>

namespace mmo
{
	/// Knows which characters are online, and on which worker.
	///
	/// A character can have two sessions for a moment, while a login replaces an older one. The session that
	/// entered last counts.
	class DirectoryService final : public NonCopyable
	{
	public:
		explicit DirectoryService(MessageBus& bus);

	private:
		struct Session
		{
			WorkerId worker = 0;
			uint64 session = 0;
		};

		struct Character
		{
			String name;

			/// Never empty. The last one counts.
			std::vector<Session> sessions;
		};

	private:
		void OnEntered(WorkerId worker, const CharacterEntered& message);
		void OnLeft(WorkerId worker, const CharacterLeft& message);
		[[nodiscard]] CharacterFound Find(const String& name) const;
		void PublishOnline(uint64 characterId, const Character& character);

	private:
		MessageBus& m_bus;
		std::unordered_map<uint64, Character> m_characters;
		std::unordered_map<String, uint64> m_byName;
	};
}
