// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "figure_capture_job.h"

#include "capture_frame.h"
#include "deferred_shading/deferred_renderer.h"
#include "figure_builder.h"
#include "graphics/graphics_device.h"
#include "log/default_log_levels.h"
#include "math/degree.h"
#include "nlohmann/json.hpp"
#include "scene_graph/animation_state.h"
#include "scene_graph/bone.h"
#include "scene_graph/camera.h"
#include "scene_graph/entity.h"
#include "scene_graph/light.h"
#include "scene_graph/material_manager.h"
#include "scene_graph/mesh.h"
#include "scene_graph/scene.h"
#include "scene_graph/scene_node.h"
#include "scene_graph/skeleton.h"
#include "scene_graph/sub_entity.h"
#include "tex/png_writer.h"

#include <fstream>

namespace mmo
{
	namespace
	{
		using json = nlohmann::json;

		constexpr uint32 MaxPictureSize = 4096;

		const char* const StageMaterial = "Models/Default.hmat";

		/// @brief Puts a slab into the scene whose upper side passes through a point.
		void AddStagePlane(Scene& scene, const String& name, const Vector3& position, const Quaternion& orientation, const float size)
		{
			Entity* plane = scene.CreateEntity(name, "Editor/Plane.hmsh");
			if (!plane)
			{
				return;
			}
			if (const MaterialPtr material = MaterialManager::Get().Load(StageMaterial))
			{
				plane->SetMaterial(material);
			}
			plane->SetCastShadows(false);

			SceneNode* node = scene.GetRootSceneNode().CreateChildSceneNode(name + "Node");
			const AABB bounds = plane->GetMesh()->GetBounds();
			node->SetScale(Vector3(size / (bounds.max.x - bounds.min.x), 1.0f, size / (bounds.max.z - bounds.min.z)));
			node->SetOrientation(orientation);
			node->SetPosition(position - orientation * Vector3(0.0f, bounds.max.y, 0.0f));
			node->AttachObject(*plane);
		}

		void AddLight(Scene& scene, const String& name, const Vector3& direction, const Vector4& color, const float intensity, const bool primary)
		{
			Light& light = scene.CreateLight(name, LightType::Directional);
			scene.GetRootSceneNode().CreateChildSceneNode(name + "Node")->AttachObject(light);
			light.SetDirection(direction.NormalizedCopy());
			light.SetColor(color);
			light.SetIntensity(intensity);
			if (primary)
			{
				scene.SetPrimaryDirectionalLight(&light);
			}
		}

		CaptureTargetResult CaptureFigure(const json& shot, const proto::Project& project, const ClientLooks& looks)
		{
			const String output = shot.value("out", String());
			const uint32 width = shot.value("width", 900u);
			const uint32 height = shot.value("height", 1200u);
			const String view = shot.value("view", String("front"));
			const String crop = shot.value("crop", String("full"));
			if (output.empty() || width == 0 || height == 0 || width > MaxPictureSize || height > MaxPictureSize
				|| (view != "front" && view != "back" && view != "side") || (crop != "full" && crop != "upper")
				|| shot.contains("creature") == shot.contains("model"))
			{
				ELOG("Figure capture: a shot needs \"out\", a size, \"creature\" or \"model\", and known values for \"view\" and \"crop\"");
				return capture_target_result::Invalid;
			}

			String error;
			const auto look = shot.contains("creature")
				? DescribeCreature(project, looks, shot.at("creature").get<uint32>(), error)
				: DescribeCharacter(project, looks, shot.at("model").get<uint32>(), shot.value("items", std::vector<uint32>()), error);
			if (!look)
			{
				ELOG("Figure capture: " << error);
				return capture_target_result::Missing;
			}

			Scene scene;
			Entity* figure = BuildFigure(scene, looks, *look, "CaptureFigure");
			if (!figure)
			{
				return capture_target_result::Invalid;
			}

			const String clip = shot.value("animation", String());
			AnimationState* animation = PlayFigureAnimation(*figure, clip.empty() ? look->idleAnimation : clip);
			if (animation)
			{
				animation->AddTime(shot.value("time", 0.5f));
			}
			else if (!clip.empty())
			{
				String known;
				const auto skeleton = figure->GetSkeleton();
				for (uint16 i = 0; skeleton && i < skeleton->GetNumAnimations(); ++i)
				{
					known += (known.empty() ? "" : ", ") + skeleton->GetAnimation(i)->GetName();
				}
				ELOG("Figure capture: the model has no animation " << clip << ", only " << known);
				return capture_target_result::Missing;
			}

			// The figure turns, the camera and the light stay
			const float yaw = view == "front" ? 0.0f : view == "back" ? 180.0f : 90.0f;
			SceneNode* figureNode = scene.GetRootSceneNode().CreateChildSceneNode("CaptureFigureNode");
			figureNode->SetOrientation(Quaternion(Degree(yaw), Vector3::UnitY));
			figureNode->SetScale(Vector3::UnitScale * look->scale);
			figureNode->AttachObject(*figure);

			AddLight(scene, "CaptureSun", Vector3(-0.45f, -0.75f, -0.8f), Vector4(1.0f, 0.96f, 0.9f, 1.0f), 1.0f, true);
			scene.SetAmbientColor(Vector3(0.32f, 0.34f, 0.38f));
			scene.SetFogEnabled(false);

			const float aspect = static_cast<float>(width) / static_cast<float>(height);
			Camera* camera = scene.CreateCamera("CaptureCamera");
			SceneNode* cameraNode = scene.GetRootSceneNode().CreateChildSceneNode("CaptureCameraNode");
			cameraNode->AttachObject(*camera);
			camera->SetNearClipDistance(0.05f);
			camera->SetFarClipDistance(500.0f);
			camera->SetAspectRatio(aspect);

			auto& gx = GraphicsDevice::Get();
			DeferredRenderer renderer(gx, scene, width, height);
			const auto draw = [&]()
			{
				gx.Reset();
				gx.SetViewport(0, 0, width, height, 0.0f, 1.0f);
				camera->SetFillMode(FillMode::Solid);
				camera->InvalidateView();
				renderer.Render(scene, *camera);
			};

			// The first frame brings the bones into their pose, only then the size of the figure is known
			cameraNode->SetPosition(Vector3(0.0f, 1.0f, 5.0f));
			draw();
			const Matrix4 toWorld = figureNode->GetFullTransform();
			std::vector<Vector3> bones;
			if (const auto skeleton = figure->GetSkeleton())
			{
				for (uint16 i = 0; i < skeleton->GetNumBones(); ++i)
				{
					bones.push_back(toWorld.TransformAffine(skeleton->GetBone(i)->GetDerivedPosition()));
				}
			}
			AABB meshBounds = figure->GetBoundingBox();
			meshBounds.Transform(toWorld);
			const AABB room = PosedBounds(meshBounds, bones);

			std::vector<uint8> picture(static_cast<size_t>(width) * height * 4, 0);
			const auto take = [&](const FigureCamera& frame, const int frames)
			{
				camera->SetFOVy(Degree(frame.fovDegrees));
				cameraNode->SetPosition(frame.position);
				cameraNode->LookAt(frame.target, TransformSpace::World, -Vector3::UnitZ);
				for (int i = 0; i < frames; ++i)
				{
					draw();
				}
				return CopyFinalPicture(renderer, width, height, picture, width, 0, 0);
			};

			// A first picture without the stage shows how much room it really takes, with everything it wears
			const FigureCamera wide = FrameFigure(room, false, aspect);
			if (!take(wide, 4))
			{
				return capture_target_result::Invalid;
			}
			const AABB bounds = VisibleBounds(picture, width, height, wide, room);
			const FigureCamera frame = FrameFigure(bounds, crop == "upper", aspect);

			const float depth = std::max(1.5f, bounds.max.z - bounds.min.z);
			const float stageSize = (frame.position - frame.target).GetLength() * 8.0f;
			AddStagePlane(scene, "CaptureGround", Vector3::Zero, Quaternion::Identity, stageSize);
			AddStagePlane(scene, "CaptureWall", Vector3(0.0f, 0.0f, bounds.min.z - depth), Quaternion(Degree(90.0f), Vector3::UnitX), stageSize);

			// Exposure and temporal shadows settle; the last frame is the picture
			if (!take(frame, 16) || !tex::WritePng(output, width, height, picture.data()))
			{
				ELOG("Figure capture: cannot write " << output);
				return capture_target_result::Invalid;
			}

			ILOG("Figure capture: wrote " << output << ", " << (bounds.max.y - bounds.min.y) << " m high");
			return capture_target_result::Ok;
		}
	}

	CaptureTargetResult CaptureFiguresJob(const String& jsonPath, const proto::Project& project, const std::filesystem::path& clientData)
	{
		std::ifstream file(jsonPath, std::ios::binary);
		const json document = file ? json::parse(file, nullptr, false) : json();
		if (!document.is_object() || !document.contains("shots") || !document["shots"].is_array() || document["shots"].empty())
		{
			ELOG("Figure capture: " << jsonPath << " is not a JSON object with an array \"shots\"");
			return capture_target_result::Invalid;
		}

		ClientLooks looks;
		if (!looks.Load(clientData))
		{
			return capture_target_result::Invalid;
		}

		CaptureTargetResult result = capture_target_result::Ok;
		for (const json& shot : document["shots"])
		{
			const CaptureTargetResult shotResult = CaptureFigure(shot, project, looks);
			result = result == capture_target_result::Ok ? shotResult : result;
		}
		return result;
	}
}
