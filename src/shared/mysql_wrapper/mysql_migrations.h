// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

namespace mmo
{
	namespace mysql
	{
		struct Connection;

		/// Runs every .sql file of a folder which the `history` table does not name yet, in the order of the file names,
		/// and enters each one there. Stops at the first error, which is logged with the name of the file.
		/// @param connection Connected with multi statements allowed.
		/// @param updatePath The folder with the files. A missing folder counts as empty.
		/// @return False if an update failed. The schema may then be incomplete, so the server must not start on it.
		bool ApplyMigrations(Connection& connection, const String& updatePath);
	}
}
