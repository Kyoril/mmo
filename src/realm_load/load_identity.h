// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/big_number.h"
#include "base/sha1.h"
#include "base/typedefs.h"

namespace mmo
{
	/// Names of the accounts, characters and nodes the tool plays. tools/realm_load/seed.sql and run.ps1 create the same ones.
	namespace load_identity
	{
		/// The session key of every account, so that clients need no login at the login server.
		constexpr const char* SessionKeyHex = "4C4F41444C4F41444C4F41444C4F41444C4F41444C4F41444C4F41444C4F41444C4F41444C4F4144";

		/// The password of every node.
		constexpr const char* NodePassword = "LOADNODEPASS";

		/// The password of every played worker.
		constexpr const char* WorkerPassword = "LOADWORKERPASS";

		/// The password of every account that logs in with one.
		constexpr const char* AccountPassword = "LOADPASSWORD";

		/// Gets the account of a client: LOAD00001 for the first.
		[[nodiscard]] String GetAccountName(uint32 client);

		/// Gets the character of a client: Loadaaaa for the first. Names consist of letters only.
		[[nodiscard]] String GetCharacterName(uint32 client);

		/// Gets the name a node logs in with: LOADNODE1 for the first.
		[[nodiscard]] String GetNodeName(uint32 node);

		/// Gets the name a played worker logs in with: LOADWORKER1 for the first.
		[[nodiscard]] String GetWorkerName(uint32 worker);

		/// Gets the hash a node or worker logs in with.
		[[nodiscard]] SHA1Hash GetPasswordHash(const String& name, const String& password);

		/// Gets what a client answers to the challenge of the realm.
		[[nodiscard]] SHA1Hash GetProof(const String& account, uint32 clientSeed, uint32 serverSeed, const BigNumber& sessionKey);
	}
}
