// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "messaging/message_bus.h"

namespace mmo
{
	/// What others see of a character, whether they are near it or not.
	struct CharacterProfile
	{
		String name;
		uint8 level = 0;
		uint32 raceId = 0;
		uint32 classId = 0;

		void Write(io::Writer& writer) const
		{
			writer << io::write_dynamic_range<uint8>(name) << io::write<uint8>(level) << io::write<uint32>(raceId) << io::write<uint32>(classId);
		}

		[[nodiscard]] bool Read(io::Reader& reader)
		{
			return reader >> io::read_container<uint8>(name) >> io::read<uint8>(level) >> io::read<uint32>(raceId) >> io::read<uint32>(classId);
		}
	};

	/// Worker to directory: a session now plays this character.
	struct CharacterEntered
	{
		static constexpr MessageId Id = MessageId::CharacterEntered;

		uint64 character = 0;

		/// Identifies the session among all sessions its worker ever had.
		uint64 session = 0;
		CharacterProfile profile;

		void Write(io::Writer& writer) const
		{
			writer << io::write<uint64>(character) << io::write<uint64>(session);
			profile.Write(writer);
		}

		[[nodiscard]] bool Read(io::Reader& reader)
		{
			return (reader >> io::read<uint64>(character) >> io::read<uint64>(session)) && profile.Read(reader);
		}
	};

	/// Worker to directory: the session no longer plays this character.
	struct CharacterLeft
	{
		static constexpr MessageId Id = MessageId::CharacterLeft;

		uint64 character = 0;
		uint64 session = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write<uint64>(session); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read<uint64>(session); }
	};

	/// Event of the directory: a character is online in this session. Comes again, without the character having
	/// been offline, when it has a newer session.
	struct CharacterOnline
	{
		static constexpr MessageId Id = MessageId::CharacterOnline;

		uint64 character = 0;
		WorkerId worker = 0;
		uint64 session = 0;
		CharacterProfile profile;

		void Write(io::Writer& writer) const
		{
			writer << io::write<uint64>(character) << io::write<uint16>(worker) << io::write<uint64>(session);
			profile.Write(writer);
		}

		[[nodiscard]] bool Read(io::Reader& reader)
		{
			return (reader >> io::read<uint64>(character) >> io::read<uint16>(worker) >> io::read<uint64>(session)) && profile.Read(reader);
		}
	};

	/// Worker to directory: the character entered the world after logging in. Until then the login can still fail.
	struct CharacterReachedWorld
	{
		static constexpr MessageId Id = MessageId::CharacterReachedWorld;

		uint64 character = 0;
		uint64 session = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write<uint64>(session); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read<uint64>(session); }
	};

	/// Event of the directory: the session of a character that is online is in the world. Follows CharacterOnline.
	struct CharacterInWorld
	{
		static constexpr MessageId Id = MessageId::CharacterInWorld;

		uint64 character = 0;
		WorkerId worker = 0;
		uint64 session = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write<uint16>(worker) << io::write<uint64>(session); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read<uint16>(worker) >> io::read<uint64>(session); }
	};

	/// Worker to directory: the character has another level now.
	struct CharacterLeveled
	{
		static constexpr MessageId Id = MessageId::CharacterLeveled;

		uint64 character = 0;
		uint64 session = 0;
		uint8 level = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write<uint64>(session) << io::write<uint8>(level); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read<uint64>(session) >> io::read<uint8>(level); }
	};

	/// Event of the directory: a character that is online has another level now.
	struct CharacterLevelChanged
	{
		static constexpr MessageId Id = MessageId::CharacterLevelChanged;

		uint64 character = 0;
		uint8 level = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write<uint8>(level); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read<uint8>(level); }
	};

	/// Worker to directory: the character is being deleted.
	struct DeleteCharacter
	{
		static constexpr MessageId Id = MessageId::DeleteCharacter;

		uint64 character = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint64>(character)); }
	};

	/// Event of the directory: a character is gone for good. Everybody forgets what refers to it.
	struct CharacterDeleted
	{
		static constexpr MessageId Id = MessageId::CharacterDeleted;

		uint64 character = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint64>(character)); }
	};

	/// Event of the directory: this session of a character is over. The character may still be online in another
	/// one, so a receiver has to compare the session with the one it knows.
	struct CharacterOffline
	{
		static constexpr MessageId Id = MessageId::CharacterOffline;

		uint64 character = 0;
		WorkerId worker = 0;
		uint64 session = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(character) << io::write<uint16>(worker) << io::write<uint64>(session); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint64>(character) >> io::read<uint16>(worker) >> io::read<uint64>(session); }
	};

	/// Answer of the directory to FindCharacter.
	struct CharacterFound
	{
		static constexpr MessageId Id = MessageId::CharacterFound;

		/// If not set, the other fields mean nothing.
		bool isOnline = false;
		uint64 character = 0;
		WorkerId worker = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint8>(isOnline) << io::write<uint64>(character) << io::write<uint16>(worker); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint8>(isOnline) >> io::read<uint64>(character) >> io::read<uint16>(worker); }
	};

	/// Request to the directory: who is online under this name? Upper and lower case count.
	struct FindCharacter
	{
		static constexpr MessageId Id = MessageId::FindCharacter;
		using Answer = CharacterFound;

		String name;

		void Write(io::Writer& writer) const { writer << io::write_dynamic_range<uint8>(name); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read_container<uint8>(name); }
	};

	/// Worker to worker: show this whisper to one of your players. Ignored if the player is gone.
	struct DeliverWhisper
	{
		static constexpr MessageId Id = MessageId::DeliverWhisper;

		uint64 recipient = 0;
		uint64 sender = 0;
		String text;

		void Write(io::Writer& writer) const
		{
			writer << io::write<uint64>(recipient) << io::write<uint64>(sender) << io::write_dynamic_range<uint16>(text);
		}

		[[nodiscard]] bool Read(io::Reader& reader)
		{
			return reader >> io::read<uint64>(recipient) >> io::read<uint64>(sender) >> io::read_container<uint16>(text);
		}
	};
}
