// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "polyline_index.h"

#include "math/path_spline.h"
#include "math/vector3.h"
#include "pcg/grid_layout.h"
#include "pcg/placement.h"
#include "pcg/river_template.h"
#include "pcg/section_asset.h"
#include "pcg/terrain_contribution.h"
#include "terrain_io/water_flow.h"

#include <array>
#include <functional>
#include <memory>
#include <unordered_map>
#include <vector>

namespace mmo::pcg::graph
{
	/// @brief Supplies river templates by path. Returns null with a message in `error` if one cannot be supplied.
	using RiverTemplateProvider = std::function<const RiverTemplate*(const String& path, String& error)>;

	/// @brief The water a river network finds at a position of the base terrain.
	struct RiverBaseWater
	{
		/// @brief Whether there is water at the position.
		bool wet = false;

		/// @brief Its level, if wet.
		float level = 0.0f;

		/// @brief Water type of the terrain tile (0 = the tile has no water), also where the position itself is dry.
		uint8 tileType = 0;
	};

	/// @brief Reads the water of the base terrain.
	using RiverBaseWaterFunction = std::function<RiverBaseWater(float x, float z)>;

	/// @brief One drawn river or lake of a network.
	struct RiverCourseInput
	{
		/// @brief The drawn line. Open (at least 2 points): a river; a point width above 0 is the half width there.
		///        Closed (at least 3 points): the shore of a lake.
		PathSpline spline;

		/// @brief Producing control (0 = generated).
		uint64 sourceId = 0;

		/// @brief Index among the network's inputs; tells generated courses apart.
		uint32 itemIndex = 0;

		/// @brief Name in messages.
		String label;

		/// @brief The look; copied by Prepare.
		const RiverTemplate* look = nullptr;

		/// @brief Half width of the water (m). Lake: how far from the shore it reaches its full depth.
		float width = 6.0f;

		/// @brief Depth of the water at the deepest line (m).
		float depth = 2.0f;

		/// @brief Water surface relative to the lower of spline and ground (m). Lake: relative to the lowest place of the shore.
		float surfaceOffset = -0.5f;

		/// @brief Lakes: whether `level` is the height of the water instead.
		bool fixedLevel = false;

		/// @brief Lakes with a fixed level: height of the water (m).
		float level = 0.0f;

		/// @brief Leaves ground and water as they are and only lays bed, stones and plants into water that is there already
		///        (a harbour or a pond made by hand). For lakes.
		bool keepGround = false;

		/// @brief Module names separated by commas, laid in this order over and over; empty = chosen by weight.
		String sequence;

		/// @brief Seed of the module choice, the mounds and the scatter.
		uint64 seed = 0;
	};

	/// @brief Numbers of a whole network.
	struct RiverNetworkSettings
	{
		/// @brief An end this close (m) to another river's water joins it.
		float snap = 6.0f;

		/// @brief Distance (m) past the waterline that still holds water, hidden under the bank. At least half a quad's
		///        diagonal (2.95 m).
		float waterMargin = 4.0f;

		/// @brief Part of every placement key (the node id).
		uint32 order = 0;
	};

	/// @brief One layer of paint: a texture and how much of the paint below it covers.
	struct RiverPaint
	{
		const String* texture = nullptr;
		float weight = 0.0f;
	};

	/// @brief The solved line of one river, for debug drawing and tests.
	struct RiverCourseOutline
	{
		/// @brief Producing control.
		uint64 sourceId = 0;

		/// @brief Water surface along the centre line, downstream, every metre or so.
		std::vector<Vector3> surface;

		/// @brief The waterlines left and right of the flow, one point per surface point, at the water surface.
		std::array<std::vector<Vector3>, 2> shores;

		/// @brief Whether the first point lies on another river (this one forks off it).
		bool forks = false;

		/// @brief Whether the last point lies on another river (this one flows into it).
		bool joins = false;

		/// @brief Whether the drawn line was turned around because it climbs.
		bool reversed = false;

		/// @brief Whether this is a lake: `surface` runs along its shore.
		bool isLake = false;

		/// @brief Names of the modules in order, with the distance each starts at.
		std::vector<std::pair<String, float>> modules;
	};

	/// @brief Several drawn rivers solved as one water system.
	///
	/// Prepare attaches the ends that touch another river, turns lines that climb, solves the water levels from the main
	/// rivers outwards, lays the modules of the templates along every course and places the mounds. Lakes are courses along
	/// their shore: the modules follow each other around them, and rivers end and begin in them as in any water of the base
	/// terrain. Afterwards the network answers what a position of the terrain should look like. The queries are const and
	/// may run concurrently.
	class RiverNetwork final
	{
	public:
		RiverNetwork();
		~RiverNetwork();
		RiverNetwork(const RiverNetwork&) = delete;
		RiverNetwork& operator=(const RiverNetwork&) = delete;

		/// @brief Solves the network.
		/// @param courses The rivers; ones without a usable line are skipped with a warning.
		/// @param settings Numbers of the network.
		/// @param ground Base terrain height.
		/// @param water Base terrain water; may be empty (no water).
		/// @param sections Supplies the section assets modules name; may be empty if none does.
		/// @param warnings Receives what was skipped or changed.
		/// @param error Receives the reason of a failure (a section asset that is not available).
		/// @return False on such an error.
		bool Prepare(const std::vector<RiverCourseInput>& courses, const RiverNetworkSettings& settings,
			const std::function<float(float, float)>& ground, const RiverBaseWaterFunction& water,
			const std::function<const SectionAsset*(const String& path, String& error)>& sections,
			std::vector<String>& warnings, String& error);

		/// @brief True if no river was usable.
		bool IsEmpty() const;

		/// @brief The rectangle outside of which the network changes nothing.
		const WorldRect& GetBounds() const
		{
			return m_bounds;
		}

		/// @brief The height the network gives the ground at a position.
		/// @param ground The height so far.
		/// @param height Receives the new height if the call returns true.
		/// @return False where no river reaches.
		bool EvaluateHeight(float x, float z, float ground, float& height) const;

		/// @brief The water the network puts at a position.
		/// @return False where it puts none (including where the base terrain already holds the water it flows into).
		bool EvaluateWater(float x, float z, uint8& type, float& level) const;

		/// @brief The paint at a position, to be laid over each other in order.
		/// @param out Receives up to three layers.
		/// @return Number of layers.
		size_t EvaluatePaint(float x, float z, std::array<RiverPaint, 3>& out) const;

		/// @brief Whether a rectangle is touched by painted ground of a river that asks for a tile material.
		/// @param bed If not null, receives that river's bed texture when the call returns a material.
		/// @return That material (of the nearest such river), or null.
		const String* FindTileMaterial(const WorldRect& rect, const String** bed = nullptr) const;

		/// @brief Everything the scatter rules and section props put into the rivers, sorted by key.
		/// @param ground The final ground.
		/// @param out Cleared, then receives the placements.
		void BuildPlacements(const std::function<float(float, float)>& ground, std::vector<Placement>& out) const;

		/// @brief The flow of every river, downstream, a point every 4 m or so.
		/// @param keep Whether a position belongs to the terrain that is written; a river is cut where it does not.
		/// @param out Appended to.
		void GetFlowPaths(const std::function<bool(float, float)>& keep, std::vector<terrain_io::water_flow::FlowPath>& out) const;

		/// @brief The water material of the first river that names one (empty if none does).
		const String& GetWaterMaterial() const
		{
			return m_waterMaterial;
		}

		/// @brief The solved lines, one per usable river in input order.
		std::vector<RiverCourseOutline> GetOutlines() const;

	private:
		struct Course;
		struct Location;

		/// @brief Turns the shore of a lake so that the water lies on its right, builds its index and finds its water level.
		void PrepareLake(Course& lake, const std::function<float(float, float)>& ground, const RiverBaseWaterFunction& water) const;

		/// @brief The course a point belongs to: the one whose water it is deepest in, or whose bank it is nearest to.
		/// @param at Receives the position relative to it.
		/// @param inLake Receives whether the point lies in a lake of the network.
		/// @return Null if no course reaches the point.
		const Course* FindOwner(float x, float z, Location& at, bool& inLake) const;

		/// @brief Position of a point relative to a course. False if it is out of the course's reach.
		bool Locate(const Course& course, float x, float z, Location& out) const;

		/// @brief Which side of a bend a point is on: -1 = the outside of a sharp bend, 0 = straight stretch or middle, 1 = the inside.
		static float BendSide(const Location& at);

		/// @brief Strength of the current at a point (0 = still, 1 = fastest): slower along the banks and inside bends.
		static float CurrentAt(const Location& at, float x, float z);

		/// @brief The height one course gives the ground: bed inside the waterline, bank outside.
		float CourseHeight(const Course& course, const Location& at, float x, float z, float ground) const;

		/// @brief Places the scatter of one course that passes `Locate`.
		void Scatter(const std::function<float(float, float)>& ground, std::vector<Placement>& out) const;

	private:
		std::vector<std::unique_ptr<Course>> m_courses;
		RiverNetworkSettings m_settings;
		RiverBaseWaterFunction m_water;
		WorldRect m_bounds;
		String m_waterMaterial;
	};
}
