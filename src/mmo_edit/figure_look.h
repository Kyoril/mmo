// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "character_outfit/outfit_display.h"
#include "math/aabb.h"
#include "math/vector3.h"
#include "proto_data/project.h"

#include <filesystem>
#include <map>
#include <optional>
#include <vector>

namespace mmo
{
	/// @brief The looks of models, items and objects as the client has them. The editor's own copies can differ, and
	///        what players see is decided by the client's.
	struct ClientLooks final
	{
		proto::ModelDataManager models;
		proto::ItemDisplayManager itemDisplays;
		proto::ObjectDisplayManager objectDisplays;

		/// @brief Loads the three files from the folder of the client's data.
		/// @return false if one of them is missing or broken.
		[[nodiscard]] bool Load(const std::filesystem::path& folder);
	};

	/// @brief An item display on a figure.
	struct WornDisplay final
	{
		uint32 displayId{ 0 };
		ItemHand hand{ item_hand::Main };
	};

	/// @brief Everything that decides what a creature or a character looks like.
	struct FigureLook final
	{
		/// @brief Id of the model in the client's data.
		uint32 modelId{ 0 };

		float scale{ 1.0f };

		/// @brief Clip it stands with.
		String idleAnimation{ "Idle" };

		/// @brief Clip whose end it lies in when it is dead.
		String deathAnimation{ "Death" };

		/// @brief What it wears, in the order the client applies it.
		std::vector<WornDisplay> worn;

		/// @brief Chosen option per customization group.
		std::map<uint32, uint32> customization;

		/// @brief Groups without a choice take their first option, like a new character.
		bool completeCustomization{ false };
	};

	/// @brief The look of a creature.
	/// @param out_error Says what is missing if there is none.
	[[nodiscard]] std::optional<FigureLook> DescribeCreature(const proto::Project& project, const ClientLooks& looks, uint32 creatureId, String& out_error);

	/// @brief The look of a character that wears items. The second of two one-handed weapons goes into the off hand.
	/// @param itemIds The items in any order.
	/// @param out_error Says what is missing or does not fit if there is none.
	[[nodiscard]] std::optional<FigureLook> DescribeCharacter(const proto::Project& project, const ClientLooks& looks, uint32 modelId, const std::vector<uint32>& itemIds, String& out_error);

	/// @brief A camera that looks along -Z at a figure.
	struct FigureCamera final
	{
		Vector3 position;
		Vector3 target;
		float fovDegrees{ 30.0f };
	};

	/// @brief Room that surely holds a figure in its pose, with horns, helmets and weapons: around its bones and as high as its mesh.
	/// @param mesh Bounds of the mesh, which for people includes outstretched arms.
	/// @param bones Positions of the bones in the pose, in the same space.
	[[nodiscard]] AABB PosedBounds(const AABB& mesh, const std::vector<Vector3>& bones);

	/// @brief Cuts the room of a figure to what a picture of it in front of black shows.
	/// @param picture Four bytes per pixel, taken with the camera.
	/// @param room Room in which the figure was looked for; its depth is kept.
	/// @return The room itself if nothing is visible.
	[[nodiscard]] AABB VisibleBounds(const std::vector<uint8>& picture, uint32 width, uint32 height, const FigureCamera& camera, const AABB& room);

	/// @brief Places the camera so that a figure fills the picture with a small margin.
	/// @param bounds Room the figure takes.
	/// @param upperHalf Show the upper part only.
	/// @param aspect Width of the picture divided by its height.
	[[nodiscard]] FigureCamera FrameFigure(const AABB& bounds, bool upperHalf, float aspect);
}
