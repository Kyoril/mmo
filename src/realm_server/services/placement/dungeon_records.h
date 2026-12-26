// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.


#pragma once

#include "dungeon_entrances.h"

#include "realm_server/database.h"

#include <functional>

namespace mmo
{
	/// Keeps in the database which dungeons are whose and where characters went in, so that neither another hub nor another start
	/// of the realm loses it.
	///
	/// Main thread only.
	class DungeonRecords final : public NonCopyable
	{
	public:
		explicit DungeonRecords(AsyncDungeonDatabase& database);

	public:
		/// Loads what was stored. Throws from the main loop if that fails: characters would end up in the middle of new instances.
		/// @param loaded Gets it, before IsLoaded is true.
		void Load(std::function<void(const DungeonData& data)> loaded);

		[[nodiscard]] bool IsLoaded() const { return m_isLoaded; }

		void StoreBinding(BindingOwner kind, uint64 owner, MapId map, const InstanceId& instance);
		void RemoveBinding(BindingOwner kind, uint64 owner, MapId map);
		void StoreEntrance(uint64 character, const DungeonEntrance& entrance);
		void RemoveEntrance(uint64 character);

	private:
		template<class... Parameters, class... Arguments>
		void Store(uint64 owner, void(IDungeonDatabase::*method)(Parameters...), Arguments&&... arguments);

	private:
		AsyncDungeonDatabase& m_database;
		bool m_isLoaded = false;
	};
}
