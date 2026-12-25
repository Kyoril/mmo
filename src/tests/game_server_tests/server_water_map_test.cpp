// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "assets/asset_registry.h"
#include "base/chunk_writer.h"
#include "game_server/world/server_water_map.h"
#include "terrain/constants.h"

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <utility>
#include <vector>

using namespace mmo;

namespace
{
	constexpr uint32 VerticesPerSide = terrain::constants::OuterVerticesPerPageSide;
	constexpr float PageSize = static_cast<float>(terrain::constants::PageSize);
	constexpr float TileSize = static_cast<float>(terrain::constants::TileSize);
	constexpr float QuadSize = TileSize / 8.0f;
	constexpr uint64 AllQuads = ~0ull;

	/// Writes terrain pages with nothing but water into a fresh folder and mounts it.
	class WaterWorld final
	{
	public:
		using Heights = std::function<float(uint32 x, uint32 z)>;
		using Masks = std::vector<std::pair<uint16, uint64>>;

		WaterWorld()
		{
			static std::atomic<uint32> s_counter{ 0 };
			const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
			m_root = std::filesystem::temp_directory_path() / ("mmo_water_tests_" + std::to_string(stamp) + "_" + std::to_string(s_counter++));
			std::filesystem::create_directories(GetPageFolder());
		}

		~WaterWorld()
		{
			AssetRegistry::Destroy();

			std::error_code error;
			std::filesystem::remove_all(m_root, error);
		}

		/// Writes page (32, 32), whose corner is the world origin.
		void WritePage(const Masks& masks, const Heights& heights) const
		{
			std::vector<char> chunk;
			Append(chunk, static_cast<uint16>(masks.size()));
			for (const auto& [tile, mask] : masks)
			{
				Append(chunk, tile);
				Append(chunk, static_cast<uint8>(0));
				Append(chunk, mask);
			}

			for (uint32 z = 0; z < VerticesPerSide; ++z)
			{
				for (uint32 x = 0; x < VerticesPerSide; ++x)
				{
					Append(chunk, heights(x, z));
				}
			}

			// The material name, which the server skips.
			Append(chunk, static_cast<uint16>(0));

			std::vector<char> file;
			Append(file, static_cast<uint32>(*MakeChunkMagic('QWCM')));
			Append(file, static_cast<uint32>(chunk.size()));
			file.insert(file.end(), chunk.begin(), chunk.end());

			std::ofstream out(GetPageFolder() / "32_32.tile", std::ios::binary);
			out.write(file.data(), static_cast<std::streamsize>(file.size()));
		}

		void Mount() const
		{
			AssetRegistry::Initialize(m_root, {});
		}

		static constexpr const char* Name = "WaterTest";

	private:
		std::filesystem::path GetPageFolder() const
		{
			return m_root / "Worlds" / Name / Name / "Terrain";
		}

		template <class T>
		static void Append(std::vector<char>& bytes, const T& value)
		{
			const auto* raw = reinterpret_cast<const char*>(&value);
			bytes.insert(bytes.end(), raw, raw + sizeof(value));
		}

		std::filesystem::path m_root;
	};

	/// Every tile of a page full of water.
	WaterWorld::Masks FullPage()
	{
		WaterWorld::Masks masks;
		for (uint16 tile = 0; tile < 256; ++tile)
		{
			masks.emplace_back(tile, AllQuads);
		}
		return masks;
	}
}

TEST_CASE("The surface of a flat page has the same height everywhere", "[server_water]")
{
	WaterWorld world;
	world.WritePage(FullPage(), [](uint32, uint32) { return 12.3456f; });
	world.Mount();

	const ServerWaterMap water(WaterWorld::Name);

	int differing = 0;
	for (int i = 0; i < 200; ++i)
	{
		const float x = 1.37f + static_cast<float>(i) * 2.61f;
		const float z = 527.9f - static_cast<float>(i) * 2.43f;

		float surface = 0.0f;
		REQUIRE(water.GetWaterSurface(x, z, surface));
		differing += surface != 12.3456f ? 1 : 0;
	}
	CHECK(differing == 0);
}

TEST_CASE("A sloped water surface is interpolated between its vertices", "[server_water]")
{
	WaterWorld world;
	world.WritePage(FullPage(), [](const uint32 x, const uint32 z) { return 10.0f + static_cast<float>(x) * 0.5f - static_cast<float>(z) * 0.25f; });
	world.Mount();

	const ServerWaterMap water(WaterWorld::Name);

	float surface = 0.0f;
	REQUIRE(water.GetWaterSurface(QuadSize * 4.0f, QuadSize * 8.0f, surface));
	CHECK(surface == Approx(10.0f));

	REQUIRE(water.GetWaterSurface(QuadSize * 20.5f, QuadSize * 7.25f, surface));
	CHECK(surface == Approx(10.0f + 20.5f * 0.5f - 7.25f * 0.25f));
}

TEST_CASE("One deviating corner makes a page uneven", "[server_water]")
{
	WaterWorld world;
	world.WritePage(FullPage(), [](const uint32 x, const uint32 z) { return x == VerticesPerSide - 1 && z == VerticesPerSide - 1 ? 7.0f : 5.0f; });
	world.Mount();

	const ServerWaterMap water(WaterWorld::Name);

	float surface = 0.0f;
	REQUIRE(water.GetWaterSurface(10.0f, 10.0f, surface));
	CHECK(surface == Approx(5.0f));

	// Half a quad away from the corner on both axes: a quarter of the difference.
	REQUIRE(water.GetWaterSurface(PageSize - QuadSize * 0.5f, PageSize - QuadSize * 0.5f, surface));
	CHECK(surface == Approx(5.5f));
}

TEST_CASE("Water is only where the page has water quads", "[server_water]")
{
	// Tile (3, 2), and in it only the quad (5, 1).
	WaterWorld world;
	world.WritePage({ { static_cast<uint16>(3 + 2 * 16), 1ull << (5 + 1 * 8) } }, [](uint32, uint32) { return 4.0f; });
	world.Mount();

	const ServerWaterMap water(WaterWorld::Name);
	const float x = 3.0f * TileSize + 5.5f * QuadSize;
	const float z = 2.0f * TileSize + 1.5f * QuadSize;

	float surface = 0.0f;
	REQUIRE(water.HasWater(x, z));
	REQUIRE(water.GetWaterSurface(x, z, surface));
	CHECK(surface == 4.0f);

	CHECK_FALSE(water.HasWater(x + QuadSize, z));
	CHECK_FALSE(water.HasWater(x, z + QuadSize));
	CHECK_FALSE(water.HasWater(x - TileSize, z));
	CHECK_FALSE(water.HasWater(x, z + TileSize));
	CHECK_FALSE(water.GetWaterSurface(x + QuadSize, z, surface));

	// A page without a file is open ocean at the sea level.
	REQUIRE(water.GetWaterSurface(-10.0f, -10.0f, surface));
	CHECK(surface == 0.0f);
}

TEST_CASE("A water page that names a tile it does not have is rejected", "[server_water]")
{
	WaterWorld world;
	world.WritePage({ { static_cast<uint16>(0), AllQuads }, { static_cast<uint16>(256), AllQuads } }, [](uint32, uint32) { return 4.0f; });
	world.Mount();

	const ServerWaterMap water(WaterWorld::Name);
	CHECK_FALSE(water.HasWater(1.0f, 1.0f));
}
