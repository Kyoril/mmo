// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "login_queue.h"
#include "placement_messages.h"
#include "shard_closing.h"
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

		/// The time of a closing shard is up: nobody in it may begin anything that needs time.
		virtual void EndShard(NodeId node, InstanceId id) = 0;

		/// Takes EndShard back: the shard stays open after all.
		virtual void ResumeShard(NodeId node, InstanceId id) = 0;

		/// Orders a node to close a shard and to log out whoever is still inside.
		virtual void ForceCloseShard(NodeId node, InstanceId id) = 0;
	};

	/// Sends characters from one shard to another. Every attempt has a number of its own, so that news of an older one
	/// can be told from those of the current one.
	class ICharacterMover
	{
	public:
		virtual ~ICharacterMover() = default;

		/// Sends a character to another shard. If that does not work, OnMoveFailed or OnMoveGivenUp follows.
		/// @param move Number of the attempt.
		virtual void RequestMove(uint64 characterGuid, uint64 move, const InstanceId& target, NodeId targetNode, MoveKind kind) = 0;

		/// Takes RequestMove back.
		virtual void CancelMove(uint64 characterGuid, uint64 move) = 0;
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

	/// Why a shard cannot be closed.
	struct ClosingRefusal
	{
		enum class Reason : uint8
		{
			UnknownShard,

			/// The shard is still being created.
			NotOpen,

			/// This shard or another one of its map is closing.
			AlreadyClosing,

			/// The map would have no open shard left.
			LastShard,

			/// The other shards do not have enough places.
			NoRoom
		};

		Reason reason = Reason::UnknownShard;

		/// Only with NoRoom.
		uint32 missingPlaces = 0;
	};

	/// Says in English why a shard cannot be closed.
	[[nodiscard]] String DescribeRefusal(const ClosingRefusal& refusal);

	/// What retiring a node takes.
	struct RetirePlan
	{
		/// Players who have to go to other nodes, those in dungeons left out.
		uint32 players = 0;

		/// Shards that open on other nodes before anybody is told.
		uint32 newShards = 0;
	};

	/// Why a node cannot retire.
	struct RetireRefusal
	{
		enum class Reason : uint8
		{
			UnknownNode,
			AlreadyRetiring,

			/// A map could not be entered any more.
			NoOtherHost,

			/// The other nodes do not have enough places.
			NoRoom
		};

		Reason reason = Reason::UnknownNode;

		/// Only with NoOtherHost.
		MapId mapId = 0;

		/// Only with NoRoom.
		uint32 missingPlaces = 0;
	};

	/// Says in English why a node cannot retire.
	[[nodiscard]] String DescribeRefusal(const RetireRefusal& refusal);

	/// What a character in a closing shard has to know.
	struct ClosingNotice
	{
		enum class Kind : uint8
		{
			/// The shard closes after the remaining time.
			Countdown,

			/// The switch the player asked for did not work. The countdown goes on.
			SwitchFailed,

			/// The shard stays open after all.
			Reopened,

			/// Another member of the group switches already.
			GroupSwitches
		};

		Kind kind = Kind::Countdown;
		GameTime remaining = 0;

		/// The group member, only with GroupSwitches.
		uint64 other = 0;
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

		/// How long a place on another map is held for a character that is about to go there, from the answer on. Its world node has to
		/// let it go first, and a loading screen may take long.
		static constexpr GameTime HeldPlaceTime = constants::OneMinute;

		/// How long somebody who lost the connection while playing skips the queue.
		static constexpr GameTime ReconnectTime = constants::OneMinute * 5;

		/// The shortest time between two rounds of queue position updates.
		static constexpr GameTime PositionUpdateInterval = constants::OneSecond * 3;

		/// How long a move is not tried again from the MaxMoveFailures-th failure in a row on; before that it is
		/// ShardLimits::moveRetryTime.
		static constexpr GameTime MovePauseTime = constants::OneMinute * 5;
		static constexpr uint32 MaxMoveFailures = 3;

		/// Share of the soft limit an automatic merge may fill, in percent.
		static constexpr uint32 MergeFillPercent = 80;

		/// Nobody enters a closing shard any more when less than this is left.
		static constexpr GameTime ClosingEntryLimit = constants::OneMinute * 2;

		/// Characters sent out of a closed shard per second and target.
		static constexpr uint32 ForcedMovesPerSecond = 10;

		/// How often a forced move fails before it is done with a loading screen.
		static constexpr uint32 MaxForcedFailures = 2;

		/// How long after its end a shard waits for the last characters to leave.
		static constexpr GameTime ClosingPatience = constants::OneMinute * 2;

	public:
		explicit ShardService(const ShardLimits& limits, IShardNodeLink& link, ICharacterMover& mover, RelationLookup relation, std::function<GameTime()> now);

		/// Places a character that is already in the game. Never queued.
		/// @param callback Called once, at once or when the shard is open. Not called if the
		///                 character leaves or is placed again before.
		void PlaceInGame(const PlacementRequest& request, InGameCallback callback);

		/// Holds a place on a map for a character that is about to go there, by the rules of PlaceInGame. It keeps its place where it
		/// is. PlaceInGame takes the held place, also if the shard is full by then.
		///
		/// A place held on this map already, because the character is being sent to its group or its shard closes, is enough.
		/// @param callback Called once with whether there is a place, at once or when the shard is open. Not called if the
		///                 character leaves, is placed or asks again before. Without a place nothing has changed.
		void HoldInGame(const PlacementRequest& request, std::function<void(bool isHeld)> callback);

		/// Holds a place for a game master in a given shard, whatever the rules and limits say.
		/// @returns false if the shard does not exist or is not open yet.
		bool HoldIn(uint64 characterGuid, InstanceId shard);

		/// The character stays where it is after all.
		void DropHeld(uint64 characterGuid);

		/// Whether a node could take a character to a new instance of a dungeon map.
		[[nodiscard]] bool CanHostDungeon(uint64 characterGuid, MapId mapId) const;

		/// Places a character that logs in. If it is queued, queuePlaceReady tells when to call this
		/// again; the place is held for it until then.
		/// @param callback See PlaceInGame.
		void PlaceAtLogin(const PlacementRequest& request, LoginCallback callback);

		/// Places a game master in a given shard, whatever the rules and limits say.
		/// @returns false if the shard does not exist or is not open yet.
		bool PlaceInto(uint64 characterGuid, InstanceId shard, LocaleIndex locale);

		/// Sends a game master to a given shard, whatever the rules and limits say. Its group has no say until the move ends.
		/// @returns false if the shard does not exist, is not open yet, or the character is in it.
		bool OrderMove(uint64 characterGuid, InstanceId shard);

		/// A character could not be sent to its new shard and stays where it is. A group tries again
		/// later, an ordered move ends.
		/// @param move Number of the attempt. News of an older one are ignored.
		void OnMoveFailed(uint64 characterGuid, uint64 move);

		/// A character was ready to go, but not for long enough. A group tries again at once, an
		/// ordered move ends.
		/// @param move Number of the attempt. News of an older one are ignored.
		void OnMoveGivenUp(uint64 characterGuid, uint64 move);

		/// Chooses the world node for a character that enters a dungeon.
		/// @param instance The instance the character enters. It does not have to exist yet.
		/// @param existingNode The node that runs the character's instance already, if there is one.
		/// @returns The node, or nothing if no node hosts the map.
		std::optional<NodeId> PlaceInDungeon(uint64 characterGuid, MapId mapId, InstanceId instance, std::optional<NodeId> existingNode);

		/// Has a dungeon instance closed that nobody is in. It counts as gone at once.
		void CloseDungeon(const InstanceId& instance);

		/// A character is gone from the world.
		/// @param connectionLost Whether it did not log out by itself.
		void OnLeft(uint64 characterGuid, bool connectionLost);

		/// Characters that are gone from the world or the login queue, all at once, because their connections are lost. With thousands of
		/// them it takes too long to look after each one who can have its place.
		void OnWorkerLost(const std::vector<uint64>& characters);

		/// A character arrived where it was placed. Its group may send it on from now on.
		void OnEntered(uint64 characterGuid);

		/// Sends the members of a group to the shard of the group, on every map they are on. Those
		/// who cannot go now, because the shard is full for example, follow later.
		/// @param leader The members gather around the leader if it is on the map.
		/// @param members All members, the leader included.
		void ReconcileGroup(uint64 groupId, uint64 leader, const std::vector<uint64>& members);

		/// The group does not exist anymore. Everybody stays where they are.
		void ForgetGroup(uint64 groupId);

		/// The world node refused the character. Its place is free again.
		void OnJoinFailed(uint64 characterGuid);

		/// The character does not want to wait any longer.
		void CancelQueue(uint64 characterGuid);

		/// What the last hub knew comes back piece by piece from now on, in any order. Until Open nobody is sent anywhere and nothing is
		/// opened or closed.
		/// @param lastMove The attempts to move characters are counted from here, so that news of those of the last hub mean nothing.
		void Gather(uint64 lastMove);

		/// A character of the last hub has a place. It counts as soon as its shard or dungeon has returned as well.
		void AddReturned(const PlaceReturned& place);

		/// A node of the last hub has reported everything it runs. A place in anything else on it is gone.
		void OnNodeReturned(NodeId node);

		/// Everything is known that will come back.
		/// @param awaited Nodes that may still return. The places on them are kept until they do or are lost.
		void Open(const std::vector<NodeId>& awaited);

		/// Whether nodes of the last hub are still missing, so that what they run is not known.
		[[nodiscard]] bool IsWaitingForNodes() const;

		/// Whether a character waits for its shard or dungeon to return.
		[[nodiscard]] bool IsReturning(uint64 characterGuid) const;

		/// A node of the last hub runs a shard or a dungeon instance.
		void OnShardReturned(NodeId node, InstanceId id, MapId mapId, bool isDungeon);

		void OnNodeChanged(NodeId node, std::vector<MapId> maps, uint32 capacity);
		void OnInstanceCountChanged(NodeId node, uint32 instances);
		void OnNodeLost(NodeId node);
		void OnShardOpened(InstanceId id);
		void OnShardFailed(InstanceId id);

		/// An instance is gone, a shard or a dungeon.
		void OnShardClosed(InstanceId id);

		/// Stops a shard from attracting players, so that it closes once it is empty.
		/// @returns false if there is no such shard.
		bool Drain(InstanceId id);

		/// Closes a shard with everybody inside: holds a place for each of them in another shard and
		/// starts the countdown.
		/// @param countdown Time until whoever is left is sent out.
		/// @returns Why this is not possible. Nothing has changed then.
		std::optional<ClosingRefusal> CloseShard(InstanceId id, GameTime countdown);

		/// Takes a node out of the pool: opens shards on other nodes as needed, then closes all of its own.
		/// Dungeons on it can be finished. nodeEmpty follows once nothing is left.
		/// @param countdown Time until whoever is left in a shard is sent out.
		/// @returns What will happen, or why this is not possible. Nothing has changed then.
		std::variant<RetirePlan, RetireRefusal> RetireNode(NodeId node, GameTime countdown);

		/// Takes a node back into the pool. Shards that are closing already do close.
		/// @returns false if the node is not retiring or nodeEmpty was fired.
		bool CancelRetiring(NodeId node);

		/// A character in a closing shard wants to go now. It does as soon as it is free.
		/// @returns false if there is nothing to switch from, or it is on its way already.
		bool SwitchNow(uint64 characterGuid);

		/// Gets the time until the shard the character is in closes, or nothing if it does not.
		[[nodiscard]] std::optional<GameTime> GetClosingTime(uint64 characterGuid) const;

		/// Gets the time until a shard closes, or nothing if it does not.
		[[nodiscard]] std::optional<GameTime> GetShardClosingTime(InstanceId id) const;

		/// Whether the character is being sent to another shard.
		[[nodiscard]] bool IsMoving(uint64 characterGuid) const { return m_moves.contains(characterGuid); }

		/// While paused, no shard is merged without an order.
		void SetMergingPaused(bool paused) { m_isMergingPaused = paused; }

		[[nodiscard]] const ShardLimits& GetLimits() const { return m_limits; }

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

		/// Fired for characters in a closing shard. Who enters one has to ask GetClosingTime.
		signal<void(uint64 characterGuid, const ClosingNotice& notice)> closingNotice;

		/// Fired when a character of the last hub has got its place back.
		signal<void(uint64 characterGuid, bool isInWorld)> placeReturned;

		/// Fired once when a retiring node has no players and no instances any more.
		signal<void(NodeId node)> nodeEmpty;

	private:
		/// A request from its arrival to its answer.
		struct Assignment
		{
			PlacementRequest request;
			bool isLogin = false;

			/// Whether it only asks for a held place, see HoldInGame.
			bool isHold = false;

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

		/// Who wants a character to go to another shard.
		enum class MoveOrigin : uint8
		{
			Group,

			/// OrderMove
			Ordered,

			/// Its shard closes.
			Closing
		};

		/// A character on its way to another shard.
		struct Move
		{
			InstanceId target;

			MoveOrigin origin = MoveOrigin::Group;
			MoveKind kind = MoveKind::WhenFree;

			/// Number of the current attempt, 0 before the first one.
			uint64 number = 0;

			/// How often it failed in a row.
			uint32 failures = 0;

			/// When to ask the node again, 0 if it was asked.
			GameTime retryAt = 0;
		};

		/// A shard that is closing with players inside.
		struct Closing
		{
			GameTime endsAt = 0;

			/// Whether the node knows that the time is up.
			bool hasEnded = false;

			/// Who switched or was asked whether to follow the group.
			std::set<uint64> asked;

			/// How often characters could not be sent out by force.
			std::map<uint64, uint32> failures;
		};

		/// A node on its way out of the pool.
		struct Retiring
		{
			GameTime countdown = 0;

			/// Shards that open for its players before the countdown.
			std::set<InstanceId> replacements;

			bool isReported = false;
		};

		/// What a plan for closing shards may use.
		struct PlaceOptions
		{
			uint32 limit = 0;

			/// Whether shards that are still being created count as well.
			bool useCreating = false;

			/// Shards that do not exist yet.
			std::vector<ClosingTarget> additional;

			/// Places on nodes that are gone already.
			std::map<NodeId, uint32> taken;
		};

		/// How the shards of a node can be closed.
		struct RetireStep
		{
			/// By shard.
			std::map<InstanceId, ClosingPlan> closings;

			/// Shards that are needed first, with their maps.
			std::vector<std::pair<MapId, NodeId>> newShards;

			uint32 players = 0;
			uint32 missingPlaces = 0;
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

		void Answer(const Assignment& assignment, InstanceId shard);

		/// Holds a place on another map for a character that keeps its own.
		void Hold(Assignment assignment);

		/// Reserves a place for a character that is about to leave its map, instead of any other.
		void ReserveForDeparture(uint64 characterGuid, InstanceId shard);

		/// Gives a place that a character no longer has reserved to others.
		/// @param before What was reserved for the character before.
		void ServeFreedPlace(uint64 characterGuid, const InstanceId& before);

		/// The held place of a character is not needed any more or belongs to something else now. Its reservation stays.
		/// @returns Whether there was one.
		bool ForgetDeparture(uint64 characterGuid);

		/// Forgets the held places whose shards are gone. Whoever still waits for the answer is assigned again.
		void ForgetLostDepartures();

		/// Ends the held places whose time is up.
		void UpdateDepartures();

		/// Assigns everybody again who waited for shards that will never open.
		void Reassign(std::vector<Assignment> assignments, bool shardFailed);

		[[nodiscard]] std::vector<Assignment> TakeWaiting(InstanceId shard);

		void DropWaiting(uint64 characterGuid);

		/// The character is about to get another place or none.
		void BeginPlacement(uint64 characterGuid);

		/// Something about a character changed that decides whether its group can gather: its place, its reservation, the state of its
		/// shard, whether it may go.
		void OnCharacterChanged(uint64 characterGuid);

		/// Groups that wait for room on a node are looked at again.
		void OnPlaceFreed(NodeId node);

		/// Finds the group of a character, or nullptr.
		[[nodiscard]] const Group* FindGroupOf(uint64 characterGuid) const;

		void EraseGroup(uint64 groupId);

		/// Sends whoever can go to the shard of its group. Looks only at the groups something has changed for.
		void GatherGroups();

		/// Sends the members of one group who can go to its shard. Forgets the group if no member is in the world: whoever comes back
		/// reports it again.
		void GatherGroup(uint64 groupId);

		/// Holds free places for those who wait in the login queues.
		void ServeLogins();

		/// Finds the shard a member should be sent to, or nil if it should stay.
		[[nodiscard]] InstanceId FindMoveTarget(uint64 groupId, uint64 characterGuid);

		/// Whether the group rule lets a character into a shard. If not, the group waits for a place on the node.
		[[nodiscard]] bool TryRoomForGroup(uint64 groupId, uint64 characterGuid, InstanceId target);

		/// Gets the shard a character is in, or the one it will be in if its shard is closing.
		[[nodiscard]] InstanceId GetFutureShard(uint64 characterGuid) const;

		/// Gets the shards the members of a group are or will be in, those on other maps left out.
		[[nodiscard]] std::map<uint64, InstanceId> GetFutureShards(const std::vector<uint64>& members, MapId mapId) const;

		/// Finds places for everybody who is in one of these shards of a map or on the way into it.
		[[nodiscard]] ClosingPlan PlanPlaces(const std::set<InstanceId>& ids, const PlaceOptions& options) const;

		/// Does the same with parties from GatherParties, for several attempts with other options.
		[[nodiscard]] ClosingPlan PlanPlaces(const std::set<InstanceId>& ids, const PlaceOptions& options, const std::vector<ClosingParty>& parties) const;

		/// Collects who has to leave these shards of a map together, and how each party sees the shards of the map.
		/// Looks at every shard for every character.
		[[nodiscard]] std::vector<ClosingParty> GatherParties(const std::set<InstanceId>& ids) const;

		/// Finds places on other nodes for everybody in the shards of a node that are not closing yet.
		[[nodiscard]] RetireStep PlanRetiring(NodeId node) const;

		/// Opens what is missing, or starts the countdown if nothing is.
		void ApplyRetiring(NodeId node, const RetireStep& step);

		/// Goes on with retiring nodes.
		void UpdateRetiring();

		void BeginClosing(InstanceId id, const ClosingPlan& plan, GameTime countdown);

		/// Holds the place of a character in a closing shard where its group goes, if there is room.
		void FollowGroupInClosing(uint64 groupId, uint64 characterGuid);

		/// Makes sure that everybody in a closing shard has a place somewhere else.
		void MaintainClosings();

		/// Finds a place for one more character in a closing shard, whatever the limits say.
		/// @returns The shard, or nil if there is no other one.
		InstanceId FindClosingTarget(uint64 characterGuid, InstanceId closing);

		/// The shard stays open because there is nowhere to go.
		void Reopen(InstanceId id);

		/// Forgets a closing and the places held for those who are offline.
		void EndClosing(InstanceId id);

		/// Sends the players of closed shards out.
		void UpdateClosings();

		/// Merges half-empty shards.
		void UpdateMerging();

		/// Finds the move of a character if this is its current attempt, or nullptr.
		[[nodiscard]] Move* FindMove(uint64 characterGuid, uint64 number);

		void CancelMove(uint64 characterGuid);

		/// Cancels the move of a character to its group, but not an ordered one.
		void CancelGroupMove(uint64 characterGuid);

		/// Sends a character on its way, or tries again, as soon as the shard is open.
		void RequestMove(uint64 characterGuid, Move& move);

		/// Gives a character its place back.
		/// @returns false if its shard or dungeon is not known.
		bool TakeReturned(const PlaceReturned& place);

		/// Takes a character out of its shard. Nobody gets the place before ServeQueue.
		void LeaveShard(uint64 characterGuid);

		/// Takes a character out of the login queue.
		/// @returns Whether it had a place reserved, which is free now.
		bool LeaveQueue(uint64 characterGuid);

		/// Gives free places to group members on their way first, then to those who wait longest.
		void ServeQueue();

	private:
		ShardLimits m_limits;
		IShardNodeLink& m_link;
		ICharacterMover& m_mover;
		uint64 m_lastMove = 0;

		/// Whether the shards and places of the last hub are still coming back.
		bool m_isGathering = false;

		/// The places whose shard or dungeon has not returned yet, by character.
		std::map<uint64, PlaceReturned> m_returning;

		/// The nodes of the last hub that are missing since Open.
		std::set<NodeId> m_awaitedNodes;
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

		/// The group of each member. A character is in one group at most.
		std::map<uint64, uint64> m_groupOf;

		/// Groups to look at with the next GatherGroups.
		std::set<uint64> m_changedGroups;

		/// Groups with a member that could not go because its shard or its node is full, by that node. May name groups that wait no more.
		std::map<NodeId, std::set<uint64>> m_groupsWaitingFor;

		/// Groups whose members are not all where they belong. Looked at once per second, because time alone may let them go.
		std::set<uint64> m_scattered;

		/// Who is on the way to another shard. A place is held there.
		std::map<uint64, Move> m_moves;

		/// Who has a place held on a map it is about to go to, and until when. 0 while the shard is being created.
		std::map<uint64, GameTime> m_departures;

		/// Characters that are in the world and not between two places.
		std::set<uint64> m_arrived;

		/// When characters lost their connection. Kept until they are in the world again, however many attempts that takes.
		std::map<uint64, GameTime> m_lostConnections;

		std::map<InstanceId, Closing> m_closings;

		/// The closing shard for whose sake a place is held for a character.
		std::map<uint64, InstanceId> m_heldFor;

		std::map<NodeId, Retiring> m_retiring;

		/// Since when shards of a map could be merged.
		std::map<MapId, GameTime> m_mergeableSince;

		bool m_isMergingPaused = false;

		GameTime m_lastPositionUpdate = 0;

		/// When shard changes that no longer count were forgotten last.
		GameTime m_lastCleanup = 0;
	};
}
