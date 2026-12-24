// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/non_copyable.h"
#include "base/typedefs.h"
#include "game/game.h"

#include <list>
#include <map>
#include <optional>
#include <utility>
#include <vector>

namespace mmo
{
	/// Characters waiting for a place on a full map: one line per map, first come, first served.
	/// Lives in memory only.
	class LoginQueue final : public NonCopyable
	{
	public:
		/// Puts a character at the end of the line of a map. A character already waiting for the same
		/// map keeps its position; one waiting for another map leaves that line.
		/// @returns The position, starting at 1.
		uint32 Join(uint64 characterGuid, MapId mapId);

		/// @returns false if the character was not waiting.
		bool Leave(uint64 characterGuid);

		/// Gets who is next on a map.
		[[nodiscard]] std::optional<uint64> Front(MapId mapId) const;

		/// Gets the position of a character, or 0 if it does not wait.
		[[nodiscard]] uint32 GetPosition(uint64 characterGuid) const;

		[[nodiscard]] uint32 GetLength(MapId mapId) const;

		/// Gets the maps somebody waits for.
		[[nodiscard]] std::vector<MapId> GetMaps() const;

		/// Gets everybody whose position changed since the last call, with the new position.
		std::vector<std::pair<uint64, uint32>> TakeChangedPositions();

	private:
		struct Entry
		{
			uint64 characterGuid;

			/// The position last handed out for this character.
			uint32 reportedPosition;
		};

	private:
		std::map<MapId, std::list<Entry>> m_lines;
	};
}
