// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "fake_mysql.h"

#include "mysql_wrapper/include_mysql.h"

#include <algorithm>

namespace mmo
{
	std::size_t FakeMySql::Count(const String& query) const
	{
		return static_cast<std::size_t>(std::ranges::count(queries, query));
	}

	FakeMySql& GetFakeMySql()
	{
		static FakeMySql fake;
		return fake;
	}
}

namespace
{
	const char* s_error = "";
	/// Statements of the last query that have not run yet.
	int s_statementsLeft = 0;
	int s_currentStatement = 0;
	bool s_hasRows = false;
	/// Only update files bring their history entry along.
	bool s_isUpdate = false;
	/// Stands for a result without rows. Nobody looks inside.
	char s_result = 0;

	/// Runs the current statement. After an error the server skips the rest.
	bool RunStatement()
	{
		const bool failed = s_isUpdate && s_currentStatement == mmo::GetFakeMySql().failingStatement;
		s_error = failed ? "statement failed" : "";
		s_statementsLeft = failed ? 0 : s_statementsLeft - 1;
		return !failed;
	}
}

extern "C"
{
	MYSQL* STDCALL mysql_init(MYSQL* mysql) { return mysql; }
	void STDCALL mysql_close(MYSQL*) {}
	int STDCALL mysql_options(MYSQL*, enum mysql_option, const void*) { return 0; }
	int STDCALL mysql_ping(MYSQL*) { return 0; }
	unsigned int STDCALL mysql_errno(MYSQL*) { return *s_error ? 1146 : 0; }
	const char* STDCALL mysql_error(MYSQL*) { return s_error; }
	void STDCALL mysql_free_result(MYSQL_RES*) {}
	MYSQL_ROW STDCALL mysql_fetch_row(MYSQL_RES*) { return nullptr; }
	unsigned int STDCALL mysql_num_fields(MYSQL_RES*) { return 1; }

	MYSQL* STDCALL mysql_real_connect(MYSQL* mysql, const char*, const char*, const char*, const char*, unsigned int, const char*, unsigned long)
	{
		return mysql;
	}

	unsigned long STDCALL mysql_real_escape_string(MYSQL*, char* to, const char* from, unsigned long length)
	{
		std::copy_n(from, length, to);
		return length;
	}

	int STDCALL mysql_real_query(MYSQL*, const char* text, unsigned long length)
	{
		auto& fake = mmo::GetFakeMySql();
		const mmo::String query(text, length);
		fake.queries.push_back(query);

		s_currentStatement = 0;
		s_statementsLeft = static_cast<int>(std::ranges::count(query, ';'));
		s_hasRows = query.starts_with("SELECT");
		s_isUpdate = query.find("INSERT INTO `history`") != mmo::String::npos;
		if (std::ranges::any_of(fake.failingQueries, [&query](const mmo::String& start) { return query.starts_with(start); }))
		{
			s_error = "query failed";
			return 1;
		}
		return RunStatement() ? 0 : 1;
	}

	MYSQL_RES* STDCALL mysql_store_result(MYSQL*)
	{
		return s_hasRows ? reinterpret_cast<MYSQL_RES*>(&s_result) : nullptr;
	}

	int STDCALL mysql_next_result(MYSQL*)
	{
		if (s_statementsLeft <= 0)
		{
			return -1;
		}

		++s_currentStatement;
		return RunStatement() ? 0 : 1;
	}
}
