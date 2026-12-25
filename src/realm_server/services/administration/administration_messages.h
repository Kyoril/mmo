// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/constants.h"
#include "messaging/message_bus.h"

namespace mmo
{
	/// How long a change of a character may take: it waits for the character, which can take 15 seconds.
	constexpr GameTime CharacterChangeLimit = 25 * constants::OneSecond;

	enum class CharacterAction : uint8
	{
		/// What a player does with a character: it can be restored.
		Delete,
		Restore,
		Rename,

		/// Removes the character from the database for good. Has to stay the last one.
		Purge
	};

	enum class CharacterChangeResult : uint8
	{
		Done,
		NotFound,
		InvalidName,
		NameInUse,

		/// Somebody still has the character. Nothing was changed.
		Busy,
		NotDeleted,
		AlreadyDeleted,

		/// The database or a service failed. Has to stay the last one.
		Failed
	};

	/// Answer to ChangeCharacter.
	struct CharacterChanged
	{
		static constexpr MessageId Id = MessageId::CharacterChanged;

		CharacterChangeResult result = CharacterChangeResult::Failed;

		void Write(io::Writer& writer) const { writer << io::write<uint8>(result); }

		[[nodiscard]] bool Read(io::Reader& reader)
		{
			uint8 value = 0;
			reader >> io::read<uint8>(value);
			result = static_cast<CharacterChangeResult>(value);
			return reader && result <= CharacterChangeResult::Failed;
		}
	};

	/// To a worker, any one: changes a character. Who plays it is kicked.
	struct ChangeCharacter
	{
		static constexpr MessageId Id = MessageId::ChangeCharacter;
		using Answer = CharacterChanged;

		CharacterAction action = CharacterAction::Delete;
		uint64 character = 0;

		/// The new name. Can be empty for Restore, which means the old one.
		String name;

		/// Whether Purge takes a character that is not deleted.
		uint8 isForced = 0;

		void Write(io::Writer& writer) const
		{
			writer << io::write<uint8>(action) << io::write<uint64>(character) << io::write_dynamic_range<uint8>(name) << io::write<uint8>(isForced);
		}

		[[nodiscard]] bool Read(io::Reader& reader)
		{
			uint8 value = 0;
			reader >> io::read<uint8>(value) >> io::read<uint64>(character) >> io::read_container<uint8>(name) >> io::read<uint8>(isForced);
			action = static_cast<CharacterAction>(value);
			return reader && action <= CharacterAction::Purge;
		}
	};
}
