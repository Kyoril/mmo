// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "account_registry.h"
#include "character_registry.h"
#include "directory_messages.h"

#include <unordered_map>

namespace mmo
{
	/// Knows which characters are online, and on which worker. Decides which session an account belongs to, and who may use a
	/// character.
	///
	/// A character can have two sessions for a moment, while a login replaces an older one. The session that
	/// entered last counts.
	class DirectoryService final : public NonCopyable
	{
	public:
		/// @param raise Raises the session number of a character in the database.
		/// @param findNode See CharacterRegistry.
		explicit DirectoryService(MessageBus& bus, CharacterRegistry::RaiseNumber raise, CharacterRegistry::FindNode findNode = nullptr);

	public:
		/// A worker is lost, and with it all its sessions.
		void RemoveWorker(WorkerId worker);

		/// Gets who has which character. It has to hear about nodes and their links.
		[[nodiscard]] CharacterRegistry& GetClaims() { return m_claims; }

	private:
		struct Session
		{
			WorkerId worker = 0;
			uint64 session = 0;
			CharacterProfile profile;
			bool isInWorld = false;
		};

		struct Character
		{
			String name;

			/// Never empty. The last one counts.
			std::vector<Session> sessions;
		};

	private:
		void OnEntered(WorkerId worker, const CharacterEntered& message);
		void OnReturned(WorkerId worker, const CharactersReturned& message);
		void AddSession(uint64 characterId, Session session, bool isReturning);
		void OnLeft(WorkerId worker, const CharacterLeft& message);
		void OnReachedWorld(WorkerId worker, const CharacterReachedWorld& message);
		void OnLeveled(WorkerId worker, const CharacterLeveled& message);
		[[nodiscard]] CharacterFound Find(const String& name) const;
		[[nodiscard]] CharacterFound Find(uint64 characterId) const;
		/// @param isReturning See CharacterOnline.
		void PublishOnline(uint64 characterId, const Character& character, bool isReturning = false);
		[[nodiscard]] static std::vector<Session>::iterator FindSession(Character& character, WorkerId worker, uint64 session);

	private:
		MessageBus& m_bus;
		AccountRegistry m_accounts;
		CharacterRegistry m_claims;
		std::unordered_map<uint64, Character> m_characters;
		std::unordered_map<String, uint64> m_byName;
	};
}
