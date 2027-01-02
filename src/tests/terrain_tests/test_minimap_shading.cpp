// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "terrain/minimap_shading.h"

#include <array>

using namespace mmo;
using namespace mmo::terrain;
using namespace mmo::terrain::minimap_shading;

namespace
{
	constexpr uint32 QuadsPerPageSide = constants::TilesPerPage * water_lookup::QuadsPerTileSide;

	/// One page of water arrays the test can paint quads into.
	struct TestPageWater
	{
		std::array<uint64, constants::TilesPerPage * constants::TilesPerPage> masks{};
		std::array<uint8, constants::TilesPerPage * constants::TilesPerPage> types{};
		std::vector<float> heights = std::vector<float>(constants::OuterVerticesPerPageSide * constants::OuterVerticesPerPageSide, 0.0f);

		void SetQuad(const uint32 gx, const uint32 gz)
		{
			const uint32 tile = gx / water_lookup::QuadsPerTileSide + (gz / water_lookup::QuadsPerTileSide) * constants::TilesPerPage;
			masks[tile] |= 1ULL << (gx % water_lookup::QuadsPerTileSide + (gz % water_lookup::QuadsPerTileSide) * water_lookup::QuadsPerTileSide);
		}

		water_lookup::PageWaterView View() const
		{
			return water_lookup::PageWaterView{ masks.data(), types.data(), heights.data() };
		}
	};

	float Luminance(const Rgb& c)
	{
		return c.r * 0.2126f + c.g * 0.7152f + c.b * 0.0722f;
	}
}

TEST_CASE("MinimapShading_Presence_Shoreline_Lies_On_Straight_Mask_Edges", "[minimap_shading]")
{
	// Water in every quad column x < 64: the 0.5 iso-line must sit exactly on the quad boundary.
	TestPageWater water;
	for (uint32 gz = 0; gz < QuadsPerPageSide; ++gz)
	{
		for (uint32 gx = 0; gx < 64; ++gx)
		{
			water.SetQuad(gx, gz);
		}
	}

	const float edge = 64.0f * water_lookup::QuadSize;
	const float z = 100.0f;
	CHECK(WaterPresence(water.View(), edge, z) == Approx(0.5f));
	CHECK(WaterPresence(water.View(), edge - water_lookup::QuadSize, z) == Approx(1.0f));
	CHECK(WaterPresence(water.View(), edge + water_lookup::QuadSize, z) == Approx(0.0f));
}

TEST_CASE("MinimapShading_Presence_Rounds_Convex_Corners", "[minimap_shading]")
{
	// A single water quad: its corner point must read as dry (rounded), its centre as wet.
	TestPageWater water;
	water.SetQuad(10, 10);

	const float q = water_lookup::QuadSize;
	CHECK(WaterPresence(water.View(), 10.5f * q, 10.5f * q) == Approx(1.0f));
	CHECK(WaterPresence(water.View(), 10.0f * q, 10.0f * q) < 0.5f);
}

TEST_CASE("MinimapShading_Presence_Without_Water_Data_Is_Dry", "[minimap_shading]")
{
	const water_lookup::PageWaterView empty{};
	CHECK(WaterPresence(empty, 100.0f, 100.0f) == 0.0f);
	CHECK(WaterSurfaceHeight(empty, 100.0f, 100.0f) == 0.0f);
}

TEST_CASE("MinimapShading_Near_Shore_Height_Ignores_Dry_Vertices", "[minimap_shading]")
{
	// One quad with its four corners at height 5; every other vertex is the zero default.
	TestPageWater water;
	water.SetQuad(20, 20);
	for (uint32 z = 20; z <= 21; ++z)
	{
		for (uint32 x = 20; x <= 21; ++x)
		{
			water.heights[x + z * constants::OuterVerticesPerPageSide] = 5.0f;
		}
	}

	// Just outside the quad, the plain blend sags toward zero while the shore-aware one stays level.
	const float q = water_lookup::QuadSize;
	CHECK(WaterSurfaceHeight(water.View(), 21.5f * q, 20.5f * q) < 4.0f);
	CHECK(WaterSurfaceHeightNearShore(water.View(), 21.5f * q, 20.5f * q) == Approx(5.0f));
	CHECK(WaterSurfaceHeightNearShore(water.View(), 20.5f * q, 20.5f * q) == Approx(5.0f));
}

TEST_CASE("MinimapShading_Deeper_Water_Is_Darker", "[minimap_shading]")
{
	const Rgb sand = FromSrgb8(200, 180, 130);
	const WaterLook look = LookFor(WaterType::Water);

	// Far from the shore so foam does not interfere; same position so the ripple pattern matches.
	const Rgb shallow = ShadeWater(look, sand, WaterType::Water, 1.0f, 50.0f, 10.0f, 10.0f);
	const Rgb deep = ShadeWater(look, sand, WaterType::Water, 12.0f, 50.0f, 10.0f, 10.0f);
	CHECK(Luminance(deep) < Luminance(shallow));
	// Deep water is blue-dominated.
	CHECK(deep.b > deep.r);
}

TEST_CASE("MinimapShading_Shoreline_Gets_Foam", "[minimap_shading]")
{
	const Rgb sand = FromSrgb8(200, 180, 130);
	const WaterLook look = LookFor(WaterType::Ocean);

	const Rgb open = ShadeWater(look, sand, WaterType::Ocean, 6.0f, 40.0f, 3.0f, 7.0f);
	const Rgb shore = ShadeWater(look, sand, WaterType::Ocean, 0.0f, 0.0f, 3.0f, 7.0f);
	CHECK(Luminance(shore) > Luminance(open));
}

TEST_CASE("MinimapShading_Lava_Reads_As_Hot", "[minimap_shading]")
{
	const Rgb rock = FromSrgb8(90, 80, 70);
	const WaterLook look = LookFor(WaterType::Lava);
	const Rgb lava = ShadeWater(look, rock, WaterType::Lava, 0.0f, 0.0f, 0.0f, 0.0f);
	CHECK(lava.r > lava.g);
	CHECK(lava.g > lava.b);
}

TEST_CASE("MinimapShading_Bank_Darkens_Only_Near_Water", "[minimap_shading]")
{
	const Rgb grass = FromSrgb8(90, 140, 60);
	const WaterLook look = LookFor(WaterType::Water);

	CHECK(Luminance(ShadeBank(grass, look, 0.0f)) < Luminance(grass));
	const Rgb far = ShadeBank(grass, look, look.bankDistance + 1.0f);
	CHECK(far.r == grass.r);
	CHECK(far.g == grass.g);
	CHECK(far.b == grass.b);
}

TEST_CASE("MinimapShading_Relief_Keeps_Flat_Ground_And_Lights_Northwest_Slopes", "[minimap_shading]")
{
	CHECK(ReliefLight(0.0f, 1.0f, 0.0f) == Approx(1.0f));
	// North is -Z, west is -X: a slope facing north-west is brighter, one facing south-east darker.
	CHECK(ReliefLight(-0.5f, 0.7f, -0.5f) > 1.0f);
	CHECK(ReliefLight(0.5f, 0.7f, 0.5f) < 1.0f);
}

TEST_CASE("MinimapShading_Base_Shade_Finds_The_Fill_Of_A_Page", "[minimap_shading]")
{
	// A grey fill with a little painted on it.
	std::vector<uint32> colors(1000, 0xff888888);
	for (size_t i = 0; i < 50; ++i)
	{
		colors[i] = 0xff202020;
		colors[999 - i] = 0xffffffff;
	}
	const Rgb grey = BaseShade(colors);
	CHECK(grey.r == Approx(136.0f / 255.0f));
	CHECK(grey.g == Approx(136.0f / 255.0f));
	CHECK(grey.b == Approx(136.0f / 255.0f));

	CHECK(BaseShade({}).r == Approx(1.0f));
	CHECK(BaseShade(std::vector<uint32>(100, 0xffffffff)).r == Approx(1.0f));

	// Channels keep their place, and a black page is not blown up.
	const Rgb tinted = BaseShade(std::vector<uint32>(100, 0xffff8000));
	CHECK(tinted.r == Approx(1.0f));
	CHECK(tinted.g == Approx(128.0f / 255.0f));
	CHECK(tinted.b == Approx(0.25f));
}

TEST_CASE("MinimapShading_Base_Shade_Is_Found_Below_Much_Paint", "[minimap_shading]")
{
	// Fields and yards painted over 40 % of a grey page. Without the fill the whole page turned dark on the map.
	std::vector<uint32> colors(1000, 0xff888888);
	for (uint32 i = 0; i < 400; ++i)
	{
		const uint32 shade = 0x60 + i % 0x60;
		colors[i] = 0xff000000u | (shade << 16) | (shade << 8) | (shade / 2);
	}
	CHECK(BaseShade(colors).g == Approx(136.0f / 255.0f));
}

TEST_CASE("MinimapShading_Base_Shade_Leaves_Painted_Pages_Alone", "[minimap_shading]")
{
	std::vector<uint32> colors;
	for (uint32 i = 0; i < 256; ++i)
	{
		colors.push_back(0xff000000u | (i << 16) | (i << 8) | i);
	}
	CHECK(BaseShade(colors).g == Approx(1.0f));
}

TEST_CASE("MinimapShading_Page_Fill_Follows_A_Fade_To_The_Neighbours_Fill", "[minimap_shading]")
{
	// A page at the end of a grey region: grey in the east, white at its western edge like the page beyond, a dark
	// yard painted on the grey. No colour covers half of it. Without the fade the whole page turned dark on the map.
	constexpr uint32 side = 33;
	std::vector<uint32> colors;
	for (uint32 z = 0; z < side; ++z)
	{
		for (uint32 x = 0; x < side; ++x)
		{
			const uint32 shade = x == 0 ? 0xffu : x >= 20 ? 0x88u : 0xffu - (0xffu - 0x88u) * x / 20u;
			const bool isYard = x > 25 && x < 30 && z > 10 && z < 15;
			colors.push_back(isYard ? 0xff404040u : 0xff000000u | (shade << 16) | (shade << 8) | shade);
		}
	}

	const PageFill fill = FindPageFill(colors, side);
	const auto grey = [](const float value) { return Rgb{ value / 255.0f, value / 255.0f, value / 255.0f }; };
	CHECK(fill.At(grey(255.0f)).g == Approx(1.0f));
	CHECK(fill.At(grey(136.0f)).g == Approx(136.0f / 255.0f));
	CHECK(fill.At(grey(200.0f)).g == Approx(200.0f / 255.0f));
	// What was painted on the grey stays visible.
	CHECK(fill.At(grey(64.0f)).g == Approx(136.0f / 255.0f));
}

TEST_CASE("MinimapShading_Page_Fill_Without_A_Fade_Is_The_Base_Shade", "[minimap_shading]")
{
	constexpr uint32 side = 33;
	std::vector<uint32> colors(side * side, 0xff888888);
	for (uint32 i = 0; i < 300; ++i)
	{
		colors[side * 3 + i] = 0xffc0c0c0;
	}

	const PageFill fill = FindPageFill(colors, side);
	CHECK(fill.At(Rgb{ 1.0f, 1.0f, 1.0f }).g == Approx(136.0f / 255.0f));
	CHECK(fill.At(Rgb{ 0.1f, 0.1f, 0.1f }).g == Approx(136.0f / 255.0f));
}

TEST_CASE("MinimapShading_Page_Fill_Is_Found_When_Most_Of_The_Page_Is_Painted", "[minimap_shading]")
{
	// A wood whose ground is shaded in many tones over four fifths of a grey page. No single tone covers more than a
	// sliver of it. Without the fill the whole page turned dark on the map.
	constexpr uint32 side = 33;
	std::vector<uint32> colors;
	for (uint32 i = 0; i < side * side; ++i)
	{
		const uint32 shade = 0x50 + (i * 7) % 0x50;
		colors.push_back(i % 5 == 0 ? 0xff888888u : 0xff000000u | (shade << 16) | ((shade + i % 11) << 8) | (shade / 2));
	}

	const PageFill fill = FindPageFill(colors, side);
	CHECK(fill.At(Rgb{ 1.0f, 1.0f, 1.0f }).g == Approx(136.0f / 255.0f));
	CHECK(fill.At(Rgb{ 0.3f, 0.3f, 0.2f }).g == Approx(136.0f / 255.0f));
}

TEST_CASE("MinimapShading_Page_Fill_Is_Found_When_Paint_Leaves_Only_Slivers_Of_It", "[minimap_shading]")
{
	// Fields from edge to edge, shaded in hundreds of tones a little lighter and darker than the grey of the page.
	// Only every hundredth vertex still has that grey itself.
	constexpr uint32 side = 65;
	std::vector<uint32> colors;
	std::vector<uint32> evenly;
	for (uint32 i = 0; i < side * side; ++i)
	{
		const uint32 shade = 0x78 + (i * 7) % 0x20;
		const uint32 paint = 0xff000000u | (shade << 16) | ((shade + i % 5 - 2) << 8) | (shade - i % 9);
		colors.push_back(i % 100 == 0 ? 0xff888888u : paint);

		// Twenty tones far apart from each other: none of them is the fill.
		const uint32 tone = 0x20 + (i % 20) * 10;
		evenly.push_back(0xff000000u | (tone << 16) | (tone << 8) | tone);
	}

	CHECK(FindPageFill(colors, side).At(Rgb{ 0.5f, 0.5f, 0.5f }).g == Approx(136.0f / 255.0f));
	CHECK(FindPageFill(evenly, side).At(Rgb{ 0.5f, 0.5f, 0.5f }).g == Approx(1.0f));
}

TEST_CASE("MinimapShading_Page_Fill_Comes_From_The_Pages_Around_When_Paint_Covers_All_Of_It", "[minimap_shading]")
{
	// A mountain range shaded from edge to edge: none of the grey is left, and the page turned dark on the map.
	constexpr uint32 side = 33;
	std::vector<uint32> painted;
	for (uint32 i = 0; i < side * side; ++i)
	{
		const uint32 tone = 0x20 + (i % 20) * 10;
		painted.push_back(0xff000000u | (tone << 16) | (tone << 8) | tone);
	}

	const Rgb anyShade{ 0.3f, 0.3f, 0.3f };
	CHECK(FindPageFill(painted, side, [](uint32) { return std::vector<uint32>(100, 0xff888888u); }).At(anyShade).g == Approx(136.0f / 255.0f));
	// Neighbours without a fill of their own, or none at all, change nothing.
	CHECK(FindPageFill(painted, side, [&painted](uint32) { return painted; }).At(anyShade).g == Approx(1.0f));
	CHECK(FindPageFill(painted, side, [](uint32) { return std::vector<uint32>{}; }).At(anyShade).g == Approx(1.0f));

	// A page with a fill never asks for its neighbours.
	bool asked = false;
	const std::vector<uint32> plain(side * side, 0xffc0c0c0u);
	CHECK(FindPageFill(plain, side, [&asked](uint32) { asked = true; return std::vector<uint32>(100, 0xff888888u); }).At(anyShade).g == Approx(192.0f / 255.0f));
	CHECK_FALSE(asked);
}

TEST_CASE("MinimapShading_Page_Fill_Is_Looked_For_Further_Out_When_The_Neighbours_Are_Painted_As_Well", "[minimap_shading]")
{
	// A region several pages wide without a spot of bare ground: the pages in its middle have only painted neighbours.
	constexpr uint32 side = 33;
	std::vector<uint32> painted;
	for (uint32 i = 0; i < side * side; ++i)
	{
		const uint32 tone = 0x20 + (i % 20) * 10;
		painted.push_back(0xff000000u | (tone << 16) | (tone << 8) | tone);
	}

	std::vector<uint32> distances;
	const PageFill fill = FindPageFill(painted, side, [&painted, &distances](const uint32 distance)
	{
		distances.push_back(distance);
		return distance < 2 ? painted : std::vector<uint32>(100, 0xff888888u);
	});
	CHECK(fill.At(Rgb{ 0.3f, 0.3f, 0.3f }).g == Approx(136.0f / 255.0f));
	CHECK(distances == std::vector<uint32>{ 1, 2 });
}

TEST_CASE("MinimapShading_Woodland_Tints_The_Ground_Below_Trees_And_Leaves_The_Rest", "[minimap_shading]")
{
	constexpr uint32 size = 64;
	constexpr float metresPerPixel = 0.5f;
	const Rgb ground{ 0.4f, 0.5f, 0.2f };
	const Rgb way{ 0.8f, 0.7f, 0.5f };

	// A tree on the page and one that stands beyond its western edge.
	const Woodland wood = CoverWithTrees({ TreeCrown{ 16.0f, 16.0f, 5.0f, 12.0f }, TreeCrown{ -2.0f, 26.0f, 5.0f, 12.0f } }, size, metresPerPixel);
	REQUIRE(wood.cover.size() == size * size);
	CHECK(wood.cover[32 * size + 32] > 0.8f);
	CHECK(wood.cover[52 * size + 1] > 0.2f);
	CHECK(wood.cover[10 * size + 60] == 0.0f);

	const Rgb below = ShadeWoodland(ground, wood, size, 32, 32, metresPerPixel);
	CHECK(below.g < ground.g);
	CHECK(below.g > ground.g * 0.4f);

	// A way through the wood stays brighter than the ground beside it.
	CHECK(ShadeWoodland(way, wood, size, 32, 32, metresPerPixel).r > below.r * 1.5f);

	// Open ground far from trees keeps its colour, and so does a page without any.
	CHECK(ShadeWoodland(ground, wood, size, 60, 10, metresPerPixel).g == Approx(ground.g));
	CHECK(CoverWithTrees({}, size, metresPerPixel).cover.empty());
	CHECK(ShadeWoodland(ground, Woodland{}, size, 5, 5, metresPerPixel).g == Approx(ground.g));
}

TEST_CASE("MinimapShading_Terrain_Relief_Keeps_Flat_Ground_And_Deepens_Slopes", "[minimap_shading]")
{
	CHECK(TerrainReliefLight(0.0f, 1.0f, 0.0f) == Approx(1.0f));
	CHECK(TerrainReliefLight(0.2f, 0.96f, 0.2f) < ReliefLight(0.2f, 0.96f, 0.2f));
	CHECK(TerrainReliefLight(-0.2f, 0.96f, -0.2f) >= ReliefLight(-0.2f, 0.96f, -0.2f));
}

TEST_CASE("MinimapShading_Noise_Is_Deterministic_And_Bounded", "[minimap_shading]")
{
	for (int32 i = 0; i < 200; ++i)
	{
		const float x = static_cast<float>(i) * 1.37f - 100.0f;
		const float z = static_cast<float>(i) * -0.71f + 33.0f;
		const float n = Fbm(x, z, 4);
		CHECK(n >= 0.0f);
		CHECK(n <= 1.0f);
		CHECK(n == Fbm(x, z, 4));
	}
}

TEST_CASE("MinimapShading_Chamfer_Distance_Measures_Pixels_To_Target", "[minimap_shading]")
{
	constexpr uint32 size = 16;
	std::vector<uint8> target(size * size, 0);
	target[5 * size + 5] = 1;

	std::vector<int32> nearest;
	const std::vector<float> dist = ChamferDistance(target, size, &nearest);

	CHECK(dist[5 * size + 5] == 0.0f);
	CHECK(dist[5 * size + 9] == Approx(4.0f));
	CHECK(dist[9 * size + 9] == Approx(4.0f * 4.0f / 3.0f));
	CHECK(nearest[0] == static_cast<int32>(5 * size + 5));
}

TEST_CASE("MinimapShading_Chamfer_Without_Targets_Is_Unreachable", "[minimap_shading]")
{
	constexpr uint32 size = 8;
	const std::vector<uint8> target(size * size, 0);
	std::vector<int32> nearest;
	const std::vector<float> dist = ChamferDistance(target, size, &nearest);
	CHECK(dist[0] == std::numeric_limits<float>::max());
	CHECK(nearest[0] == -1);
}
