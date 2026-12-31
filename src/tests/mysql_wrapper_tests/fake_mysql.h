// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

#include <cstddef>
#include <vector>

namespace mmo
{
	/// What the fake of the MySQL client in this suite does and has seen. There is one for all connections.
	struct FakeMySql
	{
		/// Every query in the order it was sent.
		std::vector<String> queries;
		/// Queries that start with one of these fail.
		std::vector<String> failingQueries;
		/// The statement of an update file that fails, counted from 0. Negative: none.
		int failingStatement = -1;

		/// How often this exact query was sent.
		[[nodiscard]] std::size_t Count(const String& query) const;
	};

	/// The state of the fake.
	FakeMySql& GetFakeMySql();
}
