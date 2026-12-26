// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.


#pragma once

#include "realm_server/database.h"

#include <map>
#include <tuple>

namespace mmo
{
	/// Keeps what is stored about dungeons. Copy the maps for the next process.
	struct MemoryDungeonDatabase final : IDungeonDatabase
	{
		std::map<std::tuple<BindingOwner, uint64, MapId>, InstanceId> bindings;
		std::map<uint64, StoredEntrance> entrances;
		uint32 writes = 0;

		std::optional<DungeonData> LoadDungeons() override
		{
			DungeonData data;
			for (const auto& [key, instance] : bindings)
			{
				data.bindings.push_back({ std::get<0>(key), std::get<1>(key), std::get<2>(key), instance });
			}
			for (const auto& [character, entrance] : entrances)
			{
				data.entrances.push_back(entrance);
			}
			return data;
		}

		void StoreDungeonBinding(const DungeonBinding& binding) override
		{
			++writes;
			bindings[{ binding.kind, binding.owner, binding.map }] = binding.instance;
		}

		void RemoveDungeonBinding(const BindingOwner kind, const uint64 owner, const MapId map) override
		{
			++writes;
			bindings.erase({ kind, owner, map });
		}

		void StoreDungeonEntrance(const StoredEntrance& entrance) override
		{
			++writes;
			entrances[entrance.character] = entrance;
		}

		void RemoveDungeonEntrance(const uint64 character) override
		{
			++writes;
			entrances.erase(character);
		}
	};

	/// Answers at once.
	struct MemoryDungeonDatabaseFixture
	{
		MemoryDungeonDatabase dungeons;
		AsyncDungeonDatabase dungeonDatabase{
			[this](uint64, const std::function<void(IDungeonDatabase&)>& work) { work(dungeons); },
			[](const std::function<void()>& result) { result(); } };
	};
}
