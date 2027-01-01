// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "deferred_shading/ocean_feed.h"

#include <vector>

using namespace mmo;

namespace
{
	/// Stands in for OceanPass: remembers whether it ever received a mask.
	struct FakeOceanPass
	{
		OceanSurfaceState surface;
		uint32 uploads { 0 };

		bool IsSupported() const { return true; }
		bool HasMask() const { return uploads > 0; }
		const OceanSurfaceState& GetSurfaceState() const { return surface; }
		void SetSurfaceState(const OceanSurfaceState& state) { surface = state; }
		void SetSettings(const OceanSettings&) {}
		void UploadMask(const std::vector<uint8>&, uint32) { ++uploads; }
	};

	/// Stands in for terrain::Terrain: a loaded world without any sea.
	struct FakeTerrain
	{
		void SetOceanRenderedExternally(bool) {}
		uint64 GetOceanMaskRevision() const { return 1; }
		float GetSeaLevel() const { return 0.0f; }

		void BuildOceanMask(const float x, const float z, const uint32 texelsPerSide, std::vector<uint8>& texels, float& originX, float& originZ) const
		{
			texels.assign(static_cast<size_t>(texelsPerSide) * texelsPerSide * 2, 0);
			originX = x - 100.0f;
			originZ = z - 200.0f;
		}
	};
}

TEST_CASE("Ocean feed uploads the mask once while nothing changes", "[ocean]")
{
	OceanFeed<FakeTerrain> feed(4.0f);
	FakeTerrain terrain;
	FakeOceanPass pass;

	feed.Update(pass, &terrain, Vector3(10.0f, 0.0f, 20.0f), OceanSettings());
	feed.Update(pass, &terrain, Vector3(10.0f, 0.0f, 20.0f), OceanSettings());

	CHECK(pass.uploads == 1);
}

TEST_CASE("Ocean feed gives a recreated ocean pass its mask at once", "[ocean]")
{
	// A ui reload destroys the renderer and creates a new one while world and camera stay the same.
	// Without a mask the ocean shader draws open sea everywhere.
	OceanFeed<FakeTerrain> feed(4.0f);
	FakeTerrain terrain;
	FakeOceanPass before;
	feed.Update(before, &terrain, Vector3(10.0f, 0.0f, 20.0f), OceanSettings());

	FakeOceanPass after;
	feed.Update(after, &terrain, Vector3(10.0f, 0.0f, 20.0f), OceanSettings());

	CHECK(after.uploads == 1);
	CHECK(after.surface.enabled);
	CHECK(after.surface.maskOriginX == Approx(-90.0f));
	CHECK(after.surface.maskOriginZ == Approx(-180.0f));
	CHECK(after.surface.maskTexelSize == Approx(4.0f));
}

TEST_CASE("Ocean feed makes a later mask in the background and places it once it is there", "[ocean]")
{
	OceanFeed<FakeTerrain> feed(4.0f);
	FakeTerrain terrain;
	FakeOceanPass pass;
	feed.Update(pass, &terrain, Vector3(10.0f, 0.0f, 20.0f), OceanSettings());
	REQUIRE(pass.uploads == 1);

	// Far enough for a new window. The old mask stays where it is until the new one is uploaded.
	const Vector3 farAway(1010.0f, 0.0f, 20.0f);
	feed.Update(pass, &terrain, farAway, OceanSettings());
	CHECK(pass.uploads == 1);
	CHECK(pass.surface.maskOriginX == Approx(-90.0f));

	feed.Update(pass, &terrain, farAway, OceanSettings());
	CHECK(pass.uploads == 2);
	CHECK(pass.surface.maskOriginX == Approx(910.0f));

	feed.Update(pass, &terrain, farAway, OceanSettings());
	CHECK(pass.uploads == 2);
}
