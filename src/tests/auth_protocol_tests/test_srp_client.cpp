// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "auth_protocol/srp_client.h"
#include "base/constants.h"

#include <array>

using namespace mmo;

namespace
{
	/// The server side, as the realm calculates it for a world node (World::OnLogonProof).
	class SrpServer final
	{
	public:
		SrpServer(const String& authName, const SHA1Hash& authHash, const BigNumber& salt)
			: m_authName(authName)
			, m_salt(salt)
		{
			const std::vector<uint8> saltBytes = salt.asByteArray();
			HashGeneratorSha1 gen;
			gen.update(reinterpret_cast<const char*>(saltBytes.data()), saltBytes.size());
			gen.update(reinterpret_cast<const char*>(authHash.data()), authHash.size());
			const SHA1Hash hash = gen.finalize();
			m_v = constants::srp::g.modExp(BigNumber{ hash.data(), hash.size() }, constants::srp::N);

			m_b.setRand(19 * 8);
			m_B = ((m_v * 3) + constants::srp::g.modExp(m_b, constants::srp::N)) % constants::srp::N;
		}

		[[nodiscard]] const BigNumber& GetB() const { return m_B; }

		void Finish(const BigNumber& A)
		{
			const SHA1Hash uHash = Sha1_BigNumbers({ A, m_B });
			BigNumber product = A;
			product = product * m_v.modExp(BigNumber{ uHash.data(), uHash.size() }, constants::srp::N);
			const BigNumber S = product.modExp(m_b, constants::srp::N);

			const std::vector<uint8> bytes = S.asByteArray(32);
			std::array<uint8, 40> key{};
			for (size_t half = 0; half < 2; ++half)
			{
				std::array<uint8, 16> part{};
				for (size_t i = 0; i < part.size(); ++i)
				{
					part[i] = bytes[i * 2 + half];
				}
				const SHA1Hash hash = sha1(reinterpret_cast<const char*>(part.data()), part.size());
				for (size_t i = 0; i < hash.size(); ++i)
				{
					key[i * 2 + half] = hash[i];
				}
			}
			sessionKey.setBinary(key.data(), key.size());

			const SHA1Hash NHash = Sha1_BigNumbers({ constants::srp::N });
			const SHA1Hash gHash = Sha1_BigNumbers({ constants::srp::g });
			std::array<uint8, 20> combined{};
			for (size_t i = 0; i < combined.size(); ++i)
			{
				combined[i] = NHash[i] ^ gHash[i];
			}
			const SHA1Hash nameHash = sha1(m_authName.data(), m_authName.size());

			HashGeneratorSha1 gen;
			Sha1_Add_BigNumbers(gen, { BigNumber{ combined.data(), combined.size() }, BigNumber{ nameHash.data(), nameHash.size() }, m_salt, A, m_B });
			gen.update(reinterpret_cast<const char*>(key.data()), key.size());
			proof = gen.finalize();

			Sha1_Add_BigNumbers(gen, { A });
			gen.update(reinterpret_cast<const char*>(proof.data()), proof.size());
			gen.update(reinterpret_cast<const char*>(key.data()), key.size());
			answer = gen.finalize();
		}

	public:
		BigNumber sessionKey;
		SHA1Hash proof {};
		SHA1Hash answer {};

	private:
		String m_authName;
		BigNumber m_salt;
		BigNumber m_v;
		BigNumber m_b;
		BigNumber m_B;
	};

	SHA1Hash HashOf(const String& text)
	{
		return sha1(text.data(), text.size());
	}

	void CheckLogin(const BigNumber& salt)
	{
		const SHA1Hash authHash = HashOf("NODE:SECRET");
		SrpServer server("NODE", authHash, salt);
		auth::SrpClient client("NODE", authHash);

		client.Calculate(server.GetB(), salt);
		server.Finish(client.GetA());

		REQUIRE(client.GetSessionKey() == server.sessionKey);
		REQUIRE(client.GetProof() == server.proof);
		REQUIRE(client.GetExpectedAnswer() == server.answer);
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

TEST_CASE("A wrong password gives another proof", "[srp]")
{
	BigNumber salt;
	salt.setRand(32 * 8);
	SrpServer server("NODE", HashOf("NODE:SECRET"), salt);
	auth::SrpClient client("NODE", HashOf("NODE:GUESS"));

	client.Calculate(server.GetB(), salt);
	server.Finish(client.GetA());

	CHECK(client.GetProof() != server.proof);
}
