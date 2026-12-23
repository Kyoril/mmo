// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "binary_io/memory_source.h"
#include "binary_io/vector_sink.h"
#include "game/shard_list.h"

#include <string>

using namespace mmo;

namespace
{
	InstanceId Id(const char* text)
	{
		return InstanceId::from_string(text).value();
	}

	game::ShardListData Sample()
	{
		game::ShardListData data;
		data.own = Id("a0f63e46-9c4b-42d1-b1df-8bbf37e7e50c");
		data.shards.push_back({ data.own, 0, "World 1", ShardState::Open, 12, true });
		data.shards.push_back({ Id("11111111-9c4b-42d1-b1df-8bbf37e7e50c"), 5, "World 2", ShardState::Draining, 0, false });
		data.queues.push_back({ 0, 3 });
		return data;
	}

	std::vector<char> Serialize(const game::ShardListData& data)
	{
		std::vector<char> buffer;
		io::VectorSink sink{ buffer };
		io::Writer writer{ sink };
		writer << data;
		return buffer;
	}

	bool Deserialize(const std::vector<char>& buffer, game::ShardListData& data)
	{
		io::MemorySource source{ buffer.data(), buffer.data() + buffer.size() };
		io::Reader reader{ source };
		return static_cast<bool>(reader >> data);
	}
}

TEST_CASE("The shard list arrives as it was sent", "[shard_list]")
{
	game::ShardListData received;
	REQUIRE(Deserialize(Serialize(Sample()), received));
	CHECK(received.own == Sample().own);
	REQUIRE(received.shards.size() == 2);
	CHECK(received.shards[1].id == Sample().shards[1].id);
	CHECK(received.shards[1].mapId == 5);
	CHECK(received.shards[1].node == "World 2");
	CHECK(received.shards[1].state == ShardState::Draining);
	CHECK(received.shards[0].players == 12);
	CHECK(received.shards[0].isDirect);
	CHECK_FALSE(received.shards[1].isDirect);
	REQUIRE(received.queues.size() == 1);
	CHECK(received.queues[0].length == 3);
}

TEST_CASE("A shard list that is cut off is refused", "[shard_list]")
{
	const std::vector<char> buffer = Serialize(Sample());
	for (size_t size = 0; size < buffer.size(); ++size)
	{
		CAPTURE(size);
		game::ShardListData received;
		CHECK_FALSE(Deserialize(std::vector<char>(buffer.begin(), buffer.begin() + size), received));
	}
}
