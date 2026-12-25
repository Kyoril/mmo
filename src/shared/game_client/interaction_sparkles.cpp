// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "interaction_sparkles.h"

#include "particle_params_cache.h"

#include "scene_graph/particle_emitter.h"
#include "scene_graph/scene.h"
#include "scene_graph/scene_node.h"

#include <algorithm>
#include <cmath>

namespace mmo
{
	InteractionSparkles::InteractionSparkles(Scene& scene, SceneNode& parent, const String& name, const InteractionSparkleArea& area)
		: m_scene(scene)
	{
		m_emitter = m_scene.CreateParticleEmitter(name);
		if (!m_emitter)
		{
			return;
		}

		m_node = parent.CreateChildSceneNode(name + "_Node");
		m_node->AttachObject(*m_emitter);
		Fit(area);
	}

	InteractionSparkles::~InteractionSparkles()
	{
		if (m_emitter)
		{
			m_emitter->Stop();
			m_scene.DestroyParticleEmitter(*m_emitter);
		}

		if (m_node)
		{
			m_scene.DestroySceneNode(*m_node);
		}
	}

	void InteractionSparkles::Fit(const InteractionSparkleArea& area)
	{
		const ParticleSystemParameters* source = LoadCachedParticleSystem(Particles);
		if (!m_emitter || !source)
		{
			return;
		}

		const float width = area.radius / SparkleReferenceRadius;
		const float height = area.height / SparkleReferenceHeight;
		const float density = GetSparkleDensity(area);

		ParticleSystemParameters params = *source;
		for (EmitterParameters& emitter : params.emitters)
		{
			if (emitter.shape == EmitterShape::Cylinder)
			{
				emitter.shapeExtents = Vector3(emitter.shapeExtents.x * width, emitter.shapeExtents.y * height, emitter.shapeExtents.z * width);
			}

			emitter.offset = Vector3(emitter.offset.x * width, emitter.offset.y * height, emitter.offset.z * width);
			emitter.spawnRate *= density;
			emitter.maxParticles = std::max(1u, static_cast<uint32>(std::ceil(static_cast<float>(emitter.maxParticles) * density)));
		}

		m_node->SetPosition(area.base);
		m_emitter->SetSystemParameters(params);
		m_emitter->Play();
	}
}
