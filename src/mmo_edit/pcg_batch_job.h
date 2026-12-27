// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

namespace mmo
{
	class WorldEditorInstance;

	/// @brief Runs a list of procedural control changes on one opened world, described by a JSON file.
	/// @details Opening a large world takes far longer than most of these changes, so a job that lays a dozen
	///          paths does them in one run. The steps are done in this order:
	///
	///          - "delete": names of controls (placed controls, section paths, graph instances) to delete with everything they
	///            generated. A name that does not exist is skipped.
	///          - "controls": placed controls to add, each { "type": ".hctl path", "points": [[x, z], ...], "name", "set": { property:
	///            value }, "halfExtents": [x, z], "yaw": degrees }. A point of a line may carry a width as third number: [x, z, width]
	///            (for a river the half width there), so one river can grow on its way.
	///          - "graphs": graph instances to add and build, each { "graph": ".hpcgg path", "points": [[x, z], ...], "name", "seed",
	///            "set": { parameter: value }, "build": false to leave it unbuilt }.
	///          - "rebuild": names of existing graph instances or section paths to rebuild.
	///
	///          A control or graph instance whose name exists already replaces the old one, so the same job can be run again.
	///          It keeps the old id, and a new one gets an id made from its name: ids seed the look of paths and water, so the
	///          same job always gives the same result. A name may stand for one control only: a job that uses a name twice, or
	///          one that the world has more than once, is refused before anything is deleted.
	///          The first failure ends the job. The world is not saved by this function.
	/// @param world The opened world.
	/// @param jsonPath Path of the job description on disk.
	/// @param error Receives the reason when the call returns false.
	/// @return True if every step succeeded.
	bool RunPcgBatchJob(WorldEditorInstance& world, const String& jsonPath, String& error);
}
