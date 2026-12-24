// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "world_instance.h"
#include "server_collision_map.h"
#include "server_water_map.h"
#include "map_static_data.h"

#include "game_server/world/creature_spawner.h"
#include "game_server/world/each_tile_in_sight.h"
#include "game_server/objects/game_creature_s.h"
#include "game_server/objects/game_world_object_s.h"
#include "game_server/world/world_instance_manager.h"
#include "game_server/world/regular_update.h"
#include "game_server/world/tile_subscriber.h"
#include "game_server/world/universe.h"
#include "log/default_log_levels.h"
#include "game_server/world/visibility_grid.h"
#include "game_server/world/visibility_tile.h"
#include "base/crash_context.h"
#include "base/utilities.h"
#include "binary_io/vector_sink.h"
#include "game_server/objects/game_object_s.h"
#include "game_server/world/each_tile_in_region.h"
#include "game_server/trigger_handler.h"
#include "game_server/movement/glide_rules.h"
#include "proto_data/project.h"
#include "nav_mesh/door_volume.h"

#include <sstream>

namespace mmo
{
	/// The tile the visibility grid files an object under: always the tile of its stored movement
	/// snapshot, never of GetPosition. For a unit GetPosition is the mover's interpolated location,
	/// which runs ahead of the snapshot while the unit walks. OnObjectMoved takes the old tile from
	/// the previous snapshot, so filing by anything else leaves the object in a tile the next move
	/// does not look in, and sends its updates to watchers that were never sent the object.
	static TileIndex2D GetObjectTile(const GameObjectS& object, const VisibilityGrid& grid)
	{
		TileIndex2D gridIndex;
		grid.GetTilePosition(object.GetMovementInfo().position, gridIndex[0], gridIndex[1]);

		return gridIndex;
	}

	bool SimpleMapData::IsInLineOfSight(const Vector3& posA, const Vector3& posB)
	{
		// No geometry available — treat everything as visible.
		return true;
	}

	NavMapData::NavMapData(std::shared_ptr<MapStaticData> staticData)
		: m_staticData(std::move(staticData))
		, m_collisionMap(std::make_unique<ServerCollisionMap>(m_staticData->GetStaticCollision()))
		, m_landQueryFilter(m_queryFilter, [this](const float x, const float z, float& outSurfaceY)
			{
				return GetWaterSurface(Vector3(x, 0.0f, z), outSurfaceY);
			})
	{
	}

	NavMapData::~NavMapData() = default;

	bool NavMapData::IsInLineOfSight(const Vector3& posA, const Vector3& posB)
	{
		if (!m_collisionMap)
		{
			// No geometry loaded — cannot determine LOS. Treat as unblocked.
			return true;
		}

		// Raise both points to approximate eye level; per-unit model height can be substituted here later.
		const Vector3 eyeOffset(0.f, LineOfSightEyeHeight, 0.f);
		return m_collisionMap->LineOfSight(posA + eyeOffset, posB + eyeOffset);
	}

	bool NavMapData::IsInLineOfSightEx(const Vector3& posA, const Vector3& posB, Vector3& hitPoint)
	{
		hitPoint = posB;

		if (!m_collisionMap)
		{
			return true;
		}

		const Vector3 eyeOffset(0.f, LineOfSightEyeHeight, 0.f);
		const bool result = m_collisionMap->LineOfSightEx(posA + eyeOffset, posB + eyeOffset, hitPoint);
		// Lower the reported hit point back to ground level for consistent world-space display.
		hitPoint -= eyeOffset;
		return result;
	}

	uint64 NavMapData::AddDynamicCollision(const String& meshPath, const Matrix4& transform, const bool enabled)
	{
		if (!m_collisionMap)
		{
			return 0;
		}

		return m_collisionMap->AddDynamicInstanceFromMesh(meshPath, transform, enabled);
	}

	void NavMapData::RemoveDynamicCollision(const uint64 handle)
	{
		if (m_collisionMap && handle != 0)
		{
			m_collisionMap->RemoveDynamicInstance(handle);
		}
	}

	void NavMapData::SetDynamicCollisionEnabled(const uint64 handle, const bool enabled)
	{
		if (m_collisionMap && handle != 0)
		{
			m_collisionMap->SetDynamicInstanceEnabled(handle, enabled);
		}
	}

	uint64 NavMapData::AddNavObstacle(const nav::DoorVolume& volume, const bool blocking)
	{
		// Doors spawn while pages may still be streaming: install the pages under the door first,
		// or its polys are not there to be found.
		Vector3 min, max;
		volume.GetWorldBounds(min, max);
		m_staticData->EnsureNavLoaded(min.x, min.z, max.x, max.z);

		NavObstacle obstacle;
		obstacle.polys = m_staticData->GetNavMap().FindDoorPolys(volume);
		if (obstacle.polys.empty())
		{
			return 0;
		}

		obstacle.blocking = blocking;
		if (blocking)
		{
			m_queryFilter.Block(obstacle.polys);
		}

		const uint64 handle = m_nextNavObstacle++;
		m_navObstacles.emplace(handle, std::move(obstacle));
		return handle;
	}

	void NavMapData::SetNavObstacleBlocking(const uint64 handle, const bool blocking)
	{
		const auto it = m_navObstacles.find(handle);
		if (it == m_navObstacles.end() || it->second.blocking == blocking)
		{
			return;
		}

		it->second.blocking = blocking;
		if (blocking)
		{
			m_queryFilter.Block(it->second.polys);
		}
		else
		{
			m_queryFilter.Unblock(it->second.polys);
		}
	}

	void NavMapData::RemoveNavObstacle(const uint64 handle)
	{
		const auto it = m_navObstacles.find(handle);
		if (it == m_navObstacles.end())
		{
			return;
		}

		if (it->second.blocking)
		{
			m_queryFilter.Unblock(it->second.polys);
		}
		m_navObstacles.erase(it);
	}

	bool NavMapData::HasWalkableNavPolysIn(const nav::DoorVolume& volume) const
	{
		Vector3 min, max;
		volume.GetWorldBounds(min, max);
		m_staticData->EnsureNavLoaded(min.x, min.z, max.x, max.z);
		return m_staticData->GetNavMap().HasPolysIn(volume);
	}

	bool NavMapData::MarkDoorWithoutNavPolysReported(const uint32 entry)
	{
		return m_staticData->MarkDoorWithoutNavPolysReported(entry);
	}

	bool NavMapData::GetDynamicCollisionLocalBounds(const uint64 handle, AABB& out) const
	{
		return m_collisionMap && handle != 0 && m_collisionMap->GetDynamicInstanceLocalBounds(handle, out);
	}

	void NavMapData::EnsureNavLoaded(const Vector3& a, const Vector3& b, const float margin) const
	{
		m_staticData->EnsureNavLoaded(
			std::min(a.x, b.x) - margin, std::min(a.z, b.z) - margin,
			std::max(a.x, b.x) + margin, std::max(a.z, b.z) + margin);
	}

	const dtQueryFilter& NavMapData::GetQueryFilter(const MovementAbilityFlags movementAbilities) const
	{
		if ((movementAbilities & movement_ability::CanSwim) != 0)
		{
			return m_queryFilter;
		}

		return m_landQueryFilter;
	}

	float NavMapData::GetSearchExtentY(const Vector3& start, const Vector3& destination) const
	{
		for (const Vector3& point : { start, destination })
		{
			float surfaceY = 0.0f;
			if (GetWaterSurface(point, surfaceY) && surfaceY - point.y >= swim::StartDepth)
			{
				return swim::NavSearchDepth;
			}
		}

		return nav::Map::DefaultSearchExtentY;
	}

	bool NavMapData::CalculatePath(const Vector3& start, const Vector3& destination, std::vector<Vector3>& out_path, const MovementAbilityFlags movementAbilities) const
	{
		// A path may bend out of the box its endpoints span; the margin covers the usual detour.
		constexpr float pathMargin = 64.0f;
		EnsureNavLoaded(start, destination, pathMargin);

		const dtQueryFilter& filter = GetQueryFilter(movementAbilities);
		const float searchExtentY = GetSearchExtentY(start, destination);

		const bool found = m_staticData->GetNavMap().FindPath(start, destination, out_path, true, &filter, searchExtentY);
		if (!found || !m_staticData->IsNavStreaming() || out_path.empty())
		{
			return found;
		}

		// While streaming, a path that stops short may have run into a page that is still
		// pending outside the margin, rather than into a real obstacle. Widen the area by a full
		// page and ask once more, so the unit is not sent to a dead end the finished map lacks.
		const float dx = out_path.back().x - destination.x;
		const float dz = out_path.back().z - destination.z;
		constexpr float arrivalTolerance = 2.0f;
		if (dx * dx + dz * dz <= arrivalTolerance * arrivalTolerance)
		{
			return true;
		}

		EnsureNavLoaded(start, destination, static_cast<float>(terrain::constants::PageSize));
		out_path.clear();
		return m_staticData->GetNavMap().FindPath(start, destination, out_path, true, &filter, searchExtentY);
	}

	bool NavMapData::FindRandomPointAroundCircle(const Vector3& centerPosition, float radius, Vector3& randomPoint, const MovementAbilityFlags movementAbilities) const
	{
		EnsureNavLoaded(centerPosition, centerPosition, radius + 5.0f);

		return m_staticData->GetNavMap().FindRandomPointAroundCircle(centerPosition, radius, randomPoint, &GetQueryFilter(movementAbilities));
	}

	bool NavMapData::GetWaterSurface(const Vector3& pos, float& outSurfaceY) const
	{
		const ServerWaterMap* waterMap = m_staticData->GetWaterMap();
		if (!waterMap)
		{
			return false;
		}

		return waterMap->GetWaterSurface(pos.x, pos.z, outSurfaceY);
	}

	bool NavMapData::IsWaterDataAvailable() const
	{
		return m_staticData->GetWaterMap() != nullptr;
	}

	WorldInstance::WorldInstance(WorldInstanceManager& manager, Universe& universe, IdGenerator<uint64>& objectIdGenerator, const proto::Project& project, const MapId mapId, std::unique_ptr<VisibilityGrid> visibilityGrid, std::unique_ptr<UnitFinder> unitFinder, ITriggerHandler& triggerHandler, const ConditionMgr& conditionMgr, const InstanceId id)
		: m_universe(universe)
		, m_objectIdGenerator(objectIdGenerator)
		, m_manager(manager)
		, m_mapId(mapId)
		, m_project(project)
		, m_visibilityGrid(std::move(visibilityGrid))
		, m_unitFinder(std::move(unitFinder))
		, m_gameTime(0, 1.0f)
		, m_triggerHandler(triggerHandler)
		, m_conditionMgr(conditionMgr) // Initialize with default time (midnight) and normal speed
	{
		m_id = id.is_nil() ? uuids::uuid_system_generator{}() : id;

		m_mapEntry = m_project.maps.getById(m_mapId);
		if (!m_mapEntry)
		{
			ELOG("Failed to load map data for map id " << m_mapId << ": Map not found!");
			return;
		}

		// Start at the realm-wide time of day this world node was told about
		m_gameTime.SetTime(m_manager.GetTimeOfDay());

		// Resolve the map's trigger ids once. The map entry never changes for the lifetime of an
		// instance, so this index never needs invalidating.
		for (const uint32 triggerId : m_mapEntry->instance_triggers())
		{
			if (const auto* triggerEntry = m_project.triggers.getById(triggerId))
			{
				m_instanceTriggers.Add(*triggerEntry);
			}
			else
			{
				WLOG("Map " << m_mapId << " references unknown instance trigger " << triggerId);
			}
		}

		// Updrafts are area triggers with an updraft strength; the glide validation reads them.
		m_updrafts = BuildUpdraftVolumes(m_project.areaTriggers.getTemplates(), m_mapId);

		m_hazards.Build(m_project.areaTriggers.getTemplates(), m_mapId);

		m_mapData = std::make_unique<NavMapData>(m_manager.GetMapStaticData().Acquire(m_mapEntry->directory()));

		// Add object spawners
		for (int i = 0; i < m_mapEntry->objectspawns_size(); ++i)
		{
			// Create a new spawner
			const auto& spawn = m_mapEntry->objectspawns(i);

			const auto* objectEntry = m_project.objects.getById(spawn.objectentry());
			if (!objectEntry)
			{
#ifdef _DEBUG
				WLOG("Unknown object spawn found in map " << m_mapId << ": Object entry " << spawn.objectentry() << " not found!");
#endif
				continue;
			}

			std::unique_ptr<WorldObjectSpawner> spawner(new WorldObjectSpawner(
				*this,
				*objectEntry,
				spawn.maxcount(),
				spawn.respawndelay(),
				Vector3(spawn.location().positionx(), spawn.location().positiony(), spawn.location().positionz()),
				{ spawn.location().rotationw(), spawn.location().rotationx(), spawn.location().rotationy(), spawn.location().rotationz() },
				spawn.radius(),
				spawn.animprogress(),
				spawn.state(),
				spawn.loot_entry(),
				spawn.trigger_id(),
				spawn.isactive(),
				spawn.respawn()));
			m_objectSpawners.push_back(std::move(spawner));
			if (!spawn.name().empty())
			{
				m_objectSpawnsByName[spawn.name()] = m_objectSpawners.back().get();
			}
		}

		// Add creature spawners
		for (int i = 0; i < m_mapEntry->unitspawns_size(); ++i)
		{
			// Create a new spawner
			const auto& spawn = m_mapEntry->unitspawns(i);

			const auto* unitEntry = m_project.units.getById(spawn.unitentry());
			if (!unitEntry)
			{
#ifdef _DEBUG
				WLOG("Unknown unit spawn found in map " << m_mapId << ": Unit entry " << spawn.unitentry() << " not found!");
#endif
				continue;
			}

			auto spawner = std::make_unique<CreatureSpawner>(
				*this,
				m_project,
				*unitEntry,
				spawn);

			m_creatureSpawners.push_back(std::move(spawner));

			if (!spawn.name().empty())
			{
				m_creatureSpawnsByName[spawn.name()] = m_creatureSpawners.back().get();
			}
		}
	}

	void WorldInstance::Update(const RegularUpdate& update)
	{
		const CrashContextScope crashContext("world instance update: map %u, instance %s",
			static_cast<uint32>(m_mapId), m_id.to_string().c_str());

		// Update game time. A full hour raises triggers which may add objects to this instance (day and
		// night routines activate spawners), so this has to happen before the instance counts as updating.
		m_gameTime.Update(update.GetTimestamp());
		CheckHourOfDay();

		m_updating = true;

		if (m_mapData)
		{
			m_mapData->Update();
		}

		// Check if we need to broadcast game time (every 5 minutes of real time)
		constexpr GameTime TimeUpdateInterval = 5 * constants::OneMinute; // Every 5 minutes
		if (update.GetTimestamp() - m_lastTimeUpdateBroadcast >= TimeUpdateInterval)
		{
			if (HasPlayers())
			{
				BroadcastGameTime();
			}
			m_lastTimeUpdateBroadcast = update.GetTimestamp();
		}

		// Create a copy of object updates to iterate over safely
		auto objectsToUpdate = m_objectUpdates;
		for (const auto& object : objectsToUpdate)
		{
			// Ensure the object is still alive and in this world instance
			if (object &&
				object->GetWorldInstance() == this)
			{
				UpdateObject(*object);
			}
		}

		// Periodically re-evaluate the per-observer visibility of stealthed units, since it
		// depends on observer position and facing which change with movement.
		constexpr GameTime stealthRefreshInterval = 300;
		if (update.GetTimestamp() >= m_nextStealthRefresh)
		{
			const std::vector<GameUnitS*> stealthedUnits(m_stealthedUnits.begin(), m_stealthedUnits.end());
			for (auto* stealthedUnit : stealthedUnits)
			{
				stealthedUnit->UpdateVisibilityAndView();
			}

			m_nextStealthRefresh = update.GetTimestamp() + stealthRefreshInterval;
		}

		m_updating = false;
		m_objectUpdates = m_queuedObjectUpdates;
		m_queuedObjectUpdates.clear();

		// After the object pass: zone ticks cast spells, and those must not run while objects
		// are being updated.
		UpdateSpellZones(update.GetTimestamp());
		UpdateHazards(update.GetTimestamp());
	}

	void WorldInstance::UpdateHazards(const GameTime now)
	{
		if (m_hazards.IsEmpty() || m_countedPlayers.empty() || now < m_nextHazardCheck)
		{
			return;
		}

		m_nextHazardCheck = now + HazardField::CheckInterval;

		// Collect first: a cast can kill or move a player, which must not disturb the loop.
		// Invisible game masters are observers and never burn.
		std::vector<std::pair<uint64, uint32>> casts;
		for (const Hazard& hazard : m_hazards.GetHazards())
		{
			const Vector3& center = hazard.volume.center;
			m_unitFinder->FindUnits(Circle(center.x, center.z, hazard.reach), [this, &hazard, &casts, now](GameUnitS& unit)
			{
				if (unit.IsPlayer() && unit.IsAlive() && !unit.IsGmInvisible() &&
					IsInsideVolume(hazard.volume, unit.GetPosition()) &&
					m_hazards.Touch(unit.GetGuid(), hazard, now))
				{
					casts.emplace_back(unit.GetGuid(), hazard.spellId);
				}

				return true;
			});
		}

		m_hazards.ForgetExpired(now);

		for (const auto& [guid, spellId] : casts)
		{
			GameUnitS* player = FindByGuid<GameUnitS>(guid);
			const proto::SpellEntry* spell = m_project.spells.getById(spellId);
			if (!player || !spell)
			{
				continue;
			}

			SpellTargetMap targetMap;
			targetMap.SetTargetMap(spell_cast_target_flags::Unit);
			targetMap.SetUnitTarget(guid);
			player->CastSpell(targetMap, *spell, 0, true);
		}
	}

	uint32 WorldInstance::CreateSpellZone(const GameUnitS& caster, const uint32 spellId, const uint32 triggerSpellId, const Vector3& position, const float radius, const GameTime duration, const GameTime tickInterval)
	{
		const GameTime now = GetAsyncTimeMs();

		SpellZone zone;
		zone.casterGuid = caster.GetGuid();
		zone.spellId = spellId;
		zone.triggerSpellId = triggerSpellId;
		zone.position = position;
		zone.radius = radius;
		zone.expiresAt = now + duration;
		zone.tickInterval = tickInterval;
		zone.nextTickAt = now + tickInterval;
		zone.castMods = caster.GetCastSpellMods();
		zone.id = m_spellZones.Add(zone);

		std::vector<char> buffer;
		io::VectorSink sink(buffer);
		game::OutgoingPacket packet(sink);
		packet.Start(game::realm_client_packet::SpellZoneStart);
		packet
			<< io::write<uint32>(zone.id)
			<< io::write_packed_guid(zone.casterGuid)
			<< io::write<uint32>(spellId)
			<< io::write<float>(position.x)
			<< io::write<float>(position.y)
			<< io::write<float>(position.z)
			<< io::write<float>(radius)
			<< io::write<uint32>(static_cast<uint32>(duration));
		packet.Finish();

		TileIndex2D tile;
		GetGrid().GetTilePosition(position, tile[0], tile[1]);
		ForEachSubscriberInSight(GetGrid(), tile, [&packet, &buffer](TileSubscriber& subscriber)
		{
			subscriber.SendPacket(packet, buffer);
		});

		return zone.id;
	}

	void WorldInstance::UpdateSpellZones(const GameTime now)
	{
		if (m_spellZones.Size() == 0)
		{
			return;
		}

		// A zone lives as long as its caster is in the world, dead or alive: a candle already set
		// still flares when the boss dies, and a Candlebearer's death leaves its flame behind. It
		// ends early only when the caster leaves (despawn, logout, a corpse being cleaned up).
		m_spellZones.RemoveIf(
			[this](const SpellZone& zone)
			{
				return FindByGuid<GameUnitS>(zone.casterGuid) == nullptr;
			},
			[this](const SpellZone& zone) { BroadcastSpellZoneEnd(zone, false); });

		m_spellZones.Advance(now,
			[this](const SpellZone& zone) { TickSpellZone(zone); },
			[this](const SpellZone& zone) { BroadcastSpellZoneEnd(zone, true); });
	}

	void WorldInstance::TickSpellZone(const SpellZone& zone)
	{
		if (zone.triggerSpellId == 0)
		{
			return;
		}

		GameUnitS* caster = FindByGuid<GameUnitS>(zone.casterGuid);
		const proto::SpellEntry* triggerSpell = m_project.spells.getById(zone.triggerSpellId);
		if (!caster || !triggerSpell)
		{
			return;
		}

		// Collect first: the casts below deal damage, and a dying unit must not be visited by the
		// finder that is still iterating.
		std::vector<uint64> targets;
		GetUnitFinder().FindUnits(Circle(zone.position.x, zone.position.z, zone.radius), [caster, &zone, &targets](GameUnitS& unit)
		{
			if (&unit != caster && unit.IsAlive() && !caster->UnitIsFriendly(unit) && IsInsideSpellZone(zone, unit.GetPosition()))
			{
				targets.push_back(unit.GetGuid());
			}
			return true;
		});

		for (const uint64 targetGuid : targets)
		{
			SpellTargetMap targetMap;
			targetMap.SetTargetMap(spell_cast_target_flags::Unit);
			targetMap.SetUnitTarget(targetGuid);
			caster->CastSpell(targetMap, *triggerSpell, 0, true, 0, false, { zone.castMods, true });
		}
	}

	void WorldInstance::BroadcastSpellZoneEnd(const SpellZone& zone, const bool expired)
	{
		std::vector<char> buffer;
		io::VectorSink sink(buffer);
		game::OutgoingPacket packet(sink);
		packet.Start(game::realm_client_packet::SpellZoneEnd);
		packet
			<< io::write<uint32>(zone.id)
			<< io::write<uint8>(expired ? 1 : 0);
		packet.Finish();

		TileIndex2D tile;
		GetGrid().GetTilePosition(zone.position, tile[0], tile[1]);
		ForEachSubscriberInSight(GetGrid(), tile, [&packet, &buffer](TileSubscriber& subscriber)
		{
			subscriber.SendPacket(packet, buffer);
		});
	}

	void WorldInstance::AddGameObject(GameObjectS& added)
	{
		ASSERT(!m_updating);
		if (!m_objectsByGuid.emplace(added.GetGuid(), &added).second)
		{
			// A second add would file the object in a second tile and spawn it twice.
			ELOG("Object " << log_hex_digit(added.GetGuid()) << " (type " << static_cast<int32>(added.GetTypeId())
				<< ") is added to world instance " << m_id << " while it is already in it - ignored");
			return;
		}

		// No need for visibility updates for item objects
		if (added.GetTypeId() == ObjectTypeId::Item ||
			added.GetTypeId() == ObjectTypeId::Container)
		{
			return;
		}

		// The snapshot, as GetObjectTile files it - not the interpolated GetPosition.
		const auto& position = added.GetMovementInfo().position;

		TileIndex2D gridIndex;
		if (!m_visibilityGrid->GetTilePosition(position, gridIndex[0], gridIndex[1]))
		{
			ELOG("Could not resolve grid location!");
			return;
		}
		
		auto &tile = m_visibilityGrid->RequireTile(gridIndex);
		tile.GetGameObjects().add(&added);
		added.SetWorldInstance(this);

	added.spawned(*this);
	
	ForEachTileInSight(
	    *m_visibilityGrid,
	    tile.GetPosition(),
	    [&added](VisibilityTile & tile)
	{
	    const std::vector objects { &added };
	    for (auto *subscriber : tile.GetWatchers())
		{
			if (subscriber->GetGameUnit().GetGuid() == added.GetGuid())
			{
				continue;
			}

			if (added.IsUnit() && !added.AsUnit().CanBeSeenBy(subscriber->GetGameUnit()))
			{
				continue; // Skip subscribers that cannot see this unit
			}

			// A client that watches this tile from two points of view (RemoteView) is told once.
			if (subscriber->IsObjectKnown(added.GetGuid()))
			{
				continue;
			}

			subscriber->NotifyObjectsSpawned(objects, game::spawn_reason::Spawned);
		}
	});

	if (const auto addedUnit = dynamic_cast<GameUnitS*>(&added))
	{
		m_unitFinder->AddUnit(*addedUnit);

		// Track units which enter the world already stealthed so the periodic stealth
		// visibility refresh includes them.
		if (addedUnit->GetVisibility() == unit_visibility::GroupStealth)
		{
			m_stealthedUnits.insert(addedUnit);
		}
	}

	// Activate passive spells AFTER spawn notifications have been sent
	// This ensures clients receive the spawn packet before any stat updates from passive effects
	if (const auto unit = dynamic_cast<GameUnitS*>(&added))
	{
		unit->ActivatePassiveSpells();
		added.AsUnit().unitTrigger.connect([this](const proto::TriggerEntry& trigger, GameUnitS& owner, GameUnitS* triggeringUnit) {
			m_triggerHandler.ExecuteTrigger(trigger, TriggerContext(&owner, triggeringUnit), 0);
			});
		}

	// World objects raise their own triggers on interaction (mirrors the unitTrigger wiring above).
	if (const auto worldObject = dynamic_cast<GameWorldObjectS*>(&added))
	{
		worldObject->objectTrigger.connect([this](const proto::TriggerEntry& trigger, GameWorldObjectS& owner, GameUnitS* triggeringUnit) {
			m_triggerHandler.ExecuteTrigger(trigger, TriggerContext(&owner, triggeringUnit), 0);
			});

		// Closed doors block line of sight — register their mesh as dynamic collision.
		if (worldObject->IsDoor())
		{
			RegisterDoorCollision(*worldObject);

			// Spawn-time state is written directly to the field map (never through
			// SetObjectState), so doors entering the world open must arm auto close here.
			worldObject->ArmAutoCloseIfOpen();
		}
	}

	if (added.GetTypeId() == ObjectTypeId::Player)
	{
		// An invisible game master observes; it must not start the instance, count towards
		// PlayerCount conditions or fire OnPlayerEnterInstance.
		if (added.AsUnit().IsGmInvisible())
		{
			return;
		}

		m_countedPlayers.insert(added.GetGuid());
		m_playerCount = static_cast<uint32>(m_countedPlayers.size());

		// Start instance-wide periodic timers once the first player is present.
		if (m_playerCount == 1)
		{
			StartInstanceTimers();
		}

		FireInstanceTriggerEvent(trigger_event::OnPlayerEnterInstance, nullptr);
	}
}

	void WorldInstance::Resume()
	{
		m_hasEnded = false;
	}

	void WorldInstance::End()
	{
		m_hasEnded = true;

		// Handing out an item may change the objects of the instance.
		std::vector<std::shared_ptr<LootInstance>> rolling;
		for (const auto& [guid, object] : m_objectsByGuid)
		{
			if (const std::shared_ptr<LootInstance>& loot = object->GetLoot(); loot && loot->HasActiveRolls())
			{
				rolling.push_back(loot);
			}
		}
		for (const std::shared_ptr<LootInstance>& loot : rolling)
		{
			loot->ExpireRolls();
		}
	}

	void WorldInstance::RemoveGameObject(GameObjectS& remove)
	{
		ASSERT(!m_updating);

		// Raised while the creature is still fully in the world, so that trigger actions work as usual.
		const auto keepAlive = remove.weak_from_this().lock();
		if (keepAlive && remove.GetTypeId() == ObjectTypeId::Unit && m_objectsByGuid.contains(remove.GetGuid()))
		{
			static_cast<GameCreatureS&>(remove).RaiseDespawnTrigger();

			// One of the actions may have removed the creature already
			if (!m_objectsByGuid.contains(remove.GetGuid()))
			{
				return;
			}
		}

		if (const auto removedUnit = dynamic_cast<GameUnitS*>(&remove))
		{
			m_unitFinder->RemoveUnit(*removedUnit);
			m_stealthedUnits.erase(removedUnit);
		}

		UnregisterDoorCollision(remove.GetGuid());

		const auto it = m_objectsByGuid.find(remove.GetGuid());
		if (it == m_objectsByGuid.end())
		{
			return;
		}

		// Keep the object alive for this call
		auto strong = remove.shared_from_this();
		const uint64 removedGuid = remove.GetGuid();
		const bool isPlayer = remove.GetTypeId() == ObjectTypeId::Player;
		m_objectsByGuid.erase(it);

		// No need for visibility updates for item objects
		if (!remove.IsItem() && !remove.IsContainer())
		{
			// The despawn hook is what releases state that must not outlive the object — auras, and
			// any spell cast in progress. It therefore runs unconditionally, before the tile work:
			// it used to live inside the successful-tile branch, so an object whose position could
			// not be resolved to a grid cell was destroyed with its cast still armed, which is the
			// exact use-after-free the hook exists to prevent.
			remove.OnDespawn();

			// GetTilePosition always yields a usable (clamped) index, and it is the same index
			// OnObjectMoved files an object under when it moves off the grid. Skipping the cleanup for
			// such a position left the object in its edge tile after it was destroyed.
			TileIndex2D gridIndex;
			if (!m_visibilityGrid->GetTilePosition(remove.GetMovementInfo().position, gridIndex[0], gridIndex[1]))
			{
				WLOG("Object " << log_hex_digit(remove.GetGuid()) << " is removed at " << remove.GetPosition() << ", outside the visibility grid - using the edge tile");
			}

			{
				auto* tile = m_visibilityGrid->GetTile(gridIndex);
				if (!tile)
				{
					ELOG("Could not find tile for object " << log_hex_digit(remove.GetGuid()) << " during removal — skipping tile cleanup");
				}
				else
				{
					// An object that is not where its position says was moved without the grid being
					// told. Leaving it in whatever tile still holds it is a dangling pointer the moment
					// the object is freed, and the next unit walking past that tile crashes on it.
					if (!tile->GetGameObjects().optionalRemove(&remove))
					{
						ForgetObjectInAllTiles(remove, gridIndex, "removed");
					}

					ForEachTileInSight(
						*m_visibilityGrid,
						tile->GetPosition(),
						[&remove](VisibilityTile& tile)
						{
							std::vector objects{ &remove };
							for (auto* subscriber : tile.GetWatchers())
							{
								// Only despawn if the client was actually told about this object.
								// Checking IsObjectKnown instead of CanBeSeenBy ensures that
								// units which are known but currently hidden (stealth) still get
								// properly destroyed at the client.
								if (!subscriber->IsObjectKnown(remove.GetGuid()))
								{
									continue;
								}

								subscriber->NotifyObjectsDespawned(objects, game::despawn_reason::Destroyed);
							}
						});
				}
			}
		}

		// Only now: OnDespawn drops the auras while the object still points at this world, and each of
		// them queues an update for its owner. Afterwards the object has no world to queue itself in,
		// so no raw pointer outlives it.
		m_objectUpdates.erase(strong.get());
		m_queuedObjectUpdates.erase(strong.get());

		if (remove.destroy)
		{
			remove.destroy(remove);
		}

		if (isPlayer)
		{
			m_hazards.Forget(removedGuid);

			if (m_countedPlayers.erase(removedGuid) == 0)
			{
				return;
			}

			m_playerCount = static_cast<uint32>(m_countedPlayers.size());

			FireInstanceTriggerEvent(trigger_event::OnPlayerLeaveInstance, nullptr);

			if (m_playerCount == 0)
			{
				// No players left — stop instance-wide periodic timers.
				StopInstanceTimers();

				if (IsInstancedPvE())
				{
					FireInstanceTriggerEvent(trigger_event::OnAllPlayersDead, nullptr);
				}
			}
		}
	}

	void WorldInstance::ForgetObjectInAllTiles(GameObjectS& object, const TileIndex2D& expectedTile, const char* context) const
	{
		std::ostringstream foundIn;
		m_visibilityGrid->ForEachExistingTile([&object, &foundIn](VisibilityTile& tile)
		{
			if (tile.GetGameObjects().optionalRemove(&object))
			{
				foundIn << " (" << tile.GetPosition()[0] << ", " << tile.GetPosition()[1] << ")";
			}
		});

		const std::string found = foundIn.str();
		ELOG("Object " << log_hex_digit(object.GetGuid()) << " (type " << static_cast<int32>(object.GetTypeId())
			<< ", map " << m_mapId << ") " << context << " at " << object.GetPosition()
			<< " was not in its tile (" << expectedTile[0] << ", " << expectedTile[1] << "); found in:"
			<< (found.empty() ? std::string(" no tile") : found));
	}

	void WorldInstance::NotifyStealthStateChanged(GameUnitS& unit, const bool stealthed)
	{
		if (stealthed)
		{
			m_stealthedUnits.insert(&unit);
		}
		else
		{
			m_stealthedUnits.erase(&unit);
		}
	}

	void WorldInstance::AddObjectUpdate(GameObjectS& object)
	{
		if (m_updating)
		{
			m_queuedObjectUpdates.emplace(&object);
		}
		else
		{
			m_objectUpdates.emplace(&object);
		}
	}

	void WorldInstance::RemoveObjectUpdate(GameObjectS& object)
	{
		if (m_updating)
		{
			m_queuedObjectUpdates.erase(&object);
		}
		else
		{
			m_objectUpdates.erase(&object);
		}
	}

	bool WorldInstance::IsObjectUpdateQueued(const GameObjectS& object) const
	{
		auto* key = const_cast<GameObjectS*>(&object);
		return m_objectUpdates.contains(key) || m_queuedObjectUpdates.contains(key);
	}

	void WorldInstance::FlushObjectUpdate(const uint64 guid)
	{
		if (auto* object = FindObjectByGuid(guid))
		{
			UpdateObject(*object);
		}
	}

	GameObjectS* WorldInstance::FindObjectByGuid(const uint64 guid)
	{
		const auto it = m_objectsByGuid.find(guid);
		if (it == m_objectsByGuid.end())
		{
			return nullptr;
		}

		return it->second;
	}

	uint32 WorldInstance::CountPlayersNear(const Vector3& position)
	{
		if (m_playerCount < respawn_pace::MinCrowd)
		{
			return 0;
		}

		constexpr GameTime snapshotLifetime = 2 * constants::OneSecond;
		const GameTime now = GetAsyncTimeMs();
		if (now >= m_playerDensityExpires)
		{
			m_playerDensityExpires = now + snapshotLifetime;
			m_playerDensity.Clear();
			for (const uint64 guid : m_countedPlayers)
			{
				const GameObjectS* object = FindObjectByGuid(guid);
				if (!object || !object->IsUnit())
				{
					continue;
				}

				const GameUnitS& player = object->AsUnit();
				if (player.IsAlive() && !player.IsGmInvisible())
				{
					m_playerDensity.Add(player.GetPosition());
				}
			}
		}

		return m_playerDensity.CountNear(position, respawn_pace::MaxCrowd);
	}

	CreatureSpawner* WorldInstance::FindCreatureSpawner(const String& name)
	{
		const auto it = m_creatureSpawnsByName.find(name);
		if (it == m_creatureSpawnsByName.end())
		{
			return nullptr;
		}

		return it->second;
	}

	WorldObjectSpawner* WorldInstance::FindObjectSpawner(const String& name)
	{
		const auto it = m_objectSpawnsByName.find(name);
		if (it == m_objectSpawnsByName.end())
		{
			return nullptr;
		}

		return it->second;
	}

	void WorldInstance::RegisterDoorCollision(GameWorldObjectS& object)
	{
		if (!m_mapData)
		{
			return;
		}

		// Guard against double registration (would leak the previous collision handle).
		UnregisterDoorCollision(object.GetGuid());

		const uint32 displayId = object.Get<uint32>(object_fields::ObjectDisplayId);
		const auto* display = m_project.objectDisplays.getById(displayId);
		if (!display || display->filename().empty())
		{
			WLOG("Door object " << log_hex_digit(object.GetGuid()) << " has no object display with a mesh "
				"file (display id " << displayId << ") — the door will not block line of sight");
			return;
		}

		// Build the same world transform the client uses for the display entity: the scene node
		// carries position, the rotation fields and uniform scale, and the entity hangs under a
		// child node with a fixed +90° yaw offset (see GameObjectC::SetupSceneObjects).
		const Quaternion rotation(
			object.Get<float>(object_fields::RotationW),
			object.Get<float>(object_fields::RotationX),
			object.Get<float>(object_fields::RotationY),
			object.Get<float>(object_fields::RotationZ));
		const Matrix4 transform = nav::MakeDoorTransform(object.GetPosition(), rotation, object.Get<float>(object_fields::Scale));

		const uint64 handle = m_mapData->AddDynamicCollision(display->filename(), transform, !object.IsOpen());
		if (handle == 0)
		{
			WLOG("Door object " << log_hex_digit(object.GetGuid()) << " mesh '" << display->filename()
				<< "' registered no collision — the door will not block line of sight");
			return;
		}

		DoorCollision& door = m_doorCollisions[object.GetGuid()];
		door.handle = handle;

		// Closed doors also block pathfinding, through the polys the nav builder cut out under them.
		AABB localBounds;
		const bool hasBounds = m_mapData->GetDynamicCollisionLocalBounds(handle, localBounds);
		const nav::DoorVolume volume = hasBounds ? nav::ComputeDoorVolume(localBounds, transform) : nav::DoorVolume();
		if (hasBounds)
		{
			door.navObstacle = m_mapData->AddNavObstacle(volume, !object.IsOpen());
		}

		const uint32 entry = object.Get<uint32>(object_fields::Entry);
		if (door.navObstacle == 0 && m_mapData->MarkDoorWithoutNavPolysReported(entry))
		{
			// Without door polys a door only lets creatures through when walkable polys run under it
			// (nav mesh built before the door existed). Over unwalkable ground there is no bypass.
			if (!hasBounds || m_mapData->HasWalkableNavPolysIn(volume))
			{
				WLOG("Door object entry " << entry << " on map " << m_mapId
					<< " has no door polys in the nav mesh - creatures can path through it while it is closed. "
					"Rebuild the map's nav mesh with nav_builder --project");
			}
			else
			{
				DLOG("Door object entry " << entry << " on map " << m_mapId
					<< " has no door polys and no walkable nav polys under it - nothing to block");
			}
		}

		const uint64 navObstacle = door.navObstacle;
		door.stateChanged = object.stateChanged.connect([this, handle, navObstacle](GameWorldObjectS&, const uint32 newState)
		{
			// Closed (state 0) doors block line of sight and paths.
			m_mapData->SetDynamicCollisionEnabled(handle, newState == 0);
			m_mapData->SetNavObstacleBlocking(navObstacle, newState == 0);
		});
	}

	void WorldInstance::UnregisterDoorCollision(const uint64 guid)
	{
		const auto it = m_doorCollisions.find(guid);
		if (it == m_doorCollisions.end())
		{
			return;
		}

		if (m_mapData)
		{
			m_mapData->RemoveDynamicCollision(it->second.handle);
			m_mapData->RemoveNavObstacle(it->second.navObstacle);
		}

		// Erasing also drops the scoped stateChanged connection.
		m_doorCollisions.erase(it);
	}

	VisibilityGrid& WorldInstance::GetGrid() const
	{
		ASSERT(m_visibilityGrid);
		return *m_visibilityGrid;
	}

	bool WorldInstance::IsValidPosition(const Vector3& position) const
	{
		// Height indexes no grid, but nothing legitimate is kilometres up or down either, and an
		// absurd value still feeds distance maths and nav queries.
		constexpr float MaxAbsoluteHeight = 20000.0f;
		if (!std::isfinite(position.y) || std::abs(position.y) > MaxAbsoluteHeight)
		{
			return false;
		}

		TileIndex2D gridIndex;
		return m_visibilityGrid->GetTilePosition(position, gridIndex[0], gridIndex[1]) &&
			m_unitFinder->IsInBounds(position);
	}

	void WorldInstance::NotifyObjectMoved(GameObjectS& object, const MovementInfo& previousMovementInfo,
		const MovementInfo& newMovementInfo) const
	{
		// CreateCreature and SpawnWorldObject point the object at this world before AddGameObject
		// files it (so passives can be cast). A move in that window used to file it in a tile and
		// spawn it to nearby players ahead of AddGameObject: players then got it twice, and an
		// object that never got added stayed in the tile after it was freed. Only objects that are
		// actually in this world have tiles to change.
		const auto it = m_objectsByGuid.find(object.GetGuid());
		if (it == m_objectsByGuid.end() || it->second != &object)
		{
			return;
		}

		OnObjectMoved(object, previousMovementInfo);

		if (GameUnitS* unit = dynamic_cast<GameUnitS*>(&object))
		{
			m_unitFinder->UpdatePosition(*unit, previousMovementInfo.position);
		}
	}

	std::shared_ptr<GameCreatureS> WorldInstance::CreateCreature(const proto::UnitEntry& entry, const Vector3& position, const float o, float randomWalkRadius, const uint64 guid)
	{
		// Create the unit
		auto spawned = std::make_shared<GameCreatureS>(
			m_project,
			m_universe.GetTimers(),
			entry);

		spawned->ApplyMovementInfo(
			{ movement_flags::None, GetAsyncTimeMs(), position, Radian(o), Radian(0), 0, Vector3::Zero });
		spawned->Initialize();
		spawned->Set<uint64>(object_fields::Guid, guid != 0 ? guid : CreateEntryGUID(m_objectIdGenerator.GenerateId(), entry.id(), GuidType::Unit));
		
		// TODO: This might be bad because we aren't technically really spawned in this world yet! We do this only so that passives can be cast!
		spawned->SetWorldInstance(this);
		spawned->SetEntry(entry);
		spawned->SetHealthPercent(1.0f);

		return spawned;
	}

	std::shared_ptr<GameWorldObjectS> WorldInstance::SpawnWorldObject(const proto::ObjectEntry& entry, const Vector3& position)
	{
		// Create the object
		auto spawned = std::make_shared<GameWorldObjectS>(m_project, entry);
		spawned->ApplyMovementInfo(
			{ movement_flags::None, GetAsyncTimeMs(), position, Radian(0.0f), Radian(0), 0, Vector3::Zero });

		spawned->Initialize();
		spawned->Set<uint64>(object_fields::Guid, CreateEntryGUID(m_objectIdGenerator.GenerateId(), entry.id(), GuidType::Object));
		spawned->SetWorldInstance(this);

		return std::static_pointer_cast<GameWorldObjectS>(spawned);
	}

	std::shared_ptr<GameCreatureS> WorldInstance::CreateTemporaryCreature(const proto::UnitEntry& entry, const Vector3& position, const float o, const float randomWalkRadius, const uint64 guid)
	{
		auto creature = CreateCreature(entry, position, o, randomWalkRadius, guid);
		m_temporaryCreatures[creature->GetGuid()] = creature;

		creature->destroy = [this](const GameObjectS& gameObjectS)
			{
				DestroyTemporaryCreature(gameObjectS.GetGuid());
			};

		return std::move(creature);
	}

	void WorldInstance::DestroyTemporaryCreature(const uint64 guid)
	{
		const auto it = m_temporaryCreatures.find(guid);
		if (it == m_temporaryCreatures.end())
		{
			ELOG("Could not find temporary creature with guid " << log_hex_digit(guid));
			return;
		}

		m_temporaryCreatures.erase(it);
	}

	std::shared_ptr<GameWorldObjectS> WorldInstance::CreateTemporaryObject(const proto::ObjectEntry& entry, const Vector3& position)
	{
		auto object = SpawnWorldObject(entry, position);
		m_temporaryObjects[object->GetGuid()] = object;

		object->destroy = [this](const GameObjectS& gameObjectS)
			{
				DestroyTemporaryObject(gameObjectS.GetGuid());
			};

		return object;
	}

	void WorldInstance::DestroyTemporaryObject(const uint64 guid)
	{
		const auto it = m_temporaryObjects.find(guid);
		if (it == m_temporaryObjects.end())
		{
			ELOG("Could not find temporary object with guid " << log_hex_digit(guid));
			return;
		}

		m_temporaryObjects.erase(it);
	}

	void WorldInstance::UpdateObject(GameObjectS& object) const
	{
		const std::vector objects{ &object };

		// Most changes of a player are its own business: money, quest progress, the bags. Leave out
		// everybody who may see none of them, unless there are new auras to tell about.
		const uint8 changedAudiences = object.GetChangedFieldAudiences();
		const bool haveAurasChanged = object.IsUnit() && object.AsUnit().HaveAurasChanged();
		const bool concernsEveryone = haveAurasChanged || changedAudiences == field_audience::None ||
			(changedAudiences & field_audience::Everyone) != 0;

		// Send updates to all subscribers in sight
		const TileIndex2D center = GetObjectTile(object, *m_visibilityGrid);
		ForEachSubscriberInSight(
			*m_visibilityGrid,
			center,
			[&objects, &object, concernsEveryone, changedAudiences](TileSubscriber& subscriber)
			{
				auto& character = subscriber.GetGameUnit();

				if (!concernsEveryone && (object.GetFieldAudience(character) & changedAudiences) == 0)
				{
					return;
				}

				if (object.IsUnit() &&
					(!object.AsUnit().CanBeSeenBy(character) || subscriber.IsObjectHiddenForClient(object.GetGuid())))
				{
					return; // Skip subscribers that cannot see this unit right now
				}

				// A client cannot apply a value update for an object it was never sent, or has had
				// destroyed, and drops the session over it. Its own unit is the one object a client
				// knows without a spawn.
				if (character.GetGuid() != object.GetGuid() && !subscriber.IsObjectKnown(object.GetGuid()))
				{
					return;
				}

				subscriber.NotifyObjectsUpdated(objects);
			});

		if (haveAurasChanged)
		{
			object.AsUnit().MarkAurasSent();
		}

		object.ClearFieldChanges();
	}

	void WorldInstance::OnObjectMoved(GameObjectS& object, const MovementInfo& oldMovementInfo) const
	{
		// Calculate old tile index
		TileIndex2D oldIndex;
		m_visibilityGrid->GetTilePosition(oldMovementInfo.position, oldIndex[0], oldIndex[1]);

		// Calculate new tile index
		const TileIndex2D newIndex = GetObjectTile(object, *m_visibilityGrid);

		// Check if tile changed
		if (oldIndex != newIndex)
		{
			// Get the tiles
			// GetTilePosition clamps, so both tiles exist; a null here means the grid and
			// GetTilePosition disagree about the grid size. ASSERT alone compiles away in release.
			VisibilityTile* oldTile = m_visibilityGrid->GetTile(oldIndex);
			VisibilityTile* newTile = m_visibilityGrid->GetTile(newIndex);
			ASSERT(oldTile && newTile);
			if (!oldTile || !newTile)
			{
				ELOG("OnObjectMoved: no visibility tile for object " << log_hex_digit(object.GetGuid()) << ", skipping tile change");
				return;
			}

			// Remove the object. Not finding it where its previous position maps to means it moved
			// without the grid being told: wherever it really is, it would stay there as well as
			// in the new tile, be sent twice to players (the client crashes on a double spawn) and
			// outlive its own removal as a dangling pointer. Take it out of every tile instead.
			if (!oldTile->GetGameObjects().optionalRemove(&object))
			{
				ForgetObjectInAllTiles(object, oldIndex, "moved on");
			}

			const std::vector objects{ &object };

			// Send despawn packets to subscribers that previously knew about this object
			// but whose tile is no longer in sight of the new position.
			// Guard with IsObjectKnown to avoid sending destroy for objects that were
			// never spawned to the client (e.g. units that were invisible while in range).
			ForEachTileInSightWithout(
				*m_visibilityGrid,
				oldTile->GetPosition(),
				newTile->GetPosition(),
				[&object, &objects](VisibilityTile& tile)
				{
					const uint64 guid = object.GetGuid();

					for (auto* subscriber : tile.GetWatchers().getElements())
					{
						if (subscriber->GetGameUnit().GetGuid() == guid)
						{
							continue;
						}

						// Only despawn if the client was actually told about this object.
						if (!subscriber->IsObjectKnown(guid))
						{
							continue;
						}

						subscriber->NotifyObjectsDespawned(objects, game::despawn_reason::OutOfSight);
					}
				});

			// Notify watchers about the pending tile change
			object.tileChangePending(*oldTile, *newTile);

			// Send spawn packets to subscribers whose tile newly comes into sight.
			// Mirror the CanBeSeenBy guard from AddGameObject so invisible units are
			// never sent as creation packets here either.
			ForEachTileInSightWithout(
				*m_visibilityGrid,
				newTile->GetPosition(),
				oldTile->GetPosition(),
				[&object, &objects](VisibilityTile& tile)
				{
					for (auto* subscriber : tile.GetWatchers().getElements())
					{
						if (subscriber->GetGameUnit().GetGuid() == object.GetGuid())
						{
							continue;
						}

						if (object.IsUnit() && !object.AsUnit().CanBeSeenBy(subscriber->GetGameUnit()))
						{
							continue;
						}

						// Only spawn if the client does not already know about this object.
						// This guards against the case where the unit was spawned via
						// SpawnTileObjects (player logged in / moved tiles) and then the
						// creature moves to a tile that ForEachTileInSightWithout considers
						// "new" without having first sent a despawn.
						if (subscriber->IsObjectKnown(object.GetGuid()))
						{
							continue;
						}

						subscriber->NotifyObjectsSpawned(objects, game::spawn_reason::CameIntoSight);
					}
				});

			// Add the object
			newTile->GetGameObjects().add(&object);
		}
	}

	void WorldInstance::SetEncounterState(uint32 slotId, uint32 state)
	{
		const auto it = m_encounterStates.find(slotId);
		const bool changed = (it == m_encounterStates.end()) || (it->second != state);

		m_encounterStates[slotId] = state;

		if (changed)
		{
			// Notify instance triggers that listen for encounter state changes.
			FireInstanceTriggerEvent(trigger_event::OnEncounterStateChanged, nullptr, { slotId, state });
		}
	}

	int64 WorldInstance::GetInstanceVariable(uint32 key) const
	{
		const auto it = m_instanceVariables.find(key);
		return (it != m_instanceVariables.end()) ? it->second : 0;
	}

	void WorldInstance::SetInstanceVariable(uint32 key, int64 value)
	{
		m_instanceVariables[key] = value;
	}

	uint32 WorldInstance::GetEncounterState(uint32 slotId) const
	{
		const auto it = m_encounterStates.find(slotId);
		return (it != m_encounterStates.end()) ? it->second : encounter_state::NotStarted;
	}

	void WorldInstance::FireInstanceTriggerEvent(trigger_event::Type eventType, GameUnitS* triggeringUnit)
	{
		FireInstanceTriggerEvent(eventType, triggeringUnit, {});
	}

	void WorldInstance::FireInstanceTriggerEvent(trigger_event::Type eventType, GameUnitS* triggeringUnit, const std::vector<uint32>& eventData)
	{
		if (!m_mapEntry)
		{
			return;
		}

		// The map names its triggers by id, so the un-indexed form cost a getById map lookup per
		// trigger per raise plus a walk of that trigger's events, for every event -- including the
		// ones nothing listens for. m_instanceTriggers resolves the ids once at construction and
		// buckets them by event, making this an array index.
		const auto& candidates = m_instanceTriggers.Get(eventType);
		for (const auto* triggerEntry : candidates)
		{
			for (const auto& triggerEvent : triggerEntry->newevents())
			{
				if (triggerEvent.type() != eventType)
				{
					continue;
				}

				// For events with filter data (e.g. OnEncounterStateChanged), only fire when the
				// event's configured data matches the supplied data.
				if (!proto::TriggerEventDataMatches(triggerEvent, eventData))
				{
					continue;
				}

				TriggerContext ctx(nullptr, triggeringUnit, this);
				m_triggerHandler.ExecuteTrigger(*triggerEntry, ctx);
				break;
			}
		}
	}

	void WorldInstance::StartInstanceTimers()
	{
		StopInstanceTimers();

		if (!m_mapEntry)
		{
			return;
		}

		for (const uint32 triggerId : m_mapEntry->instance_triggers())
		{
			const auto* triggerEntry = m_project.triggers.getById(triggerId);
			if (!triggerEntry)
			{
				continue;
			}

			bool hasTimerEvent = false;
			for (const auto& triggerEvent : triggerEntry->newevents())
			{
				if (triggerEvent.type() == trigger_event::OnTimer)
				{
					hasTimerEvent = true;
					break;
				}
			}

			if (!hasTimerEvent)
			{
				continue;
			}

			auto countdown = std::make_unique<Countdown>(m_universe.GetTimers());
			Countdown* countdownPtr = countdown.get();
			const proto::TriggerEntry* entryPtr = triggerEntry;

			countdown->ended.connect([this, countdownPtr, entryPtr]()
				{
					TriggerContext ctx(nullptr, nullptr, this);
					m_triggerHandler.ExecuteTrigger(*entryPtr, ctx);

					// Reschedule for the next interval.
					ScheduleInstanceTimer(*countdownPtr, *entryPtr);
				});

			ScheduleInstanceTimer(*countdownPtr, *triggerEntry);
			m_instanceTimers.push_back(std::move(countdown));
		}
	}

	void WorldInstance::StopInstanceTimers()
	{
		m_instanceTimers.clear();
	}

	void WorldInstance::ScheduleInstanceTimer(Countdown& countdown, const proto::TriggerEntry& entry)
	{
		uint32 minInterval = 0;
		uint32 maxInterval = 0;
		for (const auto& triggerEvent : entry.newevents())
		{
			if (triggerEvent.type() == trigger_event::OnTimer)
			{
				minInterval = triggerEvent.data_size() > 0 ? triggerEvent.data(0) : 0;
				maxInterval = triggerEvent.data_size() > 1 ? triggerEvent.data(1) : 0;
				break;
			}
		}

		if (minInterval == 0)
		{
			WLOG("Instance OnTimer trigger " << entry.id() << " has no/zero interval and will not fire");
			return;
		}

		uint32 interval = minInterval;
		if (maxInterval > minInterval)
		{
			std::uniform_int_distribution<uint32> dist(minInterval, maxInterval);
			interval = dist(randomGenerator);
		}

		countdown.SetEnd(GetAsyncTimeMs() + interval);
	}
}
