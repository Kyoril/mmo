// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "node_ticket.h"

#include "base/big_number.h"

#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/rand.h>

#include <string_view>
#include <vector>

namespace mmo
{
	namespace game
	{
		namespace
		{
			NodeKey hmacSha256(const uint8* key, const size_t keyLength, const std::vector<uint8>& message)
			{
				NodeKey result{};
				unsigned int length = static_cast<unsigned int>(result.size());
				HMAC(EVP_sha256(), key, static_cast<int>(keyLength), message.data(), message.size(), result.data(), &length);
				return result;
			}

			void append(std::vector<uint8>& message, const std::string_view text)
			{
				message.insert(message.end(), text.begin(), text.end());
			}

			/// Little endian on every platform.
			void append(std::vector<uint8>& message, const uint64 value)
			{
				for (int shift = 0; shift < 64; shift += 8)
				{
					message.push_back(static_cast<uint8>(value >> shift));
				}
			}

			NodeKey deriveFromNonces(const NodeKey& ticketKey, const std::string_view label, const NodeNonce& nodeNonce, const NodeNonce& clientNonce)
			{
				std::vector<uint8> message;
				append(message, label);
				message.insert(message.end(), nodeNonce.begin(), nodeNonce.end());
				message.insert(message.end(), clientNonce.begin(), clientNonce.end());
				return hmacSha256(ticketKey.data(), ticketKey.size(), message);
			}
		}

		NodeKey DeriveTicketKey(const BigNumber& sessionKey, const uint64 ticketId, const uint64 characterId)
		{
			std::vector<uint8> message;
			append(message, "mmo node ticket");
			append(message, ticketId);
			append(message, characterId);

			const std::vector<uint8> key = sessionKey.asByteArray();
			return hmacSha256(key.data(), key.size(), message);
		}

		NodeKey ComputeClientProof(const NodeKey& ticketKey, const NodeNonce& nodeNonce, const NodeNonce& clientNonce)
		{
			return deriveFromNonces(ticketKey, "mmo node client proof", nodeNonce, clientNonce);
		}

		NodeKey ComputeNodeProof(const NodeKey& ticketKey, const NodeNonce& nodeNonce, const NodeNonce& clientNonce)
		{
			return deriveFromNonces(ticketKey, "mmo node server proof", nodeNonce, clientNonce);
		}

		NodeKey DeriveCipherKey(const NodeKey& ticketKey, const NodeNonce& nodeNonce, const NodeNonce& clientNonce)
		{
			return deriveFromNonces(ticketKey, "mmo node cipher", nodeNonce, clientNonce);
		}

		bool ConstantTimeEquals(const NodeKey& a, const NodeKey& b)
		{
			return CRYPTO_memcmp(a.data(), b.data(), a.size()) == 0;
		}

		bool GenerateNonce(NodeNonce& out)
		{
			return RAND_bytes(out.data(), static_cast<int>(out.size())) == 1;
		}

		bool GenerateTicketId(uint64& out)
		{
			do
			{
				if (RAND_bytes(reinterpret_cast<unsigned char*>(&out), sizeof(out)) != 1)
				{
					return false;
				}
			}
			while (out == 0);

			return true;
		}
	}
}
