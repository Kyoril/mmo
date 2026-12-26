// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "realm_databases.h"

#include "configuration.h"
#include "mysql_database.h"

#include "log/default_log_levels.h"

namespace mmo
{
	namespace
	{
		/// Runs the work of one interface on the connection its key belongs to.
		template<class T>
		auto MakeWorker(DatabasePool<MySQLDatabase>& pool)
		{
			return [&pool](const uint64 key, std::function<void(T&)> work)
			{
				pool.Dispatch(key, [work = std::move(work)](MySQLDatabase& database) { work(database); });
			};
		}

		/// Gives the results back to the main thread.
		auto MakeSync(asio::io_service& io)
		{
			return [&io](std::function<void()> action) { io.post(std::move(action)); };
		}
	}

	std::unique_ptr<RealmDatabases> RealmDatabases::Open(const Configuration& config, const proto::Project& project, asio::io_service& io, const bool appliesMigrations)
	{
		auto pool = Pool::Create(config.mysqlPoolSize,
			[&config, &project, appliesMigrations](const std::size_t index) -> std::unique_ptr<MySQLDatabase>
			{
				auto database = std::make_unique<MySQLDatabase>(mysql::DatabaseInfo{
					config.mysqlHost,
					config.mysqlPort,
					config.mysqlUser,
					config.mysqlPassword,
					config.mysqlDatabase,
					config.mysqlUpdatePath
					}, project);

				if (!database->Connect())
				{
					return nullptr;
				}

				// Only the first connection migrates. Running the update scripts from several
				// connections at once races on the history table.
				if (appliesMigrations && index == 0 && !database->ApplyMigrations())
				{
					return nullptr;
				}

				return database;
			},
			[](MySQLDatabase& database) { database.KeepAlive(); });
		if (!pool)
		{
			ELOG("Could not load the database");
			return nullptr;
		}

		ILOG("Database ready with " << pool->Size() << " connection(s)");
		return std::unique_ptr<RealmDatabases>(new RealmDatabases(std::move(pool), io));
	}

	RealmDatabases::RealmDatabases(std::unique_ptr<Pool> pool, asio::io_service& io)
		: m_pool(std::move(pool))
		, realm(MakeWorker<IDatabase>(*m_pool), MakeSync(io))
		, guilds(MakeWorker<IGuildDatabase>(*m_pool), MakeSync(io))
		, groups(MakeWorker<IGroupDatabase>(*m_pool), MakeSync(io))
		, friends(MakeWorker<IFriendDatabase>(*m_pool), MakeSync(io))
		, motd(MakeWorker<IMOTDDatabase>(*m_pool), MakeSync(io))
		, channels(MakeWorker<IChatChannelDatabase>(*m_pool), MakeSync(io))
		, pets(MakeWorker<IPetDatabase>(*m_pool), MakeSync(io))
		, mails(MakeWorker<IMailDatabase>(*m_pool), MakeSync(io))
		, characterSaves(MakeWorker<ICharacterSaveDatabase>(*m_pool), MakeSync(io))
		, characterAdministration(MakeWorker<ICharacterAdminDatabase>(*m_pool), MakeSync(io))
		, accountDeletions(MakeWorker<IAccountDeletionDatabase>(*m_pool), MakeSync(io))
		, tutorial(MakeWorker<ITutorialDatabase>(*m_pool), MakeSync(io))
		, workers(MakeWorker<IWorkerDatabase>(*m_pool), MakeSync(io))
		, hub(MakeWorker<IHubDatabase>(*m_pool), MakeSync(io))
		, dungeons(MakeWorker<IDungeonDatabase>(*m_pool), MakeSync(io))
	{
	}

	RealmDatabases::~RealmDatabases() = default;

	MySQLDatabase& RealmDatabases::GetPrimary() const
	{
		return m_pool->Primary();
	}

	void RealmDatabases::Stop()
	{
		m_pool->Stop();
	}
}
