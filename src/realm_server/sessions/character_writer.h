// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "database.h"

#include "base/non_copyable.h"
#include "base/timer_queue.h"
#include "binary_io/reader.h"
#include "game/game.h"

#include <functional>
#include <vector>

namespace mmo
{
	class GamePlayerS;

	namespace proto
	{
		class Project;
	}

	/// Reads what a world node saves of a character, and writes it to the database.
	class CharacterWriter final : public NonCopyable
	{
	public:
		/// Called once, later than the call that takes it.
		using Done = std::function<void(SaveResult result)>;

		/// Sees a character before it is written.
		/// @returns The classes to write instead of those of the character. Empty for its own.
		using SeeCharacter = std::function<std::vector<CharacterClassData>(uint32 map, const InstanceId& instance, uint32 timePlayed, const GamePlayerS& player)>;

		/// Sees a quest before it is written.
		using SeeQuest = std::function<void(uint32 quest, const QuestStatusData& data)>;

	public:
		explicit CharacterWriter(AsyncCharacterSaveDatabase& database, const proto::Project& project, TimerQueue& timers);

	public:
		// Each of them reads the content of a packet behind the character.
		// session: the session number the write belongs to.
		// Returns false if the content makes no sense. Nothing is written then, and done is not called.

		[[nodiscard]] bool WriteCharacter(uint64 character, uint64 session, io::Reader& content, Done done, const SeeCharacter& see = {}) const;
		[[nodiscard]] bool WriteQuest(uint64 character, uint64 session, io::Reader& content, Done done, const SeeQuest& see = {}) const;
		[[nodiscard]] bool WriteInventory(uint64 character, uint64 session, io::Reader& content, Done done) const;
		[[nodiscard]] bool WriteInventoryRemoval(uint64 character, uint64 session, io::Reader& content, Done done) const;

	private:
		/// Asks the database, and answers also if it throws.
		template <typename Method, typename... Args>
		void Request(uint64 character, Done done, Method method, Args&&... args) const;

	private:
		AsyncCharacterSaveDatabase& m_database;
		const proto::Project& m_project;
		TimerQueue& m_timers;
	};
}
