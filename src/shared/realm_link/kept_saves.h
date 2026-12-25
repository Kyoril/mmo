// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "character_stay.h"
#include "worker_id.h"

#include "binary_io/reader.h"
#include "binary_io/writer.h"

#include <utility>
#include <vector>

namespace mmo
{
	/// From a world node to the hub: what it keeps for a worker whose link is given up.
	struct WorkerLinkReport
	{
		WorkerId worker = 0;
		uint64 link = 0;

		/// Characters whose last saves were not confirmed.
		std::vector<std::pair<uint64, CharacterStay>> kept;

		void Write(io::Writer& writer) const
		{
			writer << io::write<uint16>(worker) << io::write<uint64>(link) << io::write<uint32>(static_cast<uint32>(kept.size()));
			for (const auto& [character, stay] : kept)
			{
				writer << io::write<uint64>(character);
				stay.Write(writer);
			}
		}

		[[nodiscard]] bool Read(io::Reader& reader)
		{
			uint32 count = 0;
			reader >> io::read<uint16>(worker) >> io::read<uint64>(link) >> io::read<uint32>(count);
			for (uint32 i = 0; i < count && reader; ++i)
			{
				auto& [character, stay] = kept.emplace_back();
				reader >> io::read<uint64>(character);
				if (!stay.Read(reader))
				{
					return false;
				}
			}
			return static_cast<bool>(reader);
		}
	};

	/// Names what a world node keeps of a character.
	struct KeptStay
	{
		uint64 character = 0;
		CharacterStay stay;

		void Write(io::Writer& writer) const
		{
			writer << io::write<uint64>(character);
			stay.Write(writer);
		}

		[[nodiscard]] bool Read(io::Reader& reader) { return (reader >> io::read<uint64>(character)) && stay.Read(reader); }
	};

	/// From a world node to any worker: what it kept of a character, to be written in this order.
	struct KeptSaves
	{
		struct Save
		{
			/// See auth::realm_world_packet::SaveDone.
			uint8 opCode = 0;

			/// The packet from behind the character.
			std::vector<char> content;
		};

		KeptStay of;

		/// The session number to write with.
		uint64 session = 0;
		std::vector<Save> saves;

		void Write(io::Writer& writer) const
		{
			of.Write(writer);
			writer << io::write<uint64>(session) << io::write<uint32>(static_cast<uint32>(saves.size()));
			for (const Save& save : saves)
			{
				writer << io::write<uint8>(save.opCode) << io::write_dynamic_range<uint32>(save.content);
			}
		}

		[[nodiscard]] bool Read(io::Reader& reader)
		{
			uint32 count = 0;
			if (!of.Read(reader) || !(reader >> io::read<uint64>(session) >> io::read<uint32>(count)))
			{
				return false;
			}
			for (uint32 i = 0; i < count && reader; ++i)
			{
				Save& save = saves.emplace_back();
				reader >> io::read<uint8>(save.opCode) >> io::read_container<uint32>(save.content);
			}
			return static_cast<bool>(reader);
		}
	};
}
