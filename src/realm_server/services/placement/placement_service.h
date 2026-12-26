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
	class PlacementService final : public NonCopyable, ICharacterMover
	{
	public:
		/// Whether every group or character has its own instance of a map.
		using IsDungeon = std::function<bool(MapId map)>;

	public:
		/// @param nodes Passes on the orders about shards. Has to outlive the service.
		/// @param now Gets the current time.
		explicit PlacementService(MessageBus& bus, AsyncDungeonDatabase& database, const ShardLimits& limits, IShardNodeLink& nodes, IsDungeon isDungeon, std::function<GameTime()> now);

	public:
		/// Loads which dungeons are whose. Has to be done before anybody gets a place.
		void Load();

		[[nodiscard]] bool IsLoaded() const { return m_records.IsLoaded(); }

		/// Workers and nodes of the last hub tell what they have from now on. Whoever asks for a place waits until Open.
		/// @param lastMove See ShardService::Gather.
		void Gather(uint64 lastMove);

		/// Everything is known that will come back.
		/// @param awaited See ShardService::Open.
		void Open(const std::vector<NodeId>& awaited);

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
		using ResultAnswer = std::function<void(OrderResult)>;

	private:
		void OnPlace(WorkerId worker, const PlaceCharacter& request, const PlacedAnswer& answer);
		void OnPlaceReturned(WorkerId worker, const PlaceReturned& place);
		void Place(const PlaceCharacter& request, const PlacedAnswer& answer);
		void PlaceOnMap(const PlaceCharacter& request, const PlacedAnswer& answer);
		void PlaceInDungeon(const PlaceCharacter& request, const PlacedAnswer& answer);
		void OnHold(WorkerId worker, const HoldPlace& request, const std::function<void(PlaceHeld)>& answer);

		/// What the rules for shards need to know of a character that is in the game.
		[[nodiscard]] PlacementRequest MakeRequest(uint64 character, MapId map, uint8 locale, bool isGameMaster) const;

		void OnLeave(uint64 character, bool isConnectionLost);
		void OnWorkerGone(WorkerId worker);
		void OnResetInstances(uint64 character);
		void SendInstancesReset(MapId map, uint8 result, const std::vector<uint64>& characters);
		void SendQueueMoved(uint64 character, uint32 position);

		/// @copydoc ICharacterMover::RequestMove
		void RequestMove(uint64 character, uint64 move, const InstanceId& target, NodeId targetNode, MoveKind kind) override;

		/// @copydoc ICharacterMover::CancelMove
		void CancelMove(uint64 character, uint64 move) override;

		void OnSwitchNow(uint64 character);
		void SendClosingNotice(uint64 character, const ClosingNotice& notice);

		/// Tells a character how long its shard stays open, if it closes.
		/// @returns Whether it does.
		bool SendCountdown(uint64 character);
		void SendShardClosing(uint64 character, uint8 notice, GameTime remaining, uint64 other = 0);

		/// Registers who answers the questions and orders of game masters.
		void HandleCommands();
		[[nodiscard]] ShardList MakeShardList() const;
		[[nodiscard]] NodeList MakeNodeList() const;

		/// Gets the time players have when a game master closes something.
		[[nodiscard]] GameTime GetCountdown(uint32 seconds) const;

		/// Gets the session of a character, or nullptr if another one asks.
		[[nodiscard]] const Session* FindSession(uint64 character, uint64 session, WorkerId worker) const;

		/// Registers who takes the orders of type T that name a session. Those of an older one are dropped.
		template<class T, class Handler>
		void HandleSession(Handler handler);

	private:
		MessageBus& m_bus;
		IsDungeon m_isDungeon;
		SocialRelations m_relations;
		ShardService m_shards;
		DungeonRecords m_records;
		GroupPlacement m_groups;
		DungeonPlaces m_dungeons;

		/// When to forget the dungeons that are closed.
		GameTime m_nextCleanup = 0;
		std::function<GameTime()> m_now;

		/// Whether the workers and nodes of the last hub are still telling what they have.
		bool m_isGathering = false;

		/// Who waited in the login queue of the last hub.
		std::vector<PlaceReturned> m_waited;

		/// Who has asked for a place since Gather.
		std::vector<std::function<void()>> m_untilOpen;

		/// Everybody who has a place, asked for one or waits in the login queue.
		std::unordered_map<uint64, Session> m_sessions;

		scoped_connection m_queuePositionChanged;
		scoped_connection m_queuePlaceReady;
		scoped_connection m_closingNotice;
		scoped_connection m_placeReturned;
	};
}
