// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "database.h"

#include "base/database_pool.h"
#include "base/non_copyable.h"

#include "asio.hpp"

#include <memory>

namespace mmo
{
	class MySQLDatabase;
	struct Configuration;

	namespace proto
	{
		class Project;
	}

	/// The connections to the realm's database, and for each part of the realm the narrow access it needs.
	class RealmDatabases final : public NonCopyable
	{
	public:
		/// Connects to the database.
		/// @param appliesMigrations Whether this process brings the database up to date. Only one may do that.
		/// @returns nullptr if that failed. The log says why.
		[[nodiscard]] static std::unique_ptr<RealmDatabases> Open(const Configuration& config, const proto::Project& project, asio::io_service& io, bool appliesMigrations);

		~RealmDatabases() override;

	public:
		/// Gets the connection for the few queries at the start and of the REST API that wait for the answer.
		[[nodiscard]] MySQLDatabase& GetPrimary() const;

		/// Finishes everything that is queued. Nothing can be queued afterwards.
		void Stop();

	private:
		using Pool = DatabasePool<MySQLDatabase>;

		RealmDatabases(std::unique_ptr<Pool> pool, asio::io_service& io);

	private:
		std::unique_ptr<Pool> m_pool;

	public:
		AsyncDatabase realm;
		AsyncGuildDatabase guilds;
		AsyncGroupDatabase groups;
		AsyncFriendDatabase friends;
		AsyncMOTDDatabase motd;
		AsyncChatChannelDatabase channels;
		AsyncPetDatabase pets;
		AsyncMailDatabase mails;
		AsyncCharacterSaveDatabase characterSaves;
		AsyncCharacterAdminDatabase characterAdministration;
		AsyncAccountDeletionDatabase accountDeletions;
		AsyncTutorialDatabase tutorial;
		AsyncWorkerDatabase workers;
		AsyncHubDatabase hub;
		AsyncDungeonDatabase dungeons;
	};
}
