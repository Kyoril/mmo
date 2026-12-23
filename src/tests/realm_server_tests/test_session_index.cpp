// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "realm_server/session_index.h"

using namespace mmo;

namespace
{
	struct Session
	{
	};
}

TEST_CASE("A session is found by guid, name and account", "[session_index]")
{
	SessionIndex<Session> index;
	Session anna;
	Session bert;
	index.SetAccount(anna, 1, "ANNA");
	index.SetCharacter(anna, 10, "Anna");
	index.SetAccount(bert, 2, "BERT");

	CHECK(index.FindByCharacter(10) == &anna);
	CHECK(index.FindByCharacterName("Anna") == &anna);
	CHECK(index.FindByCharacterName("anna") == nullptr);
	CHECK(index.FindByAccountName("BERT") == &bert);
	CHECK(index.GetByAccount(1) == std::vector<Session*>{ &anna });
	CHECK(index.FindByCharacter(11) == nullptr);
	CHECK(index.GetByAccount(3).empty());
}

TEST_CASE("The older of two sessions of a character is found until it leaves", "[session_index]")
{
	SessionIndex<Session> index;
	Session older;
	Session newer;
	for (Session* session : { &older, &newer })
	{
		index.SetAccount(*session, 1, "ANNA");
		index.SetCharacter(*session, 10, "Anna");
	}

	CHECK(index.FindByCharacter(10) == &older);
	CHECK(index.GetByAccount(1) == std::vector<Session*>{ &older, &newer });

	index.Remove(older);
	CHECK(index.FindByCharacter(10) == &newer);
	CHECK(index.FindByCharacterName("Anna") == &newer);
	CHECK(index.GetByAccount(1) == std::vector<Session*>{ &newer });
}

TEST_CASE("Clearing the character keeps the account", "[session_index]")
{
	SessionIndex<Session> index;
	Session anna;
	index.SetAccount(anna, 1, "ANNA");
	index.SetCharacter(anna, 10, "Anna");
	index.ClearCharacter(anna);

	CHECK(index.FindByCharacter(10) == nullptr);
	CHECK(index.FindByCharacterName("Anna") == nullptr);
	CHECK(index.FindByAccountName("ANNA") == &anna);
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
	index.SetAccount(anna, 1, "ANNA");
	index.SetCharacter(anna, 10, "Anna");
	index.Remove(anna);

	CHECK(index.FindByCharacter(10) == nullptr);
	CHECK(index.FindByCharacterName("Anna") == nullptr);
	CHECK(index.FindByAccountName("ANNA") == nullptr);
	CHECK(index.GetByAccount(1).empty());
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
