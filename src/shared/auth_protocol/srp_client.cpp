// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "srp_client.h"

#include "base/constants.h"

#include <cassert>

namespace mmo::auth
{
	SrpClient::SrpClient(String authName, const SHA1Hash& authHash)
		: m_authName(std::move(authName))
		, m_authHash(authHash)
	{
	}

	void SrpClient::Calculate(const BigNumber& B, const BigNumber& s)
	{
		// Generate a
		BigNumber a;
		a.setRand(19 * 8);
		assert(a.asUInt32() > 0);

		// Hash generator
		HashGeneratorSha1 gen;

		// Calculate x
		gen.update(reinterpret_cast<const char*>(s.asByteArray().data()), s.getNumBytes());
		gen.update(reinterpret_cast<const char*>(m_authHash.data()), m_authHash.size());
		const SHA1Hash xHash = gen.finalize();
		BigNumber x;
		x.setBinary(xHash.data(), xHash.size());

		// Calculate A
		m_A = constants::srp::g.modExp(a, constants::srp::N);

		// Calculate u
		const SHA1Hash uHash = Sha1_BigNumbers({ m_A, B });
		BigNumber u;
		u.setBinary(uHash.data(), uHash.size());

		// Calculate S
		BigNumber k{ 3 };
		BigNumber difference = B;
		difference = difference - k * constants::srp::g.modExp(x, constants::srp::N);
		const BigNumber S = difference.modExp((a + u * x), constants::srp::N);
		assert(S.asUInt32() > 0);

		// Calculate proof hashes M1 (client) and M2 (server)

		// Split it into 2 separate strings, interleaved
		// Leave space for terminating 0
		char S1[16 + 1], S2[16 + 1];
		auto arrS = S.asByteArray(32);
		for (uint32 i = 0; i < 16; i++)
		{
			S1[i] = arrS[i * 2];
			S2[i] = arrS[i * 2 + 1];
		}

		// Calculate the hash for each string
		gen.update(static_cast<const char*>(S1), 16);
		SHA1Hash S1hash = gen.finalize();
		gen.update(static_cast<const char*>(S2), 16);
		SHA1Hash S2hash = gen.finalize();

		// Re-combine them to form the session key
		uint8 S_hash[40];
		for (uint32 i = 0; i < 20; i++)
		{
			S_hash[i * 2] = S1hash[i];
			S_hash[i * 2 + 1] = S2hash[i];
		}

		// Store the session key as BigNumber so that we can use it for 
		// calculations later on.
		m_sessionKey.setBinary(static_cast<uint8*>(S_hash), 40);

		// Generate hash of plain username
		gen.update(static_cast<const char*>(m_authName.c_str()), m_authName.size());
		const auto userhash2 = gen.finalize();

		// Generate N and g hashes
		const auto Nhash = Sha1_BigNumbers({ constants::srp::N });
		const auto ghash = Sha1_BigNumbers({ constants::srp::g });

		// Combine N and g hash like this: (N ^ g)
		uint8 Ng_hash[20];
		for (uint32 i = 0; i < 20; i++) Ng_hash[i] = Nhash[i] ^ ghash[i];

		// Convert the hash into a number so we can calculate easier
		BigNumber t_Ng_hash{ Ng_hash, 20 };

		// Caluclate M1 hash sent to the server
		Sha1_Add_BigNumbers(gen, { t_Ng_hash });
		// As a whole: a number would lose a zero byte at the end, and the server would refuse the name for good.
		gen.update(reinterpret_cast<const char*>(userhash2.data()), userhash2.size());
		Sha1_Add_BigNumbers(gen, { s, m_A, B });
		gen.update(reinterpret_cast<const char*>(S_hash), 40);
		m_proof = gen.finalize();

		// Calculate M2 hash to store for later comparison on server answer
		Sha1_Add_BigNumbers(gen, { m_A });
		gen.update(reinterpret_cast<const char*>(m_proof.data()), m_proof.size());
		gen.update(reinterpret_cast<const char*>(S_hash), 40);
		m_expectedAnswer = gen.finalize();
	}
}
