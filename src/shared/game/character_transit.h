// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "movement_info.h"

#include "base/typedefs.h"

namespace io
{
	class Reader;
	class Writer;
}

namespace mmo
{
	/// What a character takes along to another shard besides everything that is saved. A character
	/// that logs in or changes the map starts without it: standing, still, with full Vigor and full breath.
	struct CharacterTransit
	{
		/// Position, facing and movement the old world node knew last.
		MovementInfo movement;

		/// Value of unit_stand_state.
		uint8 standState { 0 };

		/// Below 0 if the character has no Vigor pool.
		float vigor { 0.0f };

		/// Filled share of the breath, from 0 to 1.
		float breath { 1.0f };
	};

	io::Writer& operator<<(io::Writer& writer, const CharacterTransit& data);
	io::Reader& operator>>(io::Reader& reader, CharacterTransit& data);
}
