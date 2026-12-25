// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include <bitset>
#include <array>
#include <vector>
#include <memory>
#include <variant>

#include "game_server/world/each_tile_in_sight.h"
#include "game_server/loot_instance.h"
#include "game/field_map.h"
#include "game/field_visibility.h"
#include "base/typedefs.h"
#include "base/signal.h"

#include "math/vector3.h"
#include "math/angle.h"
#include "math/degree.h"
#include "math/math_utils.h"

#include "binary_io/reader.h"
#include "binary_io/writer.h"

#include "game/guid_utils.h"
#include "game/movement_info.h"
#include "game/object_type_id.h"
#include "game_server/world/world_instance.h"
#include "shared/proto_data/variables.pb.h"

namespace mmo
{
	class GamePlayerS;

	struct VariableInstance
	{
		proto::VariableEntry::DataCase dataCase;
		std::variant<String, int64, float> value;
	};

	enum class ObjectUpdateType
	{
		CreateObject,
		CreatePlayer,
	};

	/// Defines object field visibility modifiers.
	enum class FieldVisibilityModifier : uint8
	{
		/// The field is ownly visible to the owning client.
		Private,
		/// The field is visible for everyone.
		Public,
	};
	
	typedef FieldMap<uint32> ObjectFieldMap;
	
	class VisibilityTile;

	/// This is the base class of server side object, spawned on the world server.
	class GameObjectS : public std::enable_shared_from_this<GameObjectS>, public NonCopyable
	{

	public:
		signal<void(WorldInstance&)> spawned;
		signal<void(GameObjectS&)> despawned;
		/// Fired when the object should be destroyed. The object should be destroyed after this call.
		std::function<void(GameObjectS&)> destroy;
		signal<void(VisibilityTile&, VisibilityTile&)> tileChangePending;

	public:
		explicit GameObjectS(const proto::Project& project);
		virtual ~GameObjectS();

	public:
		virtual ObjectTypeId GetTypeId() const;

		virtual void Initialize();

		void Despawn();

		bool IsUnit() const { return GetTypeId() == ObjectTypeId::Unit || IsPlayer(); }

		bool IsPlayer() const { return GetTypeId() == ObjectTypeId::Player; }

		GamePlayerS& AsPlayer() const;

		GameUnitS& AsUnit() const;

		GamePlayerS& AsPlayer();

		GameUnitS& AsUnit();

		GameWorldObjectS& AsObject();

		bool IsItem() const { return GetTypeId() == ObjectTypeId::Item || IsContainer(); }

		bool IsContainer() const { return GetTypeId() == ObjectTypeId::Container; }

		bool IsCorpse() const { return GetTypeId() == ObjectTypeId::Corpse; }

		bool IsWorldObject() const { return GetTypeId() == ObjectTypeId::Object; }

		virtual bool IsInteractable(const GameUnitS& interactor) const { return false; };

		virtual void OnDespawn();

		template<class T>
		void Set(ObjectFieldMap::FieldIndexType index, T value, bool notify = true)
		{
			const bool updated = m_fields.SetFieldValue(index, value);

			if (m_worldInstance && notify && updated)
			{
				m_worldInstance->AddObjectUpdate(*this);
			}
		}

		template<class T>
		T Get(ObjectFieldMap::FieldIndexType index) const
		{
			return m_fields.GetFieldValue<T>(index);
		}

		template<class T>
		void AddFlag(ObjectFieldMap::FieldIndexType index, T flag)
		{
			const T flags = Get<T>(index);
			Set<T>(index, flags | flag);
		}

		template<class T>
		void RemoveFlag(ObjectFieldMap::FieldIndexType index, T flag)
		{
			const T flags = Get<T>(index);
			Set<T>(index, flags & ~flag);
		}

		void Invalidate(ObjectFieldMap::FieldIndexType index)
		{
			m_fields.MarkAsChanged(index);
		}

		template<class OnSubscriber>
		void ForEachSubscriberInSight(OnSubscriber callback)
		{
			if (!m_worldInstance)
			{
				return;
			}

			TileIndex2D tileIndex;
			// The tile the grid files this object under (see GetTileIndex), so the receivers are
			// the watchers that were sent the object.
			m_worldInstance->GetGrid().GetTilePosition(m_movementInfo.position, tileIndex[0], tileIndex[1]);

			::mmo::ForEachSubscriberInSight(m_worldInstance->GetGrid(), tileIndex, callback);
		}

		const proto::Project& GetProject() const { return m_project; }

	protected:
		virtual void PrepareFieldMap()
		{
			m_fields.Initialize(object_fields::ObjectFieldCount);
		}

		/// Gets the audience of each field by index, or nullptr if everybody who is sent this object
		///	may see all of its fields.
		[[nodiscard]] virtual const uint8* GetFieldAudiences() const { return nullptr; }

	public:
		/// Gets the objects globally unique identifier value.
		uint64 GetGuid() const { return m_fields.GetFieldValue<uint64>(object_fields::Guid); }

		/// Gets the position of this object.
		virtual const Vector3& GetPosition() const { return m_movementInfo.position; }

		/// Gets the facing of this object.
		const Radian& GetFacing() const { return m_movementInfo.facing; }

		void SetFacing(const Radian& facing)
		{
			m_movementInfo.facing = facing;
			m_movementInfo.timestamp = GetAsyncTimeMs();
		}

		uint32 GetMapId() const;

		virtual const String& GetName() const = 0;

		virtual void Relocate(const Vector3& position, const Radian& facing)
		{
			const MovementInfo oldInfo = m_movementInfo;

			m_movementInfo.position = position;
			m_movementInfo.facing = facing;
			m_movementInfo.timestamp = GetAsyncTimeMs();

			if (m_worldInstance)
			{
				m_worldInstance->NotifyObjectMoved(*this, oldInfo, m_movementInfo);
			}
		}

		bool GetTileIndex(TileIndex2D& out_index) const
		{
			// This object has to be in a world instance
			if (!m_worldInstance)
			{
				return false;
			}

			// Try to resolve the objects position
			return m_worldInstance->GetGrid().GetTilePosition(m_movementInfo.position, out_index[0], out_index[1]);
		}

		Radian GetAngle(const GameObjectS& other) const
		{
			return GetAngle(other.GetPosition().x, other.GetPosition().z);
		}

		Radian GetAngle(const float x, const float z) const
		{
			const auto& position = GetPosition();

			return NormalizeFacingPositive(DirectionToFacing(x - position.x, z - position.z));
		}

		/// Returns true if this object acts as a quest giver and provides the given quest.
		virtual bool ProvidesQuest(uint32 questId) const
		{
			// By default, objects do not provide quests
			return false;
		}

		/// Returns true if this object acts as a quest giver and ends the given quest.
		virtual bool EndsQuest(uint32 questId) const
		{
			// By default, objects do not provide quests
			return false;
		}

		/// @brief Gets the movement info.
		[[nodiscard]] MovementInfo GetMovementInfo() { return m_movementInfo; }

		/// @brief Gets the movement info (const overload for read-only access, e.g. AI prediction).
		[[nodiscard]] const MovementInfo& GetMovementInfo() const { return m_movementInfo; }

		Vector3 GetPredictedPosition();

		virtual void ApplyMovementInfo(const MovementInfo& info);

		/// Writes what a client needs to create this object, or to apply the changes to it.
		/// @param writer The writer to use.
		/// @param filter Decides which fields the client is sent, see GetFieldFilter. A creation block
		///	carries 0 for the others, an update block leaves them out.
		/// @param creation True for a creation block, false for an update block.
		/// @param spawned Whether the object was just added to the world (creation blocks only).
		virtual void WriteObjectUpdateBlock(io::Writer &writer, const FieldFilter& filter, bool creation = true, bool spawned = false) const;

		bool HasFieldChanges() const;

		/// Gets the audiences a viewer belongs to with regard to this object, as field_audience::Type
		///	bits. Items and world objects have no private fields: who receives them at all is decided
		///	elsewhere.
		/// @param viewer The unit of the player who sees this object.
		[[nodiscard]] virtual uint8 GetFieldAudience(const GameUnitS& viewer) const { return field_audience::All; }

		/// Gets the filter for the fields of this object a viewer is sent.
		/// @param audience The audiences the viewer belongs to now, see GetFieldAudience.
		/// @param previousAudience The audiences it belonged to when it was last sent this object. A
		///	field it could not see back then is sent to it even if it has not changed since.
		[[nodiscard]] FieldFilter GetFieldFilter(const uint8 audience, const uint8 previousAudience) const
		{
			return { GetFieldAudiences(), audience, previousAudience };
		}

		/// Checks whether an update block written with the given filter would contain any field.
		[[nodiscard]] bool HasFieldUpdateFor(const FieldFilter& filter) const;

		/// Gets the audiences which may see at least one of the changed fields, None without changes.
		[[nodiscard]] uint8 GetChangedFieldAudiences() const;

		/// Whether a specific field has changed since the last update.
		[[nodiscard]] bool IsFieldChanged(const ObjectFieldMap::FieldIndexType index) const { return m_fields.IsFieldMarkedAsChanged(index); }

		void ClearFieldChanges();

		float GetSquaredDistanceTo(const Vector3& position, bool withHeight) const;

		Vector3 GetForwardVector() const;

		bool IsInArc(const GameObjectS& other, const Radian& arc) const;

		bool IsInArc(const Vector3& position, const Radian& arc) const;

		bool IsFacingTowards(const GameObjectS& other) const;

		bool IsFacingAwayFrom(const GameObjectS& other) const;

		bool IsFacingTowards(const Vector3& position) const;

		bool IsFacingAwayFrom(const Vector3& position) const;

		/// Gets the world instance of this object. May be nullptr, if the object is
		/// not in any world.
		WorldInstance* GetWorldInstance()
		{
			return m_worldInstance;
		}

		/// Sets the world instance of this object. nullptr is valid here, if the object
		/// is not in any world.
		void SetWorldInstance(WorldInstance* instance);

		virtual bool HasMovementInfo() const { return false; }

		void NotifyTriggerRunning(const uint32 triggerId) { m_runningTriggers.insert(triggerId); }

		void NotifyTriggerEnded(const uint32 triggerId) { m_runningTriggers.erase(triggerId); }

		bool IsTriggerRunning(const uint32 triggerId) const { return m_runningTriggers.contains(triggerId); }

		const std::shared_ptr<LootInstance>& GetLoot() const { return m_loot; }

	public:

		/// Adds a new variable to the list of variables of this object.
		/// @param entry Entry id of the variable.
		void AddVariable(uint32 entry);

		/// Determines if this object has an instance of the specified variable id.
		/// @param entry Entry id of the variable.
		/// @returns True, if this object owns an instance of this variable, false otherwise.
		const bool HasVariable(uint32 entry) const;

		/// Sets the value of a specific variable.
		/// @param entry Entry id of the variable.
		/// @param value Value to set.
		/// @returns false if the object does not own an instance of the variable or the type is not supported.
		template<typename T>
		bool SetVariable(uint32 entry, const T& value)
		{
			auto it = m_variables.find(entry);
			if (it == m_variables.end())
				return false;

			try
			{
				it->second.value = value;
				return true;
			}
			catch (...)
			{
				return false;
			}
		}

		/// Gets the value of a specific variable instance of this object.
		/// @param entry Entry id of the variable.
		/// @param out_value Reference of an object where the value will be copied to.
		/// @returns false if this object does not own an instance of the variable.
		template<typename T>
		bool GetVariable(uint32 entry, T& out_value)
		{
			auto it = m_variables.find(entry);
			if (it == m_variables.end())
				return false;

			try
			{
				out_value = std::get<T>(it->second.value);
				return true;
			}
			catch (...)
			{
				return false;
			}
		}

		/// Removes an instance of a variable from this object.
		/// @param entry Entry id of the variable.
		void RemoveVariable(uint32 entry);

	protected:
		const proto::Project& m_project;
		ObjectFieldMap m_fields;
		MovementInfo m_movementInfo;
		WorldInstance* m_worldInstance { nullptr };
		std::map<uint32, VariableInstance> m_variables;
		std::set<uint32> m_runningTriggers;
		std::shared_ptr<LootInstance> m_loot;

	private:
		/// Whether an update block written with the given filter contains a field.
		[[nodiscard]] bool IsFieldInUpdate(const FieldFilter& filter, size_t index) const;

		friend io::Writer& operator << (io::Writer& w, GameObjectS const& object);
		friend io::Reader& operator >> (io::Reader& r, GameObjectS& object);
	};

	io::Writer& operator << (io::Writer& w, GameObjectS const& object);
	io::Reader& operator >> (io::Reader& r, GameObjectS& object);


}
