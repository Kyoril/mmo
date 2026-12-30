// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "capture_spawns.h"

#include "assets/asset_registry.h"
#include "binary_io/reader.h"
#include "binary_io/stream_source.h"
#include "game/emote_defs.h"
#include "game/object_type_id.h"
#include "log/default_log_levels.h"
#include "math/degree.h"
#include "math/radian.h"
#include "math/aabb.h"
#include "math/ray.h"
#include "scene_graph/animation_state.h"
#include "scene_graph/entity.h"
#include "scene_graph/light.h"
#include "scene_graph/particle_emitter.h"
#include "scene_graph/particle_emitter_serializer.h"
#include "scene_graph/scene.h"
#include "scene_graph/scene_node.h"

namespace mmo
{
	namespace
	{
		/// @brief Models look along +X in the game, but are built along +Z.
		SceneNode& CreateSpawnNode(Scene& scene, const Vector3& position, const Quaternion& orientation, const float scale)
		{
			SceneNode* node = scene.GetRootSceneNode().CreateChildSceneNode(position, orientation);
			node->SetScale(Vector3::UnitScale * scale);
			return *node->CreateChildSceneNode(Vector3::Zero, Quaternion(Degree(90), Vector3::UnitY));
		}

		/// @brief Height a creature stands at. The client puts idle creatures on the ground below them, too; here only
		///        within a metre, because the collision of a building that was never drawn is not known.
		float StandingHeight(Scene& scene, const Vector3& position)
		{
			constexpr float reach = 1.0f;
			constexpr float aboveGround = 0.02f;

			const auto query = scene.CreateAABBQuery(AABB(position - Vector3(0.5f, reach, 0.5f), position + Vector3(0.5f, reach, 0.5f)));
			query->SetQueryMask(0xFFFFFFFF);
			query->Execute(*query);

			const Ray ray(position + Vector3(0.0f, reach, 0.0f), position - Vector3(0.0f, reach, 0.0f));
			std::optional<float> ground;
			for (const auto& movable : query->GetLastResult())
			{
				const ICollidable* collidable = movable->GetCollidable();
				CollisionResult result;
				if (collidable && collidable->IsCollidable() && collidable->TestRayCollision(ray, result) && result.hasCollision
					&& result.contactNormal.y > 0.5f && (!ground || result.contactPoint.y > *ground))
				{
					ground = result.contactPoint.y;
				}
			}
			return ground ? *ground + aboveGround : position.y;
		}

		/// @brief Lets a figure hold the pose of its spawn, chosen like GameUnitC::ResolvePoseEmoteEntry does it: the
		///        spawn's own variant, the pose every unit takes in that state, the clip named like the state.
		/// @return The running clip, or nullptr if the spawn just stands or its model has no such clip.
		AnimationState* PlayPose(Entity& figure, const proto::Project& project, const proto::UnitSpawnEntry& spawn)
		{
			if (const auto* variant = project.emotes.getById(spawn.defaultemote()))
			{
				if (AnimationState* pose = PlayFigureAnimation(figure, variant->animation()))
				{
					return pose;
				}
			}

			String fallback;
			switch (spawn.standstate())
			{
			case unit_stand_state::Sit:
				fallback = "Sit";
				break;
			case unit_stand_state::Sleep:
				fallback = "Sleep";
				break;
			case unit_stand_state::Kneel:
				fallback = "Kneel";
				break;
			default:
				return nullptr;
			}

			for (const auto& emote : project.emotes.getTemplates().entry())
			{
				if (emote.emotetype() == emote_type::Pose && emote.standstate() == spawn.standstate())
				{
					if (AnimationState* pose = PlayFigureAnimation(figure, emote.animation()))
					{
						return pose;
					}
				}
			}
			return PlayFigureAnimation(figure, fallback);
		}

		void AddEffect(Scene& scene, SceneNode& node, const proto::ObjectDisplayEffect& effect, const String& name)
		{
			const auto file = AssetRegistry::OpenFile(effect.particle_system());
			ParticleSystemParameters parameters;
			if (!file)
			{
				WLOG("Cannot open the effect " << effect.particle_system());
				return;
			}

			io::StreamSource source(*file);
			io::Reader reader(source);
			if (!ParticleSystemSerializer().Deserialize(parameters, reader))
			{
				WLOG("Cannot read the effect " << effect.particle_system());
				return;
			}

			ParticleSystem* system = scene.CreateParticleEmitter(name);
			system->SetSystemParameters(parameters);
			node.CreateChildSceneNode(name + "_Node", Vector3(effect.x(), effect.y(), effect.z()))->AttachObject(*system);
			system->Play();
		}

		void AddLight(Scene& scene, SceneNode& node, const proto::ObjectDisplayLight& settings, const String& name)
		{
			Light& light = scene.CreateLight(name, LightType::Point);
			node.CreateChildSceneNode(name + "_Node", Vector3(settings.x(), settings.y(), settings.z()))->AttachObject(light);
			light.SetColor(Vector4(settings.r(), settings.g(), settings.b(), 1.0f));
			light.SetIntensity(settings.intensity());
			light.SetRange(settings.range());
			light.SetFlicker(settings.flicker());
			light.SetFogScattering(settings.fog_scattering());
		}
	}

	std::vector<AnimationState*> AddCaptureSpawns(Scene& scene, const proto::Project& project, const ClientLooks& looks, const proto::MapEntry& map, const Vector3& center, const float radius, const Vector3* target)
	{
		// Guests of the night, for example, are switched on by a trigger; a picture that is about one shows it anyway
		const auto isTarget = [target](const Vector3& position)
		{
			return target && std::abs(position.x - target->x) < 0.05f && std::abs(position.z - target->z) < 0.05f;
		};
		const auto isNear = [&](const Vector3& position)
		{
			return (position - center).GetSquaredLength() <= radius * radius;
		};

		std::vector<AnimationState*> animations;
		uint32 created = 0;
		for (const auto& spawn : map.unitspawns())
		{
			Vector3 position(spawn.positionx(), spawn.positiony(), spawn.positionz());
			float rotation = spawn.rotation();
			if (spawn.locations_size() > 0)
			{
				const auto& location = spawn.locations(0);
				position = Vector3(location.positionx(), location.positiony(), location.positionz());
				rotation = location.rotation();
			}
			if ((!spawn.isactive() && !isTarget(position)) || !isNear(position))
			{
				continue;
			}

			String error;
			const auto look = DescribeCreature(project, looks, spawn.unitentry(), error);
			if (!look)
			{
				WLOG("A creature is missing in the picture: " << error);
				continue;
			}

			Entity* figure = BuildFigure(scene, looks, *look, "CaptureCreature_" + std::to_string(created));
			if (!figure)
			{
				continue;
			}
			++created;
			position.y = StandingHeight(scene, position);
			CreateSpawnNode(scene, position, Quaternion(Radian(rotation), Vector3::UnitY), look->scale).AttachObject(*figure);

			if (spawn.standstate() == unit_stand_state::Dead)
			{
				if (AnimationState* death = PlayFigureAnimation(*figure, look->deathAnimation))
				{
					death->SetLoop(false);
					death->SetTimePosition(death->GetLength());
				}
				continue;
			}

			AnimationState* animation = PlayPose(*figure, project, spawn);
			if (!animation)
			{
				animation = PlayFigureAnimation(*figure, look->idleAnimation);
			}
			if (animation)
			{
				animations.push_back(animation);
			}
		}

		uint32 objects = 0;
		for (const auto& spawn : map.objectspawns())
		{
			const auto& location = spawn.location();
			const Vector3 position(location.positionx(), location.positiony(), location.positionz());
			const auto* object = project.objects.getById(spawn.objectentry());
			const auto* display = object ? looks.objectDisplays.getById(object->displayid()) : nullptr;
			if ((!spawn.isactive() && !isTarget(position)) || !isNear(position) || !display || !AssetRegistry::HasFile(display->filename()))
			{
				continue;
			}

			const String name = "CaptureObject_" + std::to_string(objects++);
			SceneNode& node = CreateSpawnNode(scene, position, Quaternion(location.rotationw(), location.rotationx(), location.rotationy(), location.rotationz()),
				object->scale() > 0.0f ? object->scale() : 1.0f);
			node.AttachObject(*scene.CreateEntity(name, display->filename()));
			if (display->has_light())
			{
				AddLight(scene, node, display->light(), name + "_Light");
			}
			if (display->has_effect())
			{
				AddEffect(scene, node, display->effect(), name + "_Effect");
			}
		}

		ILOG("Added " << created << " creatures and " << objects << " objects to the picture");
		return animations;
	}
}
