// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

namespace mmo
{
	/// @brief Runs the unattended "measure particle effects" job described by a JSON file.
	/// @details Plays many effects at once in the deferred renderer of the game and measures what they cost per frame:
	///          simulation, building of the vertices, drawing on the CPU and drawing on the GPU. Every run is measured
	///          with and without the effects, so that the difference is the price of the particles alone.
	///
	///          The file holds "output" (.json path of the results) and "runs", an array of objects:
	///          "name", "effects" (file names), "copies" (of the whole list, default 1), "spacing" (metres between two
	///          effects, default 2.5), "distance" (from the camera to the nearest row, default 6), "behind" (share of the
	///          effects that stand behind the camera, default 0), "frames" (default 240), "workers" (threads that help
	///          with the simulation, default 8, 0 = none), "width" / "height" (default 1920x1080), "density" (particle
	///          density of the options, 0 to 1, default 1), "foreign" (if given, all effects belong to other players and
	///          this is the density for them), "compute" (whether the GPU builds the vertices, default true).
	/// @param jsonPath Path of the job description on disk.
	/// @return false if the job could not be read or an effect not be loaded.
	bool BenchmarkParticlesJob(const String& jsonPath);
}
