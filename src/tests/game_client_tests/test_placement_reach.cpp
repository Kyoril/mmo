// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "game_common/placement_reach.h"

#include "binary_io/reader.h"
#include "binary_io/stream_sink.h"
#include "binary_io/stream_source.h"
#include "binary_io/writer.h"

#include <sstream>

using namespace mmo;

namespace
{
	constexpr uint64 HavenId = 4656598557372933478ull;

	// The town as it stands on map 0: its origin lies in page (30, 33), its south wall in row 35.
	const Vector3 havenOrigin(-689.0f, -1.0f, 1025.0f);
	const AABB havenBounds(Vector3(-995.0f, -20.0f, 943.0f), Vector3(-383.0f, 90.0f, 1657.0f));

	PlacementReachIndex MakeHavenIndex()
	{
		PlacementReachIndex index;
		REQUIRE(index.Update(HavenId, havenOrigin, havenBounds));
		return index;
	}

	/// Moves the 3 x 3 pages around the player like LoadedPageSection: new pages are loaded before old ones go.
	class Walker
	{
	public:
		explicit Walker(ReachingPlacementStreaming& streaming)
			: m_streaming(streaming)
		{
		}

		void MoveTo(const uint8 x, const uint8 z)
		{
			std::set<std::pair<uint8, uint8>> pages;
			for (int dx = -1; dx <= 1; ++dx)
			{
				for (int dz = -1; dz <= 1; ++dz)
				{
					pages.emplace(static_cast<uint8>(x + dx), static_cast<uint8>(z + dz));
				}
			}

			for (const auto& page : pages)
			{
				if (!m_pages.contains(page))
				{
					loads += m_streaming.OnPageLoaded(page.first, page.second).size();
				}
			}
			for (const auto& page : m_pages)
			{
				if (!pages.contains(page))
				{
					unloads += m_streaming.OnPageUnloaded(page.first, page.second).size();
				}
			}
			m_pages = pages;
		}

		size_t loads = 0;
		size_t unloads = 0;

	private:
		ReachingPlacementStreaming& m_streaming;
		std::set<std::pair<uint8, uint8>> m_pages;
	};
}

TEST_CASE("A placement covers every page its bounds touch and the one of its origin", "[placement_reach]")
{
	CHECK(GetCoveredPages(havenOrigin, havenBounds) == PageRect{ 30, 33, 31, 35 });
	CHECK(GetPageOverhang(havenOrigin, havenBounds) == Approx(1657.0f - 3200.0f / 3.0f));

	// A model whose geometry stands far from its origin still belongs to the page of the origin.
	const AABB aside(Vector3(600.0f, 0.0f, 10.0f), Vector3(700.0f, 10.0f, 20.0f));
	CHECK(GetCoveredPages(Vector3(10.0f, 0.0f, 10.0f), aside) == PageRect{ 32, 32, 33, 32 });

	// Bounds that are not known, and bounds beyond the edge of the world
	CHECK(GetCoveredPages(havenOrigin, AABB()) == PageRect{ 30, 33, 30, 33 });
	CHECK(GetPageOverhang(havenOrigin, AABB()) == 0.0f);
	CHECK(GetCoveredPages(Vector3::Zero, AABB(Vector3(-1.0e6f, 0.0f, -1.0e6f), Vector3(1.0e6f, 1.0f, 1.0e6f))) == PageRect{ 0, 0, 63, 63 });
}

TEST_CASE("Only placements that reach far over their page are in the index", "[placement_reach]")
{
	PlacementReachIndex index = MakeHavenIndex();
	const Vector3 origin(10.0f, 0.0f, 10.0f);

	CHECK_FALSE(index.Update(7, origin, AABB(Vector3(-49.0f, 0.0f, 0.0f), Vector3(20.0f, 5.0f, 20.0f))));
	CHECK(index.Find(7) == nullptr);

	CHECK(index.Update(7, origin, AABB(Vector3(-51.0f, 0.0f, 0.0f), Vector3(20.0f, 5.0f, 20.0f))));
	REQUIRE(index.Find(7) != nullptr);
	CHECK(index.Find(7)->originPage == ((32 << 8) | 32));

	// The same again changes nothing, moving it away from the border takes it out
	CHECK_FALSE(index.Update(7, origin, AABB(Vector3(-51.0f, 0.0f, 0.0f), Vector3(20.0f, 5.0f, 20.0f))));
	CHECK(index.Update(7, Vector3(200.0f, 0.0f, 200.0f), AABB(Vector3(140.0f, 0.0f, 190.0f), Vector3(210.0f, 5.0f, 210.0f))));
	CHECK(index.Find(7) == nullptr);

	CHECK(index.Remove(HavenId));
	CHECK_FALSE(index.Remove(HavenId));
}

TEST_CASE("An index that is out of date is noticed", "[placement_reach]")
{
	const PlacementReachIndex index = MakeHavenIndex();
	CHECK(index.Covers(HavenId, havenOrigin, havenBounds));

	// The town grew into another row of pages, or a large building was never entered
	CHECK_FALSE(index.Covers(HavenId, havenOrigin, AABB(havenBounds.min, Vector3(-383.0f, 90.0f, 2200.0f))));
	CHECK_FALSE(index.Covers(8, havenOrigin, havenBounds));

	// A small one does not have to be in it
	CHECK(index.Covers(8, Vector3(10.0f, 0.0f, 10.0f), AABB(Vector3(5.0f, 0.0f, 5.0f), Vector3(15.0f, 5.0f, 15.0f))));
}

TEST_CASE("The index survives writing and reading", "[placement_reach]")
{
	PlacementReachIndex index = MakeHavenIndex();
	index.Update(7, Vector3(10.0f, 0.0f, 10.0f), AABB(Vector3(-60.0f, 0.0f, 0.0f), Vector3(20.0f, 5.0f, 20.0f)));

	std::stringstream stream;
	io::StreamSink sink{ stream };
	io::Writer writer{ sink };
	index.Write(writer);

	io::StreamSource source{ stream };
	io::Reader reader{ source };
	PlacementReachIndex copy;
	REQUIRE(copy.Read(reader));
	CHECK(copy.GetPlacements() == index.GetPlacements());

	// A file that ends too early leaves nothing half read
	std::stringstream cut(stream.str().substr(0, stream.str().size() - 4));
	io::StreamSource cutSource{ cut };
	io::Reader cutReader{ cutSource };
	CHECK_FALSE(copy.Read(cutReader));
	CHECK(copy.GetPlacements().empty());
}

TEST_CASE("Haven stays loaded while the player walks through its south gate", "[placement_reach]")
{
	ReachingPlacementStreaming streaming;
	streaming.SetIndex(MakeHavenIndex());
	Walker walker(streaming);

	// From far in the south: the town is not there yet, then comes with the first page it stands on
	walker.MoveTo(30, 37);
	CHECK_FALSE(streaming.IsWanted(HavenId));
	walker.MoveTo(30, 36);
	CHECK(streaming.IsWanted(HavenId));

	// Through the gate and back, several times: loaded once, never unloaded
	for (int i = 0; i < 3; ++i)
	{
		walker.MoveTo(30, 35);
		walker.MoveTo(30, 34);
		walker.MoveTo(30, 33);
		walker.MoveTo(30, 34);
		walker.MoveTo(30, 35);
		CHECK(streaming.IsWanted(HavenId));
	}
	CHECK(walker.loads == 1);
	CHECK(walker.unloads == 0);

	// It goes when no page it stands on is loaded any more, and comes back
	walker.MoveTo(30, 37);
	CHECK_FALSE(streaming.IsWanted(HavenId));
	CHECK(walker.unloads == 1);
	walker.MoveTo(30, 36);
	CHECK(walker.loads == 2);

	streaming.Clear();
	CHECK_FALSE(streaming.IsWanted(HavenId));
}

TEST_CASE("A page that is reported twice does not load a placement twice", "[placement_reach]")
{
	ReachingPlacementStreaming streaming;
	streaming.SetIndex(MakeHavenIndex());

	// The loading screen asks for the pages around the player again after the page section did
	CHECK(streaming.OnPageLoaded(30, 34).size() == 1);
	CHECK(streaming.OnPageLoaded(30, 34).empty());
	CHECK(streaming.OnPageLoaded(5, 5).empty());
	CHECK(streaming.OnPageUnloaded(5, 5).empty());
	CHECK(streaming.OnPageUnloaded(30, 34) == std::vector<uint64>{ HavenId });
	CHECK(streaming.OnPageUnloaded(30, 34).empty());
}

TEST_CASE("A new index counts the pages that are loaded already", "[placement_reach]")
{
	ReachingPlacementStreaming streaming;
	streaming.OnPageLoaded(30, 35);
	streaming.SetIndex(MakeHavenIndex());
	CHECK(streaming.IsReaching(HavenId, MakeHavenIndex().Find(HavenId)->originPage));
	CHECK(streaming.IsWanted(HavenId));

	streaming.SetIndex(PlacementReachIndex());
	CHECK_FALSE(streaming.IsReaching(HavenId, MakeHavenIndex().Find(HavenId)->originPage));
	CHECK_FALSE(streaming.IsWanted(HavenId));
}

TEST_CASE("A building that is stored with another page than the index says comes with its page", "[placement_reach]")
{
	ReachingPlacementStreaming streaming;
	streaming.SetIndex(MakeHavenIndex());
	const uint16 indexedPage = MakeHavenIndex().Find(HavenId)->originPage;
	CHECK(streaming.IsReaching(HavenId, indexedPage));
	CHECK_FALSE(streaming.IsReaching(HavenId, indexedPage + 1));
	CHECK_FALSE(streaming.IsReaching(HavenId + 1, indexedPage));
}

TEST_CASE("The id of a placement is read from its file name", "[placement_reach]")
{
	CHECK(GetPlacementIdFromFile("Worlds/Development/Development/Entities/7713/4656598557372933478.wobj") == HavenId);
	CHECK(GetPlacementIdFromFile("18446744073709551615.wobj") == 18446744073709551615ull);
	CHECK(GetPlacementIdFromFile("Worlds/Demo/Entities/7713/house.wobj") == 0);
	CHECK(GetPlacementIdFromFile("") == 0);
}
