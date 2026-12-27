// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "pcg_batch_job.h"

#include "editors/world_editor/edit_modes/procedural_edit_mode.h"
#include "editors/world_editor/world_editor_instance.h"
#include "log/default_log_levels.h"
#include "nlohmann/json.hpp"

#include <chrono>
#include <fstream>
#include <map>
#include <set>

namespace mmo
{
	namespace
	{
		using json = nlohmann::json;

		/// @brief Runs a step and logs how long it took.
		template <typename Step>
		bool Timed(const String& what, Step&& step)
		{
			const auto begin = std::chrono::steady_clock::now();
			const bool succeeded = step();
			const auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - begin).count();
			ILOG("--pcg-batch: " << what << (succeeded ? " done, " : " FAILED, ") << milliseconds << " ms");
			return succeeded;
		}

		/// @brief Reads [[x, z], ...].
		std::vector<std::pair<float, float>> ReadPoints(const json& entry)
		{
			std::vector<std::pair<float, float>> points;
			for (const json& point : entry.at("points"))
			{
				points.emplace_back(point.at(0).get<float>(), point.at(1).get<float>());
			}
			return points;
		}

		/// @brief Reads the third numbers of [[x, z, width], ...], 0 for a point without one. Empty if no point has one.
		std::vector<float> ReadPointWidths(const json& entry)
		{
			std::vector<float> widths;
			bool any = false;
			for (const json& point : entry.at("points"))
			{
				const bool given = point.size() > 2;
				widths.push_back(given ? point.at(2).get<float>() : 0.0f);
				any = any || given;
			}
			return any ? widths : std::vector<float>();
		}

		/// @brief Reads { name: value } as the name and value texts the command line options take.
		std::vector<std::pair<String, String>> ReadSettings(const json& entry)
		{
			std::vector<std::pair<String, String>> settings;
			if (const auto set = entry.find("set"); set != entry.end())
			{
				for (const auto& [name, value] : set->items())
				{
					settings.emplace_back(name, value.is_string() ? value.get<String>() : value.dump());
				}
			}
			return settings;
		}

		/// @brief The id a control of this name gets when there was none before (FNV-1a, never 0).
		uint64 MakeIdFromName(const String& name)
		{
			uint64 hash = 0xcbf29ce484222325ull;
			for (const char c : name)
			{
				hash = (hash ^ static_cast<uint8>(c)) * 0x100000001b3ull;
			}
			return hash != 0 ? hash : 1;
		}

		/// @brief Refuses a job that would do nothing or lose a control without an error, before anything is deleted.
		bool CheckJob(const WorldEditorInstance& world, const json& job, String& error)
		{
			if (!job.is_object())
			{
				error = "a job is an object with the lists 'delete', 'controls', 'graphs' and 'rebuild'";
				return false;
			}
			for (const auto& [key, list] : job.items())
			{
				if (key != "delete" && key != "controls" && key != "graphs" && key != "rebuild")
				{
					error = "unknown list '" + key + "'";
					return false;
				}
				if (!list.is_array())
				{
					error = "'" + key + "' is not a list";
					return false;
				}
			}

			std::set<String> names;
			for (const char* key : { "controls", "graphs" })
			{
				const auto list = job.find(key);
				if (list == job.end())
				{
					continue;
				}
				for (const json& entry : *list)
				{
					const String name = entry.at("name").get<String>();
					if (!names.insert(name).second)
					{
						error = "the job has two entries called '" + name + "'";
						return false;
					}
					if (world.GetProceduralEditMode()->FindControlsByName(name).size() > 1)
					{
						error = "the world has more than one control called '" + name + "', so it is not clear which one to replace";
						return false;
					}
				}
			}
			return true;
		}

		/// @brief Deletes every control with the given name.
		/// @param ids Receives the id of the first one deleted, by name.
		bool DeleteByName(WorldEditorInstance& world, const String& name, std::map<String, uint64>& ids, String& error)
		{
			for (const uint64 id : world.GetProceduralEditMode()->FindControlsByName(name))
			{
				ids.emplace(name, id);
				if (!Timed("delete '" + name + "'", [&] { return world.DeleteProceduralControl(id, error); }))
				{
					return false;
				}
			}
			return true;
		}

		bool RunJob(WorldEditorInstance& world, const json& job, String& error)
		{
			if (!CheckJob(world, job, error))
			{
				return false;
			}

			const json none = json::array();
			const auto listOf = [&job, &none](const char* key) -> const json&
			{
				const auto it = job.find(key);
				return it != job.end() ? *it : none;
			};

			// Graph instances first: they own the content their controls describe.
			std::vector<String> replaced;
			for (const char* key : { "graphs", "controls" })
			{
				for (const json& entry : listOf(key))
				{
					replaced.push_back(entry.at("name").get<String>());
				}
			}
			for (const json& name : listOf("delete"))
			{
				replaced.push_back(name.get<String>());
			}
			std::map<String, uint64> ids;
			for (const String& name : replaced)
			{
				if (!DeleteByName(world, name, ids, error))
				{
					return false;
				}
			}
			const auto keepId = [&world, &ids](const String& name)
			{
				const auto old = ids.find(name);
				world.GetProceduralEditMode()->SetNextControlId(old != ids.end() ? old->second : MakeIdFromName(name));
			};

			for (const json& entry : listOf("controls"))
			{
				NewPlacedControlTransform transform;
				if (const auto half = entry.find("halfExtents"); half != entry.end())
				{
					transform.halfExtents = { half->at(0).get<float>(), half->at(1).get<float>() };
				}
				if (const auto yaw = entry.find("yaw"); yaw != entry.end())
				{
					transform.yawDegrees = yaw->get<float>();
				}
				transform.pointWidths = ReadPointWidths(entry);

				uint64 id = 0;
				const String name = entry.at("name").get<String>();
				keepId(name);
				if (!world.CreateProceduralControl(entry.at("type").get<String>(), ReadPoints(entry), name, ReadSettings(entry), id, error, transform))
				{
					error = "control '" + name + "': " + error;
					return false;
				}
			}

			for (const json& entry : listOf("graphs"))
			{
				uint64 id = 0;
				const String name = entry.at("name").get<String>();
				keepId(name);
				if (!world.CreateProceduralGraphInstance(entry.at("graph").get<String>(), ReadPoints(entry), entry.value("seed", static_cast<uint64>(0)), name,
					ReadSettings(entry), id, error))
				{
					error = "graph instance '" + name + "': " + error;
					return false;
				}
				if (entry.value("build", true) && !Timed("build '" + name + "'", [&] { return world.RebuildProcedural(id, error); }))
				{
					error = "graph instance '" + name + "': " + error;
					return false;
				}
			}

			for (const json& entry : listOf("rebuild"))
			{
				const String name = entry.get<String>();
				const std::vector<uint64> ids = world.GetProceduralEditMode()->FindControlsByName(name);
				if (ids.empty())
				{
					error = "nothing to rebuild is called '" + name + "'";
					return false;
				}
				for (const uint64 id : ids)
				{
					if (!Timed("rebuild '" + name + "'", [&] { return world.RebuildProcedural(id, error); }))
					{
						error = "'" + name + "': " + error;
						return false;
					}
				}
			}
			return true;
		}
	}

	bool RunPcgBatchJob(WorldEditorInstance& world, const String& jsonPath, String& error)
	{
		if (!world.GetProceduralEditMode())
		{
			error = "The procedural edit mode is not available.";
			return false;
		}

		std::ifstream file(jsonPath, std::ios::binary);
		if (!file)
		{
			error = "cannot open " + jsonPath;
			return false;
		}

		// The JSON library reports a wrong type or a missing key by exception.
		try
		{
			return RunJob(world, json::parse(file), error);
		}
		catch (const json::exception& e)
		{
			error = "invalid job " + jsonPath + ": " + e.what();
			return false;
		}
	}
}
