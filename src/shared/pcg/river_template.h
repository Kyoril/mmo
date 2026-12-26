// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

#include <vector>

namespace mmo::pcg
{
	/// Where along a river a module may be laid (bit flags; 0 = everywhere).
	namespace river_place
	{
		enum Type : uint8
		{
			/// Everywhere.
			Any = 0,
			/// Stretches that are not bends.
			Straight = 1 << 0,
			/// Bends.
			Bend = 1 << 1,
			/// The first stretch of a river that springs from the ground.
			Source = 1 << 2,
			/// The last stretch of a river that joins no other one.
			Mouth = 1 << 3,
			/// Around forks and confluences.
			Junction = 1 << 4
		};
	}

	/// A closed interval of numbers.
	struct RiverRange
	{
		float min = 0.0f;
		float max = 0.0f;

		bool operator==(const RiverRange& other) const
		{
			return min == other.min && max == other.max;
		}
	};

	/// One mesh a scatter rule chooses from.
	struct RiverMesh
	{
		/// Mesh asset path (.hmsh).
		String asset;
		/// Relative chance among the meshes of the rule.
		float weight = 1.0f;
		/// Height of the mesh above its pivot at scale 1 (m). Needed to keep it under water and to fit it to the depth.
		float height = 1.0f;
		/// Reach of the mesh around its pivot at scale 1 (m), for groups of stones and other wide things that lie on the
		/// ground. They keep off edges of the bed where their rim would hang in the water. 0: small, not checked.
		float radius = 0.0f;
	};

	/// Scatters meshes on the bed or the bank, by water depth, distance from the shore, bend and current. A rule either
	/// covers the area by itself or, with `around`, sets companions around every placement of another rule.
	struct RiverScatter
	{
		/// Name, unique within its module or template. Placement keys depend on it.
		String name;
		std::vector<RiverMesh> meshes;
		/// Name of an earlier rule of the same list: this one then places `count` meshes around each of its placements
		/// (stones and plants beside a boulder, shrubs under a tree) and ignores `density` and the patches. Empty = none.
		String around;
		/// Companions per placement of the rule named in `around`.
		RiverRange count{ 2.0f, 4.0f };
		/// Gap (m) between the radius the other rule keeps free and the companion.
		RiverRange gap{ 0.0f, 1.0f };
		/// Side the companions gather on: 1 = downstream of it, in its lee, -1 = upstream of it, 0 = all around.
		float lee = 0.0f;
		/// True: foliage instances (drawn in batches). False: map entities.
		bool foliage = true;
		/// Whether the meshes collide (trees and rocks do, plants do not).
		bool collides = false;
		/// Placements per 100 square metres where every condition is met.
		float density = 2.0f;
		/// Share of the area left empty (0..0.95); the rest grows in patches.
		float clump = 0.0f;
		/// Size of the patches (m).
		float clumpSize = 12.0f;
		/// How much longer the patches are along the current than across it.
		float stretch = 1.0f;
		/// How much smaller the meshes get towards the rim of a patch, or away from the mesh they accompany (0..1).
		float taper = 0.0f;
		/// Water that stays above the top of the mesh (m). Negative: the top may rise that far out of the water.
		float cover = 0.3f;
		/// Share of the mesh height that is buried.
		float sink = 0.0f;
		/// Largest random tilt (degrees).
		float tilt = 0.0f;
		/// 0: upright. 1: lies on the slope of the ground, as stones and logs do.
		float slope = 0.0f;
		/// 0: any yaw. 1: +Z of the mesh points downstream.
		float align = 0.0f;
		/// Turns the direction of `align` from downstream towards the middle of the river (degrees).
		float turn = 0.0f;
		/// Leans the mesh towards the middle of the river (degrees).
		float lean = 0.0f;
		/// Radius (m, at scale 1) no other mesh of this river may be placed in. Rules are run in order, so large ones first.
		float spacing = 0.0f;
		/// Water depth at the position (m); negative = above the water.
		RiverRange depth{ 0.4f, 100.0f };
		/// Distance from the waterline (m): positive into the water, negative onto the bank.
		RiverRange shore{ 0.0f, 1000.0f };
		/// Side of the bend: -1 = the outside of a sharp bend, 0 = a straight stretch, 1 = the inside.
		RiverRange bend{ -1.0f, 1.0f };
		/// Strength of the current: 0 = still water, 1 = the fastest.
		RiverRange current{ 0.0f, 1.0f };
		/// Random scale.
		RiverRange scale{ 0.8f, 1.2f };
		/// Share of the local water depth the mesh is scaled to (then held within `scale`). 0..0 = not fitted.
		RiverRange fitDepth{ 0.0f, 0.0f };
	};

	/// A kind of river stretch: the shape of its bed and what lies on it.
	struct RiverModule
	{
		/// Name, unique within the template.
		String name;
		/// Relative chance among the modules that fit a place.
		float weight = 1.0f;
		/// Factor on the river's half width.
		float width = 1.0f;
		/// Factor on the river's depth.
		float depth = 1.0f;
		/// Cross section: 1 = a wedge, 2 = a bowl, 6 = a flat floor with steep sides.
		float shape = 2.5f;
		/// Moves the deepest line to one side (share of the half width; the seed picks the side).
		float shift = 0.0f;
		/// Height (m) of the irregular bumps on the bed.
		float roughness = 0.2f;
		/// Size (m) of these bumps.
		float roughnessSize = 9.0f;
		/// Height (m) of ridges across the current.
		float dunes = 0.0f;
		/// Distance (m) between two ridges.
		float duneLength = 14.0f;
		/// Height of a ridge along the middle, as a share of the depth.
		float bar = 0.0f;
		/// Single mounds per 100 m of river.
		float mounds = 0.0f;
		/// How fast the water runs in the middle (0 = still, 1 = a riffle). It is slower along the banks and on the inside
		/// of bends and faster on the outside.
		float current = 0.6f;
		/// Silt settles where the current is weaker than this (0 = nowhere, 1 = everywhere).
		float silt = 0.3f;
		/// Factor on the steepness of the banks.
		float bank = 1.0f;
		/// Length of one stretch (m).
		RiverRange length{ 24.0f, 44.0f };
		/// Radius of a mound (m).
		RiverRange moundRadius{ 3.0f, 6.0f };
		/// Height of a mound as a share of the water depth there.
		RiverRange moundHeight{ 0.35f, 0.65f };
		/// river_place flags.
		uint8 places = river_place::Any;
		/// Bed texture of this module (empty = the template's).
		String bedTexture;
		/// Hand-built section asset (.hsec) whose relief is added to the bed and whose props are laid on it; empty = none.
		String section;
		std::vector<RiverScatter> scatter;
	};

	/// The look of a river: modules that are laid along the course, scatter that runs through all of them, ground
	/// textures and banks. Stored as JSON (.hriv).
	struct RiverTemplate
	{
		String name;
		/// Water that always stays above mounds, ridges and bumps (m).
		float cover = 0.45f;
		/// Slope of the bed next to the waterline (m per m).
		float shoreSlope = 0.4f;
		/// Steepest slope of the banks (m per m).
		float bankSlope = 0.6f;
		/// Least width of a bank (m).
		float bankWidth = 5.0f;
		/// How far bends push the deepest line outwards (0..1).
		float bendShift = 0.6f;
		/// How far the shoreline wanders off the drawn width (m).
		float wander = 0.8f;
		/// Share of the width a spring starts with.
		float source = 0.35f;
		/// Width (m) of the painted shore beside the water.
		float shoreWidth = 2.2f;
		/// How far (m) the gravel of the bed reaches out of the water on the inside of a sharp bend.
		float pointBar = 0.0f;
		/// How much the steepness of the banks changes along the river (0..1), so coves and steep edges alternate.
		float bankVariation = 0.0f;
		/// How much a river widens on its last stretch before a lake or the sea, in shares of its half width: the funnel
		/// begins where that water backs the river up and is widest at the shore.
		float mouthFlare = 0.0f;
		/// Length (m) over which two neighbouring modules blend.
		float blend = 9.0f;
		/// Ground textures (.htex). Empty ones are not painted.
		String bedTexture;
		String siltTexture;
		String shoreTexture;
		/// Tile material (.hmat/.hmi) that has these textures as layers; empty = keep the tiles' material.
		String tileMaterial;
		/// Water material (.hmat/.hmi).
		String waterMaterial;
		std::vector<RiverModule> modules;
		std::vector<RiverScatter> scatter;
	};

	/// Describes one number of a template struct: file key, member, sensible range and help text. The file format and
	/// the editor run over the same tables.
	template <typename T>
	struct RiverNumberField
	{
		const char* name;
		float T::*field;
		float min;
		float max;
		const char* description;
	};

	/// Describes one range of a template struct.
	template <typename T>
	struct RiverRangeField
	{
		const char* name;
		RiverRange T::*field;
		float min;
		float max;
		const char* description;
	};

	/// Describes one text of a template struct; `widget` lists the asset extensions it accepts ("" = free text).
	template <typename T>
	struct RiverTextField
	{
		const char* name;
		String T::*field;
		const char* extensions;
		const char* description;
	};

	/// The numbers of a scatter rule.
	const std::vector<RiverNumberField<RiverScatter>>& RiverScatterNumbers();
	/// The texts of a scatter rule (without its name).
	const std::vector<RiverTextField<RiverScatter>>& RiverScatterTexts();
	/// The ranges of a scatter rule.
	const std::vector<RiverRangeField<RiverScatter>>& RiverScatterRanges();
	/// The numbers of a module.
	const std::vector<RiverNumberField<RiverModule>>& RiverModuleNumbers();
	/// The ranges of a module.
	const std::vector<RiverRangeField<RiverModule>>& RiverModuleRanges();
	/// The texts of a module (without its name).
	const std::vector<RiverTextField<RiverModule>>& RiverModuleTexts();
	/// The numbers of a template.
	const std::vector<RiverNumberField<RiverTemplate>>& RiverTemplateNumbers();
	/// The texts of a template (without its name).
	const std::vector<RiverTextField<RiverTemplate>>& RiverTemplateTexts();

	/// Names of the river_place flags as they stand in the file ("straight", "bend", ...), with their bit.
	const std::vector<std::pair<const char*, uint8>>& RiverPlaceNames();

	/// Writes a template as JSON. Values that equal their default are left out. Deterministic.
	String WriteRiverTemplate(const RiverTemplate& source);

	/// Reads a template from JSON and checks it (CheckRiverTemplate). Unknown keys are reported as an error, so a typo
	/// does not go unnoticed.
	/// @param error Receives what is wrong and where, if the call fails.
	/// @return False if the text is not a valid template; `out` is then unspecified.
	bool ReadRiverTemplate(const String& text, RiverTemplate& out, String& error);

	/// Checks a template: at least one module, unique names, ranges in order, numbers in bounds, meshes named.
	bool CheckRiverTemplate(const RiverTemplate& source, String& error);
}
