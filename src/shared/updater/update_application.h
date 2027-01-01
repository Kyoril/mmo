// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/filesystem.h"

#include <functional>

namespace mmo::updating
{
	struct PreparedUpdate;
	struct UpdateParameters;


	struct ApplicationUpdate
	{
		std::function<void (const UpdateParameters &, const char *const *, size_t)> perform;
	};


	/// Returns how to replace and restart the running application, or an empty `perform` if its
	/// executable is up to date.
	///
	/// In a macOS app bundle the other outdated files of the bundle are replaced first: the new
	/// executable starts right away and needs the resources it was built with.
	ApplicationUpdate updateApplication(
	    const std::filesystem::path &applicationPath,
	    const PreparedUpdate &preparedUpdate
	);
}
