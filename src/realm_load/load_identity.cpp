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
}
