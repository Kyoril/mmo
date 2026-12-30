// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "character_transit.h"

#include "binary_io/reader.h"
#include "binary_io/writer.h"

namespace mmo
{
	io::Writer& operator<<(io::Writer& writer, const CharacterTransit& data)
	{
		return writer
			<< data.movement
			<< io::write<uint8>(data.standState)
			<< io::write<float>(data.vigor)
			<< io::write<float>(data.breath);
	}

	io::Reader& operator>>(io::Reader& reader, CharacterTransit& data)
	{
		return reader
			>> data.movement
			>> io::read<uint8>(data.standState)
			>> io::read<float>(data.vigor)
			>> io::read<float>(data.breath);
	}
}
