// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

namespace mmo
{
	/// @brief Unattended `mmo_edit --build-foliage-lods`: writes the simplified versions of a tree, bush or other
	///        plant mesh next to it, as "<name>_LOD1.hmsh" and "<name>_LOD2.hmsh".
	/// @details Submeshes with a masked material count as leaf cards and are thinned out, all others are
	///          simplified as surfaces. The client draws placed foliage farther away with these files.
	/// @param assetPath The full mesh.
	/// @return False if the mesh could not be loaded or a file could not be written.
	bool BuildFoliageLodFiles(const String& assetPath);
}
