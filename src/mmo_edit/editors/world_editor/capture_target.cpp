// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "capture_target.h"

#include "log/default_log_levels.h"
#include "proto_data/project.h"

#include "nlohmann/json.hpp"

#include <fstream>

namespace mmo
{
	namespace
	{
		constexpr float eyeHeight = 1.2f;

		/// The n-th spawn of an entry, or nullptr.
		template <class Spawns, class Matches>
		const typename Spawns::value_type* FindSpawn(const Spawns& spawns, uint32 index, const Matches& matches)
		{
			for (const auto& spawn : spawns)
			{
				if (matches(spawn) && index-- == 0)
				{
					return &spawn;
				}
			}
			return nullptr;
		}
	}

	const proto::MapEntry* FindCaptureMap(const proto::Project& project, const String& worldName)
	{
		for (const auto& entry : project.maps.getTemplates().entry())
		{
			if (entry.directory() == worldName)
			{
				return &entry;
			}
		}

		return nullptr;
	}

	CaptureTargetResult ReadCaptureShot(const std::filesystem::path& path, const proto::Project& project, const String& worldName, CaptureShot& out_shot)
	{
		std::ifstream file(path);
		const nlohmann::json shot = nlohmann::json::parse(file, nullptr, false);
		const auto number = [](const nlohmann::json& object, const char* key, const float fallback)
		{
			const auto it = object.find(key);
			return it != object.end() && it->is_number() ? it->get<float>() : fallback;
		};
		const auto id = [](const nlohmann::json& object, const char* key) -> std::optional<uint32>
		{
			const auto it = object.find(key);
			return it != object.end() && it->is_number_unsigned() ? std::optional(it->get<uint32>()) : std::nullopt;
		};

		if (!shot.is_object() || !shot.contains("target") || !shot["target"].is_object())
		{
			ELOG("Capture: " << path.string() << " describes no target");
			return capture_target_result::Invalid;
		}

		out_shot.aim.distance = std::clamp(number(shot, "distance", 8.0f), 1.0f, 150.0f);
		out_shot.aim.yawDegrees = number(shot, "yaw", 0.0f);
		out_shot.aim.pitchDegrees = std::clamp(number(shot, "pitch", -15.0f), -89.0f, 89.0f);
		out_shot.timeOfDay = std::clamp(number(shot, "time", 0.5f), 0.0f, 0.999f);

		const proto::MapEntry* map = FindCaptureMap(project, worldName);

		const nlohmann::json& target = shot["target"];
		const uint32 index = id(target, "index").value_or(0);
		Vector3& position = out_shot.aim.target;
		if (const auto creature = id(target, "creature"))
		{
			const auto* spawn = map ? FindSpawn(map->unitspawns(), index, [&](const proto::UnitSpawnEntry& entry) { return entry.unitentry() == *creature; }) : nullptr;
			if (!spawn)
			{
				ELOG("Capture: spawn " << index << " of creature " << *creature << " is not on the map " << worldName);
				return capture_target_result::Missing;
			}
			position = Vector3(spawn->positionx(), spawn->positiony() + eyeHeight, spawn->positionz());
			return capture_target_result::Ok;
		}

		if (const auto object = id(target, "object"))
		{
			const auto* spawn = map ? FindSpawn(map->objectspawns(), index, [&](const proto::ObjectSpawnEntry& entry) { return entry.objectentry() == *object; }) : nullptr;
			if (!spawn)
			{
				ELOG("Capture: spawn " << index << " of object " << *object << " is not on the map " << worldName);
				return capture_target_result::Missing;
			}
			position = Vector3(spawn->location().positionx(), spawn->location().positiony() + eyeHeight, spawn->location().positionz());
			return capture_target_result::Ok;
		}

		if (const auto areaTrigger = id(target, "areaTrigger"))
		{
			const auto* trigger = project.areaTriggers.getById(*areaTrigger);
			if (!trigger || !map || trigger->map() != map->id())
			{
				ELOG("Capture: area trigger " << *areaTrigger << " is not on the map " << worldName);
				return capture_target_result::Missing;
			}
			position = Vector3(trigger->x(), trigger->y() + eyeHeight, trigger->z());
			return capture_target_result::Ok;
		}

		const auto point = target.find("point");
		if (point == target.end() || !point->is_array() || (point->size() != 2 && point->size() != 3)
			|| !std::ranges::all_of(*point, [](const nlohmann::json& value) { return value.is_number(); }))
		{
			ELOG("Capture: the target is neither a creature, an object, an area trigger nor a point");
			return capture_target_result::Invalid;
		}
		out_shot.onGround = point->size() == 2;
		position = Vector3((*point)[0].get<float>(), out_shot.onGround ? 0.0f : (*point)[1].get<float>(), (*point)[out_shot.onGround ? 1 : 2].get<float>());
		return capture_target_result::Ok;
	}
}
