// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/constants.h"
#include "game/game.h"
#include "messaging/message_bus.h"
#include "messaging/message_lists.h"
#include "node_id.h"

namespace mmo
{
	/// How long a session waits for a place. A shard that has to be created first takes a moment.
	constexpr GameTime PlacementLimit = 30 * constants::OneSecond;

	/// Stands for the countdown from the configuration.
	constexpr uint32 ConfiguredCountdown = 0xFFFFFFFF;

	/// A position on a map.
	struct MapPlace
	{
		uint32 map = 0;
		float x = 0.0f;
		float y = 0.0f;
		float z = 0.0f;

		/// In radians.
		float facing = 0.0f;

		void Write(io::Writer& writer) const { writer << io::write<uint32>(map) << io::write<float>(x) << io::write<float>(y) << io::write<float>(z) << io::write<float>(facing); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint32>(map) >> io::read<float>(x) >> io::read<float>(y) >> io::read<float>(z) >> io::read<float>(facing); }
	};

	/// What became of the request for a place.
	enum class PlacementResult : uint8
	{
		Placed,

		/// The world is full. The character waits in the login queue.
		Queued,

		/// No world node hosts the map.
		NoNode
	};

	/// Answer to PlaceCharacter.
	struct CharacterPlaced
	{
		static constexpr MessageId Id = MessageId::CharacterPlaced;

		PlacementResult result = PlacementResult::NoNode;

		/// These mean something with Placed only.
		NodeId node = 0;
		InstanceId instance;

		/// The character is where it is as a guest, whatever the rules say.
		uint8 isVisitor = 0;

		/// Why the character is not where its group is.
		uint8 isGroupFull = 0;
		uint8 isGroupRulePaused = 0;

		/// Set if the dungeon the character logged out in is gone. It enters the world at this place instead.
		uint8 isMoved = 0;
		MapPlace place;

		/// Only with Queued.
		uint32 position = 0;

		void Write(io::Writer& writer) const
		{
			writer << io::write<uint8>(static_cast<uint8>(result)) << io::write<uint64>(node) << instance << io::write<uint8>(isVisitor) << io::write<uint8>(isGroupFull)
				<< io::write<uint8>(isGroupRulePaused) << io::write<uint8>(isMoved);
			place.Write(writer);
			writer << io::write<uint32>(position);
		}

		[[nodiscard]] bool Read(io::Reader& reader)
		{
			uint8 value = 0;
			if (!(reader >> io::read<uint8>(value) >> io::read<uint64>(node) >> instance >> io::read<uint8>(isVisitor) >> io::read<uint8>(isGroupFull)
				>> io::read<uint8>(isGroupRulePaused) >> io::read<uint8>(isMoved)) || value > static_cast<uint8>(PlacementResult::NoNode))
			{
				return false;
			}

			result = static_cast<PlacementResult>(value);
			return place.Read(reader) && reader >> io::read<uint32>(position);
		}
	};

	/// Worker to placement, after another hub has taken over: where a character is, or is on its way to.
	struct PlaceReturned
	{
		static constexpr MessageId Id = MessageId::PlaceReturned;

		uint64 character = 0;
		uint64 session = 0;

		/// Nil if the character waits in the login queue.
		InstanceId instance;

		/// The world node that runs the instance.
		NodeId node = 0;

		/// Language of the client, see LocaleIndex.
		uint8 locale = 0;

		/// Whether it has arrived there.
		uint8 isInWorld = 0;

		void Write(io::Writer& writer) const
		{
			writer << io::write<uint64>(character) << io::write<uint64>(session) << instance << io::write<uint32>(node) << io::write<uint8>(locale) << io::write<uint8>(isInWorld);
		}

		[[nodiscard]] bool Read(io::Reader& reader)
		{
			return static_cast<bool>(reader >> io::read<uint64>(character) >> io::read<uint64>(session) >> instance >> io::read<uint32>(node) >> io::read<uint8>(locale) >> io::read<uint8>(isInWorld));
		}
	};

	/// Request to placement: a session wants to enter a map with its character. Everything placement hears of the
	/// character from now on has to name this session. To be sent with PlacementLimit.
	struct PlaceCharacter
	{
		static constexpr MessageId Id = MessageId::PlaceCharacter;
		using Answer = CharacterPlaced;

		uint64 character = 0;
		uint64 session = 0;
		uint32 map = 0;

		/// Language of the client, see LocaleIndex.
		uint8 locale = 0;

		/// Whether the character enters the game, as opposed to changing maps.
		uint8 isLogin = 0;
		uint8 isGameMaster = 0;

		/// The instance to visit whatever the rules say, or nil.
		InstanceId wanted;

		/// Set when a dungeon is entered from outside: where the character comes from.
		uint8 hasEntrance = 0;
		MapPlace entrance;

		void Write(io::Writer& writer) const
		{
			writer << io::write<uint64>(character) << io::write<uint64>(session) << io::write<uint32>(map) << io::write<uint8>(locale) << io::write<uint8>(isLogin)
				<< io::write<uint8>(isGameMaster) << wanted << io::write<uint8>(hasEntrance);
			entrance.Write(writer);
		}

		[[nodiscard]] bool Read(io::Reader& reader)
		{
			return (reader >> io::read<uint64>(character) >> io::read<uint64>(session) >> io::read<uint32>(map) >> io::read<uint8>(locale) >> io::read<uint8>(isLogin)
				>> io::read<uint8>(isGameMaster) >> wanted >> io::read<uint8>(hasEntrance)) && entrance.Read(reader);
		}
	};

	/// Answer to HoldPlace.
	struct PlaceHeld
	{
		static constexpr MessageId Id = MessageId::PlaceHeld;

		uint8 isHeld = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint8>(isHeld); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint8>(isHeld); }
	};

	/// Request to placement: a character that is in the world is about to change maps, but does not leave before it is sure of a
	/// place. PlaceCharacter takes the place. To be sent with PlacementLimit.
	struct HoldPlace
	{
		static constexpr MessageId Id = MessageId::HoldPlace;
		using Answer = PlaceHeld;

		uint64 character = 0;
		uint64 session = 0;
		uint32 map = 0;

		/// Language of the client, see LocaleIndex.
		uint8 locale = 0;
		uint8 isGameMaster = 0;

		/// The instance to visit whatever the rules say, or nil.
		InstanceId wanted;

		void Write(io::Writer& writer) const
		{
			writer << io::write<uint64>(character) << io::write<uint64>(session) << io::write<uint32>(map) << io::write<uint8>(locale) << io::write<uint8>(isGameMaster) << wanted;
		}

		[[nodiscard]] bool Read(io::Reader& reader)
		{
			return reader >> io::read<uint64>(character) >> io::read<uint64>(session) >> io::read<uint32>(map) >> io::read<uint8>(locale) >> io::read<uint8>(isGameMaster) >> wanted;
		}
	};

	/// Worker to placement: the character stays where it is after all.
	struct DropHeldPlace
	{
		static constexpr MessageId Id = MessageId::DropHeldPlace;

		uint64 character = 0;
		uint64 session = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write<uint64>(session); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read<uint64>(session); }
	};

	/// Worker to placement: the world node has the character in the world, where placement sent it.
	struct CharacterArrived
	{
		static constexpr MessageId Id = MessageId::CharacterArrived;

		uint64 character = 0;
		uint64 session = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write<uint64>(session); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read<uint64>(session); }
	};

	/// Worker to placement: the world node did not take the character. Its place is free again.
	struct PlacementFailed
	{
		static constexpr MessageId Id = MessageId::PlacementFailed;

		uint64 character = 0;
		uint64 session = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write<uint64>(session); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read<uint64>(session); }
	};

	/// Worker to placement: the session is over for the character. It is out of the world, or does not want the place
	/// any more it asked for.
	struct LeavePlacement
	{
		static constexpr MessageId Id = MessageId::LeavePlacement;

		uint64 character = 0;
		uint64 session = 0;

		/// Whether it was in the world and did not leave it by itself.
		uint8 isConnectionLost = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write<uint64>(session) << io::write<uint8>(isConnectionLost); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read<uint64>(session) >> io::read<uint8>(isConnectionLost); }
	};

	/// Worker to placement: the player does not want to wait in the login queue any longer, or not to take the place it
	/// waited for.
	struct LeaveQueue
	{
		static constexpr MessageId Id = MessageId::LeaveQueue;

		uint64 character = 0;

		/// The session that was told to wait.
		uint64 session = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write<uint64>(session); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read<uint64>(session); }
	};

	/// Placement to the worker that asked: the character moved up in the login queue.
	struct QueueMoved
	{
		static constexpr MessageId Id = MessageId::QueueMoved;

		uint64 character = 0;
		uint64 session = 0;

		/// 0 if a place is held for the character now. It gets it with its next PlaceCharacter.
		uint32 position = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write<uint64>(session) << io::write<uint32>(position); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read<uint64>(session) >> io::read<uint32>(position); }
	};

	/// Worker to placement: a player wants new dungeon instances instead of those the character or its group has open.
	/// Answered with InstancesReset.
	struct ResetInstances
	{
		static constexpr MessageId Id = MessageId::ResetInstances;

		uint64 character = 0;
		uint64 session = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write<uint64>(session); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read<uint64>(session); }
	};

	/// Placement to the workers: what became of a reset, for one map.
	struct InstancesReset
	{
		static constexpr MessageId Id = MessageId::InstancesReset;

		/// The dungeon. Means nothing with NotGroupLeader and NothingToReset.
		uint32 map = 0;

		/// See game::instance_reset_result.
		uint8 result = 0;

		/// The characters of this worker that are to know.
		std::vector<uint64> recipients;

		void Write(io::Writer& writer) const
		{
			writer << io::write<uint32>(map) << io::write<uint8>(result);
			WriteList(writer, recipients);
		}

		[[nodiscard]] bool Read(io::Reader& reader) { return (reader >> io::read<uint32>(map) >> io::read<uint8>(result)) && ReadList(reader, recipients); }
	};

	/// How a character is sent to another shard.
	enum class MoveKind : uint8
	{
		/// As soon as that does not disturb it.
		WhenFree,

		/// Whatever it is doing.
		Forced,

		/// Whatever it is doing, and with a loading screen, because the other way did not work.
		ForcedLoadingScreen,

		/// At once, because a game master wants to go there.
		Now
	};

	/// Placement to the worker of a character: send it to another shard, instead of any other it was to go to.
	struct MoveCharacter
	{
		static constexpr MessageId Id = MessageId::MoveCharacter;

		uint64 character = 0;
		uint64 session = 0;

		/// Number of the attempt. MoveEnded and CancelMove name it.
		uint64 move = 0;

		InstanceId target;

		/// The world node of the target.
		NodeId node = 0;

		MoveKind kind = MoveKind::WhenFree;

		void Write(io::Writer& writer) const
		{
			writer << io::write<uint64>(character) << io::write<uint64>(session) << io::write<uint64>(move) << target << io::write<uint64>(node) << io::write<uint8>(static_cast<uint8>(kind));
		}

		[[nodiscard]] bool Read(io::Reader& reader)
		{
			uint8 value = 0;
			if (!(reader >> io::read<uint64>(character) >> io::read<uint64>(session) >> io::read<uint64>(move) >> target >> io::read<uint64>(node) >> io::read<uint8>(value)) || value > static_cast<uint8>(MoveKind::Now))
			{
				return false;
			}

			kind = static_cast<MoveKind>(value);
			return true;
		}
	};

	/// Placement to the worker of a character: it is to stay after all. Means nothing if the worker knows a newer move.
	struct CancelMove
	{
		static constexpr MessageId Id = MessageId::CancelMove;

		uint64 character = 0;
		uint64 session = 0;
		uint64 move = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write<uint64>(session) << io::write<uint64>(move); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read<uint64>(session) >> io::read<uint64>(move); }
	};

	/// Worker to placement: a character did not get to the shard it was to go to, and is still where it was.
	struct MoveEnded
	{
		static constexpr MessageId Id = MessageId::MoveEnded;

		uint64 character = 0;
		uint64 session = 0;
		uint64 move = 0;

		/// Whether it could have gone, but not in time. Otherwise something went wrong.
		uint8 isGivenUp = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write<uint64>(session) << io::write<uint64>(move) << io::write<uint8>(isGivenUp); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read<uint64>(session) >> io::read<uint64>(move) >> io::read<uint8>(isGivenUp); }
	};

	/// Worker to placement: a character has left its world node to go to another shard without a loading screen. It has its
	/// place there from now on. If the shard is gone, its node will say so.
	struct TakeReservedPlace
	{
		static constexpr MessageId Id = MessageId::TakeReservedPlace;

		uint64 character = 0;
		uint64 session = 0;
		InstanceId instance;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write<uint64>(session) << instance; }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read<uint64>(session) >> instance; }
	};

	/// Answer to OrderMove.
	struct MoveOrdered
	{
		static constexpr MessageId Id = MessageId::MoveOrdered;

		/// Whether MoveCharacter was sent. It arrives before this answer.
		uint8 isMoving = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint8>(isMoving); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint8>(isMoving); }
	};

	/// Request to placement: a game master wants to go to another shard of the map it is on.
	struct OrderMove
	{
		static constexpr MessageId Id = MessageId::OrderMove;
		using Answer = MoveOrdered;

		uint64 character = 0;
		uint64 session = 0;
		InstanceId target;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write<uint64>(session) << target; }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read<uint64>(session) >> target; }
	};

	/// Worker to placement: a player does not want to wait for the end of a closing shard.
	struct SwitchNow
	{
		static constexpr MessageId Id = MessageId::SwitchNow;

		uint64 character = 0;
		uint64 session = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write<uint64>(session); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read<uint64>(session); }
	};

	/// Placement to the worker of a character: what a player in a closing shard has to know. Comes after every arrival in one.
	struct ShardClosing
	{
		static constexpr MessageId Id = MessageId::ShardClosing;

		uint64 character = 0;
		uint64 session = 0;

		/// See game::world_closing_notice.
		uint8 notice = 0;

		/// Time that is left.
		uint32 seconds = 0;

		/// Who switches already, if the notice is GroupSwitches.
		uint64 other = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write<uint64>(session) << io::write<uint8>(notice) << io::write<uint32>(seconds) << io::write<uint64>(other); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read<uint64>(session) >> io::read<uint8>(notice) >> io::read<uint32>(seconds) >> io::read<uint64>(other); }
	};

	/// Answer to FindShard.
	struct ShardFound
	{
		static constexpr MessageId Id = MessageId::ShardFound;

		/// Nil if there is none, or more than one.
		InstanceId id;

		uint32 map = 0;
		NodeId node = 0;

		void Write(io::Writer& writer) const { writer << id << io::write<uint32>(map) << io::write<uint64>(node); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> id >> io::read<uint32>(map) >> io::read<uint64>(node); }
	};

	/// Request to placement: which shard has an id that starts like this?
	struct FindShard
	{
		static constexpr MessageId Id = MessageId::FindShard;
		using Answer = ShardFound;

		String prefix;

		void Write(io::Writer& writer) const { writer << io::write_dynamic_range<uint16>(prefix); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read_container<uint16>(prefix); }
	};

	/// A shard as a list shows it.
	struct ListedShard
	{
		InstanceId id;
		uint32 map = 0;
		NodeId node = 0;

		/// See ShardState.
		uint8 state = 0;

		uint32 players = 0;

		void Write(io::Writer& writer) const { writer << id << io::write<uint32>(map) << io::write<uint64>(node) << io::write<uint8>(state) << io::write<uint32>(players); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> id >> io::read<uint32>(map) >> io::read<uint64>(node) >> io::read<uint8>(state) >> io::read<uint32>(players); }
	};

	/// How many wait for a place on a map.
	struct ListedQueue
	{
		uint32 map = 0;
		uint32 length = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint32>(map) << io::write<uint32>(length); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint32>(map) >> io::read<uint32>(length); }
	};

	/// Answer to ListShards.
	struct ShardList
	{
		static constexpr MessageId Id = MessageId::ShardList;

		std::vector<ListedShard> shards;
		std::vector<ListedQueue> queues;

		void Write(io::Writer& writer) const
		{
			WriteList(writer, shards);
			WriteList(writer, queues);
		}

		[[nodiscard]] bool Read(io::Reader& reader) { return ReadList(reader, shards) && ReadList(reader, queues); }
	};

	/// Request to placement: all shards and login queues.
	struct ListShards
	{
		static constexpr MessageId Id = MessageId::ListShards;
		using Answer = ShardList;

		void Write(io::Writer&) const {}
		[[nodiscard]] bool Read(io::Reader&) { return true; }
	};

	/// A world node as a list shows it.
	struct ListedNode
	{
		NodeId id = 0;
		uint8 isRetiring = 0;
		uint32 players = 0;
		uint32 capacity = 0;
		uint32 shards = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(id) << io::write<uint8>(isRetiring) << io::write<uint32>(players) << io::write<uint32>(capacity) << io::write<uint32>(shards); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(id) >> io::read<uint8>(isRetiring) >> io::read<uint32>(players) >> io::read<uint32>(capacity) >> io::read<uint32>(shards); }
	};

	/// A dungeon instance as a list shows it.
	struct ListedDungeon
	{
		InstanceId id;
		uint32 map = 0;
		NodeId node = 0;
		uint32 players = 0;

		void Write(io::Writer& writer) const { writer << id << io::write<uint32>(map) << io::write<uint64>(node) << io::write<uint32>(players); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> id >> io::read<uint32>(map) >> io::read<uint64>(node) >> io::read<uint32>(players); }
	};

	/// Answer to ListNodes.
	struct NodeList
	{
		static constexpr MessageId Id = MessageId::NodeList;

		std::vector<ListedNode> nodes;
		std::vector<ListedDungeon> dungeons;

		void Write(io::Writer& writer) const
		{
			WriteList(writer, nodes);
			WriteList(writer, dungeons);
		}

		[[nodiscard]] bool Read(io::Reader& reader) { return ReadList(reader, nodes) && ReadList(reader, dungeons); }
	};

	/// Request to placement: all world nodes and dungeon instances.
	struct ListNodes
	{
		static constexpr MessageId Id = MessageId::ListNodes;
		using Answer = NodeList;

		void Write(io::Writer&) const {}
		[[nodiscard]] bool Read(io::Reader&) { return true; }
	};

	/// Answer to the orders below.
	struct OrderResult
	{
		static constexpr MessageId Id = MessageId::OrderResult;

		uint8 isDone = 0;

		/// There is no such shard or node.
		uint8 isUnknown = 0;

		/// Why it was not done, in English, if there is more to say about it.
		String refusal;

		/// How long the players have.
		uint32 seconds = 0;

		/// Only for RetireNode: how many players have to leave, and how many shards open for them.
		uint32 players = 0;

		uint32 newShards = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint8>(isDone) << io::write<uint8>(isUnknown) << io::write_dynamic_range<uint16>(refusal) << io::write<uint32>(seconds) << io::write<uint32>(players) << io::write<uint32>(newShards); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint8>(isDone) >> io::read<uint8>(isUnknown) >> io::read_container<uint16>(refusal) >> io::read<uint32>(seconds) >> io::read<uint32>(players) >> io::read<uint32>(newShards); }
	};

	/// Request to placement: close a shard with everybody inside.
	struct CloseShard
	{
		static constexpr MessageId Id = MessageId::CloseShard;
		using Answer = OrderResult;

		/// How the id of the shard starts.
		String prefix;

		/// Time for the players, or ConfiguredCountdown.
		uint32 seconds = ConfiguredCountdown;

		void Write(io::Writer& writer) const { writer << io::write_dynamic_range<uint16>(prefix) << io::write<uint32>(seconds); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read_container<uint16>(prefix) >> io::read<uint32>(seconds); }
	};

	/// Request to placement: a shard is to take no new players, and to close once it is empty.
	struct DrainShard
	{
		static constexpr MessageId Id = MessageId::DrainShard;
		using Answer = OrderResult;

		/// How the id of the shard starts.
		String prefix;

		void Write(io::Writer& writer) const { writer << io::write_dynamic_range<uint16>(prefix); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read_container<uint16>(prefix); }
	};

	/// Request to placement: take a world node out of the pool.
	struct RetireNode
	{
		static constexpr MessageId Id = MessageId::RetireNode;
		using Answer = OrderResult;

		NodeId node = 0;

		/// Time for the players, or ConfiguredCountdown.
		uint32 seconds = ConfiguredCountdown;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(node) << io::write<uint32>(seconds); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(node) >> io::read<uint32>(seconds); }
	};

	/// The limits of shards, for whoever watches the realm.
	struct DescribedLimits
	{
		uint32 maxShardsPerMap = 1;
		uint32 softLimit = 0;
		uint32 hardLimit = 0;
		uint8 isAutoMerging = 0;

		/// In seconds.
		uint32 closeCountdown = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint32>(maxShardsPerMap) << io::write<uint32>(softLimit) << io::write<uint32>(hardLimit) << io::write<uint8>(isAutoMerging) << io::write<uint32>(closeCountdown); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint32>(maxShardsPerMap) >> io::read<uint32>(softLimit) >> io::read<uint32>(hardLimit) >> io::read<uint8>(isAutoMerging) >> io::read<uint32>(closeCountdown); }
	};

	/// A world node with everything there is to know about it.
	struct DescribedNode
	{
		NodeId id = 0;
		uint8 isRetiring = 0;
		uint32 players = 0;
		uint32 capacity = 0;
		uint32 shards = 0;

		/// Everything that runs there, shards included.
		uint32 instances = 0;
		std::vector<uint32> maps;

		/// Characters in dungeons on the node.
		std::vector<uint64> dungeonPlayers;

		void Write(io::Writer& writer) const
		{
			writer << io::write<uint64>(id) << io::write<uint8>(isRetiring) << io::write<uint32>(players) << io::write<uint32>(capacity) << io::write<uint32>(shards) << io::write<uint32>(instances);
			WriteList(writer, maps);
			WriteList(writer, dungeonPlayers);
		}

		[[nodiscard]] bool Read(io::Reader& reader)
		{
			return reader >> io::read<uint64>(id) >> io::read<uint8>(isRetiring) >> io::read<uint32>(players) >> io::read<uint32>(capacity) >> io::read<uint32>(shards) >> io::read<uint32>(instances)
				&& ReadList(reader, maps) && ReadList(reader, dungeonPlayers);
		}
	};

	/// How many players of a language are somewhere.
	struct LocalePlayers
	{
		/// See LocaleIndex.
		uint8 locale = 0;
		uint32 players = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint8>(locale) << io::write<uint32>(players); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint8>(locale) >> io::read<uint32>(players); }
	};

	/// A shard with everything there is to know about it.
	struct DescribedShard
	{
		InstanceId id;
		uint32 map = 0;
		NodeId node = 0;

		/// See ShardState.
		uint8 state = 0;
		uint32 players = 0;

		/// Whether a countdown runs, and how many seconds are left.
		uint8 isClosing = 0;
		uint32 closesIn = 0;
		std::vector<LocalePlayers> languages;

		void Write(io::Writer& writer) const
		{
			writer << id << io::write<uint32>(map) << io::write<uint64>(node) << io::write<uint8>(state) << io::write<uint32>(players) << io::write<uint8>(isClosing) << io::write<uint32>(closesIn);
			WriteList(writer, languages);
		}

		[[nodiscard]] bool Read(io::Reader& reader)
		{
			return reader >> id >> io::read<uint32>(map) >> io::read<uint64>(node) >> io::read<uint8>(state) >> io::read<uint32>(players) >> io::read<uint8>(isClosing) >> io::read<uint32>(closesIn)
				&& ReadList(reader, languages);
		}
	};

	/// Answer to DescribeCluster.
	struct ClusterDescription
	{
		static constexpr MessageId Id = MessageId::ClusterDescription;

		DescribedLimits limits;
		std::vector<DescribedNode> nodes;
		std::vector<DescribedShard> shards;
		std::vector<ListedDungeon> dungeons;
		std::vector<ListedQueue> queues;

		void Write(io::Writer& writer) const
		{
			limits.Write(writer);
			WriteList(writer, nodes);
			WriteList(writer, shards);
			WriteList(writer, dungeons);
			WriteList(writer, queues);
		}

		[[nodiscard]] bool Read(io::Reader& reader)
		{
			return limits.Read(reader) && ReadList(reader, nodes) && ReadList(reader, shards) && ReadList(reader, dungeons) && ReadList(reader, queues);
		}
	};

	/// Request to placement: everything about nodes, shards, dungeons, limits and queues. For whoever watches the realm.
	struct DescribeCluster
	{
		static constexpr MessageId Id = MessageId::DescribeCluster;
		using Answer = ClusterDescription;

		void Write(io::Writer&) const {}
		[[nodiscard]] bool Read(io::Reader&) { return true; }
	};

	/// Request to placement: a retiring world node is to stay.
	struct KeepNode
	{
		static constexpr MessageId Id = MessageId::KeepNode;
		using Answer = OrderResult;

		NodeId node = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(node); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(node); }
	};
}
