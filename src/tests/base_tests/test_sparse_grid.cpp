// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "base/sparse_grid.h"

#include <vector>

using namespace mmo;

TEST_CASE("An empty sparse grid finds nothing", "[sparse_grid]")
{
	const SparseGrid<int> grid(100, 50);

	CHECK(grid.GetWidth() == 100);
	CHECK(grid.GetHeight() == 50);
	CHECK(grid.GetCount() == 0);
	CHECK(grid.Find(0, 0) == nullptr);
	CHECK(grid.Find(99, 49) == nullptr);

	int visited = 0;
	grid.ForEach([&visited](int&) { ++visited; });
	CHECK(visited == 0);
}

TEST_CASE("Elements of a sparse grid stay where they are", "[sparse_grid]")
{
	SparseGrid<int> grid(100, 50);

	int& first = grid.GetOrCreate(31, 31);
	CHECK(first == 0);
	first = 7;

	// Neighbours in the same block and in the three around the corner.
	grid.GetOrCreate(30, 31) = 1;
	grid.GetOrCreate(32, 31) = 2;
	grid.GetOrCreate(31, 32) = 3;
	grid.GetOrCreate(32, 32) = 4;

	CHECK(grid.GetCount() == 5);
	CHECK(grid.Find(31, 31) == &first);
	CHECK(&grid.GetOrCreate(31, 31) == &first);
	CHECK(first == 7);
	CHECK(*grid.Find(30, 31) == 1);
	CHECK(*grid.Find(32, 31) == 2);
	CHECK(*grid.Find(31, 32) == 3);
	CHECK(*grid.Find(32, 32) == 4);
	CHECK(grid.Find(31, 30) == nullptr);
	CHECK(grid.GetCount() == 5);
}

TEST_CASE("A sparse grid works for sizes that do not fill its blocks", "[sparse_grid]")
{
	SparseGrid<int> grid(33, 1);

	grid.GetOrCreate(32, 0) = 5;
	REQUIRE(grid.Find(32, 0) != nullptr);
	CHECK(*grid.Find(32, 0) == 5);

	// Outside the grid, although its last block would have room.
	CHECK(grid.Find(33, 0) == nullptr);
	CHECK(grid.Find(32, 1) == nullptr);
	CHECK(grid.Find(static_cast<size_t>(-1), 0) == nullptr);
}

TEST_CASE("Every element of a sparse grid is visited once", "[sparse_grid]")
{
	SparseGrid<int> grid(100, 100);
	grid.GetOrCreate(0, 0) = 1;
	grid.GetOrCreate(99, 0) = 2;
	grid.GetOrCreate(0, 99) = 3;
	grid.GetOrCreate(50, 50) = 4;

	std::vector<int> visits(5, 0);
	grid.ForEach([&grid, &visits](int& element)
		{
			// Creating elements meanwhile must be safe: in the block being visited and in a new one.
			if (element == 1)
			{
				grid.GetOrCreate(1, 0);
				grid.GetOrCreate(70, 70);
			}
			++visits[static_cast<size_t>(element)];
		});

	CHECK(visits[1] == 1);
	CHECK(visits[2] == 1);
	CHECK(visits[3] == 1);
	CHECK(visits[4] == 1);
	CHECK(grid.GetCount() == 6);
}
