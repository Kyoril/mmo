// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "messaging/message_bus.h"
#include "messaging/message_lists.h"

#include <vector>

namespace mmo
{
	/// Event of the guild service: these characters are in this guild now, online or not. Comes for every guild
	/// after the start and at every change.
	struct GuildChanged
	{
		static constexpr MessageId Id = MessageId::GuildChanged;

		/// 0 if the characters are in no guild any more.
		uint64 guild = 0;
		std::vector<uint64> characters;

		void Write(io::Writer& writer) const
		{
			writer << io::write<uint64>(guild);
			WriteList(writer, characters);
		}

		[[nodiscard]] bool Read(io::Reader& reader) { return (reader >> io::read<uint64>(guild)) && ReadList(reader, characters); }
	};
}
