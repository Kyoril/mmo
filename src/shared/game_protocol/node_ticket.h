// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

#include <array>

namespace mmo
{
	class BigNumber;

	namespace game
	{
		/// A key or proof of the handshake between client and world node (HMAC-SHA256).
		using NodeKey = std::array<uint8, 32>;

		/// Random value that makes each handshake unique.
		using NodeNonce = std::array<uint8, 32>;

		/// Derives the key of a ticket. Realm and client compute it on their own from the session
		/// key they share, so it never travels to the client.
		NodeKey DeriveTicketKey(const BigNumber& sessionKey, uint64 ticketId, uint64 characterId);

		/// What the client sends to prove that it holds the ticket key.
		NodeKey ComputeClientProof(const NodeKey& ticketKey, const NodeNonce& nodeNonce, const NodeNonce& clientNonce);

		/// What the node answers to prove the same.
		NodeKey ComputeNodeProof(const NodeKey& ticketKey, const NodeNonce& nodeNonce, const NodeNonce& clientNonce);

		/// Derives the key for the packet cipher of the connection.
		NodeKey DeriveCipherKey(const NodeKey& ticketKey, const NodeNonce& nodeNonce, const NodeNonce& clientNonce);

		/// Compares two keys without revealing through the time it takes where they differ.
		bool ConstantTimeEquals(const NodeKey& a, const NodeKey& b);

		/// Fills the value with secure randomness.
		/// @returns false if none is available. The connection must be refused then.
		bool GenerateNonce(NodeNonce& out);

		/// Generates a random ticket id other than 0.
		/// @returns false if no secure randomness is available.
		bool GenerateTicketId(uint64& out);
	}
}
