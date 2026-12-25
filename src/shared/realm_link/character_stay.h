// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "binary_io/reader.h"
#include "binary_io/writer.h"

#include <compare>

namespace mmo
{
	/// One stay of a character on a world node. Later stays are greater.
	struct CharacterStay
	{
		/// The session number the character had, see CharacterRegistry.
		uint64 session = 0;

		/// Rises with every node the character is sent to in this session.
		uint32 number = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(session) << io::write<uint32>(number); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint64>(session) >> io::read<uint32>(number)); }

		auto operator<=>(const CharacterStay& other) const = default;
	};
}
