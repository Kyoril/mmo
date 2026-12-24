// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "particle_capture_job.h"

#include "assets/asset_registry.h"
#include "binary_io/reader.h"
#include "binary_io/stream_source.h"
#include "deferred_shading/deferred_renderer.h"
#include "editors/world_editor/page_bake_utils.h"
#include "graphics/graphics_device.h"
#include "graphics/render_texture.h"
#include "log/default_log_levels.h"
#include "math/degree.h"
#include "math/radian.h"
#include "nlohmann/json.hpp"
#include "scene_graph/animation_state.h"
#include "scene_graph/camera.h"
#include "scene_graph/entity.h"
#include "scene_graph/light.h"
#include "scene_graph/material_manager.h"
#include "scene_graph/mesh.h"
#include "scene_graph/particle_emitter.h"
#include "scene_graph/particle_emitter_serializer.h"
#include "scene_graph/scene.h"
#include "scene_graph/scene_node.h"
#include "scene_graph/sub_entity.h"
#include "tex/png_writer.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <memory>
#include <vector>

namespace mmo
{
	namespace
	{
		using json = nlohmann::json;

		Vector3 ReadVector(const json& object, const char* key, const Vector3& fallback)
		{
			const auto it = object.find(key);
			if (it == object.end() || !it->is_array() || it->size() != 3)
			{
				return fallback;
			}

			return Vector3((*it)[0].get<float>(), (*it)[1].get<float>(), (*it)[2].get<float>());
		}

		json ReadObject(const json& object, const char* key)
		{
			const auto it = object.find(key);
			return it != object.end() && it->is_object() ? *it : json::object();
		}

		/// @brief One effect of a shot together with the node that carries it.
		struct CapturedEffect
		{
			ParticleSystem* system { nullptr };
			SceneNode* node { nullptr };
			Vector3 velocity { Vector3::Zero };
		};

		/// @brief Copies the renderer's final picture into a cell of the contact sheet.
		bool CopyFrame(DeferredRenderer& renderer, const uint32 width, const uint32 height,
			std::vector<uint8>& sheet, const uint32 sheetWidth, const uint32 left, const uint32 top)
		{
			const auto target = std::dynamic_pointer_cast<RenderTexture>(renderer.GetFinalRenderTarget());
			std::vector<uint16> halfPixels(static_cast<size_t>(width) * height * 4);
			if (!target || target->GetColorFormat() != PixelFormat::R16G16B16A16
				|| target->GetPixelDataSize() != halfPixels.size() * sizeof(uint16))
			{
				ELOG("Particle capture: unexpected final render target");
				return false;
			}

			GraphicsDevice::Get().FlushCommands();
			target->CopyPixelDataTo(reinterpret_cast<uint8*>(halfPixels.data()));

			for (uint32 y = 0; y < height; ++y)
			{
				for (uint32 x = 0; x < width; ++x)
				{
					const uint16* source = &halfPixels[(static_cast<size_t>(y) * width + x) * 4];
					uint8* destination = &sheet[(static_cast<size_t>(top + y) * sheetWidth + left + x) * 4];
					for (int channel = 0; channel < 3; ++channel)
					{
						const float value = std::clamp(page_bake::HalfToFloat(source[channel]), 0.0f, 1.0f);
						destination[channel] = static_cast<uint8>(std::lround(value * 255.0f));
					}
					destination[3] = 255;
				}
			}

			return true;
		}

		bool CaptureShot(const json& shot)
		{
			const String output = shot.value("output", String());
			const uint32 width = shot.value("width", 640u);
			const uint32 height = shot.value("height", 640u);
			const std::vector<float> times = shot.value("times", std::vector<float>{ 0.25f, 0.5f, 1.0f, 2.0f });
			if (output.empty() || times.empty() || width == 0 || height == 0)
			{
				ELOG("Particle capture: a shot needs \"output\", \"times\" and a size");
				return false;
			}

			Scene scene;

			// Camera
			const json cameraConfig = ReadObject(shot, "camera");
			Camera* camera = scene.CreateCamera("CaptureCamera");
			SceneNode* cameraNode = scene.GetRootSceneNode().CreateChildSceneNode("CaptureCameraNode");
			cameraNode->AttachObject(*camera);
			cameraNode->SetPosition(ReadVector(cameraConfig, "eye", Vector3(0.0f, 1.6f, 4.5f)));
			cameraNode->LookAt(ReadVector(cameraConfig, "target", Vector3(0.0f, 1.0f, 0.0f)), TransformSpace::World, -Vector3::UnitZ);
			camera->SetFOVy(Degree(cameraConfig.value("fov", 45.0f)));
			camera->SetNearClipDistance(0.1f);
			camera->SetFarClipDistance(500.0f);
			camera->SetAspectRatio(static_cast<float>(width) / static_cast<float>(height));

			// Light
			const json sunConfig = ReadObject(shot, "sun");
			Light& sun = scene.CreateLight("CaptureSun", LightType::Directional);
			scene.GetRootSceneNode().CreateChildSceneNode("CaptureSunNode")->AttachObject(sun);
			sun.SetDirection(ReadVector(sunConfig, "direction", Vector3(-0.5f, -1.0f, -0.4f)).NormalizedCopy());
			const Vector3 sunColor = ReadVector(sunConfig, "color", Vector3(0.55f, 0.65f, 1.0f));
			sun.SetColor(Vector4(sunColor.x, sunColor.y, sunColor.z, 1.0f));
			sun.SetIntensity(sunConfig.value("intensity", 0.4f));
			scene.SetPrimaryDirectionalLight(&sun);
			scene.SetAmbientColor(ReadVector(shot, "ambient", Vector3(0.05f, 0.065f, 0.1f)));
			scene.SetFogEnabled(false);

			// Ground
			const json groundConfig = ReadObject(shot, "ground");
			if (const String groundMaterial = groundConfig.value("material", String()); !groundMaterial.empty())
			{
				Entity* ground = scene.CreateEntity("CaptureGround", "Editor/Plane.hmsh");
				const MaterialPtr material = MaterialManager::Get().Load(groundMaterial);
				if (!ground || !material)
				{
					ELOG("Particle capture: cannot load the ground with " << groundMaterial);
					return false;
				}

				ground->SetMaterial(material);
				SceneNode* groundNode = scene.GetRootSceneNode().CreateChildSceneNode("CaptureGroundNode");
				const float groundSize = groundConfig.value("size", 1.0f);
				groundNode->SetScale(Vector3::UnitScale * groundSize);
				// The mesh is a slab. Its top has to be at height 0, where the character stands.
				groundNode->SetPosition(Vector3(0.0f, -ground->GetMesh()->GetBounds().max.y * groundSize, 0.0f));
				groundNode->AttachObject(*ground);
			}

			// Character
			Entity* character = nullptr;
			AnimationState* animation = nullptr;
			if (const json characterConfig = ReadObject(shot, "character"); !characterConfig.empty())
			{
				character = scene.CreateEntity("CaptureCharacter", characterConfig.value("mesh", String()));
				if (!character)
				{
					ELOG("Particle capture: cannot load the character");
					return false;
				}

				SceneNode* characterNode = scene.GetRootSceneNode().CreateChildSceneNode("CaptureCharacterNode");
				characterNode->SetPosition(ReadVector(characterConfig, "position", Vector3::Zero));
				characterNode->SetOrientation(Quaternion(Degree(characterConfig.value("yaw", 0.0f)), Vector3::UnitY));
				characterNode->AttachObject(*character);

				// A character mesh holds every outfit at once.
				if (const auto parts = characterConfig.value("parts", std::vector<String>()); !parts.empty())
				{
					for (uint16 i = 0; i < character->GetMesh()->GetSubMeshCount(); ++i)
					{
						String partName;
						character->GetMesh()->GetSubMeshName(i, partName);
						character->GetSubEntity(i)->SetVisible(std::ranges::find(parts, partName) != parts.end());
					}
				}

				animation = character->GetAnimationState(characterConfig.value("animation", String("Idle")));
				if (animation)
				{
					animation->SetLoop(true);
					animation->SetWeight(1.0f);
					animation->SetEnabled(true);
				}
			}

			ParticleGeometry::SetComputeEnabled(shot.value("compute", true));
			if (shot.contains("seed"))
			{
				SeedParticleRandomness(shot.value("seed", 0u));
			}

			// Effects
			std::vector<CapturedEffect> effects;
			for (const json& effectConfig : shot.value("effects", json::array()))
			{
				const String fileName = effectConfig.value("file", String());
				const auto file = AssetRegistry::OpenFile(fileName);
				ParticleSystemParameters parameters;
				if (file)
				{
					io::StreamSource source(*file);
					io::Reader reader(source);
					if (!ParticleSystemSerializer().Deserialize(parameters, reader))
					{
						parameters.emitters.clear();
					}
				}
				if (parameters.emitters.empty())
				{
					ELOG("Particle capture: cannot load effect " << fileName);
					return false;
				}

				const String name = "CaptureEffect" + std::to_string(effects.size());
				CapturedEffect effect;
				effect.system = scene.CreateParticleEmitter(name);
				effect.system->SetAutoUpdate(false);
				effect.system->SetSystemParameters(parameters);
				ParticleDetail detail;
				detail.density = shot.value("density", 1.0f);
				detail.trailDetail = shot.value("trail_detail", 1.0f);
				effect.system->SetDetail(detail);
				effect.velocity = ReadVector(effectConfig, "velocity", Vector3::Zero);

				const String bone = effectConfig.value("bone", String());
				if (!bone.empty() && character)
				{
					character->AttachObjectToBone(bone, *effect.system);
				}
				else
				{
					effect.node = scene.GetRootSceneNode().CreateChildSceneNode(name + "Node");
					effect.node->SetPosition(ReadVector(effectConfig, "position", Vector3::Zero));
					effect.node->AttachObject(*effect.system);
				}

				effect.system->Play();
				effects.push_back(effect);
			}

			auto& gx = GraphicsDevice::Get();
			DeferredRenderer renderer(gx, scene, width, height);
			renderer.SetExposure(shot.value("exposure", 1.0f));
			const json bloomConfig = ReadObject(shot, "bloom");
			renderer.SetBloomQuality(2);
			renderer.SetBloomThreshold(bloomConfig.value("threshold", 0.8f));
			renderer.SetBloomIntensity(bloomConfig.value("intensity", 0.08f));

			const uint32 columns = std::clamp<uint32>(shot.value("columns", 4u), 1u, static_cast<uint32>(times.size()));
			const uint32 rows = (static_cast<uint32>(times.size()) + columns - 1) / columns;
			const uint32 sheetWidth = columns * width;
			std::vector<uint8> sheet(static_cast<size_t>(sheetWidth) * rows * height * 4, 0);

			// Simulated in steps of a frame. A coarse step would show the effect differently from the game.
			const float step = std::clamp(shot.value("step", 1.0f / 60.0f), 0.001f, 0.1f);
			uint64 stepsDone = 0;
			for (size_t frame = 0; frame < times.size(); ++frame)
			{
				const uint64 stepsWanted = static_cast<uint64>(std::lround(std::max(0.0f, times[frame]) / step));
				for (; stepsDone < stepsWanted; ++stepsDone)
				{
					if (animation)
					{
						animation->AddTime(step);
					}
					for (const CapturedEffect& effect : effects)
					{
						if (effect.node)
						{
							effect.node->Translate(effect.velocity * step, TransformSpace::World);
						}
						effect.system->Update(step);
					}
				}

				gx.Reset();
				gx.SetViewport(0, 0, width, height, 0.0f, 1.0f);
				camera->SetFillMode(FillMode::Solid);
				camera->InvalidateView();
				renderer.Render(scene, *camera);

				const uint32 column = static_cast<uint32>(frame) % columns;
				const uint32 row = static_cast<uint32>(frame) / columns;
				if (!CopyFrame(renderer, width, height, sheet, sheetWidth, column * width, row * height))
				{
					return false;
				}
			}

			if (!tex::WritePng(output, sheetWidth, rows * height, sheet.data()))
			{
				ELOG("Particle capture: cannot write " << output);
				return false;
			}

			size_t particles = 0;
			for (const CapturedEffect& effect : effects)
			{
				particles += effect.system->GetTotalParticleCount();
			}
			ILOG("Particle capture: wrote " << output << ", " << particles << " particles in the last frame");
			return true;
		}
	}

	bool CaptureParticlesJob(const String& jsonPath)
	{
		std::ifstream file(jsonPath, std::ios::binary);
		if (!file)
		{
			ELOG("Particle capture: cannot open " << jsonPath);
			return false;
		}

		const json document = json::parse(file, nullptr, false);
		if (document.is_discarded() || !document.is_object() || !document.contains("shots") || !document["shots"].is_array())
		{
			ELOG("Particle capture: " << jsonPath << " is not a JSON object with an array \"shots\"");
			return false;
		}

		bool succeeded = true;
		for (const json& overrides : document["shots"])
		{
			json shot = ReadObject(document, "defaults");
			shot.update(overrides);
			succeeded = CaptureShot(shot) && succeeded;
		}

		return succeeded;
	}
}
