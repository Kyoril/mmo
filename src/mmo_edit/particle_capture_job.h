// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

namespace mmo
{
	/// @brief Runs the unattended "capture particle effects" job described by a JSON file.
	/// @details Renders effects the way the game does (deferred renderer with HDR and bloom) next to a character and
	///          writes one contact sheet per shot, so that an effect can be judged without starting the client.
	///
	///          The file holds "shots", an array of objects, and optionally "defaults", an object whose keys apply to
	///          every shot that does not set them itself. Keys of a shot:
	///          "output" (.png path), "width" / "height" of one frame (default 640x640), "columns" (default 4),
	///          "times" (seconds at which a frame is taken), "step" (simulation step, default 1/60),
	///          "effects": [{ "file", "position" [x, y, z], "velocity" [x, y, z], "bone", "offset" (bone-local) }],
	///          "character": { "mesh", "parts" (names of the sub-meshes to show), "animation", "position", "yaw" (degrees),
	///          "scale" (uniform, default 1), "mesh_particles" (include the mesh's bone attachments, default false) },
	///          "ground": { "material", "size" },
	///          "camera": { "eye", "target", "fov" (degrees) },
	///          "sun": { "direction", "color", "intensity" }, "ambient" [r, g, b], "exposure",
	///          "bloom": { "threshold", "intensity" }, "seed" (equal seeds show the same particles, to compare pictures),
	///          "density" and "trail_detail" (share of the authored particles and trail points, default 1),
	///          "compute" (false = the processor builds the vertices).
	/// @param jsonPath Path of the job description on disk.
	/// @return false if the job could not be read, an asset could not be loaded or a picture not be written.
	bool CaptureParticlesJob(const String& jsonPath);
}
