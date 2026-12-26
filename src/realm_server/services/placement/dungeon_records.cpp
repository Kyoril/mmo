// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.


#include "dungeon_records.h"

#include "log/default_log_levels.h"

#include <stdexcept>
#include <utility>

namespace mmo
{
	DungeonRecords::DungeonRecords(AsyncDungeonDatabase& database)
		: m_database(database)
	{
	}

	void DungeonRecords::Load(std::function<void(const DungeonData& data)> loaded)
	{
		const auto done = [this, loaded = std::move(loaded)](const std::optional<DungeonData>& data)
		{
			if (!data)
			{
				ELOG("Failed to load which dungeons are whose!");
				throw std::runtime_error("Failed to load the dungeons!");
			}
			loaded(*data);
			m_isLoaded = true;
		};
		m_database.asyncRequestKeyedOrFail(database_key::Global, done, [done]() { done(std::nullopt); }, &IDungeonDatabase::LoadDungeons);
	}

	void DungeonRecords::StoreBinding(const BindingOwner kind, const uint64 owner, const MapId map, const InstanceId& instance)
	{
		Store(owner, &IDungeonDatabase::StoreDungeonBinding, DungeonBinding{ kind, owner, map, instance });
	}

	void DungeonRecords::RemoveBinding(const BindingOwner kind, const uint64 owner, const MapId map)
	{
		Store(owner, &IDungeonDatabase::RemoveDungeonBinding, kind, owner, map);
	}

	void DungeonRecords::StoreEntrance(const uint64 character, const DungeonEntrance& entrance)
	{
		Store(character, &IDungeonDatabase::StoreDungeonEntrance, StoredEntrance{ character, entrance.mapId, entrance.position, entrance.facing, entrance.instance });
	}

	void DungeonRecords::RemoveEntrance(const uint64 character)
	{
		Store(character, &IDungeonDatabase::RemoveDungeonEntrance, character);
	}

	template<class... Parameters, class... Arguments>
	void DungeonRecords::Store(const uint64 owner, void(IDungeonDatabase::*method)(Parameters...), Arguments&&... arguments)
	{
		m_database.asyncRequestKeyed(owner, [owner](const bool success)
		{
			if (!success)
			{
				ELOG("Could not store the dungeons of " << owner << ": the next hub will not know them");
			}
		}, method, std::forward<Arguments>(arguments)...);
	}
}
