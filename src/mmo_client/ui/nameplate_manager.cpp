// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "nameplate_manager.h"

#include "nameplate_frame.h"
#include "unit_name_frame.h"

#include "client_setting_limits.h"
#include "console/console_var.h"
#include "frame_ui/frame_mgr.h"
#include "game_client/game_player_c.h"
#include "game_client/game_unit_c.h"
#include "game_client/object_mgr.h"

namespace mmo
{
	namespace
	{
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
