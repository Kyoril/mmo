// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "load_identity.h"

namespace mmo::load_identity
{
	String GetAccountName(const uint32 client)
	{
		String number = std::to_string(client + 1);
		if (number.size() < 5)
		{
			number.insert(0, 5 - number.size(), '0');
		}
		return "LOAD" + number;
	}

	String GetCharacterName(const uint32 client)
	{
		String name = "Loadaaaa";
		uint32 rest = client;
		for (size_t i = name.size() - 1; i >= 4; --i)
		{
			name[i] = static_cast<char>('a' + rest % 26);
			rest /= 26;
		}
		return name;
	}

	String GetNodeName(const uint32 node)
	{
		return "LOADNODE" + std::to_string(node + 1);
	}

	String GetWorkerName(const uint32 worker)
	{
		return "LOADWORKER" + std::to_string(worker + 1);
	}

	SHA1Hash GetPasswordHash(const String& name, const String& password)
	{
		const String text = name + ":" + password;
		return sha1(text.data(), text.size());
	}

	SHA1Hash GetProof(const String& account, const uint32 clientSeed, const uint32 serverSeed, const BigNumber& sessionKey)
	{
		HashGeneratorSha1 generator;
		generator.update(account.data(), account.size());
		generator.update(reinterpret_cast<const char*>(&clientSeed), sizeof(clientSeed));
		generator.update(reinterpret_cast<const char*>(&serverSeed), sizeof(serverSeed));
		Sha1_Add_BigNumbers(generator, { sessionKey });
		return generator.finalize();
	}
}
