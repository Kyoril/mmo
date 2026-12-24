// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "game/update_compressor.h"

#include <vector>

using namespace mmo;

namespace
{
	/// A body that compresses a little: short runs between bytes that do not repeat.
	std::vector<char> makeBody(const size_t size, const unsigned seed)
	{
		std::vector<char> body(size);
		unsigned state = seed;
		for (size_t i = 0; i < size; ++i)
		{
			state = state * 1103515245u + 12345u;
			body[i] = (i / 16) % 2 == 0 ? static_cast<char>(state >> 16) : static_cast<char>(seed);
		}

		return body;
	}

	/// What the server sent before the compressor existed.
	std::vector<char> compressOnce(const std::vector<char>& body)
	{
		uLongf size = compressBound(static_cast<uLong>(body.size()));
		std::vector<char> compressed(size);
		REQUIRE(compress2(reinterpret_cast<Bytef*>(compressed.data()), &size,
			reinterpret_cast<const Bytef*>(body.data()), static_cast<uLong>(body.size()), Z_BEST_SPEED) == Z_OK);
		compressed.resize(size);
		return compressed;
	}
}

TEST_CASE("Updates compressed one after the other do not depend on each other", "[update_compressor]")
{
	game::UpdateCompressor compressor;
	std::vector<char> compressed;

	// Large, small, large again, the same twice, and one that is bigger than zlib's window.
	unsigned seed = 1;
	for (const size_t size : { 5000, 101, 5000, 5000, 200000, 101, 0, 300 })
	{
		CAPTURE(size);
		const std::vector<char> body = makeBody(size, seed);
		seed = size == 5000 ? seed : seed + 1;

		REQUIRE(compressor.Compress(body, compressed) == Z_OK);
		CHECK(compressed == compressOnce(body));

		std::vector<char> inflated(size + 1);
		uLongf inflatedSize = static_cast<uLongf>(inflated.size());
		REQUIRE(uncompress(reinterpret_cast<Bytef*>(inflated.data()), &inflatedSize,
			reinterpret_cast<const Bytef*>(compressed.data()), static_cast<uLong>(compressed.size())) == Z_OK);
		inflated.resize(inflatedSize);
		CHECK(inflated == body);
	}
}
