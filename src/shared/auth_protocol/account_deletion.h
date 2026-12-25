// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "binary_io/reader.h"
#include "binary_io/writer.h"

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
		/// The position that was asked for.
		AccountDeletionPosition after;

		/// Whether the list contains the position. If not, there are no entries.
		bool isKnown = false;
		std::vector<AccountDeletion> entries;
	};

	/// How many deleted accounts the login server sends at once.
	constexpr uint32 AccountDeletionBatchSize = 100;

	inline io::Writer& operator<<(io::Writer& writer, const AccountDeletionPosition& position)
	{
		return writer << io::write<uint64>(position.id) << io::write<uint64>(position.token);
	}

	inline io::Reader& operator>>(io::Reader& reader, AccountDeletionPosition& position)
	{
		return reader >> io::read<uint64>(position.id) >> io::read<uint64>(position.token);
	}

	inline io::Writer& operator<<(io::Writer& writer, const AccountDeletionBatch& batch)
	{
		writer << batch.after << io::write<uint8>(batch.isKnown) << io::write<uint16>(batch.entries.size());
		for (const AccountDeletion& entry : batch.entries)
		{
			writer << entry.position << io::write<uint64>(entry.accountId);
		}
		return writer;
	}

	inline io::Reader& operator>>(io::Reader& reader, AccountDeletionBatch& batch)
	{
		uint8 isKnown = 0;
		uint16 count = 0;
		reader >> batch.after >> io::read<uint8>(isKnown) >> io::read<uint16>(count);
		batch.isKnown = isKnown != 0;
		batch.entries.clear();
		for (uint16 i = 0; reader && i < count; ++i)
		{
			AccountDeletion& entry = batch.entries.emplace_back();
			reader >> entry.position >> io::read<uint64>(entry.accountId);
		}
		return reader;
	}
}
