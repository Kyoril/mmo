// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "capture_camera.h"

#include "base/typedefs.h"

#include <filesystem>
#include <optional>

namespace mmo
{
	namespace proto
	{
		class MapEntry;
		class Project;
	}

	/// @brief A shot read from the file of `--capture-view --aim`.
	struct CaptureShot final
	{
		/// @brief Where the camera aims; the height of the target is still to be found if `onGround` is set.
		CaptureAim aim;

		/// @brief The target has no height of its own and stands on the terrain.
		bool onGround = false;

		/// @brief Normalized time of day (0 = midnight, 0.5 = noon).
		float timeOfDay = 0.5f;
	};

	namespace capture_target_result
	{
		enum Type
		{
			Ok,
			/// The file cannot be read or says something impossible.
			Invalid,
			/// The creature, object or area trigger is not on this map.
			Missing
		};
	}
	typedef capture_target_result::Type CaptureTargetResult;

	/// @brief Finds the map that a world belongs to.
	/// @param worldName Name of the world's folder.
	/// @return nullptr if no map uses it.
	[[nodiscard]] const proto::MapEntry* FindCaptureMap(const proto::Project& project, const String& worldName);

	/// @brief Reads a shot: `{"target": {"creature": id, "index": n} | {"object": id, "index": n} | {"areaTrigger": id} |
	///        {"point": [x, z]} | {"point": [x, y, z]}, "distance", "yaw", "pitch", "time"}` with angles in degrees.
	///        Creatures and objects are aimed at 1.2 m above their feet; `index` counts the spawns of that entry on the map from 0.
	/// @param path The JSON file.
	/// @param project The editor's game data.
	/// @param worldName Name of the world the map entry points to.
	/// @param out_shot Receives the shot.
	[[nodiscard]] CaptureTargetResult ReadCaptureShot(const std::filesystem::path& path, const proto::Project& project, const String& worldName, CaptureShot& out_shot);
}
