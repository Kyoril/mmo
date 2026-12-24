// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "quest_marker_visuals.h"

#include "particle_params_cache.h"

#include "scene_graph/particle_emitter.h"
#include "scene_graph/scene.h"
#include "scene_graph/scene_node.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace mmo
{
	namespace
	{
		/// Length of the gate edge the particle system is authored for, in metres.
		constexpr float ReferenceEdgeLength = 10.0f;

		/// Stretches the authored edge to the length of this one, just as dense.
		ParticleSystemParameters FitToEdge(const ParticleSystemParameters& source, const QuestMarkerGateEdge& edge)
		{
			const float scale = std::max({ edge.extents.x, edge.extents.y, edge.extents.z }) / ReferenceEdgeLength;

			ParticleSystemParameters params = source;
			for (EmitterParameters& emitter : params.emitters)
			{
				emitter.shapeExtents.y *= scale;
				emitter.spawnRate *= scale;
				emitter.maxParticles = std::max(1u, static_cast<uint32>(std::ceil(static_cast<float>(emitter.maxParticles) * scale)));
			}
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

		const ParticleSystemParameters* source = LoadCachedParticleSystem(EdgeParticles);
		if (!source)
		{
			return;
		}

		static uint64 s_counter = 0;
		for (const QuestMarkerVolume& marker : markers)
		{
			const UpdraftVolume& v = marker.volume;
			if (v.radius > 0.0f)
			{
				// Only box markers have a flight direction to stand a gate across.
				continue;
			}

			Marker m;
			m.questId = marker.questId;
			m.objectiveIndex = marker.objectiveIndex;
			const Quaternion rotation(Radian(v.orientation), Vector3::UnitY);
			for (const QuestMarkerGateEdge& edge : GetQuestMarkerGateEdges(v))
			{
				const std::string name = "QuestMarker_" + std::to_string(s_counter++);
				ParticleSystem* emitter = m_scene.CreateParticleEmitter(name);
				if (!emitter)
				{
					continue;
				}

				emitter->SetSystemParameters(FitToEdge(*source, edge));
				SceneNode* node = m_scene.GetRootSceneNode().CreateChildSceneNode(name + "_Node");
				node->SetPosition(v.center + rotation * edge.offset);
				// The authored light streams upwards.
				node->SetOrientation(rotation * Vector3::UnitY.GetRotationTo(edge.direction));
				node->AttachObject(*emitter);
				emitter->SetVisible(false);
				m.emitters.push_back(emitter);
				m.nodes.push_back(node);
			}

			m_markers.push_back(std::move(m));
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
				for (ParticleSystem* emitter : marker.emitters)
				{
					// Stopped while hidden: no hidden simulation, and no lingering motes once shown again.
					if (visible)
					{
						emitter->Play();
					}
					else
					{
						emitter->Stop();
					}
					emitter->SetVisible(visible);
				}
			}
		}
	}

	void QuestMarkerVisuals::Clear()
	{
		for (const Marker& marker : m_markers)
		{
			for (ParticleSystem* emitter : marker.emitters)
			{
				emitter->Stop();
				m_scene.DestroyParticleEmitter(*emitter);
			}
			for (SceneNode* node : marker.nodes)
			{
				m_scene.DestroySceneNode(*node);
			}
		}

		m_markers.clear();
	}
}
