// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "nameplate_manager.h"

#include "nameplate_frame.h"
#include "unit_name_frame.h"

#include "base/profiler.h"
#include "client_setting_limits.h"
#include "console/console_var.h"
#include "frame_ui/frame_mgr.h"
#include "game_client/game_player_c.h"
#include "game_client/game_unit_c.h"
#include "game_client/object_mgr.h"
#include "scene_graph/camera.h"
#include "scene_graph/entity.h"

#include <algorithm>

namespace mmo
{
	namespace
	{
		/// How often per second the sight of each unit is tested. The grace time of the plates hides the delay.
		constexpr float SightTestsPerSecond = 5.0f;

		/// Upper limit per frame: a test takes about 0.15 ms next to a building. In a crowd every unit then
		/// waits a little longer for its turn.
		constexpr float MaxSightTestsPerFrame = 2.0f;

		/// Query flag of buildings, props and terrain: the same geometry that stops the camera.
		constexpr uint32 SightBlockerMask = 1 << 6;

		/// Reads a boolean console variable, falling back to a default if it doesn't exist.
		bool GetBoolCVar(const char* name, const bool defaultValue)
		{
			const ConsoleVar* var = ConsoleVarMgr::FindConsoleVar(name);
			return var ? var->GetBoolValue() : defaultValue;
		}
	}

	void NameplateManager::Update(const float elapsed, Camera& camera)
	{
		const auto player = ObjectMgr::GetActivePlayer();
		if (!player)
		{
			if (!m_nameplates.empty())
			{
				m_nameplates.clear();
				if (m_layer)
				{
					m_layer->RemoveAllChildren();
					if (m_unitName)
					{
						m_layer->AddChild(m_unitName);
					}
				}
			}
			if (m_unitName)
			{
				m_unitName->Animate(nullptr);
			}
			return;
		}

		const Filters filters = ReadFilters();

		bool changed = false;

		// The selected unit's name text lives in the same layer, created once.
		if (!m_unitName && EnsureLayer())
		{
			m_unitName = std::make_shared<UnitNameFrame>(camera);
			changed = true;
		}

		// Drop plates whose units vanished or no longer pass the filters.
		for (auto it = m_nameplates.begin(); it != m_nameplates.end();)
		{
			const auto unit = ObjectMgr::Get<GameUnitC>(it->first);
			if (!unit || !ShouldShowNameplate(*unit, *player, filters))
			{
				it = m_nameplates.erase(it);
				changed = true;
			}
			else
			{
				++it;
			}
		}

		// Create plates for units which just started passing the filters.
		ObjectMgr::ForEachUnit([this, &player, &filters, &camera, &changed](GameUnitC& unit)
		{
			const ObjectGuid guid = unit.GetGuid();
			if (m_nameplates.find(guid) != m_nameplates.end())
			{
				return;
			}

			if (!ShouldShowNameplate(unit, *player, filters))
			{
				return;
			}

			if (!EnsureLayer())
			{
				return;
			}

			const std::string plateName = "Nameplate_" + std::to_string(++m_nameplateCounter);
			m_nameplates[guid] = std::make_shared<NameplateFrame>(plateName, camera, guid, m_interactHandler);
			changed = true;
		});

		// Rebuild the layer's children from the plate list so removed plates are released
		// and new ones are attached (Frame has no single-child removal).
		if (changed && m_layer)
		{
			m_layer->RemoveAllChildren();
			for (const auto& [guid, plate] : m_nameplates)
			{
				m_layer->AddChild(plate);
			}

			// Fills the layer so the frame rectangle is the world viewport. Added last so the
			// selected unit's name draws above the plates of other units.
			if (m_unitName)
			{
				m_layer->AddChild(m_unitName);
				m_unitName->SetAnchor(anchor_point::Left, anchor_point::Left, nullptr);
				m_unitName->SetAnchor(anchor_point::Top, anchor_point::Top, nullptr);
				m_unitName->SetAnchor(anchor_point::Right, anchor_point::Right, nullptr);
				m_unitName->SetAnchor(anchor_point::Bottom, anchor_point::Bottom, nullptr);
			}
		}

		UpdateOcclusion(elapsed, camera, filters.hideOccluded);

		for (const auto& [guid, plate] : m_nameplates)
		{
			plate->Animate(elapsed);
		}

		// The floating 3D name text of the selected unit is redundant while its nameplate
		// is on screen: show either the plate or the name text, never both. This runs every
		// frame because plate visibility changes dynamically (distance, filters, off-screen),
		// and ObjectMgr re-shows the name text on every selection change.
		if (const auto selected = ObjectMgr::GetSelectedObject())
		{
			const auto plateIt = m_nameplates.find(selected->GetGuid());
			const bool plateVisible = plateIt != m_nameplates.end() && plateIt->second->IsVisible();
			selected->SetUnitNameVisible(!plateVisible);

			// Keep the selected plate above overlapping plates. Applied every frame since
			// the layer rebuild above re-adds the children in map (guid) order.
			if (plateVisible)
			{
				plateIt->second->BringToFront();
			}
		}

		if (m_unitName)
		{
			m_unitName->Animate(ObjectMgr::GetSelectedObject().get());
		}
	}

	std::optional<float> NameplateManager::GetVisibleLabelTop(const ObjectGuid unitGuid) const
	{
		const auto it = m_nameplates.find(unitGuid);
		if (it != m_nameplates.end() && it->second->IsVisible())
		{
			return it->second->GetPosition().y;
		}

		// Without a plate, the selected unit shows its floating name text
		const auto selected = ObjectMgr::GetSelectedObject();
		if (m_unitName && selected && selected->GetGuid() == unitGuid)
		{
			return m_unitName->GetVisibleTextTop();
		}

		return std::nullopt;
	}

	void NameplateManager::UpdateOcclusion(const float elapsed, const Camera& camera, const bool hideOccluded)
	{
		PROFILE_SCOPE("Nameplates::Occlusion");

		const ObjectGuid selectedGuid = ObjectMgr::GetSelectedObjectGuid();

		// Also tests units outside of the view, so turning the camera does not bring up plates of units
		// that have been behind a wall all along.
		m_pendingSightTests = hideOccluded
			? std::min(m_pendingSightTests + elapsed * SightTestsPerSecond * static_cast<float>(m_nameplates.size()), MaxSightTestsPerFrame)
			: 0.0f;
		for (; m_pendingSightTests >= 1.0f && !m_nameplates.empty(); m_pendingSightTests -= 1.0f)
		{
			auto it = m_nameplates.upper_bound(m_lastSightTest);
			if (it == m_nameplates.end())
			{
				it = m_nameplates.begin();
			}

			m_lastSightTest = it->first;

			const auto unit = ObjectMgr::Get<GameUnitC>(it->first);
			if (!unit || unit->IsPlayer() || it->first == selectedGuid)
			{
				continue;
			}

			// Without a model there is nothing to look at yet
			const Entity* entity = unit->GetEntity();
			Scene* scene = entity ? entity->GetScene() : nullptr;
			if (!scene)
			{
				continue;
			}

			const AABB& bounds = entity->GetWorldBoundingBox(true);
			if (!bounds.IsNull())
			{
				it->second->GetOcclusion().SetOccluded(
					IsOccludedByScene(*scene, camera.GetDerivedPosition(), bounds, SightBlockerMask));
			}
		}

		for (const auto& [guid, plate] : m_nameplates)
		{
			const auto unit = ObjectMgr::Get<GameUnitC>(guid);
			const bool alwaysShow = !hideOccluded || guid == selectedGuid || (unit && unit->IsPlayer());
			plate->GetOcclusion().Update(elapsed, alwaysShow);
		}
	}

	void NameplateManager::Clear()
	{
		m_nameplates.clear();
		m_unitName.reset();
		m_layer.reset();
	}

	NameplateManager::Filters NameplateManager::ReadFilters()
	{
		Filters filters;
		filters.enemyNpcs = GetBoolCVar("NameplateShowEnemyNpcs", true);
		filters.enemyPlayers = GetBoolCVar("NameplateShowEnemyPlayers", true);
		filters.friendlyNpcs = GetBoolCVar("NameplateShowFriendlyNpcs", false);
		filters.friendlyPlayers = GetBoolCVar("NameplateShowFriendlyPlayers", false);
		filters.enemyPets = GetBoolCVar("NameplateShowEnemyPets", false);
		filters.friendlyPets = GetBoolCVar("NameplateShowFriendlyPets", false);

		filters.hideOccluded = GetBoolCVar("NameplateHideOccluded", true);

		if (const ConsoleVar* distanceVar = ConsoleVarMgr::FindConsoleVar("NameplateDistance"))
		{
			filters.maxDistance = ClampNameplateDistance(distanceVar->GetFloatValue());
		}

		return filters;
	}

	bool NameplateManager::ShouldShowNameplate(GameUnitC& unit, const GamePlayerC& player, const Filters& filters)
	{
		// Never show a plate for the player himself or for dead units.
		if (unit.GetGuid() == player.GetGuid())
		{
			return false;
		}

		if (!unit.IsAlive())
		{
			return false;
		}

		if (filters.maxDistance > 0.0f && !player.IsWithinRange(unit, filters.maxDistance))
		{
			return false;
		}

		const bool friendly = player.IsFriendlyTo(unit);

		if (unit.IsPlayer())
		{
			return friendly ? filters.friendlyPlayers : filters.enemyPlayers;
		}

		// Units owned by a player (pets and their summons) use the pet filters. Units owned
		// only by creatures (boss adds, NPC swarms) keep the NPC filters, so they keep their
		// enemy plates and cast bars.
		if (unit.IsOwnedByPlayer())
		{
			return friendly ? filters.friendlyPets : filters.enemyPets;
		}

		// Neutral NPCs (neither friendly nor hostile) share the enemy NPC filter and are
		// distinguished by their yellow bar color instead.
		return friendly ? filters.friendlyNpcs : filters.enemyNpcs;
	}

	bool NameplateManager::EnsureLayer()
	{
		if (m_layer)
		{
			return true;
		}

		const FramePtr worldFrame = FrameManager::Get().Find("WorldFrame");
		if (!worldFrame)
		{
			return false;
		}

		// Created directly (not registered with the FrameManager) so it is owned by the
		// WorldFrame and torn down together with the world UI on every world reload.
		m_layer = std::make_shared<Frame>("Frame", "NameplateLayer");
		m_layer->SetClickable(false);

		// The world frame stays visible during a cutscene; the plates in front of it do not
		m_layer->SetVisibleWhileUiHidden(false);

		// Keep the layer above the chat bubble layer (frame level 0) regardless of which
		// of the two is created first: hit-testing only descends into the topmost
		// full-screen sibling, and nameplates must receive clicks while bubbles don't.
		m_layer->SetFrameLevel(1);

		worldFrame->AddChild(m_layer);

		// Fill the world frame so plate screen positions map 1:1 into this container.
		m_layer->SetAnchor(anchor_point::Left, anchor_point::Left, nullptr);
		m_layer->SetAnchor(anchor_point::Top, anchor_point::Top, nullptr);
		m_layer->SetAnchor(anchor_point::Right, anchor_point::Right, nullptr);
		m_layer->SetAnchor(anchor_point::Bottom, anchor_point::Bottom, nullptr);

		return true;
	}
}
