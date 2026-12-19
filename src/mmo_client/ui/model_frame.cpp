// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "model_frame.h"
#include "scene_graph/bone.h"
#include "scene_graph/mesh_manager.h"
#include "scene_graph/skeleton_instance.h"

#include "base/filesystem.h"

namespace mmo
{
	ModelFrame::ModelFrame(const std::string & name)
		: Frame("Model", name)
	{
		m_entityNode = m_scene.GetRootSceneNode().CreateChildSceneNode(Vector3::Zero, Quaternion(Degree(GetYaw()), Vector3::UnitY));
		m_entity = nullptr;
		m_animationState = nullptr;

		m_cameraAnchorNode = m_scene.GetRootSceneNode().CreateChildSceneNode(Vector3::UnitY, Quaternion(Degree(-120), Vector3::UnitY));
		m_cameraNode = m_cameraAnchorNode->CreateChildSceneNode(Vector3::UnitZ * GetZoom());
		m_camera = m_scene.CreateCamera("Camera");
		m_cameraNode->AttachObject(*m_camera);
		
		// Register default properties and subscribe to their Changed events.
		m_propConnections += AddProperty("ModelFile", "").Changed.connect(this, &ModelFrame::OnModelFileChanged);
		m_propConnections += AddProperty("Zoom", "4.0").Changed.connect(this, &ModelFrame::OnZoomChanged);
		m_propConnections += AddProperty("Yaw", "0").Changed.connect(this, &ModelFrame::OnYawChanged);
		m_propConnections += AddProperty("Animation", "").Changed.connect(this, &ModelFrame::OnAnimationChanged);
		m_propConnections += AddProperty("OffsetX", "0").Changed.connect(this, &ModelFrame::OnOffsetChanged);
		m_propConnections += AddProperty("OffsetY", "1").Changed.connect(this, &ModelFrame::OnOffsetChanged);
		m_propConnections += AddProperty("OffsetZ", "0").Changed.connect(this, &ModelFrame::OnOffsetChanged);
		m_propConnections += AddProperty("AutoRender", "true").Changed.connect(this, &ModelFrame::OnAutoRenderChanged);
	}

	void ModelFrame::SetModelFile(const std::string & filename)
	{
		auto* prop = GetProperty("ModelFile");
		if (prop != nullptr)
		{
			prop->Set(filename);
		}
	}

	void ModelFrame::SetYaw(const float angleDegrees)
	{
		m_yaw = Degree(angleDegrees);
		Invalidate(false);
	}

	void ModelFrame::Yaw(const float angleDegrees)
	{
		m_yaw += Degree(angleDegrees);
		Invalidate(false);
	}

	void ModelFrame::ResetYaw()
	{
		m_yaw = Degree(0);
		Invalidate(false);
	}

	void ModelFrame::SetModelScale(const float scale)
	{
		m_entityNode->SetScale(Vector3(scale, scale, scale));
		Invalidate(false);
	}

	void ModelFrame::SetAutoRender(bool value)
	{
		SetProperty("AutoRender", value ? "true" : "false");
	}

	void ModelFrame::SetZoom(const float zoom)
	{
		m_zoom = zoom;
		Invalidate(false);
	}

	void ModelFrame::SetAnimation(const std::string& animation)
	{
		m_animation = animation;

		// The animation state is normally bound while the model file is applied. Rebinding here
		// as well means a caller which changes the animation of a model that is already loaded
		// gets what it asked for instead of silently keeping the previous animation.
		RebindAnimationState();

		Invalidate(false);
	}

	void ModelFrame::Update(const float elapsed)
	{
		Frame::Update(elapsed);

		m_entityNode->SetOrientation(Quaternion(Degree(GetYaw()), Vector3::UnitY));

		// Share of the way to its target the camera covers this frame, whatever the frame rate is. A
		// long hitch must not throw it past the target.
		constexpr float cameraFollowSpeed = 3.0f;
		const float follow = 1.0f - std::exp(-cameraFollowSpeed * elapsed);

		// Interpolate zoom
		if (std::fabsf(m_cameraNode->GetPosition().z - m_zoom) > FLT_EPSILON)
		{
			const float diff = m_zoom - m_cameraNode->GetPosition().z;
			const float step = diff * follow;
			m_cameraNode->Translate(Vector3::UnitZ * step, TransformSpace::Local);
		}

		// Interpolate offset
		if (!m_cameraAnchorNode->GetPosition().IsNearlyEqual(m_offset))
		{
			const Vector3 diff = m_offset - m_cameraAnchorNode->GetPosition();
			const Vector3 step = diff * follow;
			m_cameraAnchorNode->Translate(step, TransformSpace::World);
		}

		if (m_animationState)
		{
			m_animationState->AddTime(elapsed);
		}
	}

	StageView ModelFrame::GetStageView() const
	{
		StageView view;
		view.camera.distance = m_cameraNode->GetPosition().z;
		view.camera.height = m_cameraAnchorNode->GetPosition().y;
		view.fovY = m_camera->GetFOVy().GetValueRadians();
		view.modelScale = m_entityNode->GetScale().y;
		view.hasModel = m_entity != nullptr;

		const auto skeleton = m_entity ? m_entity->GetSkeleton() : nullptr;
		if (!skeleton)
		{
			return view;
		}

		// The bones are those of the last rendered pose, which is close enough for a soft shadow.
		const Vector3 right = m_cameraAnchorNode->GetOrientation() * Vector3::UnitX;
		const Vector3 towardsCamera = m_cameraAnchorNode->GetOrientation() * Vector3::UnitZ;
		const std::pair<const char*, const char*> feet[] = { { "foot_l", "ball_l" }, { "foot_r", "ball_r" } };
		for (const auto& [ankleName, ballName] : feet)
		{
			const Bone* ankle = skeleton->GetBone(ankleName);
			const Bone* ball = skeleton->GetBone(ballName);
			if (!ankle || !ball)
			{
				continue;
			}

			const Vector3 sole = (ankle->GetDerivedPosition() + ball->GetDerivedPosition()) * 0.5f;
			const Vector3 position = m_entityNode->GetOrientation() * (sole * view.modelScale);
			view.contacts[view.contactCount++] = { position.Dot(right), -position.Dot(towardsCamera) };
		}
		return view;
	}

	void ModelFrame::InvalidateModel()
	{
		m_modelInvalidated = true;
		Invalidate(false);
	}

	bool ModelFrame::ShouldAutoUpdateModel()
	{
		return m_autoUpdateModel;
	}

	bool ModelFrame::ShouldRenderModel()
	{
		if (m_autoUpdateModel)
		{
			return m_needsRedraw;
		}

		return m_modelInvalidated;
	}

	void ModelFrame::OnModelFileChanged(const Property& prop)
	{
		if (m_entity)
		{
			m_entityNode->DetachObject(*m_entity);
			m_scene.DestroyEntity(*m_entity);
			m_entity = nullptr;
			m_animationState = nullptr;
		}

		m_cameraNode->SetPosition(Vector3::UnitZ * GetZoom());
		m_cameraAnchorNode->SetPosition(m_offset);

		m_mesh = prop.GetValue().empty() ? nullptr : MeshManager::Get().Load(prop.GetValue());
		if (m_mesh)
		{
			m_entity = m_scene.CreateEntity("Preview", m_mesh);
			m_entityNode->AttachObject(*m_entity);

			RebindAnimationState();
		}

		// Invalidate the frame
		Invalidate(false);
	}

	void ModelFrame::OnYawChanged(const Property& prop)
	{
		SetYaw(std::atof(prop.GetValue().c_str()));
	}

	void ModelFrame::OnZoomChanged(const Property& prop)
	{
		SetZoom(std::atof(prop.GetValue().c_str()));
	}

	void ModelFrame::OnAnimationChanged(const Property& prop)
	{
		SetAnimation(prop.GetValue());
	}

	void ModelFrame::OnOffsetChanged(const Property& prop)
	{
		m_offset.x = std::atof(GetProperty("OffsetX")->GetValue().c_str());
		m_offset.y = std::atof(GetProperty("OffsetY")->GetValue().c_str());
		m_offset.z = std::atof(GetProperty("OffsetZ")->GetValue().c_str());
		Invalidate(false);
	}

	void ModelFrame::RebindAnimationState()
	{
		if (m_animationState)
		{
			m_animationState->SetEnabled(false);
			m_animationState = nullptr;
		}

		if (!m_entity || m_animation.empty())
		{
			return;
		}

		m_animationState = m_entity->GetAnimationState(m_animation);
		if (m_animationState)
		{
			m_animationState->SetWeight(1.0f);
			m_animationState->SetLoop(true);
			m_animationState->SetEnabled(true);
		}
	}

	void ModelFrame::OnAutoRenderChanged(const Property& prop)
	{
		m_autoUpdateModel = prop.GetBoolValue();
	}
}
