// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "shard_assignment.h"

#include "base/non_copyable.h"
#include "base/localization.h"

#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string_view>
#include <vector>

namespace mmo
{
	/// One shard as the realm knows it.
	struct ShardInfo
	{
		InstanceId id;
		MapId mapId = 0;
		NodeId node = 0;
		ShardState state = ShardState::Creating;

		/// Places taken, reservations included.
		uint32 players = 0;

		/// Players inside per client language.
		std::map<LocaleIndex, uint32> languages;

		/// When the last player left, or when the shard was created. Only meaningful while empty.
		GameTime emptySince = 0;
	};

	/// How a player is related to another one.
	enum class SocialRelation : uint8
	{
		None,
		GuildMate,
		Friend
	};

	typedef std::function<void(uint64 other, SocialRelation relation)> RelationVisitor;

	/// Visits everybody a character has a relation to, each once. The number of relations is small, the number of players is not.
	typedef std::function<void(uint64 characterGuid, const RelationVisitor& visit)> RelationLookup;

	/// One world node as the realm knows it.
	struct NodeInfo
	{
		NodeId id = 0;
		bool isRetiring = false;
		uint32 playerCapacity = 0;
		std::vector<MapId> hostedMaps;

		/// Places taken, reservations included.
		uint32 players = 0;
		uint32 shards = 0;

		/// What the node reported, dungeons included.
		uint32 instances = 0;

		/// Who is in a dungeon.
		std::vector<uint64> dungeonPlayers;
	};

	/// One dungeon instance as the realm knows it.
	struct DungeonInfo
	{
		InstanceId id;
		MapId mapId = 0;
		NodeId node = 0;
		uint32 players = 0;
	};

	/// The whole pool at one moment.
	struct ClusterInfo
	{
		std::vector<NodeInfo> nodes;
		std::vector<ShardInfo> shards;
		std::vector<DungeonInfo> dungeons;
	};

	/// Knows every world node, every shard and who holds a place where.
	///
	/// Places are counted from the assignments and not from what the nodes report: between a decision
	/// and the arrival of the player, a report would show places as free which are not.
	///
	/// Generates the id of a new world instance.
	InstanceId GenerateInstanceId();

	/// Has no clock and no connection to anything. Used on the io thread only.
	class ShardDirectory final : public NonCopyable
	{
	public:
		/// Shard changes on one map after which the group rule pauses for a character.
		static constexpr size_t MaxShardChanges = 3;

		/// The time these changes have to happen in.
		static constexpr GameTime ShardChangeWindow = constants::OneMinute * 30;

		/// How long a node has to report a dungeon instance after its last player left.
		static constexpr GameTime AbandonedDungeonTime = constants::OneMinute;

	public:
		/// Where a shard is, which is cheap to look up in contrast to who is in it.
		struct Location
		{
			MapId mapId = 0;
			NodeId node = 0;
			ShardState state = ShardState::Creating;
		};

	public:
		/// @param characterChanged Called when the place or the reservation of a character changed, or the state of a shard it has one in.
		/// @param placeFreed Called when a character gave up a place or a reservation on a node, for each shard or dungeon.
		///        Both are called in the middle of a change and may only take notes.
		explicit ShardDirectory(std::function<void(uint64 characterGuid)> characterChanged = {}, std::function<void(NodeId node)> placeFreed = {});

		/// Adds a world node or updates what it hosts.
		void SetNode(NodeId node, std::vector<MapId> hostedMaps, uint32 playerCapacity);

		/// Sets how many instances, dungeons included, a node runs.
		void SetInstanceCount(NodeId node, uint32 instances);

		/// A retiring node gets no new shards and dungeons.
		void SetRetiring(NodeId node, bool isRetiring);

		[[nodiscard]] bool IsRetiring(NodeId node) const;

		/// Forgets a node with its shards and everybody on it.
		/// @returns The shards that are gone.
		std::vector<InstanceId> RemoveNode(NodeId node);

		/// Adds a shard with a new random id in state Creating.
		InstanceId AddShard(MapId mapId, NodeId node, GameTime now);

		/// Adds a shard or a dungeon instance that runs on a node of the last hub.
		void AddReturned(InstanceId id, MapId mapId, NodeId node, bool isDungeon, GameTime now);

		/// The node reported a shard or a dungeon instance.
		void MarkOpen(InstanceId id);

		/// Forgets a dungeon instance. Whoever has a place in it still counts for the node.
		void RemoveDungeon(InstanceId id);

		/// Stops a shard from attracting players, so that it closes once it is empty.
		/// @returns false if there is no such shard.
		bool SetDraining(InstanceId id);

		/// Lets a draining shard attract players again.
		/// @returns false if the shard is not draining.
		bool Reopen(InstanceId id);

		/// Forgets a shard, its places and reservations, and that anybody was in it.
		void RemoveShard(InstanceId id);

		/// Gives a character a place in a shard. Replaces its previous place and uses up its
		/// reservation, wherever that was.
		void Enter(uint64 characterGuid, InstanceId shard, LocaleIndex locale, GameTime now);

		/// The character is in the shard it has a place in. Only this counts as a change of the shard.
		/// @param isCounted Whether the change counts for the pause of the group rule.
		void ConfirmArrival(uint64 characterGuid, GameTime now, bool isCounted = true);

		/// Gives a character a place in a dungeon instance, which counts for the node only. The instance is
		/// remembered until RemoveDungeon, or until its last player leaves if the node has not reported it by then.
		void EnterDungeon(uint64 characterGuid, NodeId node, MapId mapId, InstanceId instance, GameTime now);

		/// Frees the place of a character. The shard is remembered as its last one.
		void Leave(uint64 characterGuid, GameTime now);

		/// Holds a place for a character. A character has one reservation at most.
		void Reserve(uint64 characterGuid, InstanceId shard);

		void ClearReservation(uint64 characterGuid);

		/// Gets the shard a place is held in for the character, or nil.
		[[nodiscard]] InstanceId GetReservation(uint64 characterGuid) const;

		/// Gets the shard the character has a place in, or nil.
		[[nodiscard]] InstanceId GetShardOf(uint64 characterGuid) const;

		/// Gets the shard of this map the character was in last, or nil if it is gone.
		[[nodiscard]] InstanceId GetLastShard(uint64 characterGuid, MapId mapId) const;

		/// Forgets shard changes that no longer count for the pause of the group rule.
		void ForgetOldChanges(GameTime now);

		/// Whether the character changed shards on this map so often that the group rule pauses.
		[[nodiscard]] bool IsGroupRulePaused(uint64 characterGuid, MapId mapId, GameTime now) const;

		/// Gets the client language of a character with a place, else enUS.
		[[nodiscard]] LocaleIndex GetLocaleOf(uint64 characterGuid) const;

		/// Gets everybody who has a place in the shard.
		[[nodiscard]] std::vector<uint64> GetPlayersIn(InstanceId id) const;

		/// Gets everybody a place is held for in the shard.
		[[nodiscard]] std::vector<uint64> GetReservedIn(InstanceId id) const;

		/// Collects what the assignment of a character depends on, except for its group.
		/// The character's own place and reservation are left out.
		/// @param relation Asked once for the relations of the character.
		[[nodiscard]] AssignmentInput BuildInput(uint64 characterGuid, MapId mapId, LocaleIndex locale,
			const ShardLimits& limits, const RelationLookup& relation) const;

		/// Collects the pool as seen for one map.
		/// @param exceptCharacter Not counted as a player.
		[[nodiscard]] std::vector<NodeView> BuildNodes(MapId mapId, uint64 exceptCharacter) const;

		/// Finds empty shards to close: draining ones at once, others after the timeout, but never
		/// the last shard of a map, except on a retiring node.
		[[nodiscard]] std::vector<InstanceId> CollectClosable(GameTime now, const ShardLimits& limits) const;

		/// Describes the whole pool. Goes through the players of the realm once, whatever the number of
		/// nodes and shards.
		[[nodiscard]] ClusterInfo Describe() const;

		/// Describes all shards. Does not go through the players.
		[[nodiscard]] std::vector<ShardInfo> List() const;

		[[nodiscard]] std::vector<NodeInfo> ListNodes() const { return Describe().nodes; }

		/// Finds a map this node hosts and no other node that is not retiring.
		[[nodiscard]] std::optional<MapId> FindMapWithoutOtherHost(NodeId node) const;

		/// Describes a shard. Use Locate if it does not matter who is in there.
		[[nodiscard]] std::optional<ShardInfo> Find(InstanceId id) const;

		[[nodiscard]] std::optional<Location> Locate(InstanceId id) const;

		/// Finds a dungeon instance somebody has a place in or that runs on a node. It is in state Creating until the node
		/// has reported it.
		[[nodiscard]] std::optional<Location> LocateDungeon(const InstanceId& instance) const;

		/// Gets the dungeon instance the character has a place in, or nil.
		[[nodiscard]] InstanceId GetDungeonOf(uint64 characterGuid) const;

		/// Gets everybody who has a place in the dungeon instance, those on their way there included.
		[[nodiscard]] std::vector<uint64> GetPlayersInDungeon(const InstanceId& instance) const;

		/// Gets how full a shard and its node are for a character, without its relations to who is in there.
		/// @returns Nothing if there is no such shard.
		[[nodiscard]] std::optional<ShardView> GetRoom(InstanceId id, uint64 characterGuid) const;

		/// Gets the shard whose id starts with the given text, in any case. Nil if none or several do.
		[[nodiscard]] InstanceId FindByPrefix(std::string_view prefix) const;

	private:
		struct Node
		{
			std::vector<MapId> hostedMaps;
			uint32 playerCapacity = 0;
			uint32 instances = 0;
			bool isRetiring = false;
		};

		struct Shard
		{
			MapId mapId = 0;
			NodeId node = 0;
			ShardState state = ShardState::Creating;
			GameTime emptySince = 0;

			/// How many have a place or a reservation in it, each once. A lookup sees every shard of a map, so it should not
			/// have to search for this.
			uint32 players = 0;

			/// How many have a place in it, by client language.
			std::map<LocaleIndex, uint32> languages;
		};

		struct Dungeon
		{
			MapId mapId = 0;
			NodeId node = 0;

			/// Whether the node has reported the instance.
			bool isReported = false;
		};

		/// A dungeon instance whose last player left before the node reported it. The node may still do so.
		struct AbandonedDungeon
		{
			Dungeon dungeon;
			GameTime since = 0;
		};

		struct Place
		{
			/// Nil in a dungeon.
			InstanceId shard;

			/// Nil in a shard.
			InstanceId dungeon;
			NodeId node = 0;
			LocaleIndex locale{};
		};

		typedef std::pair<uint64, MapId> CharacterMap;

	private:
		/// Characters with a place or a reservation in the shard or a place in the dungeon instance, each once.
		[[nodiscard]] const std::set<uint64>& GetOccupants(const InstanceId& shard) const;

		/// Carries out a change to the place or the reservation of a character. Both may only be changed in here, so that
		/// m_occupants, m_nodePlayers and the counts of the shards stay right.
		void Change(uint64 characterGuid, const std::function<void()>& change);

		/// Adds the character to the lists its place and its reservation belong to, or takes it out of them.
		void SetListed(uint64 characterGuid, bool isListed);

		template<typename Key>
		[[nodiscard]] static const std::set<uint64>& GetListed(const std::map<Key, std::set<uint64>>& lists, const Key& key)
		{
			static const std::set<uint64> nobody;
			const auto it = lists.find(key);
			return it != lists.end() ? it->second : nobody;
		}

		/// Adds a shard to the lists of its map and its node, or takes it out of them.
		void SetListed(const InstanceId& id, const Shard& shard, bool isListed);

		/// Gets where a character takes up room: the shard or dungeon it is in and the shard it has a reservation in.
		[[nodiscard]] std::vector<std::pair<InstanceId, NodeId>> GetTaken(uint64 characterGuid) const;

		/// Changes the state of a shard and reports everybody who has a place or a reservation in it.
		void SetState(const InstanceId& id, Shard& shard, ShardState state);

		/// Takes the character's place away and notes the time if its shard is empty now.
		void FreePlace(uint64 characterGuid, GameTime now);

		[[nodiscard]] uint32 CountNodePlayers(NodeId node, uint64 exceptCharacter) const;

		/// Describes a shard with the counts of its players.
		[[nodiscard]] ShardInfo MakeFullInfo(const InstanceId& id, const Shard& shard) const;

		/// Describes a shard without its players.
		[[nodiscard]] static ShardInfo MakeInfo(const InstanceId& id, const Shard& shard);

	private:
		std::function<void(uint64)> m_characterChanged;
		std::function<void(NodeId)> m_placeFreed;
		std::map<NodeId, Node> m_nodes;
		std::map<InstanceId, Shard> m_shards;
		std::map<InstanceId, Dungeon> m_dungeons;
		std::map<InstanceId, AbandonedDungeon> m_abandonedDungeons;
		std::map<uint64, Place> m_places;
		std::map<uint64, InstanceId> m_reservations;

		/// Who has a place or a reservation in a shard, or a place in a dungeon.
		std::map<InstanceId, std::set<uint64>> m_occupants;

		/// Points into m_shards.
		std::map<MapId, std::map<InstanceId, const Shard*>> m_shardsOfMap;

		/// How many shards of each map a node has.
		std::map<NodeId, std::map<MapId, uint32>> m_shardsOnNode;

		/// Who has a place or a reservation on a node.
		std::map<NodeId, std::set<uint64>> m_nodePlayers;

		std::map<CharacterMap, InstanceId> m_lastShards;
		std::map<CharacterMap, std::vector<GameTime>> m_changes;
	};
}
