// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/big_number.h"
#include "base/sha1.h"
#include "base/typedefs.h"

namespace mmo
{
	namespace auth
	{
		/// The client side of the SRP6a login that servers use among each other. One object is good for one login.
		class SrpClient final
		{
		public:
			/// @param authName The name to log in with, in upper case letters.
			/// @param authHash SHA1 of "NAME:PASSWORD", both in upper case letters.
			explicit SrpClient(String authName, const SHA1Hash& authHash);

		public:
			/// Calculates the session key and both proofs with a new random secret.
			/// @param B The public value of the server.
			/// @param s The salt of the account.
			void Calculate(const BigNumber& B, const BigNumber& s);

			/// Gets the public value of the client.
			[[nodiscard]] const BigNumber& GetA() const { return m_A; }

			/// Gets the proof to send to the server (M1).
			[[nodiscard]] const SHA1Hash& GetProof() const { return m_proof; }

			/// Gets the proof the server has to answer with (M2).
			[[nodiscard]] const SHA1Hash& GetExpectedAnswer() const { return m_expectedAnswer; }

			/// Gets the session key both sides share.
			[[nodiscard]] const BigNumber& GetSessionKey() const { return m_sessionKey; }

		private:
			String m_authName;
			SHA1Hash m_authHash;
			BigNumber m_A;
			BigNumber m_sessionKey;
			SHA1Hash m_proof {};
			SHA1Hash m_expectedAnswer {};
		};
	}
}
