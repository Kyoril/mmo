// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "game_object_fade_target.h"

#include "game_unit_c.h"
#include "object_mgr.h"

#include "scene_graph/entity.h"
#include "scene_graph/scene_node.h"

#include <utility>

namespace mmo
{
	namespace
	{
		/// Visits everything attached to a node or to one of its children.
		template<class Visitor>
		void ForEachAttached(const SceneNode& node, const Visitor& visitor)
		{
			for (uint32 i = 0; i < node.GetNumAttachedObjects(); ++i)
			{
				visitor(*node.GetAttachedObject(i));
			}

			for (uint32 i = 0; i < node.GetNumChildren(); ++i)
			{
				ForEachAttached(static_cast<const SceneNode&>(*node.GetChild(i)), visitor);
			}
		}
	}

	GameObjectFadeTarget::GameObjectFadeTarget(std::shared_ptr<GameObjectC> object)
		: m_object(std::move(object))
	{
		if (const Entity* entity = m_object->GetEntity())
		{
			m_opacity = entity->GetOpacity();
		}
	}

	ShardStandIn GameObjectFadeTarget::Describe() const
	{
		ShardStandIn result;
		result.entry = m_object->Get<uint32>(object_fields::Entry);
		result.type = m_object->GetTypeId();
		result.position = m_object->GetPosition();
		result.isMoving = m_object->IsUnit() && m_object->AsUnit().IsBeingMoved();
		return result;
	}

	bool GameObjectFadeTarget::IsShown() const
	{
		return m_object->GetEntity() != nullptr;
	}

	bool GameObjectFadeTarget::IsRemoved() const
	{
		return ObjectMgr::Get<GameObjectC>(m_object->GetGuid()) != m_object;
	}

	void GameObjectFadeTarget::SetOpacity(const float opacity)
	{
		m_opacity = opacity;
		ForEachAttached(*m_object->GetSceneNode(), [opacity](MovableObject& object)
		{
			object.SetOpacity(opacity);
		});
	}

	void GameObjectFadeTarget::LeaveWorld()
	{
		// A flag nobody asks for: picking by mouse no longer finds it, but the ground the character
		// stands on stays solid until its stand-in is there.
		constexpr uint32 solidOnly = 0x80000000;
		ForEachAttached(*m_object->GetSceneNode(), [](MovableObject& object)
		{
			object.SetQueryFlags(solidOnly);
		});
	}

	void GameObjectFadeTarget::BeginFadeOut()
	{
		ForEachAttached(*m_object->GetSceneNode(), [](MovableObject& object)
		{
			object.SetQueryFlags(0);

			// Names, rings and particles cannot fade.
			if (dynamic_cast<const Entity*>(&object) == nullptr)
			{
				object.SetVisible(false);
			}
		});
	}

	void GameObjectFadeTarget::Update(const float deltaTime)
	{
		m_object->Update(deltaTime);
		if (m_object->IsUnit())
		{
			m_object->AsUnit().AdvanceAnimationTimes(deltaTime);
		}
	}
}
