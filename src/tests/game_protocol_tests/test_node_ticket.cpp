// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "game_protocol/node_ticket.h"
#include "base/big_number.h"

#include <set>

using namespace mmo;
using namespace mmo::game;

namespace
{
	const BigNumber sessionKey(String("112233445566778899AABBCCDDEEFF0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF"));
	constexpr uint64 ticketId = 0x1122334455667788;
	constexpr uint64 characterId = 0x0A0B0C;

	NodeNonce MakeNonce(const uint8 first)
	{
		NodeNonce nonce;
		for (size_t i = 0; i < nonce.size(); ++i)
		{
			nonce[i] = static_cast<uint8>(first + i);
		}
		return nonce;
	}
}

// The expected values were computed with Python's hmac module.
TEST_CASE("Ticket key and proofs match an independent implementation", "[node_ticket]")
{
	const NodeKey expectedTicket = { 0x55, 0xbd, 0xc6, 0x93, 0x63, 0xce, 0xc5, 0xe5, 0x84, 0x06, 0x48, 0xb4, 0xdc, 0x78, 0xde, 0x34, 0x9c, 0xef, 0xed, 0x28, 0x2d, 0x63, 0x53, 0x02, 0xa1, 0x72, 0x64, 0x25, 0xd3, 0x5f, 0x44, 0xe4 };
	const NodeKey expectedClient = { 0x9d, 0x9a, 0x80, 0xd3, 0x60, 0x3f, 0x24, 0xec, 0x7b, 0x29, 0x13, 0x0c, 0x2f, 0x66, 0x21, 0x12, 0x66, 0xb7, 0xce, 0x97, 0x3e, 0x8c, 0x27, 0xf0, 0x06, 0xef, 0xf7, 0x22, 0xeb, 0x8f, 0xe5, 0xae };
	const NodeKey expectedNode = { 0xbe, 0xb2, 0x43, 0xaa, 0xbf, 0x34, 0x68, 0xcf, 0x2e, 0x6b, 0x2b, 0x35, 0x53, 0x53, 0x4a, 0x5f, 0x0a, 0xb8, 0x60, 0x63, 0xbd, 0x26, 0xed, 0xc0, 0x00, 0xf8, 0x3c, 0x39, 0x50, 0xdb, 0xeb, 0xe1 };
	const NodeKey expectedCipher = { 0x59, 0xb5, 0x48, 0x9f, 0xd3, 0x87, 0xe2, 0x7a, 0x19, 0xdd, 0x7c, 0x11, 0x42, 0x8a, 0xd2, 0x4f, 0xea, 0x47, 0xa9, 0x96, 0x01, 0x36, 0xa0, 0xf4, 0x06, 0x38, 0x6c, 0x38, 0x99, 0xd5, 0xc1, 0x68 };

	const NodeKey ticketKey = DeriveTicketKey(sessionKey, ticketId, characterId);
	CHECK(ticketKey == expectedTicket);
	CHECK(ComputeClientProof(ticketKey, MakeNonce(0), MakeNonce(100)) == expectedClient);
	CHECK(ComputeNodeProof(ticketKey, MakeNonce(0), MakeNonce(100)) == expectedNode);
	CHECK(DeriveCipherKey(ticketKey, MakeNonce(0), MakeNonce(100)) == expectedCipher);
}

TEST_CASE("Every input changes the derived values", "[node_ticket]")
{
	const NodeKey ticketKey = DeriveTicketKey(sessionKey, ticketId, characterId);
	CHECK(DeriveTicketKey(sessionKey, ticketId + 1, characterId) != ticketKey);
	CHECK(DeriveTicketKey(sessionKey, ticketId, characterId + 1) != ticketKey);
	CHECK(DeriveTicketKey(BigNumber(String("1234")), ticketId, characterId) != ticketKey);

	const NodeKey proof = ComputeClientProof(ticketKey, MakeNonce(0), MakeNonce(100));
	CHECK(ComputeClientProof(ticketKey, MakeNonce(1), MakeNonce(100)) != proof);
	CHECK(ComputeClientProof(ticketKey, MakeNonce(0), MakeNonce(101)) != proof);
}

TEST_CASE("Keys are compared over their whole length", "[node_ticket]")
{
	const NodeKey key = DeriveTicketKey(sessionKey, ticketId, characterId);
	CHECK(ConstantTimeEquals(key, key));

	NodeKey first = key;
	first.front() ^= 1;
	CHECK_FALSE(ConstantTimeEquals(key, first));

	NodeKey last = key;
	last.back() ^= 0x80;
	CHECK_FALSE(ConstantTimeEquals(key, last));
}

TEST_CASE("Random values do not repeat", "[node_ticket]")
{
	std::set<NodeNonce> nonces;
	std::set<uint64> ids;
	for (int i = 0; i < 100; ++i)
	{
		NodeNonce nonce;
		uint64 id = 0;
		REQUIRE(GenerateNonce(nonce));
		REQUIRE(GenerateTicketId(id));
		CHECK(id != 0);
		nonces.insert(nonce);
		ids.insert(id);
	}
	CHECK(nonces.size() == 100);
	CHECK(ids.size() == 100);
}
