// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include <map>
#include <unordered_set>
#include <unordered_map>
#include <vector>
#include <memory>

#include "creature_spawner.h"
#include "player_density_grid.h"
#include "unit_finder.h"
#include "game/game.h"
#include "game/game_time_component.h"
#include "game/hour_chime.h"
#include "visibility_grid.h"
#include "world_object_spawner.h"
#include "spell_zone_set.h"
#include "hazard_field.h"
#include "base/id_generator.h"
#include "base/countdown.h"
#include "math/matrix4.h"
#include "math/aabb.h"
#include "shared/proto_data/maps.pb.h"
#include "shared/proto_data/trigger_helper.h"
#include "shared/proto_data/trigger_event_index.h"
#include "shared/proto_data/trigger_event_filter.h"

#include "game/movement_ability.h"
#include "game/traversal.h"
#include "game_server/deep_water_nav_filter.h"
#include "nav_mesh/map.h"
#include "nav_mesh/door_volume.h"
#include "nav_mesh/instance_query_filter.h"

namespace mmo
{
	class ConditionMgr;
	class ITriggerHandler;
	class LuaScriptMgr;

	namespace proto
	{
		class TriggerEntry;
	}
}

namespace mmo
{
	class MapData
	{
	public:
		virtual ~MapData() = default;

		/// @brief Height above a unit's position at which line of sight is tested. 1.8 m is used for
		///        all unit types as a static approximation of eye level.
		static constexpr float LineOfSightEyeHeight = 1.8f;

		/// @brief Checks whether posA can see posB without obstruction.
		virtual bool IsInLineOfSight(const Vector3& posA, const Vector3& posB) = 0;

		/// @brief Like IsInLineOfSight but also reports the hit position when blocked.
		/// @param posA Source position.
		/// @param posB Destination position.
		/// @param hitPoint Set to the obstruction point when returning false, or to posB when returning true.
		///        Reported at the height of posA/posB, i.e. LineOfSightEyeHeight below the tested ray.
		/// @return true when the ray reaches posB unobstructed.
		virtual bool IsInLineOfSightEx(const Vector3& posA, const Vector3& posB, Vector3& hitPoint) = 0;

		/// @brief Finds a path between two world positions.
		/// @param movementAbilities movement_ability flags of the moving unit. Water deep enough
		///        to swim in is carved out of the navigation mesh for a unit which can not swim,
		///        so its path is routed around the water body like around a wall.
		virtual bool CalculatePath(const Vector3& start, const Vector3& destination, std::vector<Vector3>& out_path, MovementAbilityFlags movementAbilities = movement_ability::Default) const = 0;

		/// @brief Picks a random reachable point around a center position.
		/// @param movementAbilities movement_ability flags of the unit the point is for, see
		///        CalculatePath.
		virtual bool FindRandomPointAroundCircle(const Vector3& centerPosition, float radius, Vector3& randomPoint, MovementAbilityFlags movementAbilities = movement_ability::Default) const = 0;

		/// @brief Gets the water surface height at the given world position, if water is present.
		/// @param pos World position to query (only X/Z are used).
		/// @param outSurfaceY Receives the water surface height (Y) when water is present.
		/// @return True when there is water at the position, false otherwise.
		virtual bool GetWaterSurface(const Vector3& pos, float& outSurfaceY) const = 0;

		/// @brief Returns true if server-side water data is loaded for this map. When false, swim
		/// validation is skipped (the server trusts the client) rather than rejecting all swimming.
		virtual bool IsWaterDataAvailable() const = 0;

		/// @brief Registers dynamic (toggleable) collision geometry, e.g. a door mesh.
		/// @param meshPath Path of the mesh asset whose COLL chunk provides the collision tree.
		/// @param transform The local → world transform of the instance.
		/// @param enabled Whether the instance initially blocks line of sight.
		/// @return Opaque handle for later removal/toggling, or 0 when dynamic collision is
		/// unsupported by this map data or the mesh has no collision tree.
		virtual uint64 AddDynamicCollision(const String& meshPath, const Matrix4& transform, bool enabled) { return 0; }

		/// @brief Removes dynamic collision geometry. Handle 0 and unknown handles are a safe no-op.
		virtual void RemoveDynamicCollision(uint64 handle) {}

		/// @brief Enables or disables dynamic collision geometry. Handle 0 and unknown handles are a safe no-op.
		virtual void SetDynamicCollisionEnabled(uint64 handle, bool enabled) {}

		/// @brief Blocks pathfinding through a door's baked nav polys while the obstacle is blocking.
		/// @param volume The door footprint (nav::ComputeDoorVolume), matching what the nav builder baked.
		/// @param blocking Whether the obstacle initially blocks (door closed).
		/// @return Handle for toggling/removal, or 0 when the map has no door polys inside the volume.
		virtual uint64 AddNavObstacle(const nav::DoorVolume& volume, bool blocking) { return 0; }

		/// @brief Makes a nav obstacle block or let paths pass. Handle 0 and unknown handles are a safe no-op.
		virtual void SetNavObstacleBlocking(uint64 handle, bool blocking) {}

		/// @brief Removes a nav obstacle, unblocking its polys. Handle 0 and unknown handles are a safe no-op.
		virtual void RemoveNavObstacle(uint64 handle) {}

		/// @brief Whether walkable nav polys (default filter) lie inside a door volume. Used when
		/// AddNavObstacle found no door polys: walkable polys there mean the nav mesh predates the
		/// door, no polys mean there is nothing a creature could path through anyway.
		/// @return False when unsupported.
		virtual bool HasWalkableNavPolysIn(const nav::DoorVolume& volume) const { return false; }

		/// @brief Records that a door entry was reported for having no door polys, once per map.
		/// @return True the first time an entry is reported on this map (shared by all its instances).
		virtual bool MarkDoorWithoutNavPolysReported(uint32 entry) { return true; }

		/// @brief Gets the mesh-space collision bounds of dynamic collision geometry.
		/// @return False when unsupported or for unknown handles.
		virtual bool GetDynamicCollisionLocalBounds(uint64 handle, AABB& out) const { return false; }

		/// @brief Called once per world tick on the world thread, for map data that finishes
		/// loading in the background.
		virtual void Update() {}
	};

	class SimpleMapData final : public MapData
	{
	public:
		~SimpleMapData() override = default;

		bool IsInLineOfSight(const Vector3& posA, const Vector3& posB) override;

		bool IsInLineOfSightEx(const Vector3& posA, const Vector3& posB, Vector3& hitPoint) override
		{
			hitPoint = posB;
			return true;
		}

		bool CalculatePath(const Vector3& start, const Vector3& destination, std::vector<Vector3>& out_path, MovementAbilityFlags /*movementAbilities*/ = movement_ability::Default) const override
		{
			out_path.push_back(start);
			out_path.push_back(destination);
			return true;
		}

		bool FindRandomPointAroundCircle(const Vector3& centerPosition, float radius, Vector3& randomPoint, MovementAbilityFlags /*movementAbilities*/ = movement_ability::Default) const override
		{
			const float x = fmod(rand(), (radius * 2)) - radius;
			const float z = fmod(rand(), (radius * 2)) - radius;

			randomPoint = centerPosition + Vector3(x, 0.0f, z);

			return true;
		}

		bool GetWaterSurface(const Vector3& /*pos*/, float& /*outSurfaceY*/) const override
		{
			return false;
		}

		bool IsWaterDataAvailable() const override
		{
			return false;
		}
	};

	class ServerCollisionMap;
	class MapStaticData;

	class NavMapData final : public MapData
	{
	public:
		/// @param staticData The map's shared static data (nav mesh, static collision, water).
		explicit NavMapData(std::shared_ptr<MapStaticData> staticData);
		~NavMapData() override;

		bool IsInLineOfSight(const Vector3& posA, const Vector3& posB) override;

		bool IsInLineOfSightEx(const Vector3& posA, const Vector3& posB, Vector3& hitPoint) override;

		bool CalculatePath(const Vector3& start, const Vector3& destination, std::vector<Vector3>& out_path, MovementAbilityFlags movementAbilities = movement_ability::Default) const override;

		bool FindRandomPointAroundCircle(const Vector3& centerPosition, float radius, Vector3& randomPoint, MovementAbilityFlags movementAbilities = movement_ability::Default) const override;

		bool GetWaterSurface(const Vector3& pos, float& outSurfaceY) const override;

		bool IsWaterDataAvailable() const override;

		uint64 AddDynamicCollision(const String& meshPath, const Matrix4& transform, bool enabled) override;

		void RemoveDynamicCollision(uint64 handle) override;

		void SetDynamicCollisionEnabled(uint64 handle, bool enabled) override;

		uint64 AddNavObstacle(const nav::DoorVolume& volume, bool blocking) override;

		void SetNavObstacleBlocking(uint64 handle, bool blocking) override;

		void RemoveNavObstacle(uint64 handle) override;

		bool HasWalkableNavPolysIn(const nav::DoorVolume& volume) const override;

		bool MarkDoorWithoutNavPolysReported(uint32 entry) override;

		bool GetDynamicCollisionLocalBounds(uint64 handle, AABB& out) const override;

		/// @brief The map's shared static data.
		[[nodiscard]] const MapStaticData& GetStaticData() const { return *m_staticData; }

	private:
		/// @brief Makes sure the nav mesh has every page overlapping the XZ rectangle spanned by
		/// a and b, grown by margin. No-op once streaming has completed.
		void EnsureNavLoaded(const Vector3& a, const Vector3& b, float margin) const;

		/// @brief The query filter to path a unit with the given movement abilities with: deep
		/// water is carved out of the mesh for a unit which is not able to swim.
		[[nodiscard]] const dtQueryFilter& GetQueryFilter(MovementAbilityFlags movementAbilities) const;

		/// @brief Vertical half-extent for the nav mesh search under the endpoints of a path.
		/// @details A swimming unit floats in the water surface band, which lies far above the
		/// nav mesh baked on the bottom of the water body.
		[[nodiscard]] float GetSearchExtentY(const Vector3& start, const Vector3& destination) const;

	private:
		/// Shared by every instance of the map. Streaming is driven by MapStaticDataRegistry.
		std::shared_ptr<MapStaticData> m_staticData;
		/// This instance's LOS view: the shared static geometry plus this instance's doors.
		std::unique_ptr<ServerCollisionMap> m_collisionMap;
		/// This instance's door state on the shared nav mesh.
		nav::InstanceQueryFilter m_queryFilter;
		/// m_queryFilter with deep water carved out, for units which are not able to swim.
		DeepWaterQueryFilter m_landQueryFilter;

		struct NavObstacle
		{
			std::vector<dtPolyRef> polys;
			bool blocking = false;
		};

		/// This instance's door obstacles, by handle. Poly refs stay valid for the lifetime of the
		/// MapStaticData: pages are never unloaded from a shared map.
		std::unordered_map<uint64, NavObstacle> m_navObstacles;
		uint64 m_nextNavObstacle = 1;
	};

	class Universe;

	namespace proto
	{
		class Project;
		class MapEntry;
	}

	class MovementInfo;
	class GameObjectS;
	class WorldInstanceManager;
	class RegularUpdate;
	class VisibilityGrid;
	
	/// Represents a single world instance at the world server.
	class WorldInstance
	{
	public:
		explicit WorldInstance(WorldInstanceManager& manager, Universe& universe, IdGenerator<uint64>& objectIdGenerator, const proto::Project& project, MapId mapId, std::unique_ptr<VisibilityGrid> visibilityGrid, std::unique_ptr<UnitFinder> unitFinder, ITriggerHandler& triggerHandler, const ConditionMgr& conditionMgr, InstanceId id = {});
	
	public:
		
		/// Called to update the world instance once every tick.
		void Update(const RegularUpdate& update);
		
		/// Gets the id of this world instance.
		[[nodiscard]] InstanceId GetId() const { return m_id; }
		
		/// Gets the map id of this world instance.
		[[nodiscard]] MapId GetMapId() const { return m_mapId; }

		/// Gets the updraft volumes of this map (area triggers with an updraft strength), which lift
		/// gliders. Built once with the instance.
		[[nodiscard]] const std::vector<UpdraftVolume>& GetUpdrafts() const { return m_updrafts; }

		/// Gets the hazards of this map (area triggers with a hazard spell), such as burning campfires.
		[[nodiscard]] const HazardField& GetHazards() const { return m_hazards; }

		Universe& GetUniverse() const { return m_universe; }

		WorldInstanceManager& GetManager() const { return m_manager; }

		/// Adds a game object to this world instance.
		void AddGameObject(GameObjectS &added);

		/// Removes a specific game object from this world.
		void RemoveGameObject(GameObjectS &remove);

		// Not thread safe
		void AddObjectUpdate(GameObjectS& object);
		
		// Not thread safe
		void RemoveObjectUpdate(GameObjectS& object);

		/// @brief Whether an object is queued for an update, for inspection.
		/// @details The object is only compared by address, so it may already have left this world.
		[[nodiscard]] bool IsObjectUpdateQueued(const GameObjectS& object) const;

		void FlushObjectUpdate(uint64 guid);

		UnitFinder& GetUnitFinder() { return *m_unitFinder; }

		/// Keeps track of units entering or leaving stealth so their per-observer
		/// visibility can be re-evaluated periodically in Update.
		void NotifyStealthStateChanged(GameUnitS& unit, bool stealthed);

		GameObjectS* FindObjectByGuid(uint64 guid);

		///
		CreatureSpawner* FindCreatureSpawner(const String& name);

		/// @brief Finds a world object spawner by its name.
		/// @param name The name to search for.
		/// @return Pointer to the spawner, or nullptr if not found.
		WorldObjectSpawner* FindObjectSpawner(const String& name);

		/// @brief Returns the Lua script manager, if set.
		/// @return Pointer to the script manager, or nullptr if not set.
		LuaScriptMgr* GetScriptMgr() const { return m_scriptMgr; }

		/// @brief Sets the Lua script manager for this world instance.
		/// @param scriptMgr Pointer to the script manager.
		void SetScriptMgr(LuaScriptMgr* scriptMgr) { m_scriptMgr = scriptMgr; }

		/// The time of the instance is up and its players are about to be moved: decides all loot
		/// rolls. Those that start later end at once.
		void End();

		/// Takes End back: the players stay after all.
		void Resume();

		/// Whether nobody may begin anything here that takes time.
		[[nodiscard]] bool HasEnded() const { return m_hasEnded; }

		template<class T>
		T* FindByGuid(uint64 guid)
		{
			return dynamic_cast<T*>(FindObjectByGuid(guid));
		}

		VisibilityGrid& GetGrid() const;

		/// Tests whether a position can be held by this world: finite, and inside both the
		/// visibility grid and the unit finder grid. Every position that comes from a client must
		/// pass this before it is applied - the grids index directly by position.
		/// @param position The world position to test.
		/// @return true if the position is valid in this world.
		[[nodiscard]] bool IsValidPosition(const Vector3& position) const;

		void NotifyObjectMoved(GameObjectS& object, const MovementInfo& previousMovementInfo, const MovementInfo& newMovementInfo) const;

		/// Creates a creature in this world. It is not spawned yet: AddGameObject spawns it.
		/// @param guid The creature's guid, or 0 to generate a new creature guid. Persistent pets
		///	       pass their stable pet guid here.
		std::shared_ptr<GameCreatureS> CreateCreature(const proto::UnitEntry& entry, const Vector3& position, float o, float randomWalkRadius, uint64 guid = 0);

		std::shared_ptr<GameWorldObjectS> SpawnWorldObject(const proto::ObjectEntry& entry, const Vector3& position);

		MapData* GetMapData() const { return m_mapData.get(); }

		/// Creates a temporary creature that the world instance will also keep a strong reference to. The creature will not be spawned and thus
		///	needs to be spawned using the AddGameObject method.
		///	@param guid The creature's guid, or 0 to generate a new creature guid (see CreateCreature).
		std::shared_ptr<GameCreatureS> CreateTemporaryCreature(const proto::UnitEntry& entry, const Vector3& position, float o, float randomWalkRadius, uint64 guid = 0);

		/// Creates a spell zone on the ground and tells every client in sight of it. The zone
		/// casts its trigger spell on each enemy of the caster inside it every tickInterval
		/// milliseconds, and ends after duration milliseconds or when its caster leaves the world.
		/// A dead caster keeps its zones: they belong to the corpse until it despawns.
		/// @param caster Unit the zone belongs to; it casts the ticks.
		/// @param spellId Spell whose PersistentAreaAura effect created the zone.
		/// @param triggerSpellId Spell cast on enemies inside on each tick, 0 for none.
		/// @param position Centre of the zone.
		/// @param radius Radius of the zone.
		/// @param duration Lifetime in milliseconds.
		/// @param tickInterval Milliseconds between ticks; the first tick comes one interval after creation.
		/// @return The zone id.
		uint32 CreateSpellZone(const GameUnitS& caster, uint32 spellId, uint32 triggerSpellId, const Vector3& position, float radius, GameTime duration, GameTime tickInterval);

		/// The live spell zones, for inspection.
		const SpellZoneSet& GetSpellZones() const { return m_spellZones; }

		/// Removes the reference to a creature that was created using CreateTemporaryCreature. The creature needs to be despawned before this call.
		void DestroyTemporaryCreature(uint64 guid);

		/// Creates a temporary world object that the world instance will also keep a strong reference to. The object
		/// will not be spawned and thus needs to be spawned using the AddGameObject method.
		std::shared_ptr<GameWorldObjectS> CreateTemporaryObject(const proto::ObjectEntry& entry, const Vector3& position);

		/// Removes the reference to an object that was created using CreateTemporaryObject. The object needs to be despawned before this call.
		void DestroyTemporaryObject(uint64 guid);

		bool IsDungeon() const { return m_mapEntry->instancetype() == proto::MapEntry_MapInstanceType_DUNGEON; }

		bool IsRaid() const { return m_mapEntry->instancetype() == proto::MapEntry_MapInstanceType_RAID; }

		bool IsInstancedPvE() const { return IsDungeon() || IsRaid(); }

		bool IsPersistent() const { return m_mapEntry->instancetype() == proto::MapEntry_MapInstanceType_GLOBAL; }

		/// Iterates all game objects currently in this world instance.
		///	@param callback Callable receiving `GameObjectS&`; return false to stop early.
		template<typename Callback>
		void ForEachObject(Callback&& callback) const
		{
			for (const auto& [guid, obj] : m_objectsByGuid)
			{
				if (!callback(*obj))
				{
					break;
				}
			}
		}

		bool IsArena() const { return m_mapEntry->instancetype() == proto::MapEntry_MapInstanceType_ARENA; }

		bool IsBattleground() const { return m_mapEntry->instancetype() == proto::MapEntry_MapInstanceType_BATTLEGROUND; }

		bool IsPvP() const { return IsArena() || IsBattleground(); }

		IdGenerator<uint64>& GetItemIdGenerator() { return m_itemIdGenerator; }
		const ConditionMgr& GetConditionMgr() const { return m_conditionMgr; }

		/// @brief Gets the game time component.
		/// @return Reference to the game time component.
		GameTimeComponent& GetGameTime() { return m_gameTime; }

		/// @brief Gets the game time component.
		/// @return Constant reference to the game time component.
		const GameTimeComponent& GetGameTime() const { return m_gameTime; }

		/// @brief Checks for players in the world instance.
		/// @return True if there are players in the world instance, false otherwise.
		[[nodiscard]] bool HasPlayers() const;

		/// @brief Keeps the instance from being closed for a player who is on the way.
		/// @return The reservation, which ends when the last copy is released.
		[[nodiscard]] std::shared_ptr<void> Reserve() const { return m_reservation; }

		/// @brief Whether players are inside or on their way.
		[[nodiscard]] bool IsOccupied() const { return m_reservation.use_count() > 1 || HasPlayers(); }
	
		/// @brief Broadcasts the current game time to all players in the world.
		/// @param transitionMs How long clients should blend towards the broadcast time. 0 is a
		///        plain clock sync that never interrupts a blend already running on a client.
		void BroadcastGameTime(uint32 transitionMs = 0);

		/// @brief Changes the game time of day of this instance and tells every player in it.
		/// @param timeOfDay Time of day in milliseconds since midnight.
		/// @param transitionMs How long clients should blend towards the new time, 0 = instantly.
		void SetTimeOfDay(GameTime timeOfDay, uint32 transitionMs);

		/// @brief Raises OnHourOfDay once the authoritative time of day reaches a full hour.
		void CheckHourOfDay();

		/// Sets the state of a named encounter slot for this instance.
		void SetEncounterState(uint32 slotId, uint32 state);

		/// Gets the current state of a named encounter slot.
		uint32 GetEncounterState(uint32 slotId) const;

		/// Sets an instance-scoped variable (counter) for this world instance.
		/// @param key The variable key.
		/// @param value The new value.
		void SetInstanceVariable(uint32 key, int64 value);

		/// Gets the value of an instance-scoped variable, or 0 if it was never set.
		/// @param key The variable key.
		/// @return The variable value, or 0 if unset.
		int64 GetInstanceVariable(uint32 key) const;

		/// @brief Gets the number of players currently in this instance.
		uint32 GetPlayerCount() const { return m_playerCount; }

		/// @brief Counts the living players around a position to find out how crowded it is. Game
		///        masters observing invisibly do not count.
		///
		/// Cheap enough for every spawn point to ask: all queries share one snapshot of the player
		/// positions, which is up to two seconds old and only taken when somebody asks.
		/// @param position The center, usually a spawn point.
		/// @return The number of players within respawn_pace::PlayerRadius, at most
		///         respawn_pace::MaxCrowd. 0 if the whole instance has no crowd (respawn_pace::MinCrowd).
		uint32 CountPlayersNear(const Vector3& position);

		/// Raises an instance-owned (map-global) trigger event. Used for events that originate outside
		/// of the standard player enter/leave flow, such as a summoned creature death for an
		/// ownerless instance trigger.
		/// @param eventType The event type to raise.
		/// @param triggeringUnit The unit that raised the event, or nullptr.
		void RaiseInstanceTrigger(trigger_event::Type eventType, GameUnitS* triggeringUnit)
		{
			FireInstanceTriggerEvent(eventType, triggeringUnit);
		}

	protected:

		void UpdateObject(GameObjectS& object) const;

		void OnObjectMoved(GameObjectS& object, const MovementInfo& oldMovementInfo) const;

	private:
		void FireInstanceTriggerEvent(trigger_event::Type eventType, GameUnitS* triggeringUnit);

		/// Fires a specific instance trigger only if it listens for the given event (with optional data match).
		/// @param eventType The event type to match.
		/// @param triggeringUnit The unit that raised the event, or nullptr.
		/// @param eventData Optional data values to match against the event's data (e.g. encounter slot/state).
		void FireInstanceTriggerEvent(trigger_event::Type eventType, GameUnitS* triggeringUnit, const std::vector<uint32>& eventData);

		/// (Re)builds and starts the repeating OnTimer timers for instance-owned (map) triggers.
		void StartInstanceTimers();

		/// Stops and clears all instance-owned OnTimer timers.
		void StopInstanceTimers();

		/// (Re)schedules the next firing of an instance OnTimer timer based on its interval data.
		void ScheduleInstanceTimer(Countdown& countdown, const proto::TriggerEntry& entry);

		/// Registers a door's mesh as dynamic collision so closed doors block line of sight.
		/// The instance is toggled on state changes and removed again on despawn.
		void RegisterDoorCollision(GameWorldObjectS& object);

		/// Removes the dynamic collision registered for the given door, if any.
		void UnregisterDoorCollision(uint64 guid);

		/// Removes an object from every visibility tile still holding it. Used when an object is
		/// missing from the tile its position maps to - on removal, or when it moves on. Logs where
		/// it was found, since that means it moved without the grid being told.
		/// @param object The object.
		/// @param expectedTile The tile its position maps to.
		/// @param context What was being done to the object, for the log line ("removed", "moved").
		void ForgetObjectInAllTiles(GameObjectS& object, const TileIndex2D& expectedTile, const char* context) const;

	private:
		Universe& m_universe;
		IdGenerator<uint64>& m_objectIdGenerator;
		IdGenerator<uint64> m_itemIdGenerator;
		WorldInstanceManager& m_manager;
		InstanceId m_id;
		MapId m_mapId;
		std::unique_ptr<MapData> m_mapData{nullptr};
		const proto::Project& m_project;
		const proto::MapEntry* m_mapEntry{nullptr};

		/// The map's instance_triggers, resolved once and bucketed by event type so firing an
		/// instance trigger event is an array index rather than a lookup per trigger.
		proto::TriggerEventIndex m_instanceTriggers;

		/// Updraft volumes of the map, see GetUpdrafts.
		std::vector<UpdraftVolume> m_updrafts;

		volatile bool m_updating { false };
		std::unordered_set<GameObjectS*> m_objectUpdates;
		std::unordered_set<GameObjectS*> m_queuedObjectUpdates;
		/// Units currently in GroupStealth visibility whose per-observer visibility has to
		/// be re-evaluated periodically (observers and the stealthed unit move around).
		std::unordered_set<GameUnitS*> m_stealthedUnits;
		/// Timestamp of the next periodic stealth visibility refresh.
		GameTime m_nextStealthRefresh = 0;
		std::unique_ptr<VisibilityGrid> m_visibilityGrid;
		std::unique_ptr<UnitFinder> m_unitFinder;
		GameTimeComponent m_gameTime;
		
		/// Last time when game time update was broadcast to players
		GameTime m_lastTimeUpdateBroadcast { 0 };

		/// Decides when the time of day reaches a full hour, for the OnHourOfDay instance trigger.
		HourChime m_hourChime;

		std::map<uint64, std::shared_ptr<GameCreatureS>> m_temporaryCreatures;
		std::map<uint64, std::shared_ptr<GameWorldObjectS>> m_temporaryObjects;
		ITriggerHandler& m_triggerHandler;

		typedef std::unordered_map<uint64, GameObjectS*> GameObjectsByGuid;
		GameObjectsByGuid m_objectsByGuid;

		typedef std::vector<std::unique_ptr<CreatureSpawner>> CreatureSpawners;
		typedef std::vector<std::unique_ptr<WorldObjectSpawner>> ObjectSpawners;
		CreatureSpawners m_creatureSpawners;
		std::map<String, CreatureSpawner*> m_creatureSpawnsByName;
		ObjectSpawners m_objectSpawners;
		std::map<String, WorldObjectSpawner*> m_objectSpawnsByName;

		const ConditionMgr& m_conditionMgr;

		LuaScriptMgr* m_scriptMgr = nullptr;

		bool m_hasEnded = false;

		/// Per-instance encounter slot states. Key = slot id, value = encounter_state::Type value.
		std::unordered_map<uint32, uint32> m_encounterStates;

		/// Per-instance script variables/counters owned by the world instance. Key = variable key.
		std::unordered_map<uint32, int64> m_instanceVariables;

		/// Ticks, expires and prunes the spell zones. Runs after the object update pass.
		void UpdateSpellZones(GameTime now);

		/// Casts the spells of the hazards players are standing in. Runs after the object update pass.
		void UpdateHazards(GameTime now);

		/// Casts a zone's trigger spell on every enemy of its caster standing inside it.
		void TickSpellZone(const SpellZone& zone);

		/// Tells every client in sight of a zone that it ended.
		void BroadcastSpellZoneEnd(const SpellZone& zone, bool expired);

		/// Ground zones created by PersistentAreaAura spell effects.
		SpellZoneSet m_spellZones;

		/// Hazards of the map, see GetHazards.
		HazardField m_hazards;

		/// Time of the next check whether players stand in a hazard.
		GameTime m_nextHazardCheck { 0 };

		/// Active repeating OnTimer timers for instance-owned (map) triggers.
		std::vector<std::unique_ptr<Countdown>> m_instanceTimers;

		/// Players counted towards the instance (game-master observers are not), by guid. Removal
		/// uncounts exactly the players that were counted on entry.
		std::unordered_set<uint64> m_countedPlayers;
		/// Number of players currently in this instance (tracked for wipe detection).
		uint32 m_playerCount{ 0 };

		/// Shared with everyone who holds a reservation.
		std::shared_ptr<void> m_reservation { std::make_shared<uint8>() };

		/// Snapshot of the player positions, see CountPlayersNear.
		PlayerDensityGrid m_playerDensity{ respawn_pace::PlayerRadius };
		/// When m_playerDensity is too old to be used any more.
		GameTime m_playerDensityExpires{ 0 };

		/// Dynamic collision bookkeeping for spawned doors (key = object guid).
		struct DoorCollision
		{
			uint64 handle { 0 };
			/// Nav obstacle of the door's baked polys, 0 when the nav mesh has none for it.
			uint64 navObstacle { 0 };
			scoped_connection stateChanged;
		};
		std::unordered_map<uint64, DoorCollision> m_doorCollisions;
	};
}
