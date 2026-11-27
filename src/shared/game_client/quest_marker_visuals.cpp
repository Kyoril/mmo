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
		/// A curtain of slowly drifting white-gold motes (distinct from the orange ambient motes) filling the marker volume, drawn with the soft
		/// glow sprite (the updraft's streak sprite turns into hard squares at this size).
		ParticleSystemParameters MakeMarkerParameters(const Vector3& extents)
		{
			// Built from defaults: copying another system would carry over its forces (swirl,
			// radial acceleration) and scatter the motes far outside the volume.
			ParticleSystemParameters params;
			EmitterParameters e;
			e.name = "QuestMarker";
			e.simulationSpace = SimulationSpace::World;
			e.loop = true;
			e.warmupTime = 3.0f;
			e.shape = EmitterShape::Box;
			e.shapeExtents = extents;
			const float area = std::max(1.0f, extents.y * std::max(extents.x, extents.z));
			e.spawnRate = std::clamp(area * 0.25f, 30.0f, 160.0f);
			e.maxParticles = static_cast<uint32>(e.spawnRate * 4.0f);
			e.minLifetime = 2.5f;
			e.maxLifetime = 3.5f;
			e.minVelocity = Vector3(-0.05f, -0.15f, -0.05f);
			e.maxVelocity = Vector3(0.05f, 0.15f, 0.05f);
			e.gravity = Vector3::Zero;
			e.minStartSize = 0.12f;
			e.maxStartSize = 0.25f;
			e.renderMode = ParticleRenderMode::BillboardFacing;
			e.materialName = "Particles/Particle_Glow.hmi";
			e.colorOverLifetime = ColorCurve(std::vector<ColorKey>{
				ColorKey{ 0.0f, Vector4(1.0f, 0.97f, 0.82f, 0.0f), Vector4::Zero, Vector4::Zero, 0 },
				ColorKey{ 0.5f, Vector4(1.0f, 0.95f, 0.75f, 0.9f), Vector4::Zero, Vector4::Zero, 0 },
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
			// A thin curtain across the flight, in the middle of the volume: the volume is deep along
			// the flight (so the server sees the player inside it), the curtain shows where it is.
			Vector3 extents = v.radius > 0.0f
				? Vector3(v.radius * 1.4f, v.radius * 1.4f, v.radius * 1.4f)
				: Vector3(v.halfExtents.x * 2.0f, v.halfExtents.y * 2.0f, v.halfExtents.z * 2.0f);
			if (v.radius <= 0.0f)
			{
				if (extents.x <= extents.z)
				{
					extents.x = 0.6f;
				}
				else
				{
					extents.z = 0.6f;
				}
			}

			const std::string name = "QuestMarker_" + std::to_string(s_counter++);
			Marker m;
			m.emitter = m_scene.CreateParticleEmitter(name);
			if (!m.emitter)
			{
				continue;
			}

			m.emitter->SetSystemParameters(MakeMarkerParameters(extents));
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
