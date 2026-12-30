// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "binary_io/memory_source.h"
#include "binary_io/reader.h"
#include "binary_io/string_sink.h"
#include "binary_io/writer.h"
#include "game/character_transit.h"

using namespace mmo;

namespace
{
	std::string Write(const CharacterTransit& data)
	{
		std::string buffer;
		io::StringSink sink(buffer);
		io::Writer writer(sink);
		writer << data;
		return buffer;
	}

	CharacterTransit MakeTransit()
	{
		CharacterTransit data;
		data.movement.movementFlags = movement_flags::Forward | movement_flags::Swimming;
		data.movement.position = Vector3(1.5f, -2.0f, 3.25f);
		data.movement.facing = Radian(1.25f);
		data.standState = 3;
		data.vigor = 0.37f;
		data.breath = 0.62f;
		return data;
	}
}

TEST_CASE("A character's transit state survives the way to the other node", "[character_transit]")
{
	const std::string buffer = Write(MakeTransit());
	io::MemorySource source(buffer);
	io::Reader reader(source);

	CharacterTransit read;
	reader >> read;

	REQUIRE(reader);
	CHECK(source.end());
	CHECK(read.movement.movementFlags == (movement_flags::Forward | movement_flags::Swimming));
	CHECK(read.movement.position == Vector3(1.5f, -2.0f, 3.25f));
	CHECK(read.movement.facing.GetValueRadians() == Approx(1.25f));
	CHECK(read.standState == 3);
	CHECK(read.vigor == Approx(0.37f));
	CHECK(read.breath == Approx(0.62f));
}

TEST_CASE("A truncated transit state cannot be read", "[character_transit]")
{
	std::string buffer = Write(MakeTransit());
	REQUIRE_FALSE(buffer.empty());
	buffer.pop_back();

	io::MemorySource source(buffer);
	io::Reader reader(source);
	CharacterTransit read;
	reader >> read;

	CHECK_FALSE(reader);
}
