// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "area_trigger_manager.h"

#include "shared/client_data/proto_client/area_triggers.pb.h"
#include "log/default_log_levels.h"
#include "math/math_utils.h"

#include <cmath>

namespace mmo
{
	void AreaTriggerManager::LoadTriggersForMap(const uint32 mapId, const proto_client::AreaTriggerManager& areaTriggerManager)
	{
		ClearTriggers();

		// Load all area triggers for this map
		for (const auto& trigger : areaTriggerManager.getTemplates().entry())
		{
			if (trigger.map() == mapId)
			{
				m_triggers.push_back(&trigger);
			}

			// Quest markers (drawn while the player needs them, see QuestMarkerVisuals).
			if (trigger.map() == mapId && trigger.quest_marker_quest() != 0)
			{
				QuestMarkerVolume marker;
				marker.volume.center = Vector3(trigger.x(), trigger.y(), trigger.z());
				if (trigger.has_radius())
				{
					marker.volume.radius = trigger.radius();
				}
				else
				{
					marker.volume.halfExtents = Vector3(trigger.box_x() * 0.5f, trigger.box_y() * 0.5f, trigger.box_z() * 0.5f);
					marker.volume.orientation = trigger.has_box_o() ? trigger.box_o() : 0.0f;
				}
				marker.questId = trigger.quest_marker_quest();
				marker.objectiveIndex = trigger.quest_marker_objective();
				m_questMarkers.push_back(marker);
			}

			// Updraft volumes, converted exactly like the world server's BuildUpdraftVolumes: a
			// radius wins, box_x/y/z are the full box size, box_o is its facing.
			if (trigger.map() != mapId || !trigger.has_updraft_strength() || trigger.updraft_strength() <= 0.0f)
			{
				continue;
			}

			UpdraftVolume volume;
			volume.center = Vector3(trigger.x(), trigger.y(), trigger.z());
			volume.strength = trigger.updraft_strength();
			if (trigger.has_radius())
			{
				if (trigger.radius() <= 0.0f)
				{
					continue;
				}

				volume.radius = trigger.radius();
			}
			else if (trigger.has_box_x() && trigger.has_box_y() && trigger.has_box_z())
			{
				volume.halfExtents = Vector3(trigger.box_x() * 0.5f, trigger.box_y() * 0.5f, trigger.box_z() * 0.5f);
				volume.orientation = trigger.has_box_o() ? trigger.box_o() : 0.0f;
			}
			else
			{
				continue;
			}

			m_updrafts.push_back(volume);
		}

		ILOG("Loaded " << m_triggers.size() << " area triggers (" << m_updrafts.size() << " updrafts) for map " << mapId);
	}

	void AreaTriggerManager::ClearTriggers()
	{
		m_triggers.clear();
		m_updrafts.clear();
		m_questMarkers.clear();
		m_activeTriggers.clear();
	}

	float AreaTriggerManager::GetUpdraftStrength(const Vector3& position) const
	{
		return mmo::GetUpdraftStrength(m_updrafts, position);
	}

	void AreaTriggerManager::CheckForTriggerOverlap(
		const Vector3& position,
		std::vector<uint32>& outNewlyEnteredTriggers,
		std::vector<uint32>& outNewlyExitedTriggers)
	{
		outNewlyEnteredTriggers.clear();
		outNewlyExitedTriggers.clear();

		std::unordered_set<uint32> currentlyInTriggers;

		for (const auto* trigger : m_triggers)
		{
			if (IsPointInTrigger(*trigger, position))
			{
				currentlyInTriggers.insert(trigger->id());

				if (m_activeTriggers.find(trigger->id()) == m_activeTriggers.end())
				{
					outNewlyEnteredTriggers.push_back(trigger->id());
				}
			}
		}

		for (const uint32 prevId : m_activeTriggers)
		{
			if (currentlyInTriggers.find(prevId) == currentlyInTriggers.end())
			{
				outNewlyExitedTriggers.push_back(prevId);
			}
		}

		m_activeTriggers = std::move(currentlyInTriggers);
	}

	bool AreaTriggerManager::IsPointInTrigger(const proto_client::AreaTriggerEntry& trigger, const Vector3& position)
	{
		const Vector3 triggerCenter(trigger.x(), trigger.y(), trigger.z());

		// Check if it's a sphere trigger
		if (trigger.has_radius())
		{
			return IsPointInSphere(triggerCenter, trigger.radius(), position);
		}
		
		// Check if it's a box trigger
		if (trigger.has_box_x() && trigger.has_box_y() && trigger.has_box_z())
		{
			const Vector3 halfExtents(trigger.box_x() * 0.5f, trigger.box_y() * 0.5f, trigger.box_z() * 0.5f);
			const float orientation = trigger.has_box_o() ? trigger.box_o() : 0.0f;
			return IsPointInBox(triggerCenter, halfExtents, orientation, position);
		}

		// Invalid trigger definition
		WLOG("Area trigger " << trigger.id() << " has neither radius nor box dimensions defined");
		return false;
	}

	bool AreaTriggerManager::IsPointInSphere(const Vector3& center, const float radius, const Vector3& point)
	{
		const Vector3 delta = point - center;
		const float distanceSquared = delta.GetSquaredLength();
		const float radiusSquared = radius * radius;
		return distanceSquared <= radiusSquared;
	}

	bool AreaTriggerManager::IsPointInBox(const Vector3& center, const Vector3& halfExtents, const float orientation, const Vector3& point)
	{
		// Transform point to box local space
		Vector3 localPoint = point - center;

		// Project onto the box axes if the box is oriented. The orientation is a facing, so the
		// box local axes are FacingToDirection(orientation) and its perpendicular. Deriving them
		// from the shared helper keeps this in step with the engine wide facing convention.
		//
		// NOTE: an identical copy of this lives in world_server/player.cpp. Both must agree or
		// the client would predict trigger entry the server never confirms.
		if (std::abs(orientation) > 1e-6f)
		{
			const Vector3 axisX = FacingToDirection(Radian(orientation));
			const Vector3 axisZ(-axisX.z, 0.0f, axisX.x);

			const float rotatedX = localPoint.x * axisX.x + localPoint.z * axisX.z;
			const float rotatedZ = localPoint.x * axisZ.x + localPoint.z * axisZ.z;

			localPoint.x = rotatedX;
			localPoint.z = rotatedZ;
		}

		// Check if point is within box bounds
		return std::abs(localPoint.x) <= halfExtents.x &&
		       std::abs(localPoint.y) <= halfExtents.y &&
		       std::abs(localPoint.z) <= halfExtents.z;
	}
}
