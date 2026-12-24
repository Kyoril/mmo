// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "database.h"

#include "base/big_number.h"
#include "base/sha1.h"

namespace mmo
{
	/// Whether a client may enter a realm with the session of its login.
	enum class SessionCheck : uint8
	{
		/// It may.
		Valid,

		/// The account has never logged in, or its session was ended.
		NoSession,

		/// The account is banned.
		Banned,

		/// The client does not know the session key.
		WrongProof
	};

	/// Checks the session of an account.
	/// @param account What the database knows about the account.
	/// @param expected The proof calculated with the session key of the account.
	/// @param received The proof of the client.
	inline SessionCheck CheckSession(const AccountAuthData& account, const SHA1Hash& expected, const SHA1Hash& received)
	{
		// Without a session key the proof consists of nothing but what the client knows anyway, so it would
		// prove nothing: everybody could enter an account that never logged in.
		if (account.sessionKey.empty() || BigNumber(account.sessionKey).isZero())
		{
			return SessionCheck::NoSession;
		}

		if (account.banned != BanState::None)
		{
			return SessionCheck::Banned;
		}

		return expected == received ? SessionCheck::Valid : SessionCheck::WrongProof;
	}
}
