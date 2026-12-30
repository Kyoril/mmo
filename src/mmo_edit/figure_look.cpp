// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "figure_look.h"

#include "log/default_log_levels.h"
#include "math/degree.h"
#include "math/radian.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>

namespace mmo
{
	namespace
	{
		template <class Manager>
		bool LoadFile(Manager& manager, const std::filesystem::path& file)
		{
			std::ifstream stream(file, std::ios::binary);
			if (!stream || !manager.load(stream))
			{
				ELOG("Cannot read the client data " << file.string());
				return false;
			}

			return true;
		}

		/// @brief Half the height of the picture at a distance of one metre.
		float HalfSlope(const FigureCamera& camera)
		{
			return std::tan(Radian(Degree(camera.fovDegrees * 0.5f)).GetValueRadians());
		}

		String SlotClip(const proto::Project& project, const proto::ModelDataEntry& model, const proto::AnimationSlot slot, const String& fallback)
		{
			if (const auto* profile = project.animationProfiles.getById(model.animation_profile()))
			{
				for (const auto& binding : profile->base().bindings())
				{
					if (binding.slot() == static_cast<uint32>(slot))
					{
						return binding.clip();
					}
				}
			}

			return fallback;
		}

		std::optional<FigureLook> DescribeModel(const proto::Project& project, const ClientLooks& looks, const uint32 modelId, String& out_error)
		{
			const proto::ModelDataEntry* model = looks.models.getById(modelId);
			if (!model)
			{
				out_error = "there is no model " + std::to_string(modelId);
				return std::nullopt;
			}

			FigureLook look;
			look.modelId = modelId;
			look.idleAnimation = SlotClip(project, *model, proto::ANIM_SLOT_IDLE, look.idleAnimation);
			look.deathAnimation = SlotClip(project, *model, proto::ANIM_SLOT_DEATH, look.deathAnimation);
			for (const auto& [group, option] : model->customizationproperties())
			{
				look.customization[group] = option;
			}
			return look;
		}
	}

	bool ClientLooks::Load(const std::filesystem::path& folder)
	{
		return LoadFile(models, folder / "model_data.data")
			&& LoadFile(itemDisplays, folder / "item_displays.data")
			&& LoadFile(objectDisplays, folder / "object_displays.data");
	}

	std::optional<FigureLook> DescribeCreature(const proto::Project& project, const ClientLooks& looks, const uint32 creatureId, String& out_error)
	{
		const proto::UnitEntry* creature = project.units.getById(creatureId);
		if (!creature)
		{
			out_error = "there is no creature " + std::to_string(creatureId);
			return std::nullopt;
		}

		auto look = DescribeModel(project, looks, creature->malemodel() ? creature->malemodel() : creature->femalemodel(), out_error);
		if (look)
		{
			look->scale = creature->scale() > 0.0f ? creature->scale() : 1.0f;
			for (const uint32 displayId : looks.models.getById(look->modelId)->item_displays())
			{
				look->worn.push_back({ displayId, item_hand::Main });
			}
		}
		return look;
	}

	std::optional<FigureLook> DescribeCharacter(const proto::Project& project, const ClientLooks& looks, const uint32 modelId, const std::vector<uint32>& itemIds, String& out_error)
	{
		auto look = DescribeModel(project, looks, modelId, out_error);
		if (!look)
		{
			return std::nullopt;
		}
		look->completeCustomization = true;

		std::array<const proto::ItemEntry*, player_equipment_slots::Count_> equipment{};
		for (const uint32 itemId : itemIds)
		{
			const String name = "item " + std::to_string(itemId);
			const proto::ItemEntry* item = project.items.getById(itemId);
			if (!item)
			{
				out_error = "there is no " + name;
				return std::nullopt;
			}
			if (item->displayid() != 0 && !looks.itemDisplays.getById(item->displayid()))
			{
				out_error = name + " has the unknown display " + std::to_string(item->displayid());
				return std::nullopt;
			}

			bool wearable = false;
			bool worn = false;
			for (uint32 index = 0; index < 2 && !worn; ++index)
			{
				const int32 slot = GetComparisonEquipmentSlot(static_cast<InventoryType>(item->inventorytype()), index);
				if (slot < 0 || slot >= static_cast<int32>(equipment.size()))
				{
					continue;
				}
				wearable = true;
				if (!equipment[slot])
				{
					equipment[slot] = item;
					worn = true;
				}
			}
			if (!worn)
			{
				out_error = name + (wearable ? " does not fit, its slot is taken" : " cannot be worn");
				return std::nullopt;
			}
		}

		for (uint32 slot = 0; slot < equipment.size(); ++slot)
		{
			if (equipment[slot] && equipment[slot]->displayid() != 0 && ShouldShowEquipmentSlot(slot, equipment[player_equipment_slots::Chest] != nullptr))
			{
				look->worn.push_back({ equipment[slot]->displayid(), GetItemHandForSlot(slot) });
			}
		}
		return look;
	}

	AABB PosedBounds(const AABB& mesh, const std::vector<Vector3>& bones)
	{
		if (bones.empty())
		{
			return mesh;
		}

		AABB result(bones.front(), bones.front());
		for (const Vector3& bone : bones)
		{
			result.Combine(bone);
		}

		const float height = mesh.max.y - mesh.min.y;
		const Vector3 around(height * 0.4f, 0.0f, height * 0.2f);
		result.min = result.min - around;
		result.max = result.max + around;
		result.min.y = std::min(result.min.y, mesh.min.y);
		result.max.y = std::max(result.max.y, mesh.max.y) + height * 0.25f;
		return result;
	}

	AABB VisibleBounds(const std::vector<uint8>& picture, const uint32 width, const uint32 height, const FigureCamera& camera, const AABB& room)
	{
		constexpr uint8 visible = 4;

		uint32 left = width;
		uint32 right = 0;
		uint32 top = height;
		uint32 bottom = 0;
		for (uint32 y = 0; y < height; ++y)
		{
			for (uint32 x = 0; x < width; ++x)
			{
				const uint8* pixel = &picture[(static_cast<size_t>(y) * width + x) * 4];
				if (std::max({ pixel[0], pixel[1], pixel[2] }) >= visible)
				{
					left = std::min(left, x);
					right = std::max(right, x + 1);
					top = std::min(top, y);
					bottom = std::max(bottom, y + 1);
				}
			}
		}
		if (left >= right)
		{
			return room;
		}

		// The figure stands around the target, so its outline is measured there
		const float perPixel = 2.0f * HalfSlope(camera) * (camera.position.z - camera.target.z) / static_cast<float>(height);
		const auto toX = [&](const uint32 x) { return camera.target.x + (static_cast<float>(x) - width * 0.5f) * perPixel; };
		const auto toY = [&](const uint32 y) { return camera.target.y - (static_cast<float>(y) - height * 0.5f) * perPixel; };
		return AABB(Vector3(toX(left), toY(bottom), room.min.z), Vector3(toX(right), toY(top), room.max.z));
	}

	FigureCamera FrameFigure(const AABB& bounds, const bool upperHalf, const float aspect)
	{
		constexpr float margin = 1.08f;
		constexpr float upperShare = 0.5f;

		const float bottom = upperHalf ? bounds.max.y - (bounds.max.y - bounds.min.y) * upperShare : bounds.min.y;
		const float halfHeight = (bounds.max.y - bottom) * 0.5f;
		const float halfWidth = (bounds.max.x - bounds.min.x) * 0.5f * (upperHalf ? 0.8f : 1.0f);

		FigureCamera camera;
		camera.target = Vector3((bounds.min.x + bounds.max.x) * 0.5f, (bottom + bounds.max.y) * 0.5f, (bounds.min.z + bounds.max.z) * 0.5f);
		const float slope = HalfSlope(camera);
		const float distance = std::max(std::max(halfHeight, halfWidth / aspect) * margin / slope, 0.15f);
		camera.position = camera.target;
		camera.position.z = bounds.max.z + distance;
		return camera;
	}
}
