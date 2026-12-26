// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "world_server/character_workers.h"

#include <algorithm>

using namespace mmo;

TEST_CASE("A character belongs to the worker that sent it last", "[character_workers]")
{
	CharacterWorkers workers;
	CHECK_FALSE(workers.Find(1));
	CHECK_FALSE(workers.Owns(1, 1));

	workers.Set(1, 1, { 4, 7 });
	CHECK(workers.GetStay(1) == CharacterStay{ 4, 7 });
	CHECK(workers.Find(1) == WorkerId{ 1 });
	CHECK(workers.Owns(1, 1));
	CHECK_FALSE(workers.Owns(2, 1));

	workers.Set(1, 2, { 5, 3 });
	CHECK(workers.GetStay(1) == CharacterStay{ 5, 3 });
	CHECK(workers.Owns(2, 1));
	CHECK_FALSE(workers.Owns(1, 1));
	CHECK(workers.GetOf(1).empty());

	workers.Remove(1);
	CHECK(workers.GetStay(1) == CharacterStay());
	CHECK_FALSE(workers.Find(1));
	CHECK(workers.GetOf(2).empty());
}

TEST_CASE("Only the characters of a lost worker are listed", "[character_workers]")
{
	CharacterWorkers workers;
	workers.Set(1, 1, { 1, 1 });
	workers.Set(2, 2, { 1, 1 });
	workers.Set(3, 1, { 1, 1 });

	std::vector<uint64> characters = workers.GetOf(1);
	std::ranges::sort(characters);
	CHECK(characters == std::vector<uint64>{ 1, 3 });
	CHECK(workers.GetOf(3).empty());
}

TEST_CASE("Another hub hears of every character with its worker and stay", "[character_workers]")
{
	CharacterWorkers workers;
	workers.Set(1, 1, { 4, 7 });
	workers.Set(2, 2, { 5, 1 });
	workers.Set(3, 1, { 6, 1 });
	workers.Remove(3);

	std::vector<NodeReport::Character> characters = workers.GetAll();
	std::ranges::sort(characters, {}, &NodeReport::Character::character);
	CHECK(characters == std::vector<NodeReport::Character>{ { 1, 1, { 4, 7 } }, { 2, 2, { 5, 1 } } });
}
