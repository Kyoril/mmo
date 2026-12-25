// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

namespace mmo
{
	/// What the database stores so that another server (a world node, a worker) can log in at the realm.
	struct ServerLogin
	{
		/// The name in capitals.
		String name;

		/// SRP salt and verifier.
		String s;
		String v;
	};

	/// Makes the login that belongs to a name and a password. The server that logs in has SHA1(NAME:PASSWORD) in its config,
	/// both in capitals.
	[[nodiscard]] ServerLogin MakeServerLogin(String name, String password);
}
