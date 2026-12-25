// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "realm_server/sessions/session_index.h"

using namespace mmo;

namespace
{
	struct Session
	{
	};
}

TEST_CASE("A session is found by guid and name", "[session_index]")
{
	SessionIndex<Session> index;
	Session anna;
	index.SetCharacter(anna, 10, "Anna");

	CHECK(index.FindByCharacter(10) == &anna);
	CHECK(index.FindByCharacterName("Anna") == &anna);
	CHECK(index.FindByCharacterName("anna") == nullptr);
	CHECK(index.FindByCharacter(11) == nullptr);
}

TEST_CASE("The newer of two sessions of a character is found", "[session_index]")
{
	SessionIndex<Session> index;
	Session older;
	Session newer;
	for (Session* session : { &older, &newer })
	{
		index.SetCharacter(*session, 10, "Anna");
	}

	CHECK(index.FindByCharacter(10) == &newer);
	CHECK(index.FindByCharacterName("Anna") == &newer);

	SECTION("and still when the older one goes")
	{
		index.Remove(older);
		CHECK(index.FindByCharacter(10) == &newer);
	}
	SECTION("and the older one again when the newer one goes")
	{
		index.Remove(newer);
		CHECK(index.FindByCharacter(10) == &older);
		CHECK(index.FindByCharacterName("Anna") == &older);
	}
}

TEST_CASE("A session whose character is cleared is not found", "[session_index]")
{
	SessionIndex<Session> index;
	Session anna;
	index.SetCharacter(anna, 10, "Anna");
	index.ClearCharacter(anna);

	CHECK(index.FindByCharacter(10) == nullptr);
	CHECK(index.FindByCharacterName("Anna") == nullptr);
}

TEST_CASE("Setting another character forgets the first", "[session_index]")
{
	SessionIndex<Session> index;
	Session anna;
	index.SetCharacter(anna, 10, "Anna");
	index.SetCharacter(anna, 11, "Annika");

	CHECK(index.FindByCharacter(10) == nullptr);
	CHECK(index.FindByCharacterName("Anna") == nullptr);
	CHECK(index.FindByCharacter(11) == &anna);
}

TEST_CASE("Removing forgets every key", "[session_index]")
{
	SessionIndex<Session> index;
	Session anna;
	index.SetCharacter(anna, 10, "Anna");
	index.Remove(anna);

	CHECK(index.FindByCharacter(10) == nullptr);
	CHECK(index.FindByCharacterName("Anna") == nullptr);
}

TEST_CASE("Removing an unknown session changes nothing", "[session_index]")
{
	SessionIndex<Session> index;
	Session anna;
	Session stranger;
	index.SetCharacter(anna, 10, "Anna");
	index.Remove(stranger);
	index.ClearCharacter(stranger);

	CHECK(index.FindByCharacter(10) == &anna);
}
