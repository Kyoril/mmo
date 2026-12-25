// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "realm_server/rest_forms.h"
#include "realm_server/server_login.h"

#include "base/big_number.h"
#include "base/constants.h"
#include "base/sha1.h"
#include "nlohmann/json.hpp"
#include "realm_server/services/gate/gate_messages.h"
#include "realm_server/services/placement/placement_messages.h"
#include "realm_server/services/placement/shard_directory.h"

using namespace mmo;

TEST_CASE("Only a complete id names a shard", "[rest_forms]")
{
	const InstanceId id = GenerateInstanceId();
	const String text = id.to_string();
	CHECK(ReadShardId({ { "id", text } }) == id);
	CHECK_FALSE(ReadShardId({}));
	CHECK_FALSE(ReadShardId({ { "id", "" } }));
	CHECK_FALSE(ReadShardId({ { "id", text.substr(0, 8) } }));
}

TEST_CASE("A countdown is a number of seconds", "[rest_forms]")
{
	const auto read = [](const String& text) { return ReadCountdown({ { "countdown", text } }); };
	CHECK(ReadCountdown({}) == ConfiguredCountdown);
	CHECK(read("0") == 0);
	CHECK(read("600") == 600);
	CHECK_FALSE(read(""));
	CHECK_FALSE(read("-1"));
	CHECK_FALSE(read("1x"));
	CHECK_FALSE(read("4294967296"));

	// This number stands for the configured time.
	CHECK_FALSE(read("4294967295"));
}

TEST_CASE("An id in a request is a positive number", "[rest_forms][admin]")
{
	const auto read = [](const String& text) { return ReadId({ { "id", text } }, "id"); };
	CHECK(read("12") == 12);
	CHECK(read("18446744073709551615") == 18446744073709551615ull);
	CHECK_FALSE(ReadId({}, "id"));
	CHECK_FALSE(read(""));
	CHECK_FALSE(read("0"));
	CHECK_FALSE(read("-1"));
	CHECK_FALSE(read("12x"));
	CHECK_FALSE(read("18446744073709551616"));
}

TEST_CASE("The login of a server belongs to the hash in its config", "[rest_forms][admin]")
{
	const ServerLogin login = MakeServerLogin("node1", "Secret");
	CHECK(login.name == "NODE1");

	// What the server does with the hash from its config.
	const String config = "NODE1:SECRET";
	const SHA1Hash hash = sha1(config.c_str(), config.size());
	BigNumber s;
	s.setHexStr(login.s);
	HashGeneratorSha1 generator;
	generator.update(reinterpret_cast<const char*>(s.asByteArray().data()), s.getNumBytes());
	generator.update(reinterpret_cast<const char*>(hash.data()), hash.size());
	const SHA1Hash xHash = generator.finalize();
	BigNumber x;
	x.setBinary(xHash.data(), xHash.size());
	CHECK(BigNumber(constants::srp::g).modExp(x, constants::srp::N).asHexStr() == login.v);

	CHECK(MakeServerLogin("node1", "Secret").s != login.s);
}

TEST_CASE("The list of workers is complete JSON", "[rest_forms]")
{
	const WorkerList list{ { { 1, "WORKER1", { 12, 5000, "play.example", 8130 } }, { 2, "A \"quoted\" name", { 0, 100, "", 0 }, WorkerState::Draining }, { 3, "", {}, WorkerState::Away } } };
	CHECK(DescribeWorkers(list).dump() ==
		R"({"workers":[{"address":"play.example","id":1,"maxPlayers":5000,"name":"WORKER1","players":12,"port":8130,"state":"active"},)"
		R"({"address":"","id":2,"maxPlayers":100,"name":"A \"quoted\" name","players":0,"port":0,"state":"draining"},)"
		R"({"address":"","id":3,"maxPlayers":0,"name":"","players":0,"port":0,"state":"away"}]})");
	CHECK(DescribeWorkers({}).dump() == R"({"workers":[]})");
}
