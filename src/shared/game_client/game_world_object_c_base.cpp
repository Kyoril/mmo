
#include "game_world_object_c_base.h"

#include "game/movement_info.h"
#include "scene_graph/scene.h"

#include "door_volume.h"
#include "net_client.h"
#include "object_mgr.h"
#include "client_data/project.h"
#include "game/object_info.h"
#include "scene_graph/mesh_manager.h"
#include "game_player_c.h"
#include "particle_params_cache.h"
#include "game/quest.h"
#include "scene_graph/animation_state.h"
#include "scene_graph/light.h"
#include "scene_graph/particle_emitter.h"
#include "scene_graph/particle_emitter_serializer.h"
#include "assets/asset_registry.h"
#include "binary_io/stream_source.h"
#include "binary_io/reader.h"
#include "graphics/material_instance.h"
#include "scene_graph/sub_entity.h"

namespace mmo
{
	namespace
	{
		/// Scalar material parameter a door material exposes to fade out instead of animating.
		const String s_doorDissolveParameter = "Dissolve";

		/// Seconds a door takes to fully dissolve (open) or reform (close).
		constexpr float s_doorDissolveDuration = 1.6f;
	}

	GameWorldObjectC::GameWorldObjectC(Scene& scene, const proto_client::Project& project, NetClient& netDriver, uint32 map)
		: GameObjectC(scene, project, map)
		, m_netDriver(netDriver)
	{
	}

	void GameWorldObjectC::InitializeFieldMap()
	{
		m_fieldMap.Initialize(object_fields::WorldObjectFieldCount);
	}

	const String& GameWorldObjectC::GetName() const
	{
		if (m_entry && !m_entry->name.empty())
		{
			return m_entry->name;
		}

		return GameObjectC::GetName();
	}

	void GameWorldObjectC::Deserialize(io::Reader& reader, bool complete)
	{
		uint32 updateFlags = 0;
		if (!(reader >> io::read<uint32>(updateFlags)))
		{
			return;
		}

		MovementInfo info;

		ASSERT(!complete || (updateFlags & object_update_flags::HasMovementInfo) != 0);
		if (updateFlags & object_update_flags::HasMovementInfo)
		{
			if (!(reader >> info))
			{
				return;
			}
		}

		if (complete)
		{
			if (!(m_fieldMap.DeserializeComplete(reader)))
			{
				ASSERT(false);
			}

			switch (GetType())
			{
			case GameWorldObjectType::Chest:
				m_typeData = std::make_unique<GameWorldObjectC_Type_Chest>();
				break;
			case GameWorldObjectType::Door:
				m_typeData = std::make_unique<GameWorldObjectC_Type_Door>();
				break;
			case GameWorldObjectType::Mailbox:
				m_typeData = std::make_unique<GameWorldObjectC_Type_Mailbox>();
				break;
			case GameWorldObjectType::QuestObject:
				m_typeData = std::make_unique<GameWorldObjectC_Type_QuestObject>();
				break;
			default:
				ASSERT(false);
				break;
			}

			ASSERT(GetGuid() > 0);
			SetupSceneObjects();

			// Apply spark emitter for the initial (complete) update.
			UpdateSparkEmitter((Get<uint32>(object_fields::DynamicObjectFlags) & dynamic_world_object_flags::Interactable) != 0);

			// Snap doors and chests to their initial pose (the creation block always carries the full
			// State). At this point m_entity is still the placeholder cube — the real display
			// mesh resolves asynchronously and OnDisplayIdChanged re-applies the state then.
			ApplyOpenState(false);
		}
		else
		{
			if (!(m_fieldMap.DeserializeChanges(reader)))
			{
				ASSERT(false);
			}

			// This field has to be constant!
			ASSERT(!m_fieldMap.IsFieldMarkedAsChanged(object_fields::ObjectTypeId));

			if (!complete && m_fieldMap.IsFieldMarkedAsChanged(object_fields::ObjectDisplayId))
			{
				OnDisplayIdChanged();
			}

			if (!complete && m_fieldMap.IsFieldMarkedAsChanged(object_fields::Scale))
			{
				//OnScaleChanged();
			}

			HandleFieldMapChanges();

			// React to dynamic flag changes (e.g. server toggling Interactable on/off).
			if (m_fieldMap.IsFieldMarkedAsChanged(object_fields::DynamicObjectFlags))
			{
				UpdateSparkEmitter((Get<uint32>(object_fields::DynamicObjectFlags) & dynamic_world_object_flags::Interactable) != 0);
			}

			// React to door and chest state changes (open/close) with animation.
			if (m_fieldMap.IsFieldMarkedAsChanged(object_fields::State))
			{
				ApplyOpenState(true);
			}
		}

		if (complete || m_fieldMap.IsFieldMarkedAsChanged(object_fields::Entry))
		{
			OnEntryChanged();
		}

		m_fieldMap.MarkAllAsUnchanged();

		if (updateFlags & object_update_flags::HasMovementInfo)
		{
			m_sceneNode->SetDerivedPosition(info.position);
			m_sceneNode->SetDerivedOrientation(Quaternion(
				Get<float>(object_fields::RotationW),
				Get<float>(object_fields::RotationX),
				Get<float>(object_fields::RotationY),
				Get<float>(object_fields::RotationZ)));
		}
	}

	void GameWorldObjectC::NotifyObjectData(const ObjectInfo& data)
	{
		m_entry = &data;

		OnDisplayIdChanged();
	}

	bool GameWorldObjectC::IsUsable(const GamePlayerC& player) const
	{
		// Check per-player dynamic flags set by server
		const uint32 dynamicFlags = Get<uint32>(object_fields::DynamicObjectFlags);
		return (dynamicFlags & dynamic_world_object_flags::Interactable) != 0;
	}

	String GameWorldObjectC::MakeSceneName(const String& prefix) const
	{
		// Besides the guid it carries a counter: an object that fades out still owns its scene objects
		// when another shard shows the same guid, and scene names must be unique.
		static uint64 s_counter = 0;
		return prefix + std::to_string(GetGuid()) + "_" + std::to_string(s_counter++);
	}

	void GameWorldObjectC::SetupSceneObjects()
	{
		GameObjectC::SetupSceneObjects();

		m_entity = m_scene.CreateEntity(MakeSceneName(""), "Models/Cube/Cube.hmsh");
		m_entity->SetUserObject(this);
		m_entity->SetQueryFlags(0x00000002);
		m_entityOffsetNode->AttachObject(*m_entity);
	}

	void GameWorldObjectC::OnDisplayIdChanged()
	{
		const uint32 displayId = Get<uint32>(object_fields::ObjectDisplayId);
		if (displayId == 0 && !m_entry)
		{
			return;
		}

		const proto_client::ObjectDisplayEntry* displayEntry = m_project.objectDisplays.getById(displayId);
		if (m_entity) m_entity->SetVisible(displayEntry != nullptr);
		UpdateDisplayLight(displayEntry && displayEntry->has_light() ? &displayEntry->light() : nullptr);
		UpdateDisplayEffect(displayEntry && displayEntry->has_effect() ? &displayEntry->effect() : nullptr);
		if (!displayEntry)
		{
			return;
		}

		String meshFile = displayEntry->filename();

		// Update or create entity
		if (!m_entity)
		{
			m_entity = m_scene.CreateEntity(MakeSceneName(""), meshFile);
			m_entity->SetUserObject(this);
			m_entity->SetQueryFlags(0x00000002);
			m_entityOffsetNode->AttachObject(*m_entity);
		}
		else
		{
			// Just update the mesh. This resets all animation states, so the door pose has to
			// be re-applied below.
			m_openAnimState = nullptr;
			m_entity->SetMesh(MeshManager::Get().Load(meshFile));
		}

		SetupDoorDissolveMaterials();

		// (Re)apply the door pose and collision to the new mesh without animating.
		ApplyOpenState(false);
	}

	void GameWorldObjectC::Update(const float deltaTime)
	{
		GameObjectC::Update(deltaTime);

		UpdateDoorCollision();

		if (m_openAnimState)
		{
			m_openAnimState->AddTime(deltaTime);

			if (m_openAnimState->HasEnded())
			{
				// Keep the state enabled so the final pose is held; just stop advancing it.
				m_openAnimState = nullptr;
			}
		}

		if (m_doorDissolve != m_doorDissolveTarget)
		{
			const float step = deltaTime / s_doorDissolveDuration;
			m_doorDissolve = m_doorDissolve < m_doorDissolveTarget
				? std::min(m_doorDissolve + step, m_doorDissolveTarget)
				: std::max(m_doorDissolve - step, m_doorDissolveTarget);
			ApplyDoorDissolve();
		}
	}

	void GameWorldObjectC::ApplyOpenState(const bool animate)
	{
		const bool isDoor = GetType() == GameWorldObjectType::Door;
		if ((!isDoor && GetType() != GameWorldObjectType::Chest) || !m_entity)
		{
			return;
		}

		const bool open = Get<uint32>(object_fields::State) != 0;

		// Collision is edge-triggered on the state change: off the instant opening starts (so
		// players never bump into an opening door), back on when closing starts. This matches the
		// server's line of sight blocking convention. Closing leaves the last step to the next
		// update: only then the object is placed, and the player may stand in the doorway. A chest
		// stays solid when opened.
		if (isDoor)
		{
			m_entity->SetCollisionEnabled(false);
			m_doorCollisionPending = !open;
		}

		// Doors drawn by a dissolving material (magic barriers) fade instead of moving.
		if (!m_doorDissolveMaterials.empty())
		{
			m_doorDissolveTarget = open ? 1.0f : 0.0f;
			if (!animate)
			{
				m_doorDissolve = m_doorDissolveTarget;
			}

			ApplyDoorDissolve();
		}

		// Door and chest meshes are authored closed at bind pose and ship an "Open" (and ideally "Close")
		// clip. Without a skeleton or clips the object simply snaps (no visual change for closed).
		static const String s_openAnimName = "Open";
		static const String s_closeAnimName = "Close";

		m_openAnimState = nullptr;

		AnimationState* openState = m_entity->HasAnimationState(s_openAnimName) ? m_entity->GetAnimationState(s_openAnimName) : nullptr;
		AnimationState* closeState = m_entity->HasAnimationState(s_closeAnimName) ? m_entity->GetAnimationState(s_closeAnimName) : nullptr;

		AnimationState* targetState = open ? openState : closeState;
		if (!open && !closeState)
		{
			// No dedicated "Close" clip: disabling all clips returns the mesh to bind pose,
			// which is the closed pose by authoring convention.
			targetState = nullptr;
		}

		if (openState && openState != targetState)
		{
			openState->SetEnabled(false);
		}
		if (closeState && closeState != targetState)
		{
			closeState->SetEnabled(false);
		}

		if (!targetState)
		{
			return;
		}

		targetState->SetLoop(false);
		targetState->SetWeight(1.0f);
		targetState->SetEnabled(true);

		if (animate)
		{
			targetState->SetTimePosition(0.0f);
			m_openAnimState = targetState;
		}
		else
		{
			// Snap to the settled pose (end of the clip).
			targetState->SetTimePosition(targetState->GetLength());
		}
	}

	void GameWorldObjectC::UpdateDoorCollision()
	{
		if (!m_doorCollisionPending || !m_entity)
		{
			return;
		}

		const std::shared_ptr<GamePlayerC> player = ObjectMgr::GetActivePlayer();
		const auto& mesh = m_entity->GetMesh();
		if (player && mesh)
		{
			// The player's collider is not moved with every step, so place it where the player stands.
			const Capsule& collider = player->GetCollider();
			const Vector3 offset = player->GetPosition() + Vector3(0.0f, collider.GetRadius(), 0.0f) - collider.GetPointA();
			const Capsule capsule(collider.GetPointA() + offset, collider.GetPointB() + offset, collider.GetRadius());

			// The root of the collision tree encloses exactly what would block.
			const auto& nodes = mesh->GetCollisionTree().GetNodes();
			if (!nodes.empty() && IsCapsuleInsideDoor(capsule, nodes.front().bounds, m_entity->GetParentNodeFullTransform()))
			{
				return;
			}
		}

		m_doorCollisionPending = false;
		m_entity->SetCollisionEnabled(true);
	}

	void GameWorldObjectC::SetupDoorDissolveMaterials()
	{
		m_doorDissolveMaterials.clear();

		if (GetType() != GameWorldObjectType::Door || !m_entity)
		{
			return;
		}

		for (uint16 i = 0; i < m_entity->GetNumSubEntities(); ++i)
		{
			SubEntity* subEntity = m_entity->GetSubEntity(i);
			if (!subEntity || !subEntity->GetMaterial())
			{
				continue;
			}

			float value = 0.0f;
			if (!subEntity->GetMaterial()->GetScalarParameter(s_doorDissolveParameter, value))
			{
				continue;
			}

			auto instance = std::make_shared<MaterialInstance>(String(m_entity->GetName()) + "_Dissolve_" + std::to_string(i), subEntity->GetMaterial());
			subEntity->SetMaterial(instance);
			m_doorDissolveMaterials.push_back(std::move(instance));
		}
	}

	void GameWorldObjectC::ApplyDoorDissolve()
	{
		for (const auto& material : m_doorDissolveMaterials)
		{
			material->SetScalarParameter(s_doorDissolveParameter, m_doorDissolve);
		}

		if (m_entity)
		{
			m_entity->SetVisible(m_doorDissolve < 1.0f);
		}
	}

	void GameWorldObjectC::OnEntryChanged()
	{
		const uint32 entryId = Get<uint32>(object_fields::Entry);
		if (entryId == 0 && !m_entry)
		{
			return;
		}

		if (m_entry && m_entry->id == entryId)
		{
			return;
		}

		m_netDriver.GetObjectData(entryId, static_pointer_cast<GameWorldObjectC>(shared_from_this()));
	}

	GameWorldObjectC::~GameWorldObjectC()
	{
		// Destroy the emitters and the light before the scene nodes are torn down.
		UpdateSparkEmitter(false);
		UpdateDisplayLight(nullptr);
		UpdateDisplayEffect(nullptr);
	}

	void GameWorldObjectC::UpdateDisplayLight(const proto_client::ObjectDisplayLight* light)
	{
		if (!light)
		{
			if (m_displayLight)
			{
				m_scene.DestroyLight(*m_displayLight);
				m_displayLight = nullptr;
			}

			if (m_displayLightNode)
			{
				m_scene.DestroySceneNode(*m_displayLightNode);
				m_displayLightNode = nullptr;
			}

			return;
		}

		if (!m_entityOffsetNode)
		{
			return;
		}

		if (!m_displayLight)
		{
			const String lightName = MakeSceneName("Light_WO_");
			m_displayLight = &m_scene.CreateLight(lightName, LightType::Point);

			// Next to the mesh, so that the offset is one in the space of the mesh.
			m_displayLightNode = m_entityOffsetNode->CreateChildSceneNode(lightName + "_Node");
			m_displayLightNode->AttachObject(*m_displayLight);
		}

		m_displayLightNode->SetPosition(Vector3(light->x(), light->y(), light->z()));
		m_displayLight->SetColor(Vector4(light->r(), light->g(), light->b(), 1.0f));
		m_displayLight->SetIntensity(light->intensity());
		m_displayLight->SetRange(light->range());
		m_displayLight->SetFlicker(light->flicker());
		m_displayLight->SetFogScattering(light->fog_scattering());
	}

	void GameWorldObjectC::UpdateDisplayEffect(const proto_client::ObjectDisplayEffect* effect)
	{
		if (m_displayEffect)
		{
			m_scene.DestroyParticleEmitter(*m_displayEffect);
			m_displayEffect = nullptr;
		}

		if (m_displayEffectNode)
		{
			m_scene.DestroySceneNode(*m_displayEffectNode);
			m_displayEffectNode = nullptr;
		}

		if (!effect || !m_entityOffsetNode)
		{
			return;
		}

		const ParticleSystemParameters* params = LoadCachedParticleSystem(effect->particle_system());
		if (!params)
		{
			WLOG("Object display effect '" << effect->particle_system() << "' could not be loaded");
			return;
		}

		const String effectName = MakeSceneName("Effect_WO_");
		m_displayEffect = m_scene.CreateParticleEmitter(effectName);
		if (!m_displayEffect)
		{
			return;
		}

		m_displayEffect->SetSystemParameters(*params);
		m_displayEffectNode = m_entityOffsetNode->CreateChildSceneNode(effectName + "_Node", Vector3(effect->x(), effect->y(), effect->z()));
		m_displayEffectNode->AttachObject(*m_displayEffect);
		m_displayEffect->Play();
	}

	void GameWorldObjectC::UpdateSparkEmitter(bool active)
	{
		if (active)
		{
			// Already active – nothing to do.
			if (m_sparkEmitter)
			{
				return;
			}

			if (!m_entityOffsetNode)
			{
				return;
			}

			const String emitterName = MakeSceneName("Spark_WO_");
			m_sparkEmitter = m_scene.CreateParticleEmitter(emitterName);
			if (!m_sparkEmitter)
			{
				return;
			}

			// Load parameters from asset file (silent failure: use emitter defaults).
			const auto file = AssetRegistry::OpenFile("Particles/Sparkles.hpar");
			if (file)
			{
				io::StreamSource source(*file);
				io::Reader reader(source);

				ParticleEmitterSerializer serializer;
				ParticleEmitterParameters params;
				if (serializer.Deserialize(params, reader))
				{
					m_sparkEmitter->SetParameters(params);
				}
			}

			m_sparkEmitterNode = m_entityOffsetNode->CreateChildSceneNode(emitterName + "_Node");
			m_sparkEmitterNode->AttachObject(*m_sparkEmitter);
			m_sparkEmitter->Play();
		}
		else
		{
			// Idempotent: nothing to destroy.
			if (!m_sparkEmitter)
			{
				return;
			}

			m_sparkEmitter->Stop();
			m_scene.DestroyParticleEmitter(*m_sparkEmitter);
			m_sparkEmitter = nullptr;

			if (m_sparkEmitterNode)
			{
				m_scene.DestroySceneNode(*m_sparkEmitterNode);
				m_sparkEmitterNode = nullptr;
			}
		}
	}
}
