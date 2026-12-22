// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "game/subsystem.h"
#include "game/tutorial_state.h"
#include "binary_io/memory_source.h"
#include "binary_io/reader.h"
#include "binary_io/vector_sink.h"
#include "binary_io/writer.h"

#include "catch.hpp"

using namespace mmo;

namespace
{
	std::vector<char> Serialize(const game::TutorialState& state)
	{
		std::vector<char> buffer;
		io::VectorSink sink{ buffer };
		io::Writer writer{ sink };
		writer << state;
		return buffer;
	}
}

TEST_CASE("The tutorial state arrives as it was sent", "[tutorial]")
{
	game::TutorialState out;
	out.enabled = false;
	out.introQuestRewarded = true;
	out.completedLessons = { 1, 20, game::MaxTutorialLessonId };
	const std::vector<char> buffer = Serialize(out);

	io::MemorySource source{ buffer.data(), buffer.data() + buffer.size() };
	io::Reader reader{ source };
	game::TutorialState in;
	REQUIRE(reader >> in);
	CHECK_FALSE(in.enabled);
	CHECK(in.introQuestRewarded);
	CHECK(in.completedLessons == out.completedLessons);
}

TEST_CASE("An account without progress has the tutorial on", "[tutorial]")
{
	const std::vector<char> buffer = Serialize(game::TutorialState{});

	io::MemorySource source{ buffer.data(), buffer.data() + buffer.size() };
	io::Reader reader{ source };
	game::TutorialState in;
	in.enabled = false;
	REQUIRE(reader >> in);
	CHECK(in.enabled);
	CHECK_FALSE(in.introQuestRewarded);
	CHECK(in.completedLessons.empty());
}

TEST_CASE("A tutorial state cut off inside the lesson list is refused", "[tutorial]")
{
	game::TutorialState out;
	out.completedLessons = { 1, 20, 21 };
	const std::vector<char> buffer = Serialize(out);

	io::MemorySource source{ buffer.data(), buffer.data() + buffer.size() - 1 };
	io::Reader reader{ source };
	game::TutorialState in;
	reader >> in;
	CHECK_FALSE(reader);
}

TEST_CASE("The tutorial is a subsystem of the realm", "[tutorial]")
{
	game::Subsystem subsystem = game::subsystem::BugReport;
	REQUIRE(game::FindSubsystemByName("TUTORIAL", subsystem));
	CHECK(subsystem == game::subsystem::Tutorial);
	CHECK(game::GetSubsystemOwner(subsystem) == game::subsystem_owner::Realm);
}
