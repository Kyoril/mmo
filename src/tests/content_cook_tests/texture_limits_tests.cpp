// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <vector>

#include "binary_io/memory_source.h"
#include "binary_io/reader.h"
#include "binary_io/vector_sink.h"
#include "content_cook/texture_limits.h"
#include "tex/pre_header.h"
#include "tex/pre_header_load.h"
#include "tex_v1_0/header.h"
#include "tex_v1_0/header_load.h"
#include "tex_v1_0/header_save.h"

using namespace mmo;

namespace
{
	/// Builds a DXT1 texture whose mip levels are each filled with their own index.
	std::vector<char> MakeTexture(const uint16 width, const uint16 height, const size_t mipCount)
	{
		tex::v1_0::Header header(tex::Version_1_0);
		header.format = tex::v1_0::DXT1;
		header.hasMips = true;
		header.width = width;
		header.height = height;

		std::vector<char> content;
		io::VectorSink<char> sink(content);
		tex::v1_0::HeaderSaver saver(sink, header);
		for (size_t mip = 0; mip < mipCount; ++mip)
		{
			const size_t blocks = std::max(1, ((width >> mip) + 3) / 4) * std::max(1, ((height >> mip) + 3) / 4);
			const std::vector<char> level(blocks * 8, static_cast<char>(mip));
			header.mipmapOffsets[mip] = static_cast<uint32>(sink.Position());
			header.mipmapLengths[mip] = static_cast<uint32>(level.size());
			sink.Write(level.data(), level.size());
		}
		saver.finish();
		return content;
	}

	tex::v1_0::Header ReadHeader(const std::vector<char>& content)
	{
		io::MemorySource source(content.data(), content.data() + content.size());
		io::Reader reader(source);
		tex::PreHeader preHeader;
		REQUIRE(tex::loadPreHeader(preHeader, reader));
		tex::v1_0::Header header(preHeader.version);
		REQUIRE(tex::v1_0::loadHeader(header, reader));
		return header;
	}

	void WriteFile(const std::filesystem::path& path, const std::vector<char>& content)
	{
		std::filesystem::create_directories(path.parent_path());
		std::ofstream file(path, std::ios::binary);
		file.write(content.data(), static_cast<std::streamsize>(content.size()));
	}
}

TEST_CASE("a texture above its limit loses its largest mip levels only", "[texture_limits]")
{
	const std::vector<char> content = MakeTexture(64, 32, 5);

	std::vector<char> output;
	REQUIRE(LimitTexture(content, 16, output) == TextureLimitResult::Reduced);

	const auto header = ReadHeader(output);
	CHECK(header.format == tex::v1_0::DXT1);
	CHECK(header.hasMips);
	CHECK(header.width == 16);
	CHECK(header.height == 8);

	// Levels 2 to 4 of the original, byte for byte.
	const auto original = ReadHeader(content);
	for (size_t mip = 0; mip < 3; ++mip)
	{
		REQUIRE(header.mipmapLengths[mip] == original.mipmapLengths[mip + 2]);
		CHECK(std::equal(output.begin() + header.mipmapOffsets[mip], output.begin() + header.mipmapOffsets[mip] + header.mipmapLengths[mip],
			content.begin() + original.mipmapOffsets[mip + 2]));
	}
	CHECK(header.mipmapLengths[3] == 0);
	CHECK(header.mipmapOffsets[2] + header.mipmapLengths[2] == output.size());
}

TEST_CASE("a texture which can't be reduced is left alone", "[texture_limits]")
{
	std::vector<char> output;
	CHECK(LimitTexture(MakeTexture(64, 64, 5), 64, output) == TextureLimitResult::Unchanged);
	CHECK(LimitTexture(MakeTexture(64, 64, 1), 32, output) == TextureLimitResult::NoSmallerMip);

	// The second level would be 34 x 34, which is no whole number of 4 x 4 blocks.
	CHECK(LimitTexture(MakeTexture(68, 68, 3), 40, output) == TextureLimitResult::NoSmallerMip);

	CHECK(LimitTexture({ 'n', 'o' }, 32, output) == TextureLimitResult::Invalid);
	std::vector<char> truncated = MakeTexture(64, 64, 5);
	truncated.resize(truncated.size() - 1);
	CHECK(LimitTexture(truncated, 32, output) == TextureLimitResult::Invalid);
	CHECK(output.empty());
}

TEST_CASE("the longest matching rule sets the limit", "[texture_limits]")
{
	std::istringstream text("# comment\n\n1024 Textures/\r\n512 Textures/Small/\n2048 Textures/Small/Big One.htex\n");
	TextureLimits limits;
	String error;
	REQUIRE(limits.Load(text, error));

	CHECK(limits.GetLimit("Textures/A.htex") == 1024u);
	CHECK(limits.GetLimit("Textures/Small/A.htex") == 512u);
	CHECK(limits.GetLimit("Textures/Small/Big One.htex") == 2048u);
	CHECK_FALSE(limits.GetLimit("Interface/A.htex").has_value());

	std::istringstream malformed("1024 Textures/\nTextures/A.htex\n");
	CHECK_FALSE(limits.Load(malformed, error));
	CHECK(error.find("line 2") != String::npos);
	CHECK(limits.GetRules().size() == 3);

	std::istringstream twice("1024 Textures/\n2048 Textures/\n");
	CHECK_FALSE(limits.Load(twice, error));
}

TEST_CASE("the overlay gets the reduced textures and the report the problems", "[texture_limits]")
{
	const auto root = std::filesystem::temp_directory_path() / ("mmo_texture_limits_test_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
	const auto data = root / "data";
	const auto overlay = root / "overlay";
	WriteFile(data / "Textures/Large.htex", MakeTexture(64, 64, 5));
	WriteFile(data / "Textures/Small.htex", MakeTexture(32, 32, 4));
	WriteFile(data / "Textures/Exception.htex", MakeTexture(64, 64, 5));
	WriteFile(data / "Textures/NoMips.htex", MakeTexture(64, 64, 1));
	WriteFile(data / "Interface/Large.htex", MakeTexture(64, 64, 5));

	std::istringstream text("32 Textures/\n64 Textures/Exception.htex\n64 Textures/Misspelled.htex\n");
	TextureLimits limits;
	String error;
	REQUIRE(limits.Load(text, error));

	CookReport report;
	REQUIRE(CookTextures(data, limits, overlay, report));

	std::vector<String> written;
	for (const auto& entry : std::filesystem::recursive_directory_iterator(overlay))
	{
		if (entry.is_regular_file())
		{
			written.push_back(entry.path().lexically_relative(overlay).generic_string());
		}
	}
	CHECK(written == std::vector<String>{ "Textures/Large.htex" });

	const auto warnings = report.GetSortedWarnings();
	REQUIRE(warnings.size() == 2);
	CHECK(warnings[0].asset == "Textures/Misspelled.htex");
	CHECK(warnings[1].asset == "Textures/NoMips.htex");

	std::error_code removeError;
	std::filesystem::remove_all(root, removeError);
}
