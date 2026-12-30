// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "editors/world_editor/capture_target.h"

#include <filesystem>

namespace mmo
{
	/// @brief Runs the unattended "capture figures" job described by a JSON file: creatures and dressed characters on a
	///        plain stage, as the client shows them.
	/// @details The file holds "shots", an array of objects with these keys:
	///          "out" (.png path), "creature" (id) or "model" (id) with "items" (ids of what the character wears),
	///          "animation" (clip name, default is how the figure stands), "time" (seconds into the clip, default 0.5),
	///          "view" ("front", "back" or "side"), "crop" ("full" or "upper"), "width" / "height" (default 900x1200).
	/// @param jsonPath Path of the job description on disk.
	/// @param project The editor's game data: creatures and items.
	/// @param clientData Folder of the client's data, which decides what models and items look like.
	/// @return Missing if a creature, model, item or clip does not exist; Invalid if anything else went wrong.
	[[nodiscard]] CaptureTargetResult CaptureFiguresJob(const String& jsonPath, const proto::Project& project, const std::filesystem::path& clientData);
}
