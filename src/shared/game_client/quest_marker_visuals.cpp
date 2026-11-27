// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "quest_marker_visuals.h"

#include "particle_params_cache.h"
#include "updraft_visuals.h"

#include "scene_graph/particle_emitter.h"
#include "scene_graph/scene.h"
#include "scene_graph/scene_node.h"

#include <algorithm>
#include <string>

namespace mmo
{
	namespace
	{
		/// A curtain of slowly drifting golden motes filling the marker volume. Uses the updraft's
		/// particle material, so no asset of its own is needed.
		ParticleSystemParameters MakeMarkerParameters(const ParticleSystemParameters& updraft, const Vector3& extents)
		{
			ParticleSystemParameters params = updraft;
			if (params.emitters.empty())
			{
				return params;
			}

			params.emitters.resize(1);
			EmitterParameters& e = params.emitters.front();
			e.shape = EmitterShape::Box;
			e.shapeExtents = extents;
			e.loop = true;
			e.warmupTime = 3.0f;
			const float volume = std::max(1.0f, extents.x * extents.y * extents.z);
			e.spawnRate = std::clamp(volume * 0.05f, 20.0f, 150.0f);
			e.maxParticles = static_cast<uint32>(e.spawnRate * 4.0f);
			e.minLifetime = 2.5f;
			e.maxLifetime = 4.0f;
			e.minVelocity = Vector3(-0.2f, -0.3f, -0.2f);
			e.maxVelocity = Vector3(0.2f, 0.3f, 0.2f);
			e.minStartSpeed = e.maxStartSpeed = 0.0f;
			e.gravity = Vector3::Zero;
			e.minStartSize = 0.25f;
			e.maxStartSize = 0.45f;
			e.noiseAmplitude = 0.4f;
			e.renderMode = ParticleRenderMode::BillboardFacing;
			e.colorOverLifetime = ColorCurve(Vector4(1.0f, 0.75f, 0.3f, 0.0f), Vector4(1.0f, 0.55f, 0.2f, 0.0f));
			std::vector<ColorKey> keys = e.colorOverLifetime.GetKeys();
			ColorKey mid = keys.front();
			mid.time = 0.5f;
			mid.color = Vector4(1.0f, 0.7f, 0.25f, 0.85f);
			keys.insert(keys.begin() + 1, mid);
			e.colorOverLifetime = ColorCurve(std::move(keys));
			return params;
		}
	}

	QuestMarkerVisuals::QuestMarkerVisuals(Scene& scene)
		: m_scene(scene)
	{
	}

	QuestMarkerVisuals::~QuestMarkerVisuals()
	{
		Clear();
	}

	void QuestMarkerVisuals::Show(const std::vector<QuestMarkerVolume>& markers)
	{
		Clear();

		const ParticleSystemParameters* source = LoadCachedParticleSystem(UpdraftVisuals::ColumnParticles);
		if (!source)
		{
			return;
		}

		static uint64 s_counter = 0;
		for (const QuestMarkerVolume& marker : markers)
		{
			const UpdraftVolume& v = marker.volume;
			const Vector3 extents = v.radius > 0.0f
				? Vector3(v.radius * 1.4f, v.radius * 1.4f, v.radius * 1.4f)
				: Vector3(v.halfExtents.x * 2.0f, v.halfExtents.y * 2.0f, v.halfExtents.z * 2.0f);

			const std::string name = "QuestMarker_" + std::to_string(s_counter++);
			Marker m;
			m.emitter = m_scene.CreateParticleEmitter(name);
			if (!m.emitter)
			{
				continue;
			}

			m.emitter->SetSystemParameters(MakeMarkerParameters(*source, extents));
			m.node = m_scene.GetRootSceneNode().CreateChildSceneNode(name + "_Node");
			m.node->SetPosition(v.center);
			m.node->SetOrientation(Quaternion(Radian(v.orientation), Vector3::UnitY));
			m.node->AttachObject(*m.emitter);
			m.emitter->Play();
			m.emitter->SetVisible(false);
			m.questId = marker.questId;
			m.objectiveIndex = marker.objectiveIndex;
			m_markers.push_back(m);
		}
	}

	void QuestMarkerVisuals::UpdateVisibility(const QuestField* log, const uint32 count)
	{
		for (Marker& marker : m_markers)
		{
			const bool visible = IsQuestMarkerVisibleInLog(log, count, marker.questId, marker.objectiveIndex);
			if (visible != marker.visible)
			{
				marker.visible = visible;
				marker.emitter->SetVisible(visible);
			}
		}
	}

	void QuestMarkerVisuals::Clear()
	{
		for (const Marker& marker : m_markers)
		{
			marker.emitter->Stop();
			m_scene.DestroyParticleEmitter(*marker.emitter);
			if (marker.node)
			{
				m_scene.DestroySceneNode(*marker.node);
			}
		}

		m_markers.clear();
	}
}
