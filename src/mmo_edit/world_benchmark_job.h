// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "editors/world_editor/editor_viewpoint.h"

#include <optional>
#include <string>

namespace mmo
{
	class MainWindow;

	/// @brief Settings of a world editor benchmark (mmo_edit --benchmark-world).
	struct WorldBenchmarkSettings
	{
		/// Asset path of the world.
		std::string world;
		/// Where the results are written (JSON).
		std::string output;
		/// Camera to measure from; without one the camera stays where the editor opens the world.
		std::optional<EditorViewpoint> view;
		/// Seconds every phase is measured.
		float secondsPerPhase = 5.0f;
	};

	/// @brief Measures how the world editor feels: how long opening a world blocks, how long its frames take while it
	///        streams in, and the frame times in the plain view and in the procedural mode. Runs the editor's real frame,
	///        panels included, in the (hidden) main window. Nothing is saved.
	/// @return False if the world cannot be opened or the results cannot be written.
	bool BenchmarkWorldJob(MainWindow& mainWindow, const WorldBenchmarkSettings& settings);
}
