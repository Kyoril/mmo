// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "binary_io/reader.h"
#include "binary_io/writer.h"

#include <vector>

namespace mmo::auth
{
	/// A process of a realm that players connect to.
	struct RealmWorker
	{
		String address;
		uint16 port = 0;
		uint32 players = 0;
		uint32 maxPlayers = 0;

		bool operator==(const RealmWorker&) const = default;
	};

	/// Every worker of a realm that players can connect to.
	struct RealmWorkerList
	{
		std::vector<RealmWorker> workers;
	};

	inline io::Writer& operator<<(io::Writer& writer, const RealmWorkerList& list)
	{
		writer << io::write<uint16>(list.workers.size());
		for (const RealmWorker& worker : list.workers)
		{
			writer << io::write_dynamic_range<uint8>(worker.address) << io::write<uint16>(worker.port) << io::write<uint32>(worker.players) << io::write<uint32>(worker.maxPlayers);
		}
		return writer;
	}

	inline io::Reader& operator>>(io::Reader& reader, RealmWorkerList& list)
	{
		uint16 count = 0;
		reader >> io::read<uint16>(count);
		list.workers.clear();
		for (uint16 i = 0; reader && i < count; ++i)
		{
			RealmWorker& worker = list.workers.emplace_back();
			reader >> io::read_container<uint8>(worker.address) >> io::read<uint16>(worker.port) >> io::read<uint32>(worker.players) >> io::read<uint32>(worker.maxPlayers);
		}
		return reader;
	}
}
