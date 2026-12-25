// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "game/character_customization/customizable_avatar_definition.h"
#include "game/spell_target_map.h"
#include "binary_io/memory_source.h"
#include "binary_io/reader.h"
#include "binary_io/vector_sink.h"
#include "binary_io/writer.h"

#include "catch.hpp"

#include <limits>
#include <vector>

using namespace mmo;

namespace
{
	/// Writes a configuration and reads it again.
	bool Transfer(const AvatarConfiguration& configuration, AvatarConfiguration& received)
	{
		std::vector<char> buffer;
		io::VectorSink sink(buffer);
		io::Writer writer(sink);
		writer << configuration;

		io::MemorySource source(buffer);
		io::Reader reader(source);
		reader >> received;
		return static_cast<bool>(reader);
	}
}

TEST_CASE("An avatar configuration of a client has a limited size", "[client_input]")
{
	AvatarConfiguration configuration;
	AvatarConfiguration received;

	SECTION("A usual one is read")
	{
		configuration.chosenOptionPerGroup[1] = 5;
		configuration.scalarValues[2] = 0.5f;
		REQUIRE(Transfer(configuration, received));
		CHECK(received.chosenOptionPerGroup.at(1) == 5);
		CHECK(received.scalarValues.at(2) == 0.5f);
	}

	SECTION("The largest one is read, one more entry is not")
	{
		for (uint32 i = 0; i < AvatarConfiguration::MaxEntries; ++i)
		{
			configuration.chosenOptionPerGroup[i] = i;
			configuration.scalarValues[i] = 1.0f;
		}
		CHECK(Transfer(configuration, received));

		SECTION("Options")
		{
			configuration.chosenOptionPerGroup[AvatarConfiguration::MaxEntries] = 1;
			CHECK_FALSE(Transfer(configuration, received));
		}

		SECTION("Scalars")
		{
			configuration.scalarValues[AvatarConfiguration::MaxEntries] = 1.0f;
			CHECK_FALSE(Transfer(configuration, received));
		}
	}

	SECTION("A value that is no number is refused")
	{
		configuration.scalarValues[1] = std::numeric_limits<float>::quiet_NaN();
		CHECK_FALSE(Transfer(configuration, received));
	}
}

TEST_CASE("Of the spell targets of a client only the unit and the object count", "[client_input]")
{
	// Unit, destination location and a text, as only a modified client would send them
	std::vector<char> buffer;
	io::VectorSink sink(buffer);
	io::Writer writer(sink);
	writer
		<< io::write<uint32>(spell_cast_target_flags::Unit | spell_cast_target_flags::DestLocation | spell_cast_target_flags::String)
		<< io::write_packed_guid(0x1234)
		<< io::write<float>(1.0f) << io::write<float>(2.0f) << io::write<float>(3.0f)
		<< io::write_dynamic_range<uint8>(String("text"));

	SpellTargetMap targets;
	io::MemorySource source(buffer);
	io::Reader reader(source);
	reader >> targets;
	REQUIRE(targets.HasDestTarget());

	targets.KeepObjectTargetsOnly();

	CHECK(targets.GetTargetMap() == spell_cast_target_flags::Unit);
	CHECK(targets.GetUnitTarget() == 0x1234);
	CHECK_FALSE(targets.HasDestTarget());
	CHECK_FALSE(targets.HasStringTarget());
	CHECK(targets.GetStringTarget().empty());
}
