// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "fake_mysql.h"

#include "base/signal.h"
#include "log/default_log.h"
#include "log/log_entry.h"
#include "mysql_wrapper/mysql_connection.h"
#include "mysql_wrapper/mysql_exception.h"
#include "mysql_wrapper/mysql_migrations.h"

#include <filesystem>
#include <fstream>

using namespace mmo;

namespace
{
	/// A connection to the fake, a folder for update files and everything that is logged meanwhile.
	struct Fixture
	{
		Fixture()
			: folder(std::filesystem::temp_directory_path() / "mmo_mysql_wrapper_tests")
		{
			GetFakeMySql() = {};
			std::filesystem::remove_all(folder);
			std::filesystem::create_directories(folder);
			REQUIRE(connection.Connect(mysql::DatabaseInfo{}, true));
			logged = g_DefaultLog.signal().connect([this](const LogEntry& entry) { log += entry.message + "\n"; });
		}

		~Fixture()
		{
			std::error_code error;
			std::filesystem::remove_all(folder, error);
		}

		void AddUpdate(const String& name, const String& sql) const
		{
			std::ofstream(folder / name) << sql;
		}

		bool Apply()
		{
			return mysql::ApplyMigrations(connection, folder.string());
		}

		std::filesystem::path folder;
		mysql::Connection connection;
		String log;
		scoped_connection logged;
	};
}

TEST_CASE_METHOD(Fixture, "Updates are committed together with their history entry", "[mysql][migrations]")
{
	AddUpdate("20270101_1_first.sql", "CREATE TABLE a (id INT);\nCREATE TABLE b (id INT);\n");
	AddUpdate("20270102_1_second.sql", "CREATE TABLE c (id INT);");

	CHECK(Apply());
	CHECK(GetFakeMySql().Count("COMMIT") == 2);
	CHECK(GetFakeMySql().Count("ROLLBACK") == 0);
	CHECK(GetFakeMySql().Count("CREATE TABLE c (id INT);\nINSERT INTO `history` (`id`) VALUES ('20270102_1_second');") == 1);
}

TEST_CASE_METHOD(Fixture, "An error in any statement of an update stops the start", "[mysql][migrations]")
{
	// The last one is the history entry.
	const int statement = GENERATE(0, 1, 2, 3);
	CAPTURE(statement);
	GetFakeMySql().failingStatement = statement;
	AddUpdate("20270101_1_first.sql", "CREATE TABLE a (id INT);\nCREATE TABLE b (id INT);\nCREATE TABLE c (id INT);\n");
	AddUpdate("20270102_1_second.sql", "CREATE TABLE d (id INT);\n");

	CHECK_FALSE(Apply());
	CHECK(GetFakeMySql().Count("COMMIT") == 0);
	CHECK(GetFakeMySql().Count("ROLLBACK") == 1);
	CHECK(log.find("20270101_1_first.sql") != String::npos);
	CHECK(log.find("statement failed") != String::npos);
	CHECK(log.find("20270102_1_second") == String::npos);
}

TEST_CASE_METHOD(Fixture, "An update that cannot be committed stops the start", "[mysql][migrations]")
{
	GetFakeMySql().failingQueries = { "COMMIT", "ROLLBACK" };
	AddUpdate("20270101_1_first.sql", "CREATE TABLE a (id INT);\n");

	CHECK_FALSE(Apply());
	CHECK(log.find("20270101_1_first.sql") != String::npos);
}

TEST_CASE_METHOD(Fixture, "A failing rollback is logged and does not end the process", "[mysql][transaction]")
{
	GetFakeMySql().failingQueries = { "ROLLBACK" };
	{
		mysql::Transaction transaction(connection);
	}

	CHECK(GetFakeMySql().Count("ROLLBACK") == 1);
	CHECK(log.find("query failed") != String::npos);
}
