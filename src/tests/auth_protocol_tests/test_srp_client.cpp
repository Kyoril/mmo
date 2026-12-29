// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "auth_protocol/srp_client.h"
#include "auth_protocol/srp_server.h"
#include "base/constants.h"

#include <algorithm>
#include <array>

using namespace mmo;

namespace
{
	SHA1Hash HashOf(const String& text)
	{
		return sha1(text.data(), text.size());
	}

	/// The verifier that is stored for a name and its password.
	BigNumber GetVerifier(const SHA1Hash& authHash, const BigNumber& salt)
	{
		const std::vector<uint8> saltBytes = salt.asByteArray();
		HashGeneratorSha1 gen;
		gen.update(reinterpret_cast<const char*>(saltBytes.data()), saltBytes.size());
		gen.update(reinterpret_cast<const char*>(authHash.data()), authHash.size());
		const SHA1Hash hash = gen.finalize();
		return constants::srp::g.modExp(BigNumber{ hash.data(), hash.size() }, constants::srp::N);
	}

	/// Logs in the way it goes over the network.
	std::optional<SrpResult> LogIn(auth::SrpClient& client, const SHA1Hash& storedHash, const BigNumber& salt, const String& name = "NODE")
	{
		SrpServer server(salt, GetVerifier(storedHash, salt));
		client.Calculate(server.GenerateChallenge().B, salt);

		std::array<uint8, 32> A{};
		std::ranges::copy(client.GetA().asByteArray(32), A.begin());
		std::array<uint8, 20> proof{};
		std::ranges::copy(client.GetProof(), proof.begin());
		return server.VerifyProof(A, proof, name);
	}

	/// Logs in with the right password and returns the session key.
	BigNumber CheckLogin(const BigNumber& salt)
	{
		auth::SrpClient client("NODE", HashOf("NODE:SECRET"));
		const std::optional<SrpResult> result = LogIn(client, HashOf("NODE:SECRET"), salt);

		REQUIRE(result);
		REQUIRE(client.GetSessionKey() == result->K);
		REQUIRE(client.GetExpectedAnswer() == result->m2);
		return result->K;
	}
}

TEST_CASE("Client and server calculate the same session key", "[srp]")
{
	for (int i = 0; i < 50; ++i)
	{
		BigNumber salt;
		salt.setRand(32 * 8);
		CheckLogin(salt);
	}
}

TEST_CASE("A session key with a leading zero byte works", "[srp]")
{
	// One login in 256 has such a key. World nodes and realms were refused with the right password then.
	BigNumber salt;
	salt.setRand(32 * 8);

	bool wasShort = false;
	for (int i = 0; i < 10000 && !wasShort; ++i)
	{
		wasShort = CheckLogin(salt).getNumBytes() < 40;
	}
	CHECK(wasShort);
}

TEST_CASE("A salt with a leading zero byte works", "[srp]")
{
	BigNumber salt;
	salt.setRand(31 * 8);
	REQUIRE(salt.getNumBytes() < 32);

	// The way it takes over the network: always 32 bytes.
	const std::vector<uint8> sent = salt.asByteArray(32);
	REQUIRE(sent.size() == 32);
	CheckLogin(BigNumber{ sent.data(), sent.size() });
}

TEST_CASE("A name whose hash ends with a zero byte can log in", "[srp]")
{
	// One name in 256 has such a hash. Its owner could never log in, whatever the password.
	const String name = GENERATE("LOAD00172", "LOAD00505");
	REQUIRE(HashOf(name).back() == 0);

	BigNumber salt;
	salt.setRand(32 * 8);
	auth::SrpClient client(name, HashOf(name + ":SECRET"));
	CHECK(LogIn(client, HashOf(name + ":SECRET"), salt, name));
}

TEST_CASE("A wrong password is refused", "[srp]")
{
	BigNumber salt;
	salt.setRand(32 * 8);
	auth::SrpClient client("NODE", HashOf("NODE:GUESS"));
	CHECK_FALSE(LogIn(client, HashOf("NODE:SECRET"), salt));
}
