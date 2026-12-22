// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "login_queue.h"
#include "shard_directory.h"

#include "base/signal.h"

#include <functional>
#include <map>
#include <optional>
#include <set>
#include <variant>
#include <vector>

namespace mmo
{
	/// The orders the shard service gives to world nodes.
	class IShardNodeLink
	{
	public:
		virtual ~IShardNodeLink() = default;

		/// Orders a new shard. Answered with OnShardOpened or OnShardFailed.
		virtual void RequestShard(NodeId node, InstanceId id, MapId mapId) = 0;

		/// Orders a node to close a shard, which it refuses while players are inside.
		virtual void CloseShard(NodeId node, InstanceId id) = 0;

		/// Asks a node to send a character to another shard as soon as that does not disturb it. If it
		/// cannot, OnMoveFailed or OnMoveGivenUp follows.
		virtual void RequestMove(NodeId node, uint64 characterGuid, InstanceId target, NodeId targetNode) = 0;

		/// Takes RequestMove back.
		virtual void CancelMove(NodeId node, uint64 characterGuid) = 0;
	};

	/// Who needs a place on a persistent map.
	struct PlacementRequest
	{
		uint64 characterGuid = 0;
		MapId mapId = 0;
		LocaleIndex locale = LocaleIndex::enUS;

		/// 0 without a group.
		uint64 groupLeader = 0;
		std::vector<uint64> groupMembers;

		bool isGameMaster = false;
	};

	/// The place a character got.
	struct Placement
	{
		NodeId node = 0;
		InstanceId shard;

		/// The group is in another shard, which has no room.
		bool groupShardFull = false;

		/// The group is in another shard, and the character changed shards too often to follow.
		bool groupRulePaused = false;
	};

	/// The world is full and the character waits in line.
	struct Queued
	{
		uint32 position = 0;
	};

	/// Answer to a character that is in the game. Without a value, no node hosts the map.
	typedef std::function<void(const std::optional<Placement>&)> InGameCallback;

	typedef std::variant<Placement, Queued, NoNode> LoginResult;
	typedef std::function<void(const LoginResult&)> LoginCallback;

	/// Gives every character a place in a shard: applies the assignment rules, opens and closes
	/// shards on the world nodes and runs the login queue.
	///
	/// Knows neither sessions nor connections. Used on the io thread only.
	class ShardService final : public NonCopyable
	{
	public:
		/// How long a place is held for somebody from the queue.
		static constexpr GameTime ReservationTime = constants::OneMinute;

		/// How long somebody who lost the connection while playing skips the queue.
		static constexpr GameTime ReconnectTime = constants::OneMinute * 5;

		/// The shortest time between two rounds of queue position updates.
		static constexpr GameTime PositionUpdateInterval = constants::OneSecond * 3;

		/// How long a move that failed is not tried again.
		static constexpr GameTime MoveRetryTime = constants::OneSecond * 30;

		/// The same from the MaxMoveFailures-th failure in a row on.
		static constexpr GameTime MovePauseTime = constants::OneMinute * 5;
		static constexpr uint32 MaxMoveFailures = 3;

	public:
		explicit ShardService(const ShardLimits& limits, IShardNodeLink& link, RelationLookup relation, std::function<GameTime()> now);

		/// Places a character that is already in the game. Never queued.
		/// @param callback Called once, at once or when the shard is open. Not called if the
		///                 character leaves or is placed again before.
		void PlaceInGame(const PlacementRequest& request, InGameCallback callback);

		/// Places a character that logs in. If it is queued, queuePlaceReady tells when to call this
		/// again; the place is held for it until then.
		/// @param callback See PlaceInGame.
		void PlaceAtLogin(const PlacementRequest& request, LoginCallback callback);

		/// Places a game master in a given shard, whatever the rules and limits say.
		/// @returns false if the shard does not exist or is not open yet.
		bool PlaceInto(uint64 characterGuid, InstanceId shard, LocaleIndex locale);

		/// Holds a place for a game master who is sent to a given shard, whatever the rules and limits
		/// say. The caller tells the node. Its group has no say until the move ends.
		/// @returns false if the shard does not exist, is not open yet, or the character is in it.
		bool OrderMove(uint64 characterGuid, InstanceId shard);

		/// Whether the character is being sent somewhere by OrderMove.
		[[nodiscard]] bool IsMoveOrdered(uint64 characterGuid) const;

		/// A character could not be sent to its new shard and stays where it is. A group tries again
		/// later, an ordered move ends.
		void OnMoveFailed(uint64 characterGuid);

		/// A character was ready to go, but not for long enough. A group tries again at once, an
		/// ordered move ends.
		void OnMoveGivenUp(uint64 characterGuid);

		/// Chooses the world node for a character that enters a dungeon.
		/// @param existingNode The node that runs the character's instance already, if there is one.
		/// @returns The node, or nothing if no node hosts the map.
		std::optional<NodeId> PlaceInDungeon(uint64 characterGuid, MapId mapId, std::optional<NodeId> existingNode);

		/// A character is gone from the world.
		/// @param connectionLost Whether it did not log out by itself.
		void OnLeft(uint64 characterGuid, bool connectionLost);

		/// A character arrived where it was placed. Its group may send it on from now on.
		void OnEntered(uint64 characterGuid);

		/// Sends the members of a group to the shard of the group, on every map they are on. Those
		/// who cannot go now, because the shard is full for example, follow later.
		/// @param leader The members gather around the leader if it is on the map.
		/// @param members All members, the leader included.
		void ReconcileGroup(uint64 groupId, uint64 leader, const std::vector<uint64>& members);

		/// The group does not exist anymore. Everybody stays where they are.
		void ForgetGroup(uint64 groupId);

		/// A character is no longer in its group and stays where it is.
		void OnLeftGroup(uint64 characterGuid);

		/// The world node refused the character. Its place is free again.
		void OnJoinFailed(uint64 characterGuid);

		/// The character does not want to wait any longer.
		void CancelQueue(uint64 characterGuid);

		void OnNodeChanged(NodeId node, std::vector<MapId> maps, uint32 capacity);
		void OnInstanceCountChanged(NodeId node, uint32 instances);
		void OnNodeLost(NodeId node);
		void OnShardOpened(InstanceId id);
		void OnShardFailed(InstanceId id);

		/// An instance is gone. Ignored if it was no shard.
		void OnShardClosed(InstanceId id);

		/// Stops a shard from attracting players, so that it closes once it is empty.
		/// @returns false if there is no such shard.
		bool Drain(InstanceId id);

		/// Closes empty shards, passes unused places on and reports queue positions. Once per second.
		void Update();

		[[nodiscard]] const ShardDirectory& GetDirectory() const { return m_directory; }

		[[nodiscard]] uint32 GetQueueLength(MapId mapId) const { return m_queue.GetLength(mapId); }

		/// Gets the maps somebody waits for, with the number of those waiting.
		[[nodiscard]] std::map<MapId, uint32> GetQueues() const;

		/// Fired when a waiting character moved up.
		signal<void(uint64 characterGuid, uint32 position)> queuePositionChanged;

		/// Fired when a place is held for a waiting character.
		signal<void(uint64 characterGuid)> queuePlaceReady;

	private:
		/// A request from its arrival to its answer.
		struct Assignment
		{
			PlacementRequest request;
			bool isLogin = false;

			/// How many shards could not be created for it.
			uint32 failures = 0;

			LoginCallback callback;
		};

		/// What the group of a character means for its place.
		struct GroupInfo
		{
			/// Nil without a group on the map.
			InstanceId shard;
			bool isPaused = false;
		};

		struct Group
		{
			uint64 leader = 0;
			std::vector<uint64> members;
		};

		/// A character on its way to another shard.
		struct Move
		{
			/// The node the character is on.
			NodeId node = 0;
			InstanceId target;

			/// Whether OrderMove began it, and not the group.
			bool isOrdered = false;

			/// How often it failed in a row.
			uint32 failures = 0;

			/// When to ask the node again, 0 if it was asked.
			GameTime retryAt = 0;
		};

	private:
		[[nodiscard]] GroupInfo GetGroupInfo(const PlacementRequest& request) const;
		[[nodiscard]] AssignmentInput BuildInput(const PlacementRequest& request, const GroupInfo& group) const;

		void Assign(Assignment assignment);

		/// Uses the place that is held for a character from the queue, if there is one.
		/// @returns The shard, or nil.
		InstanceId TakeReservedShard(const PlacementRequest& request);

		/// Orders a shard that is in the directory already.
		void OrderShard(NodeId node, InstanceId shard, MapId mapId);

		/// Puts the character into the shard and answers as soon as it is open.
		void Admit(Assignment assignment, InstanceId shard, const char* rule);

		void Answer(const Assignment& assignment, InstanceId shard) const;

		/// Assigns everybody again who waited for shards that will never open.
		void Reassign(std::vector<Assignment> assignments, bool shardFailed);

		[[nodiscard]] std::vector<Assignment> TakeWaiting(InstanceId shard);

		void DropWaiting(uint64 characterGuid);

		/// The character is about to get another place or none.
		void BeginPlacement(uint64 characterGuid);

		/// Sends whoever can go to the shard of its group.
		void GatherGroups();

		/// Finds the shard a member should be sent to, or nil if it should stay.
		[[nodiscard]] InstanceId FindMoveTarget(const Group& group, uint64 characterGuid) const;

		void CancelMove(uint64 characterGuid);

		/// Cancels the move of a character to its group, but not an ordered one.
		void CancelGroupMove(uint64 characterGuid);

		/// Asks the node of a character to send it to its group.
		void RequestMove(uint64 characterGuid, Move& move);

		/// Gives free places to group members on their way first, then to those who wait longest.
		void ServeQueue();

	private:
		ShardLimits m_limits;
		IShardNodeLink& m_link;
		RelationLookup m_relation;
		std::function<GameTime()> m_now;
		ShardDirectory m_directory;
		LoginQueue m_queue;

		/// The requests of everybody in the queue.
		std::map<uint64, PlacementRequest> m_queued;

		/// Since when a place is held for a character from the queue.
		std::map<uint64, GameTime> m_reservedSince;

		/// Who waits for which shard to open.
		std::map<InstanceId, std::vector<Assignment>> m_waiting;

		std::map<uint64, Group> m_groups;

		/// Who is on the way to another shard. A place is held there.
		std::map<uint64, Move> m_moves;

		/// Characters that are in the world and not between two places.
		std::set<uint64> m_arrived;

		/// When characters lost their connection.
		std::map<uint64, GameTime> m_lostConnections;

		GameTime m_lastPositionUpdate = 0;
	};
}
