// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "realm_link/node_report.h"

#include "binary_io/vector_sink.h"

using namespace mmo;

namespace
{
	NodeReport MakeReport(const size_t characters, const size_t kept)
	{
		NodeReport report;
		report.links = { { 1, 11, { 5, 6 } }, { 2, 12, { 7 } } };
		report.instances = { { InstanceId(std::array<uint8, 16>{ 3 }), 0 }, { InstanceId(std::array<uint8, 16>{ 4 }), 12 } };
		for (size_t i = 0; i < characters; ++i)
		{
			report.characters.push_back({ 100 + i, static_cast<WorkerId>(1 + i % 2), { i, 3 } });
		}
		for (size_t i = 0; i < kept; ++i)
		{
			report.kept.emplace_back(5000 + i, CharacterStay{ 9, 4 });
		}
		return report;
	}
}

TEST_CASE("The report of a node arrives as it was", "[node_report]")
{
	const auto [characters, kept, parts] = GENERATE(table<size_t, size_t, size_t>({ { 0, 0, 1 }, { 2, 1, 1 }, { 1000, 1000, 1 }, { 3000, 1500, 3 }, { 5, 1001, 2 } }));
	const NodeReport report = MakeReport(characters, kept);
	const std::vector<NodeReport> split = report.Split();
	REQUIRE(split.size() == parts);

	NodeReport read;
	for (const NodeReport& part : split)
	{
		CHECK_FALSE(read.isLast);
		std::vector<char> packet;
		io::VectorSink sink(packet);
		io::Writer writer(sink);
		part.Write(writer);
		CHECK(packet.size() < 100 * 1024);

		io::MemorySource source(packet);
		io::Reader reader(source);
		NodeReport arrived;
		REQUIRE(arrived.Read(reader));
		CHECK(source.getRest() == 0);
		read.Append(std::move(arrived));
	}
	CHECK(read.isLast);
	CHECK(read.links == report.links);
	CHECK(read.instances == report.instances);
	CHECK(read.characters == report.characters);
	CHECK(read.kept == report.kept);
}

TEST_CASE("A report that is cut off is not read", "[node_report]")
{
	std::vector<char> packet;
	io::VectorSink sink(packet);
	io::Writer writer(sink);
	MakeReport(3, 2).Write(writer);
	REQUIRE(packet.size() > 100);
	for (size_t size = 0; size < packet.size(); size += 7)
	{
		io::MemorySource source(packet.data(), packet.data() + size);
		io::Reader reader(source);
		NodeReport read;
		CHECK_FALSE(read.Read(reader));
	}
}
