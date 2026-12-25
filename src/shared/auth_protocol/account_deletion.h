// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

#include <vector>

namespace mmo::auth
{
	/// Names an entry in the login server's list of deleted accounts.
	struct AccountDeletionPosition
	{
		/// Grows with every entry. 0 is the beginning of the list.
		uint64 id = 0;

		/// Random per entry. Tells apart two entries with the same id, which exist after an older login database was restored.
		uint64 token = 0;

		bool operator==(const AccountDeletionPosition&) const = default;
	};

	/// An account that was deleted for good.
	struct AccountDeletion
	{
		AccountDeletionPosition position;
		uint64 accountId = 0;

		bool operator==(const AccountDeletion&) const = default;
	};

	/// The deleted accounts that follow a position.
	struct AccountDeletionBatch
	{
		/// Whether the list contains the position. If not, there are no entries.
		bool isKnown = false;
		std::vector<AccountDeletion> entries;
	};

	/// How many deleted accounts the login server sends at once.
	constexpr uint32 AccountDeletionBatchSize = 100;
}
