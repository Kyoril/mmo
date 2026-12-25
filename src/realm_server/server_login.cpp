// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "server_login.h"

#include "base/big_number.h"
#include "base/constants.h"
#include "base/sha1.h"

#include <algorithm>
#include <cctype>
#include <utility>

namespace mmo
{
	namespace
	{
		void Capitalise(String& text)
		{
			std::ranges::transform(text, text.begin(), [](const unsigned char letter) { return static_cast<char>(std::toupper(letter)); });
		}
	}

	ServerLogin MakeServerLogin(String name, String password)
	{
		Capitalise(name);
		Capitalise(password);
		const String config = name + ":" + password;
		const SHA1Hash configHash = sha1(config.c_str(), config.size());

		BigNumber s;
		s.setRand(32 * 8);

		HashGeneratorSha1 generator;
		generator.update(reinterpret_cast<const char*>(s.asByteArray().data()), s.getNumBytes());
		generator.update(reinterpret_cast<const char*>(configHash.data()), configHash.size());
		const SHA1Hash secret = generator.finalize();
		BigNumber x;
		x.setBinary(secret.data(), secret.size());

		const BigNumber v = constants::srp::g.modExp(x, constants::srp::N);
		return { std::move(name), s.asHexStr(), v.asHexStr() };
	}
}
