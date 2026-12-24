// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "dungeon_places.h"
#include "group_placement.h"
#include "placement_messages.h"
#include "shard_service.h"
#include "social_relations.h"

#include "messaging/message_bus.h"

#include <functional>
#include <unordered_map>

namespace mmo
{
	/// Decides on which world node, in which shard or dungeon a character plays. Sessions reach it by messages only.
	///
	/// The rules for shards are those of ShardService. This class adds who asks, and with which session: whatever an
	/// older session says about a character is ignored.
	class PlacementService final : public NonCopyable
	{
	public:
		/// Whether every group or character has its own instance of a map.
		using IsDungeon = std::function<bool(MapId map)>;

	public:
		/// @param nodes Passes on the orders about shards. Has to outlive the service.
		/// @param now Gets the current time.
		explicit PlacementService(MessageBus& bus, const ShardLimits& limits, IShardNodeLink& nodes, IsDungeon isDungeon, std::function<GameTime()> now);

	public:
		/// Has to be called once per second.
		void Update();

		/// Gets the rules and the book of who is where. For the link to the world nodes, the REST API and ClusterReport only.
		[[nodiscard]] ShardService& GetShards() { return m_shards; }

	private:
		/// The session a character has now.
		struct Session
		{
			WorkerId worker = 0;
			uint64 id = 0;
		};

		using PlacedAnswer = std::function<void(CharacterPlaced)>;

	private:
		void OnPlace(WorkerId worker, const PlaceCharacter& request, const PlacedAnswer& answer);
		void PlaceOnMap(const PlaceCharacter& request, const PlacedAnswer& answer);
		void PlaceInDungeon(const PlaceCharacter& request, const PlacedAnswer& answer);
		void OnLeave(uint64 character, bool isConnectionLost);
		void OnResetInstances(uint64 character);
		void SendInstancesReset(MapId map, uint8 result, const std::vector<uint64>& characters);
		void SendQueueMoved(uint64 character, uint32 position);

		/// Registers who takes the orders of type T that name a session. Those of an older one are dropped.
		template<class T, class Handler>
		void HandleSession(Handler handler);

	private:
		MessageBus& m_bus;
		IsDungeon m_isDungeon;
		SocialRelations m_relations;
		ShardService m_shards;
		GroupPlacement m_groups;
		DungeonPlaces m_dungeons;

		/// When to forget the dungeons that are closed.
		GameTime m_nextCleanup = 0;
		std::function<GameTime()> m_now;

		/// Everybody who has a place, asked for one or waits in the login queue.
		std::unordered_map<uint64, Session> m_sessions;

		scoped_connection m_queuePositionChanged;
		scoped_connection m_queuePlaceReady;
	};
}
