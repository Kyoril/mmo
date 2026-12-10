// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "quest_marker_visuals.h"


#include "scene_graph/particle_emitter.h"
#include "scene_graph/scene.h"
#include "scene_graph/scene_node.h"

#include <algorithm>
#include <string>

namespace mmo
{
	namespace
	{
		/// Light streaming along one gate edge: elongated soft glow streaks flowing in the edge's
		/// direction, white-gold so they stand apart from the orange ambient motes. Built from
		/// defaults: copying another system would carry over its forces.
		ParticleSystemParameters MakeEdgeParameters(const QuestMarkerGateEdge& edge)
		{
			ParticleSystemParameters params;
			EmitterParameters e;
			e.name = "QuestMarkerGate";
			e.simulationSpace = SimulationSpace::World;
			e.loop = true;
			e.warmupTime = 3.0f;
			e.shape = EmitterShape::Box;
			e.shapeExtents = edge.extents;
			const float length = std::max({ edge.extents.x, edge.extents.y, edge.extents.z });
			e.spawnRate = std::clamp(length * 3.0f, 20.0f, 90.0f);
			e.maxParticles = static_cast<uint32>(e.spawnRate * 3.0f);
			e.minLifetime = 1.6f;
			e.maxLifetime = 2.4f;
			e.minVelocity = edge.velocity * 0.8f;
			e.maxVelocity = edge.velocity * 1.2f;
			e.gravity = Vector3::Zero;
			e.minStartSize = 0.35f;
			e.maxStartSize = 0.55f;
			e.renderMode = ParticleRenderMode::Stretched;
			e.lengthScale = 1.6f;
			e.materialName = "Particles/Particle_Glow.hmi";
			e.colorOverLifetime = ColorCurve(std::vector<ColorKey>{
				ColorKey{ 0.0f, Vector4(1.0f, 0.97f, 0.85f, 0.0f), Vector4::Zero, Vector4::Zero, 0 },
				ColorKey{ 0.25f, Vector4(1.0f, 0.96f, 0.8f, 1.0f), Vector4::Zero, Vector4::Zero, 0 },
				ColorKey{ 0.8f, Vector4(1.0f, 0.92f, 0.7f, 0.8f), Vector4::Zero, Vector4::Zero, 0 },
				ColorKey{ 1.0f, Vector4(1.0f, 0.9f, 0.65f, 0.0f), Vector4::Zero, Vector4::Zero, 0 } });
			params.emitters.push_back(e);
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

				QuestMarkerGateEdge rotated = edge;
				rotated.velocity = rotation * edge.velocity;
				emitter->SetSystemParameters(MakeEdgeParameters(rotated));
				SceneNode* node = m_scene.GetRootSceneNode().CreateChildSceneNode(name + "_Node");
				node->SetPosition(v.center + rotation * edge.offset);
				node->SetOrientation(rotation);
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
