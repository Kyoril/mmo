// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "game_object_s.h"
#include "game_player_s.h"

#include "base/clock.h"
#include "binary_io/vector_sink.h"
#include "math/math_utils.h"

#include <cmath>

#include "game_world_object_s.h"
#include "proto_data/project.h"

namespace mmo
{
	GameObjectS::GameObjectS(const proto::Project& project)
		: m_project(project)
	{
	}

	GameObjectS::~GameObjectS() = default;

	ObjectTypeId GameObjectS::GetTypeId() const
	{
		return ObjectTypeId::Object;
	}

	void GameObjectS::Initialize()
	{
		PrepareFieldMap();
	}

	void GameObjectS::Despawn()
	{
		if (!m_worldInstance)
		{
			return;
		}

		m_worldInstance->RemoveGameObject(*this);
	}

	GamePlayerS& GameObjectS::AsPlayer() const
	{
		ASSERT(IsPlayer());
		return *static_cast<GamePlayerS*>(const_cast<GameObjectS*>(this));
	}

	GameUnitS& GameObjectS::AsUnit() const
	{
		ASSERT(IsUnit());
		return *static_cast<GameUnitS*>(const_cast<GameObjectS*>(this));
	}

	GamePlayerS& GameObjectS::AsPlayer()
	{
		ASSERT(IsPlayer());
		return *static_cast<GamePlayerS*>(this);
	}

	GameUnitS& GameObjectS::AsUnit()
	{
		ASSERT(IsUnit());
		return *static_cast<GameUnitS*>(this);
	}

	GameWorldObjectS& GameObjectS::AsObject()
	{
		ASSERT(IsWorldObject());
		return *static_cast<GameWorldObjectS*>(this);
	}

	void GameObjectS::OnDespawn()
	{
		ASSERT(m_worldInstance);

		SetWorldInstance(nullptr);
		despawned(*this);
	}

	uint32 GameObjectS::GetMapId() const
	{
		if (!m_worldInstance)
		{
			return 0;
		}

		return m_worldInstance->GetMapId();
	}

	Vector3 GameObjectS::GetPredictedPosition()
	{
		Vector3 position = m_movementInfo.position;

		// TODO: Predict position based on movement flags

		return position;
	}

	void GameObjectS::ApplyMovementInfo(const MovementInfo& info)
	{
		const MovementInfo previousMovement = m_movementInfo;
		m_movementInfo = info;

		if (m_worldInstance)
		{
			m_worldInstance->NotifyObjectMoved(*this, previousMovement, info);
		}
	}

	void GameObjectS::WriteObjectUpdateBlock(io::Writer& writer, const FieldFilter& filter, bool creation, bool spawned) const
	{
		writer
			<< io::write<uint8>(GetTypeId())
			<< io::write<uint8>(creation);

		if (!creation)
		{
			writer
				<< io::write_packed_guid(GetGuid());
		}

		uint32 flags = object_update_flags::None;
		if (HasMovementInfo() && creation)
		{
			flags |= object_update_flags::HasMovementInfo;
		}

		if (spawned && creation)
		{
			flags |= object_update_flags::Spawned;
		}

		writer << io::write<uint32>(flags);
		if (flags & object_update_flags::HasMovementInfo)
		{
			writer << m_movementInfo;
		}

		if (creation)
		{
			m_fields.SerializeComplete(writer, [&filter](const size_t i) { return filter.IsVisible(i); });
		}
		else
		{
			ASSERT(HasFieldUpdateFor(filter));
			m_fields.SerializeSelected(writer, [this, &filter](const size_t i) { return IsFieldInUpdate(filter, i); });
		}
	}

	bool GameObjectS::IsFieldInUpdate(const FieldFilter& filter, const size_t index) const
	{
		return filter.IsVisible(index) &&
			(m_fields.IsFieldMarkedAsChanged(static_cast<ObjectFieldMap::FieldIndexType>(index)) || filter.IsRevealed(index));
	}

	bool GameObjectS::HasFieldUpdateFor(const FieldFilter& filter) const
	{
		for (size_t i = 0; i < m_fields.GetFieldCount(); ++i)
		{
			if (IsFieldInUpdate(filter, i))
			{
				return true;
			}
		}

		return false;
	}

	uint8 GameObjectS::GetChangedFieldAudiences() const
	{
		const uint8* audiences = GetFieldAudiences();
		if (!audiences)
		{
			return m_fields.HasChanges() ? field_audience::All : field_audience::None;
		}

		uint8 result = field_audience::None;
		for (size_t i = 0; i < m_fields.GetFieldCount(); ++i)
		{
			if (m_fields.IsFieldMarkedAsChanged(static_cast<ObjectFieldMap::FieldIndexType>(i)))
			{
				result |= audiences[i];
			}
		}

		return result;
	}

	bool GameObjectS::HasFieldChanges() const
	{
		return m_fields.HasChanges();
	}

	void GameObjectS::ClearFieldChanges()
	{
		m_fields.MarkAsUnchanged();

		if (m_worldInstance)
		{
			m_worldInstance->RemoveObjectUpdate(*this);
		}
	}

	float GameObjectS::GetSquaredDistanceTo(const Vector3& position, bool withHeight) const
	{
		if (withHeight)
		{
			return position.GetSquaredDistanceTo(GetPosition());
		}

		Vector3 flatPosition = GetPosition();
		flatPosition.y = 0.0f;

		return flatPosition.GetSquaredDistanceTo(Vector3(position.x, 0.0f, position.z));
	}

	Vector3 GameObjectS::GetForwardVector() const
	{
		return FacingToDirection(GetFacing());
	}

	bool GameObjectS::IsInArc(const GameObjectS& other, const Radian& arc) const
	{
		return IsInArc(other.GetPosition(), arc);
	}

	bool GameObjectS::IsInArc(const Vector3& position, const Radian& arcRadian) const
	{
		const auto myPosition = GetPosition();

		// Get the direction between the current position and the target position
		const Vector3 direction = (position - myPosition).NormalizedCopy();
		const Vector3 forward = GetForwardVector();

		const float dotProduct = direction.Dot(forward);
		const float angle = acos(dotProduct);

		return angle <= (arcRadian.GetValueRadians() / 2);
	}

	bool GameObjectS::IsFacingTowards(const GameObjectS& other) const
	{
		if (&other == this)
		{
			return true;
		}

		return IsFacingTowards(other.GetPosition());
	}

	bool GameObjectS::IsFacingAwayFrom(const GameObjectS& other) const
	{
		if (&other == this)
		{
			return true;
		}

		return IsFacingAwayFrom(other.GetPosition());
	}

	bool GameObjectS::IsFacingTowards(const Vector3& position) const
	{
		// 120 degrees view cone in total
		return IsInArc(position, Radian(Pi * 2.0f / 3.0f));
	}

	bool GameObjectS::IsFacingAwayFrom(const Vector3& position) const
	{
		return IsInArc(position, Radian(Pi));
	}

	void GameObjectS::SetWorldInstance(WorldInstance* instance)
	{
		// Use new instance
		m_worldInstance = instance;
	}

	void GameObjectS::AddVariable(uint32 entry)
	{
		// Find variable
		const auto* var = m_project.variables.getById(entry);
		if (!var)
		{
			return;
		}

		if (!HasVariable(entry))
		{
			VariableInstance instance;
			instance.dataCase = var->data_case();

			// Initialize using default value
			switch (instance.dataCase)
			{
			case proto::VariableEntry::kIntvalue:
				instance.value = static_cast<int64>(var->intvalue());
				break;
			case proto::VariableEntry::kLongvalue:
				instance.value = static_cast<int64>(var->longvalue());
				break;
			case proto::VariableEntry::kFloatvalue:
				instance.value = static_cast<float>(var->floatvalue());
				break;
			case proto::VariableEntry::kStringvalue:
				instance.value = static_cast<String>(var->stringvalue());
				break;
			}

			// Save
			m_variables[entry] = std::move(instance);
		}
	}

	const bool GameObjectS::HasVariable(uint32 entry) const
	{
		return (m_variables.find(entry) != m_variables.end());
	}

	void GameObjectS::RemoveVariable(uint32 entry)
	{
		auto it = m_variables.find(entry);
		if (it != m_variables.end())
		{
			it = m_variables.erase(it);
		}
	}

	io::Writer& operator<<(io::Writer& w, GameObjectS const& object)
	{
		object.m_fields.SerializeComplete(w);
		return w << object.m_movementInfo;
	}

	io::Reader& operator>>(io::Reader& r, GameObjectS& object)
	{
		object.m_fields.DeserializeComplete(r);
		return r >> object.m_movementInfo;
	}
}
