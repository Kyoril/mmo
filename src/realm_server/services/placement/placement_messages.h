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
}
