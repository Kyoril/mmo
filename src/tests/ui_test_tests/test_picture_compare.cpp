// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "ui_test/picture_compare.h"

#include "tex/png_writer.h"

#include <filesystem>
#include <fstream>
#include <vector>

using namespace mmo;

namespace
{
	std::vector<uint8> MakePicture(const size_t pixels, const uint8 value)
	{
		return std::vector<uint8>(pixels * 4, value);
	}
}

TEST_CASE("Only visible differences count", "[picture_compare]")
{
	const auto base = MakePicture(16, 100);
	CHECK(ComparePixels(base.data(), base.data(), 16) == 0.0);

	const auto noise = MakePicture(16, 105);
	CHECK(ComparePixels(base.data(), noise.data(), 16) == 0.0);

	auto quarter = base;
	for (size_t i = 0; i < 4; ++i)
	{
		quarter[i * 4 + 1] = 200;
	}
	CHECK(ComparePixels(base.data(), quarter.data(), 16) == 0.25);

	auto alpha = base;
	alpha[3] = 0;
	CHECK(ComparePixels(base.data(), alpha.data(), 16) == 0.0);
}

TEST_CASE("Picture files are compared", "[picture_compare]")
{
	const auto folder = std::filesystem::temp_directory_path() / "ui_test_picture_compare";
	const auto pixels = MakePicture(16, 100);
	REQUIRE(tex::WritePng(folder / "a.png", 4, 4, pixels.data()));
	REQUIRE(tex::WritePng(folder / "b.png", 4, 4, MakePicture(16, 200).data()));
	REQUIRE(tex::WritePng(folder / "c.png", 8, 2, pixels.data()));
	std::ofstream(folder / "broken.png") << "no picture";

	const auto same = ComparePictures(folder / "a.png", folder / "a.png");
	REQUIRE(same);
	CHECK(same->sameSize);
	CHECK(same->changed == 0.0);
	CHECK(ComparePictures(folder / "a.png", folder / "b.png")->changed == 1.0);
	CHECK_FALSE(ComparePictures(folder / "a.png", folder / "c.png")->sameSize);
	CHECK_FALSE(ComparePictures(folder / "a.png", folder / "broken.png"));
	CHECK_FALSE(ComparePictures(folder / "a.png", folder / "missing.png"));

	std::filesystem::remove_all(folder);
}
