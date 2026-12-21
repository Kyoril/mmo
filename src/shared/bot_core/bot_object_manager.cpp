// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "bot_object_manager.h"

#include "game/object_type_id.h"

#include <limits>

namespace mmo
{
	const BotUnit* BotObjectManager::GetSelf() const
	{
		if (m_selfGuid == 0)
		{
			return nullptr;
		}

		return GetUnit(m_selfGuid);
	}

	BotUnit* BotObjectManager::GetSelfMutable()
	{
		if (m_selfGuid == 0)
		{
			return nullptr;
		}

		return GetUnitMutable(m_selfGuid);
	}

	bool BotObjectManager::AddOrUpdateUnit(const BotUnit& unit)
	{
		const uint64 guid = unit.GetGuid();
		
		auto it = m_units.find(guid);
		if (it != m_units.end())
		{
			// Update existing unit
			it->second = unit;
			UnitUpdated(it->second);
			return false;
		}
		else
		{
			// Add new unit
			auto [insertIt, inserted] = m_units.emplace(guid, unit);
			if (inserted)
			{
				UnitSpawned(insertIt->second);
			}
			return inserted;
		}
	}

	bool BotObjectManager::RemoveUnit(const uint64 guid)
	{
		auto it = m_units.find(guid);
		if (it != m_units.end())
		{
			m_units.erase(it);
			UnitDespawned(guid);
			return true;
		}

		return false;
	}

	void BotObjectManager::Clear()
	{
		// Emit despawn signals for all units
		for (const auto& [guid, unit] : m_units)
		{
			UnitDespawned(guid);
		}

		m_units.clear();
		m_worldObjects.clear();
		m_items.clear();
	}

	const BotUnit* BotObjectManager::GetUnit(const uint64 guid) const
	{
		auto it = m_units.find(guid);
		if (it != m_units.end())
		{
			return &it->second;
		}

		return nullptr;
	}

	BotUnit* BotObjectManager::GetUnitMutable(const uint64 guid)
	{
		auto it = m_units.find(guid);
		if (it != m_units.end())
		{
			return &it->second;
		}

		return nullptr;
	}

	bool BotObjectManager::HasUnit(const uint64 guid) const
	{
		return m_units.find(guid) != m_units.end();
	}

	void BotObjectManager::FindUnitsInRadius(
		const Vector3& center,
		const float radius,
		const UnitCallback& callback) const
	{
		const float radiusSquared = radius * radius;

		for (const auto& [guid, unit] : m_units)
		{
			if (unit.GetDistanceToSquared(center) <= radiusSquared)
			{
				if (!callback(unit))
				{
					return;  // Callback requested to stop
				}
			}
		}
	}

	const BotUnit* BotObjectManager::GetNearestUnit(
		const Vector3& position,
		const std::function<bool(const BotUnit&)>& filter) const
	{
		const BotUnit* nearest = nullptr;
		float nearestDistSq = std::numeric_limits<float>::max();

		for (const auto& [guid, unit] : m_units)
		{
			// Apply filter if provided
			if (filter && !filter(unit))
			{
				continue;
			}

			const float distSq = unit.GetDistanceToSquared(position);
			if (distSq < nearestDistSq)
			{
				nearestDistSq = distSq;
				nearest = &unit;
			}
		}

		return nearest;
	}

	std::vector<const BotUnit*> BotObjectManager::GetNearbyPlayers(
		const Vector3& position,
		const float radius) const
	{
		std::vector<const BotUnit*> result;
		const float radiusSquared = radius * radius;

		for (const auto& [guid, unit] : m_units)
		{
			if (unit.IsPlayer() && unit.GetDistanceToSquared(position) <= radiusSquared)
			{
				result.push_back(&unit);
			}
		}

		return result;
	}

	std::vector<const BotUnit*> BotObjectManager::GetNearbyCreatures(
		const Vector3& position,
		const float radius) const
	{
		std::vector<const BotUnit*> result;
		const float radiusSquared = radius * radius;

		for (const auto& [guid, unit] : m_units)
		{
			if (unit.IsCreature() && unit.GetDistanceToSquared(position) <= radiusSquared)
			{
				result.push_back(&unit);
			}
		}

		return result;
	}

	std::vector<const BotUnit*> BotObjectManager::GetNearbyUnits(
		const Vector3& position,
		const float radius) const
	{
		std::vector<const BotUnit*> result;
		const float radiusSquared = radius * radius;

		for (const auto& [guid, unit] : m_units)
		{
			if (unit.GetDistanceToSquared(position) <= radiusSquared)
			{
				result.push_back(&unit);
			}
		}

		return result;
	}

	const BotUnit* BotObjectManager::GetNearestHostile(const Vector3& position, const float maxRange) const
	{
		const BotUnit* self = GetSelf();
		if (!self)
		{
			return nullptr;
		}

		const Vector3& selfPos = position;
		const float maxRangeSq = maxRange * maxRange;

		return GetNearestUnit(selfPos, [this, self, maxRangeSq, &selfPos](const BotUnit& unit)
		{
			// Skip self
			if (unit.GetGuid() == m_selfGuid)
			{
				return false;
			}

			// Must be alive
			if (!unit.IsAlive())
			{
				return false;
			}

			// Must be within range
			if (unit.GetDistanceToSquared(selfPos) > maxRangeSq)
			{
				return false;
			}

			// Must be hostile
			return unit.IsHostileTo(*self);
		});
	}

	const BotUnit* BotObjectManager::GetNearestAttackable(
		const Vector3& position,
		const float maxRange,
		const std::function<bool(const BotUnit&)>& exclude) const
	{
		const BotUnit* self = GetSelf();
		if (!self)
		{
			return nullptr;
		}

		const Vector3& selfPos = position;
		const float maxRangeSq = maxRange * maxRange;

		return GetNearestUnit(selfPos, [this, self, maxRangeSq, &selfPos, &exclude](const BotUnit& unit)
		{
			// Skip self
			if (unit.GetGuid() == m_selfGuid)
			{
				return false;
			}

			// Must be alive
			if (!unit.IsAlive())
			{
				return false;
			}

			// Must be within range
			if (unit.GetDistanceToSquared(selfPos) > maxRangeSq)
			{
				return false;
			}

			if (exclude && exclude(unit))
			{
				return false;
			}

			// Use the attackability check
			return unit.IsAttackableBy(*self);
		});
	}

	const BotUnit* BotObjectManager::GetNearestFriendly(const Vector3& position, const float maxRange) const
	{
		const BotUnit* self = GetSelf();
		if (!self)
		{
			return nullptr;
		}

		const Vector3& selfPos = position;
		const float maxRangeSq = maxRange * maxRange;

		return GetNearestUnit(selfPos, [this, self, maxRangeSq, &selfPos](const BotUnit& unit)
		{
			// Skip self
			if (unit.GetGuid() == m_selfGuid)
			{
				return false;
			}

			// Must be alive
			if (!unit.IsAlive())
			{
				return false;
			}

			// Must be within range
			if (unit.GetDistanceToSquared(selfPos) > maxRangeSq)
			{
				return false;
			}

			// Must be friendly
			return unit.IsFriendlyTo(*self);
		});
	}

	const BotUnit* BotObjectManager::GetNearestFriendlyPlayer(const Vector3& position, const float maxRange) const
	{
		const BotUnit* self = GetSelf();
		if (!self)
		{
			return nullptr;
		}

		const Vector3& selfPos = position;
		const float maxRangeSq = maxRange * maxRange;

		return GetNearestUnit(selfPos, [this, self, maxRangeSq, &selfPos](const BotUnit& unit)
		{
			// Skip self
			if (unit.GetGuid() == m_selfGuid)
			{
				return false;
			}

			// Must be a player
			if (!unit.IsPlayer())
			{
				return false;
			}

			// Must be alive
			if (!unit.IsAlive())
			{
				return false;
			}

			// Must be within range
			if (unit.GetDistanceToSquared(selfPos) > maxRangeSq)
			{
				return false;
			}

			// Must be friendly
			return unit.IsFriendlyTo(*self);
		});
	}

	std::vector<const BotUnit*> BotObjectManager::GetHostilesInRange(const Vector3& position, const float maxRange) const
	{
		std::vector<const BotUnit*> result;

		const BotUnit* self = GetSelf();
		if (!self)
		{
			return result;
		}

		const Vector3& selfPos = position;
		const float maxRangeSq = maxRange * maxRange;

		for (const auto& [guid, unit] : m_units)
		{
			// Skip self
			if (guid == m_selfGuid)
			{
				continue;
			}

			// Must be alive
			if (!unit.IsAlive())
			{
				continue;
			}

			// Must be within range
			if (unit.GetDistanceToSquared(selfPos) > maxRangeSq)
			{
				continue;
			}

			// Must be hostile
			if (unit.IsHostileTo(*self))
			{
				result.push_back(&unit);
			}
		}

		return result;
	}

	std::vector<const BotUnit*> BotObjectManager::GetFriendlyPlayersInRange(const Vector3& position, const float maxRange) const
	{
		std::vector<const BotUnit*> result;

		const BotUnit* self = GetSelf();
		if (!self)
		{
			return result;
		}

		const Vector3& selfPos = position;
		const float maxRangeSq = maxRange * maxRange;

		for (const auto& [guid, unit] : m_units)
		{
			// Skip self
			if (guid == m_selfGuid)
			{
				continue;
			}

			// Must be a player
			if (!unit.IsPlayer())
			{
				continue;
			}

			// Must be alive
			if (!unit.IsAlive())
			{
				continue;
			}

			// Must be within range
			if (unit.GetDistanceToSquared(selfPos) > maxRangeSq)
			{
				continue;
			}

			// Must be friendly
			if (unit.IsFriendlyTo(*self))
			{
				result.push_back(&unit);
			}
		}

		return result;
	}

	std::vector<const BotUnit*> BotObjectManager::GetUnitsTargetingSelf(const Vector3& position, const float maxRange) const
	{
		std::vector<const BotUnit*> result;

		if (m_selfGuid == 0)
		{
			return result;
		}

		const float maxRangeSq = maxRange * maxRange;
		const bool checkRange = maxRange > 0.0f;

		for (const auto& [guid, unit] : m_units)
		{
			// Skip self
			if (guid == m_selfGuid)
			{
				continue;
			}

			// Must be targeting us
			if (unit.GetTargetGuid() != m_selfGuid)
			{
				continue;
			}

			// Range check if requested
			if (checkRange && unit.GetDistanceToSquared(position) > maxRangeSq)
			{
				continue;
			}

			result.push_back(&unit);
		}

		return result;
	}

	void BotObjectManager::SetItem(const BotItemState& item)
	{
		m_items[item.guid] = item;
	}

	void BotObjectManager::SetSelfInventorySlot(const uint8 slot, const uint64 itemGuid)
	{
		if (slot < m_selfInventorySlots.size())
		{
			m_selfInventorySlots[slot] = itemGuid;
		}
	}

	uint64 BotObjectManager::GetSelfInventorySlot(const uint8 slot) const
	{
		return slot < m_selfInventorySlots.size() ? m_selfInventorySlots[slot] : 0;
	}

	void BotObjectManager::SetSelfQuestLogSlot(const uint8 slot, const QuestField& field)
	{
		if (slot < m_selfQuestLog.size())
		{
			m_selfQuestLog[slot] = field;
		}
	}

	const QuestField* BotObjectManager::FindSelfQuest(const uint32 questId) const
	{
		if (questId == 0)
		{
			return nullptr;
		}

		for (const QuestField& field : m_selfQuestLog)
		{
			if (field.questId == questId)
			{
				return &field;
			}
		}

		return nullptr;
	}

	void BotObjectManager::AddOrUpdateItem(const BotItemState& item)
	{
		auto it = m_items.find(item.guid);
		if (it == m_items.end())
		{
			m_items[item.guid] = item;
			return;
		}

		// Merge: field updates only carry changed fields, so zero values mean "unchanged".
		if (item.entry != 0)
		{
			it->second.entry = item.entry;
		}
		if (item.stackCount != 0)
		{
			it->second.stackCount = item.stackCount;
		}
		if (item.ownerGuid != 0)
		{
			it->second.ownerGuid = item.ownerGuid;
		}
	}

	bool BotObjectManager::RemoveItem(const uint64 guid)
	{
		return m_items.erase(guid) > 0;
	}

	const BotItemState* BotObjectManager::GetItem(const uint64 guid) const
	{
		const auto it = m_items.find(guid);
		return (it != m_items.end()) ? &it->second : nullptr;
	}

	uint32 BotObjectManager::GetItemCountByEntry(const uint32 entry) const
	{
		uint32 count = 0;
		for (const auto& [guid, item] : m_items)
		{
			if (item.entry == entry)
			{
				count += (item.stackCount > 0) ? item.stackCount : 1;
			}
		}
		return count;
	}

	void BotObjectManager::AddOrUpdateWorldObject(const BotWorldObjectState& object)
	{
		m_worldObjects[object.guid] = object;
	}

	bool BotObjectManager::RemoveWorldObject(const uint64 guid)
	{
		return m_worldObjects.erase(guid) > 0;
	}

	const BotWorldObjectState* BotObjectManager::GetWorldObject(const uint64 guid) const
	{
		const auto it = m_worldObjects.find(guid);
		if (it != m_worldObjects.end())
		{
			return &it->second;
		}

		return nullptr;
	}

	const BotWorldObjectState* BotObjectManager::FindNearestWorldObjectByEntry(const uint32 entry, const Vector3& position) const
	{
		const BotWorldObjectState* nearest = nullptr;
		float nearestDistanceSq = 0.0f;
		for (const auto& [guid, object] : m_worldObjects)
		{
			if (object.entry != entry)
			{
				continue;
			}

			const float distanceSq = (object.position - position).GetSquaredLength();
			if (!nearest || distanceSq < nearestDistanceSq)
			{
				nearest = &object;
				nearestDistanceSq = distanceSq;
			}
		}

		return nearest;
	}

	const BotWorldObjectState* BotObjectManager::FindWorldObjectByEntry(const uint32 entry) const
	{
		for (const auto& [guid, object] : m_worldObjects)
		{
			if (object.entry == entry)
			{
				return &object;
			}
		}

		return nullptr;
	}


	std::vector<BotWorldObjectState> BotObjectManager::GetClosedDoors() const
	{
		std::vector<BotWorldObjectState> doors;
		for (const auto& [guid, object] : m_worldObjects)
		{
			if (object.type == game_world_object_type::Door && object.state == 0)
			{
				doors.push_back(object);
			}
		}
		return doors;
	}

	std::vector<Vector3> BotObjectManager::GetClosedDoorPositions() const
	{
		std::vector<Vector3> doors;
		for (const auto& [guid, object] : m_worldObjects)
		{
			if (object.type == game_world_object_type::Door && object.state == 0)
			{
				doors.push_back(object.position);
			}
		}
		return doors;
	}
}
