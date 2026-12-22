// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "enter_node.h"

#include "binary_io/reader.h"
#include "binary_io/writer.h"

namespace mmo
{
	namespace game
	{
		io::Writer& operator<<(io::Writer& writer, const EnterNodeData& data)
		{
			writer << io::write<uint8>(data.isDirect ? 1 : 0);
			if (data.isDirect)
			{
				writer
					<< io::write_dynamic_range<uint8>(data.address)
					<< io::write<uint16>(data.port)
					<< io::write<uint64>(data.ticketId)
					<< io::write<uint64>(data.characterId);
			}
			return writer;
		}

		io::Reader& operator>>(io::Reader& reader, EnterNodeData& data)
		{
			data = EnterNodeData();

			uint8 isDirect = 0;
			if (!(reader >> io::read<uint8>(isDirect)) || isDirect == 0)
			{
				return reader;
			}

			data.isDirect = true;
			return reader
				>> io::read_container<uint8>(data.address)
				>> io::read<uint16>(data.port)
				>> io::read<uint64>(data.ticketId)
				>> io::read<uint64>(data.characterId);
		}
	}
}
