// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "game/game.h"
#include "messaging/message_bus.h"

namespace mmo
{
	/// Where a character is. The instance is nil if it is not known.
	struct CharacterPlace
	{
		uint32 map = 0;
		float x = 0.0f;
		float y = 0.0f;
		float z = 0.0f;
		float facing = 0.0f;
		InstanceId instance;

		friend io::Writer& operator<<(io::Writer& writer, const CharacterPlace& place)
		{
			return writer << io::write<uint32>(place.map) << io::write<float>(place.x) << io::write<float>(place.y) << io::write<float>(place.z) << io::write<float>(place.facing) << place.instance;
		}

		friend io::Reader& operator>>(io::Reader& reader, CharacterPlace& place)
		{
			return reader >> io::read<uint32>(place.map) >> io::read<float>(place.x) >> io::read<float>(place.y) >> io::read<float>(place.z) >> io::read<float>(place.facing) >> place.instance;
		}
	};

	/// Answer of a worker to AskWhereabouts.
	struct Whereabouts
	{
		static constexpr MessageId Id = MessageId::Whereabouts;

		/// Not set if the character is not in the world at the moment.
		bool isKnown = false;
		CharacterPlace place;

		void Write(io::Writer& writer) const { writer << io::write<uint8>(isKnown) << place; }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint8>(isKnown) >> place); }
	};

	/// Request to the worker of a character: where is it right now?
	struct AskWhereabouts
	{
		static constexpr MessageId Id = MessageId::AskWhereabouts;
		using Answer = Whereabouts;

		uint64 character = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint64>(character)); }
	};

	/// Order to the worker of a character: teleport it there.
	struct SummonCharacter
	{
		static constexpr MessageId Id = MessageId::SummonCharacter;

		uint64 character = 0;
		CharacterPlace place;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << place; }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint64>(character) >> place); }
	};

	/// To the worker of the target: a character follows it into every instance from now on, or no longer.
	struct FollowCharacter
	{
		static constexpr MessageId Id = MessageId::FollowCharacter;

		uint64 follower = 0;
		uint64 target = 0;
		bool isFollowing = false;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(follower) << io::write<uint64>(target) << io::write<uint8>(isFollowing); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint64>(follower) >> io::read<uint64>(target) >> io::read<uint8>(isFollowing)); }
	};

	/// To the worker of a follower: the target is in this instance. Sent at once, and after every arrival of the target.
	struct FollowedPlace
	{
		static constexpr MessageId Id = MessageId::FollowedPlace;

		uint64 follower = 0;
		uint64 target = 0;
		uint32 map = 0;

		/// Nil while the target is on its way.
		InstanceId instance;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(follower) << io::write<uint64>(target) << io::write<uint32>(map) << instance; }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint64>(follower) >> io::read<uint64>(target) >> io::read<uint32>(map) >> instance); }
	};

	/// To the worker of a follower: the target left the world, so there is nobody to follow any more.
	struct FollowedLeft
	{
		static constexpr MessageId Id = MessageId::FollowedLeft;

		uint64 follower = 0;
		uint64 target = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(follower) << io::write<uint64>(target); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint64>(follower) >> io::read<uint64>(target)); }
	};
}
