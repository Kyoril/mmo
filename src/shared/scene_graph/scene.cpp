// Copyright (C) 2019 - 2026, Kyoril. All rights reserved.

#include "scene.h"

#include <algorithm>
#include <cstring>
#include <ranges>

#include "camera.h"
#include "debug_geometry.h"
#include "graphics/g_buffer.h"
#include "material_manager.h"
#include "mesh_manager.h"
#include "preview_lighting.h"
#include "render_operation.h"
#include "world_model_instance.h"

#include "light.h"
#include "base/clock.h"
#include "base/macros.h"
#include "base/profiler.h"
#include "base/task_system.h"
#include "octree_scene.h"
#include "graphics/graphics_device.h"
#include "log/default_log_levels.h"


namespace mmo
{
	bool Scene::s_drawMerging = true;
	bool Scene::s_occlusionCulling = false;
	bool Scene::s_figureShadowMerging = true;
	bool Scene::s_modelShadowMerging = true;
	float Scene::s_depthPrepassDistance = 0.0f;

	void SceneQueuedRenderableVisitor::Visit(RenderablePass& rp)
	{
	}

	bool SceneQueuedRenderableVisitor::Visit(const Pass& p)
	{
		return true;
	}

	void SceneQueuedRenderableVisitor::Visit(Renderable& r, const uint32 groupId)
	{
		targetScene->RenderSingleObject(r, groupId);
	}

	struct alignas(16) PsCameraConstantBuffer
	{
		// MUST stay field-for-field in sync with CameraBuffer in AtmosphereCommon.hlsli and the
		// CameraParameters cbuffer emitted by MaterialCompilerHlsl.
		Vector3 cameraPosition;
		float fogDensity;			// 0 when fog is disabled
		float fogHeightFalloff;
		Vector3 fogTint;
		Matrix4 inverseViewMatrix;
		float time;
		float fogBaseHeight;
		float fogAnisotropy;
		float _cameraPadding0;

		// Forward lighting, populated from the scene's primary directional light.
		Vector3 sunDirection;		// World-space direction *toward* the sun (normalised)
		float sunIntensity;
		Vector3 sunColor;
		float forwardOutputLinear;	// 1 = forward materials skip tone mapping (DeferredRenderer's forward pass)
		Vector3 ambientColor;
		float forwardExposure;		// Exposure the TonemapPass will apply; 1 outside the deferred forward pass

		// Sun light inside the fog.
		Vector3 sunScatterColor;
		float shaftStrength;

		// Distance fog, blended over the height fog.
		Vector3 distanceFogColor;
		float distanceFogOpacity;	// 0 = off
		float distanceFogStart;
		float distanceFogInverseRange;
		float distanceFogSkyBand;
		float _cameraPadding1;
	};

	static_assert(sizeof(PsCameraConstantBuffer) == 208, "PsCameraConstantBuffer must match the 208-byte HLSL CameraBuffer layout");

	Scene::Scene()
	{
		m_renderQueue = std::make_unique<RenderQueue>();
		m_psCameraBuffer = GraphicsDevice::Get().CreateConstantBuffer(sizeof(PsCameraConstantBuffer), nullptr);
	}

	void Scene::Clear()
	{
		// Debug geometry owns a scene node and a manual render object and destroys them through
		// the scene, so it has to go while both still exist.
		m_debugGeometry.reset();

		m_cameras.clear();
		m_entities.clear();
		m_manualRenderObjects.clear();
		m_lights.clear();
		m_particleEmitters.clear();
		m_worldModelInstances.clear();

		m_sceneNodes.clear();
		m_rootNode = nullptr;
	}

	IDebugGeometry& Scene::GetDebugGeometry()
	{
		if (!m_debugGeometry)
		{
			m_debugGeometry = std::make_unique<DebugGeometry>(*this);
		}

		return *m_debugGeometry;
	}

	Camera* Scene::CreateCamera(const String& name)
	{
		ASSERT(!name.empty());
		ASSERT(m_cameras.find(name) == m_cameras.end());

		auto camera = std::make_unique<Camera>(name);
		camera->SetScene(this);

		const auto insertedCamIt = 
			m_cameras.emplace(Cameras::value_type(name, std::move(camera)));

		auto* cam = insertedCamIt.first->second.get();

		return cam;
	}

	void Scene::DestroyCamera(const Camera& camera)
	{
		DestroyCamera(camera.GetName());
	}

	void Scene::DestroyCamera(const String& name)
	{
		if (const auto cameraIt = m_cameras.find(name); cameraIt != m_cameras.end())
		{
			m_cameras.erase(cameraIt);
		}
	}

	void Scene::DestroyEntity(const Entity& entity)
	{
		const auto entityIt = m_entities.find(entity.GetName());
		if (entityIt != m_entities.end())
		{
			m_entities.erase(entityIt);
		}
	}

	void Scene::DestroySceneNode(const SceneNode& sceneNode)
	{
		ASSERT(&sceneNode != m_rootNode);

		const auto nodeIt = m_sceneNodes.find(sceneNode.GetName());
		if (nodeIt != m_sceneNodes.end())
		{
			m_sceneNodes.erase(nodeIt);
		}
	}

	Light& Scene::CreateLight(const String& name, LightType type)
	{
		auto light = std::make_unique<Light>(name, type);
		light->SetScene(this);

		auto [iterator, inserted] = m_lights.emplace(name, std::move(light));
		return *iterator->second.get();
	}

	void Scene::DestroyLight(const Light& light)
	{
		const auto lightIt = m_lights.find(light.GetName());
		if (lightIt != m_lights.end())
		{
			m_lights.erase(lightIt);
		}
	}

	ParticleEmitter* Scene::CreateParticleEmitter(const String& name)
	{
		ASSERT(!name.empty());
		ASSERT(m_particleEmitters.find(name) == m_particleEmitters.end());

		auto emitter = std::make_unique<ParticleEmitter>(name, GraphicsDevice::Get());
		emitter->SetScene(this);

		auto [iterator, inserted] = m_particleEmitters.emplace(name, std::move(emitter));
		return iterator->second.get();
	}

	void Scene::DestroyParticleEmitter(const ParticleEmitter& emitter)
	{
		DestroyParticleEmitter(emitter.GetName());
	}

	void Scene::DestroyParticleEmitter(const String& name)
	{
		const auto emitterIt = m_particleEmitters.find(name);
		if (emitterIt != m_particleEmitters.end())
		{
			m_particleEmitters.erase(emitterIt);
		}
	}

	std::vector<ParticleEmitter*> Scene::GetAllParticleEmitters() const
	{
		std::vector<ParticleEmitter*> emitters;
		emitters.reserve(m_particleEmitters.size());

		for (const auto& [name, emitter] : m_particleEmitters)
		{
			emitters.push_back(emitter.get());
		}

		return emitters;
	}

	RibbonTrail* Scene::CreateRibbonTrail(const String& name)
	{
		ASSERT(!name.empty());
		ASSERT(m_ribbonTrails.find(name) == m_ribbonTrails.end());

		auto trail = std::make_unique<RibbonTrail>(name, GraphicsDevice::Get());
		trail->SetScene(this);

		auto [iterator, inserted] = m_ribbonTrails.emplace(name, std::move(trail));
		return iterator->second.get();
	}

	void Scene::DestroyRibbonTrail(const RibbonTrail& trail)
	{
		DestroyRibbonTrail(trail.GetName());
	}

	void Scene::DestroyRibbonTrail(const String& name)
	{
		const auto trailIt = m_ribbonTrails.find(name);
		if (trailIt != m_ribbonTrails.end())
		{
			m_ribbonTrails.erase(trailIt);
		}
	}

	std::vector<RibbonTrail*> Scene::GetAllRibbonTrails() const
	{
		std::vector<RibbonTrail*> trails;
		trails.reserve(m_ribbonTrails.size());

		for (const auto& [name, trail] : m_ribbonTrails)
		{
			trails.push_back(trail.get());
		}

		return trails;
	}

	bool Scene::HasEntity(const String& name) const
	{
		return m_entities.find(name) != m_entities.end();
	}

	Entity* Scene::GetEntity(const String& name) const
	{
		const auto entityIt = m_entities.find(name);
		ASSERT(entityIt != m_entities.end());
		return entityIt->second.get();
	}

	Camera* Scene::GetCamera(const String& name)
	{
		const auto cameraIt = m_cameras.find(name);
		ASSERT(cameraIt != m_cameras.end());
		
		return cameraIt->second.get();
	}

	Camera* Scene::GetCamera(uint32 index) const
	{
		if (index >= m_cameras.size())
		{
			return nullptr;
		}

		auto it = m_cameras.begin();
		std::advance(it, index);

		ASSERT(it != m_cameras.end());
		return it->second.get();
	}

	bool Scene::HasCamera(const String& name)
	{
		return m_cameras.find(name) != m_cameras.end();
	}

	void Scene::DestroyAllCameras()
	{
		m_cameras.clear();
	}

	void Scene::Render(Camera& camera, PixelShaderType shaderType)
	{
		PROFILE_SCOPE("Scene::Render");

		m_pixelShaderType = shaderType;

		auto& gx = GraphicsDevice::Get();

		m_activeCamera = &camera;

		ASSERT(m_psCameraBuffer);

		// Update ps constant buffer
		RefreshCameraBuffer(camera);

		// Vertex wave materials read the time from it in the vertex shader. Nothing else binds this
		// vertex register, and a D3D11 binding persists across draws, so once per pass is enough.
		m_psCameraBuffer->BindToStage(ShaderType::VertexShader, kCameraParametersVsSlot);

		m_renderableVisitor.targetScene = this;
		m_renderableVisitor.scissoring = false;

		UpdateSceneGraph();

		// In the deferred renderer, scene.Render is called twice per frame:
		//   1. GBuffer pass  (m_forwardTransparentOnly = false) – builds the render queue and renders opaque geometry.
		//   2. Forward transparent pass (m_forwardTransparentOnly = true) – renders only transparent groups.
		//
		// We must NOT rebuild the render queue during the transparent pass.  If we did,
		// PopulateRenderQueue would be called a second time for every visible object in the
		// same frame.  For terrain tiles this is catastrophic: the occlusion-culling state
		// machine (consecutive-occluded-frame counter, skipped-frame counter, TryGetResult)
		// runs twice per real frame, which:
		//   • Halves the effective OcclusionGraceFrames threshold (tiles get culled twice as fast).
		//   • Consumes the pending GPU query result in the forward pass so the next G-buffer
		//     pass finds no result and the tile stays frozen in its culled state.
		//   • Causes the "flicker every other frame / does not recover" artifact at the horizon.
		//
		// The forward transparent pass reuses the queue that was built during the G-buffer pass.
		// RenderVisibleObjects already skips groups < Transparent when m_forwardTransparentOnly,
		// so only particles, ribbon trails, and other transparent renderables are drawn.
		if (!m_frozen && !m_forwardTransparentOnly && !m_reuseRenderQueue)
		{
			// Particle emitters and ribbon trails are *simulation*, not rendering — the game
			// update drives them via UpdateSimulation() once per frame (see WorldState::OnIdle).
			// For scenes whose owner does not call it (editor previews, login screen), fall back
			// to running it inline during the primary opaque queue-build pass, and never during
			// the shadow cascade passes (which would otherwise re-simulate and re-sort every
			// emitter up to NUM_SHADOW_CASCADES extra times each frame). A shadow cascade pass
			// is a ShadowMap-typed pass that is not the main-view depth pre-pass.
			const bool isShadowCascadePass = (shaderType == PixelShaderType::ShadowMap) && !m_depthPrepass;
			if (!isShadowCascadePass && !m_simulationExternallyDriven)
			{
				const bool externallyDriven = false;
				UpdateSimulationImpl(externallyDriven);
			}

			// The depth pre-pass renders with the ShadowMap pixel shader but must capture the full
			// visible set (not just shadow casters) so the G-Buffer pass can reuse the same queue.
			const bool onlyShadowCasters = (shaderType == PixelShaderType::ShadowMap) && !m_depthPrepass;
			QueueVisibleObjects(camera, onlyShadowCasters);
		}
		
		// Clear current render target
		gx.SetFillMode(camera.GetFillMode());

		// Depth state: opaque passes write depth; the forward transparent pass
		// depth-tests against the GBuffer depth but must not overwrite it.
		gx.SetDepthEnabled(true);
		gx.SetDepthWriteEnabled(!m_forwardTransparentOnly);
		gx.SetDepthTestComparison(DepthTestMethod::Less);

		gx.SetTransformMatrix(World, Matrix4::Identity);
		gx.SetTransformMatrix(Projection, camera.GetProjectionMatrix());
		gx.SetTransformMatrix(View, camera.GetViewMatrix());

		RenderVisibleObjects();

		m_activeCamera = nullptr;
	}

	void Scene::QueueVisibleObjects(Camera& camera, const bool onlyShadowCasters)
	{
		PrepareRenderQueue();

		// Update portal culling for all WorldModelInstances BEFORE FindVisibleObjects
		// so that entity visibility is set correctly before octree traversal.
		//
		// A camera inside an interior room of one world model sees the rest of the world only
		// through that room's doors: every other instance is then culled against the door frustums.
		{
			PROFILE_SCOPE("World models: culling");

			const PortalFrustum cameraFrustum = PortalFrustum::FromCamera(camera);
			PortalInteriorView& interiorView = m_interiorView;
			WorldModelInstance* interiorOwner = nullptr;
			m_interiorViewCamera = nullptr;
			for (auto* wmi : m_worldModelInstances)
			{
				if (wmi && wmi->DetectInteriorView(cameraFrustum, interiorView))
				{
					interiorOwner = wmi;
					m_interiorViewCamera = &camera;
					break;
				}
			}

			for (auto* wmi : m_worldModelInstances)
			{
				if (wmi)
				{
					wmi->UpdatePortalCulling(camera, cameraFrustum, (interiorOwner && wmi != interiorOwner) ? &interiorView : nullptr);
				}
			}
		}

		// Out of enclosed rooms nothing of the world is seen but what the doors show. A shadow camera is not
		// limited: what it does not draw would let the sun into the rooms.
		GetRenderQueue().SetInteriorView(onlyShadowCasters ? nullptr : GetEnclosedView(camera));
		GetRenderQueue().SetOcclusionCulling(&camera == m_occlusionCamera && !onlyShadowCasters);
		FindVisibleObjects(camera, onlyShadowCasters);
		GetRenderQueue().SetOcclusionCulling(false);
		GetRenderQueue().SetInteriorView(nullptr);

		// Effects and ribbons are drawn by a forward pass after the lighting, never into a shadow map.
		if (!onlyShadowCasters)
		{
			QueueEffects(camera);
		}
	}

	void Scene::BeginOcclusionCulling(const Camera& camera)
	{
		// Frozen culling shows from outside what was visible
		if (!s_occlusionCulling || m_frozen)
		{
			return;
		}

		m_occlusionCamera = &camera;
		m_occlusionCuller.BeginView(camera.GetDerivedPosition());
	}

	void Scene::EndOcclusionCulling(const Camera& camera)
	{
		if (m_occlusionCamera != &camera)
		{
			return;
		}

		m_occlusionCuller.Test(GraphicsDevice::Get(), camera);
		m_occlusionCamera = nullptr;
	}

	void Scene::UpdateSceneGraph()
	{
		PROFILE_SCOPE("UpdateSceneGraph");

		GetRootSceneNode().Update(true, false);
	}

	void Scene::UpdateSimulation()
	{
		const bool externallyDriven = true;
		UpdateSimulationImpl(externallyDriven);
	}

	void Scene::UpdateSimulationImpl(const bool externallyDriven)
	{
		PROFILE_SCOPE("ParticleEmitters::Update");

		m_simulationExternallyDriven |= externallyDriven;

		// Compute a single shared deltaTime for all particle systems this frame.
		const auto particleNow = RenderClock::Now();
		float particleDelta = 0.0f;
		if (m_particleTimerInitialized)
		{
			particleDelta = std::chrono::duration_cast<std::chrono::microseconds>(
				particleNow - m_lastParticleUpdate).count() / 1000000.0f;
		}
		m_lastParticleUpdate = particleNow;
		m_particleTimerInitialized = true;

		UpdateParticles(particleDelta);

		for (auto& [name, trail] : m_ribbonTrails)
		{
			trail->Update();
		}
	}

	void Scene::UpdateParticles(const float deltaTime)
	{
		const Camera* camera = GetCamera(static_cast<uint32>(0));

		m_simulatedParticles.clear();
		m_seenParticles.clear();
		for (auto& [name, system] : m_particleEmitters)
		{
			// Those advance themselves, like the one in the particle editor.
			if (!system->IsAutoUpdate())
			{
				continue;
			}

			bool seen = system->IsVisible();
			if (camera)
			{
				ParticleDetail detail = particle_lod::GetDetail(system->GetReach(),
					(system->GetDerivedPosition() - camera->GetDerivedPosition()).GetLength());
				detail.density *= particle_lod::GetOptionDensity(system->GetAudience(), m_particleQuality);
				system->SetDetail(detail);

				seen = seen && detail.drawn && (!system->HasSimulated() || camera->IsVisible(system->GetGenerousBounds()));
			}

			// Nobody sees the difference if the others move in steps. They still have to move: a one-shot effect has to
			// come to its end, and the box that decides whether an effect is in view has to be right.
			if (!seen && system->HasSimulated() && system->GetDeferredTime() + deltaTime < UnseenParticleInterval)
			{
				system->Defer(deltaTime);
				continue;
			}

			system->PrepareSimulation(deltaTime);
			m_simulatedParticles.push_back(system.get());
			if (seen)
			{
				m_seenParticles.push_back(system.get());
			}
		}

		// Serial when the TaskSystem is uninitialized, e.g. in the editor.
		{
			PROFILE_SCOPE("Particles: simulation");
			TaskSystem::Get().ParallelFor(m_simulatedParticles.size(), 1, [this](const size_t begin, const size_t end)
			{
				for (size_t i = begin; i < end; ++i)
				{
					m_simulatedParticles[i]->RunSimulation();
				}
			});
		}

		if (camera)
		{
			if (!m_particleGeometry)
			{
				m_particleGeometry = std::make_unique<ParticleGeometry>(GraphicsDevice::Get());
			}

			m_particleGeometry->Begin(*camera);
			for (ParticleSystem* system : m_seenParticles)
			{
				system->AddTo(*m_particleGeometry);
			}
			m_particleGeometry->Build();
		}
	}

	void Scene::QueueEffects(const Camera& camera)
	{
		const PortalInteriorView* interiorView = GetEnclosedView(camera);
		const auto isInView = [&camera, interiorView](const MovableObject& effect)
		{
			return effect.IsVisible()
				&& (RenderDebugFilter::hiddenInView.empty() || !RenderDebugFilter::Contains(RenderDebugFilter::hiddenInView, effect.GetMovableType()))
				&& camera.IsVisible(effect.GetWorldBoundingBox(true))
				&& (!interiorView || interiorView->CanSee(effect.GetWorldBoundingBox(false)));
		};

		for (const auto& [name, system] : m_particleEmitters)
		{
			if (isInView(*system))
			{
				system->Queue(GetRenderQueue());
			}
		}

		for (const auto& [name, trail] : m_ribbonTrails)
		{
			if (isInView(*trail))
			{
				trail->Queue(GetRenderQueue());
			}
		}
	}

	MaterialPtr Scene::GetDefaultMaterial()
	{
		// Create default material
		if (!m_defaultMaterial)
		{
			m_defaultMaterial = MaterialManager::Get().Load("Models/Default.hmat");
			ASSERT(m_defaultMaterial);
		}

		return m_defaultMaterial;
	}

	std::vector<Light*> Scene::GetAllLights() const
	{
		std::vector<Light*> lights;
		lights.reserve(m_lights.size());

		for (const auto& [name, light] : m_lights)
		{
			lights.push_back(light.get());
		}

		return lights;
	}

	float Scene::GetFlickerTime()
	{
		if (RenderClock::IsFixed())
		{
			return RenderClock::GetFixedSeconds();
		}

		// Wrapped before the conversion: a float cannot hold an absolute time stamp in milliseconds
		return static_cast<float>(GetAsyncTimeMs() % 3600000) / 1000.0f;
	}

	void Scene::GatherVisibleLights(const Camera& camera, uint32 maxLights, std::vector<VisibleLightInfo>& visibleLights)
	{
		// Reset statistics
		m_lightRenderStats = LightRenderStats{};
		m_lightRenderStats.totalLightsInScene = static_cast<uint32>(m_lights.size());

		visibleLights.clear();
		visibleLights.reserve(m_lights.size());

		const Vector3 cameraPosition = camera.GetDerivedPosition();
		const float flickerTime = GetFlickerTime();
		const PortalInteriorView* interiorView = GetEnclosedView(camera);

		// Gather all visible lights
		for (const auto& [name, light] : m_lights)
		{
			if (!light->IsVisible())
			{
				continue;
			}

			VisibleLightInfo info;
			info.light = light.get();
			info.type = light->GetType();
			info.color = Vector3(light->GetColor().x, light->GetColor().y, light->GetColor().z);
			info.intensity = light->GetFlickeredIntensity(flickerTime);
			info.range = light->GetRange();
			info.castsShadows = light->IsCastingShadows();
			info.fogScattering = light->GetFogScattering();

			// Handle different light types
			if (info.type == LightType::Directional)
			{
				// Directional lights are always visible (no position-based culling)
				info.position = Vector3::Zero;
				info.direction = light->GetDerivedDirection();
				info.innerConeAngle = 0.0f;
				info.outerConeAngle = 0.0f;
				info.priority = 1000.0f;  // Directional lights have highest priority
				++m_lightRenderStats.directionalLights;
			}
			else
			{
				info.position = light->GetDerivedPosition();

				// Frustum culling for point and spot lights
				const Sphere lightSphere(info.position, info.range);
				if (!camera.IsVisible(lightSphere))
				{
					continue;  // Light is outside the view frustum
				}

				const Vector3 halfExtent(info.range, info.range, info.range);
				if (interiorView && !interiorView->CanSee(AABB(info.position - halfExtent, info.position + halfExtent)))
				{
					continue;  // Light reaches nothing that is seen from inside the rooms
				}

				if (info.type == LightType::Point)
				{
					info.direction = Vector3(0.0f, -1.0f, 0.0f);  // Default direction for point lights
					info.innerConeAngle = 0.0f;
					info.outerConeAngle = 0.0f;
					++m_lightRenderStats.pointLights;
				}
				else // Spot light
				{
					info.direction = light->GetDerivedDirection();
					info.innerConeAngle = light->GetInnerConeAngle();
					info.outerConeAngle = light->GetOuterConeAngle();
					++m_lightRenderStats.spotLights;
				}

				// Calculate priority based on distance and range
				info.priority = CalculateLightPriority(*light, cameraPosition);
			}

			if (info.castsShadows)
			{
				++m_lightRenderStats.shadowCastingLights;
			}

			visibleLights.push_back(info);
		}

		m_lightRenderStats.visibleLights = static_cast<uint32>(visibleLights.size());

		// Sort by priority (higher priority first)
		// Directional lights always come first, then by calculated priority
		std::sort(visibleLights.begin(), visibleLights.end(), 
			[](const VisibleLightInfo& a, const VisibleLightInfo& b)
			{
				// Directional lights always first
				if (a.type == LightType::Directional && b.type != LightType::Directional)
				{
					return true;
				}
				if (a.type != LightType::Directional && b.type == LightType::Directional)
				{
					return false;
				}
				// Then sort by priority (higher first)
				return a.priority > b.priority;
			});

		// Limit the number of lights if requested
		if (maxLights > 0 && visibleLights.size() > maxLights)
		{
			visibleLights.resize(maxLights);
		}

		m_lightRenderStats.lightsRendered = static_cast<uint32>(visibleLights.size());
	}

	float Scene::CalculateLightPriority(const Light& light, const Vector3& cameraPosition) const
	{
		// Priority factors:
		// 1. Distance from camera (closer = higher priority)
		// 2. Light range (larger range = higher priority)
		// 3. Light intensity (brighter = higher priority)

		const Vector3 lightPosition = light.GetDerivedPosition();
		const float distanceSquared = (lightPosition - cameraPosition).GetSquaredLength();
		const float range = light.GetRange();
		const float intensity = light.GetIntensity();

		// Avoid division by zero
		const float distance = std::sqrt(distanceSquared) + 0.001f;

		// Priority formula:
		// - Closer lights get higher priority (inverse distance)
		// - Larger lights get higher priority (range factor)
		// - Brighter lights get higher priority (intensity factor)
		// - Lights within their range get a bonus
		const float distanceFactor = range / distance;
		const float rangeFactor = range * 0.1f;  // Normalize range contribution
		const float intensityFactor = intensity;

		// If the camera is within the light's range, give it a significant priority boost
		const float withinRangeBonus = (distance < range) ? 10.0f : 1.0f;

		return (distanceFactor + rangeFactor + intensityFactor) * withinRangeBonus;
	}

	void Scene::QueueAnimationUpdate(Entity& entity)
	{
		// Duplicate submissions must not evaluate the same SkeletonInstance concurrently.
		if (entity.TryMarkQueuedForAnimationUpdate())
		{
			m_pendingAnimationUpdates.push_back(&entity);
		}
	}

	void Scene::ProcessPendingAnimationUpdates()
	{
		if (m_pendingAnimationUpdates.empty())
		{
			return;
		}

		PROFILE_SCOPE("Scene::AnimationUpdates");

		// Main-thread pre-pass: primes the shared animation caches (keyframe index maps,
		// splines, base keyframes) and creates/sizes each entity's bone matrix buffer.
		for (Entity* entity : m_pendingAnimationUpdates)
		{
			entity->PrepareAnimationSampling();
		}

		// Pose evaluation is per-entity independent (each entity owns its SkeletonInstance)
		// and pure CPU after the pre-pass.
		auto& entities = m_pendingAnimationUpdates;
		TaskSystem::Get().ParallelFor(entities.size(), 1, [&entities](const size_t begin, const size_t end)
		{
			for (size_t i = begin; i < end; ++i)
			{
				entities[i]->ComputeBoneMatrices();
			}
		});

		// Opt-in race detector (flip in the debugger): serially re-evaluates every pose and
		// compares bit-for-bit with the parallel result. The math is deterministic, so any
		// mismatch means a data race in the worker path.
		static volatile bool s_verifyParallelBoneEval = false;
		if (s_verifyParallelBoneEval)
		{
			for (Entity* entity : m_pendingAnimationUpdates)
			{
				ASSERT(entity->VerifySerialBoneMatrices());
			}
		}

		// GPU constant buffer uploads must stay on the main thread.
		for (Entity* entity : m_pendingAnimationUpdates)
		{
			entity->UploadBoneMatrices();
			entity->ClearQueuedForAnimationUpdate();
		}

		m_pendingAnimationUpdates.clear();
	}

	void Scene::RenderVisibleObjects()
	{
		PROFILE_SCOPE("RenderVisibleObjects");

		// Compute bone matrices for every skinned entity queued during this pass's queue
		// build, in parallel, before any draw call needs them.
		ProcessPendingAnimationUpdates();

		m_renderQueue->SortByMaterial();

		for (auto& queue = GetRenderQueue(); auto& [groupId, group] : queue)
		{
			// Shadow maps skip background/sky groups (they have no geometry to cast shadows).
			if (m_pixelShaderType == PixelShaderType::ShadowMap && groupId < RenderQueueGroupId::WorldGeometry1)
			{
				continue;
			}

			// GBuffer and ShadowMap passes only render opaque geometry.
			// Transparent objects (Transparent group and above) are handled by a
			// dedicated forward pass after deferred lighting.
			if ((m_pixelShaderType == PixelShaderType::GBuffer || m_pixelShaderType == PixelShaderType::ShadowMap)
				&& groupId >= RenderQueueGroupId::Transparent)
			{
				continue;
			}

			// The Forward pass is used exclusively for transparent objects.
			// Skip opaque groups — they were already rendered in the GBuffer pass.
			// Note: when Scene::Render is called directly with Forward (editor, model viewer)
			// this skip does not apply because those callers never emit a GBuffer pass.
			// We detect the deferred context via m_forwardTransparentOnly, which the
			// deferred renderer sets before calling scene.Render with Forward.
			if (m_pixelShaderType == PixelShaderType::Forward && m_forwardTransparentOnly
				&& (groupId < RenderQueueGroupId::Transparent || groupId < m_forwardGroupFirst || groupId >= m_forwardGroupEnd))
			{
				continue;
			}

			// Only here, in the pass that draws them: the shadow and G-buffer passes have left already.
			if (groupId == RenderQueueGroupId::Transparent)
			{
				group->SortByDepth(*m_activeCamera);
			}

			// GPU timing per queue group of the camera view (only recorded while profiling).
			const char* gpuScope = nullptr;
			if (m_pixelShaderType == PixelShaderType::GBuffer)
			{
				gpuScope = groupId == RenderQueueGroupId::Main ? "GPU: GBuffer main group"
					: groupId == RenderQueueGroupId::TerrainGeometry ? "GPU: GBuffer terrain group"
					: "GPU: GBuffer other groups";
			}
			else if (groupId == RenderQueueGroupId::Transparent)
			{
				gpuScope = "GPU: Transparent group";
			}

			if (gpuScope)
			{
				GraphicsDevice::Get().BeginGpuScope(gpuScope);
			}

			if (groupId == RenderQueueGroupId::Transparent)
			{
				PROFILE_SCOPE("Transparent group");
				RenderQueueGroupObjects(*group);
			}
			else
			{
				RenderQueueGroupObjects(*group);
			}

			if (gpuScope)
			{
				GraphicsDevice::Get().EndGpuScope();
			}
		}
	}

	void Scene::InitRenderQueue()
	{
		m_renderQueue = std::make_unique<RenderQueue>();

		// Create default material
		(void)GetDefaultMaterial();

		// TODO: Maybe initialize some properties for special render queues
	}

	void Scene::PrepareRenderQueue()
	{
		auto& renderQueue = GetRenderQueue();
		renderQueue.Clear();
	}

	void Scene::FindVisibleObjects(Camera& camera, bool onlyShadowCasters)
	{
		PROFILE_SCOPE("FindVisibleObjects");

		GetRootSceneNode().FindVisibleObjects(camera, GetRenderQueue(), true, onlyShadowCasters);
	}

	void Scene::RenderObjects(const QueuedRenderableCollection& objects)
	{
		if (objects.GetRenderableCount() == 0)
		{
			return;
		}

		// One scope per collection, not per draw: thousands of scopes per frame cost more than a
		// millisecond in Debug and distorted the very numbers they were measuring.
		PROFILE_SCOPE("RenderObjects");

		if (!s_drawMerging)
		{
			objects.AcceptVisitor(m_renderableVisitor);
			return;
		}

		const std::vector<Renderable*>& renderables = objects.GetRenderables();
		m_instanceBatcher.Build(renderables);
		if (!UploadMergedInstances())
		{
			objects.AcceptVisitor(m_renderableVisitor);
			return;
		}

		for (const InstancedDrawRun& run : m_instanceBatcher.GetRuns())
		{
			Renderable& first = *renderables[run.first];
			if (run.IsInstanced())
			{
				RenderMergedObjects(first, run, objects.GetGroupId());
			}
			else
			{
				RenderSingleObject(first, objects.GetGroupId(), run.joinedIndexCount);
			}
		}

		// Holds on to no buffer of geometry that may be gone by the next frame
		m_joinedIndices.indexBuffer.reset();
	}

	bool Scene::UploadMergedInstances()
	{
		const std::vector<MeshInstanceData>& instances = m_instanceBatcher.GetInstances();
		if (instances.empty())
		{
			return true;
		}

		if (!m_mergedInstanceBuffer || m_mergedInstanceBuffer->GetVertexCount() < instances.size())
		{
			// Grow in powers of two, so a slowly growing scene does not recreate the buffer every frame
			size_t capacity = 256;
			while (capacity < instances.size())
			{
				capacity *= 2;
			}

			m_mergedInstanceBuffer = GraphicsDevice::Get().CreateVertexBuffer(capacity, sizeof(MeshInstanceData), BufferUsage::DynamicWriteOnlyDiscardable, nullptr);
		}

		// Discard renames the buffer, so draws of earlier passes keep reading their own contents
		void* memory = m_mergedInstanceBuffer ? m_mergedInstanceBuffer->Map(LockOptions::Discard) : nullptr;
		if (!memory)
		{
			return false;
		}

		std::memcpy(memory, instances.data(), instances.size() * sizeof(MeshInstanceData));
		m_mergedInstanceBuffer->Unmap();
		return true;
	}

	bool Scene::IsLeftOutOfPass(const Renderable& renderable) const
	{
		if (m_pixelShaderType != PixelShaderType::ShadowMap)
		{
			return false;
		}

		if (m_depthPrepass && renderable.IsExcludedFromDepthPrepass())
		{
			return true;
		}

		if (m_shadowCasterKind == ShadowCasterKind::All)
		{
			return false;
		}

		const MaterialPtr material = renderable.GetMaterial();
		const bool alphaTested = material && material->GetType() == MaterialType::Masked;
		return alphaTested != (m_shadowCasterKind == ShadowCasterKind::Canopy);
	}

	void Scene::RenderMergedObjects(Renderable& first, const InstancedDrawRun& run, const uint32 groupId)
	{
		if (IsLeftOutOfPass(first))
		{
			return;
		}

		auto& gx = GraphicsDevice::Get();

		RenderOperation& op = m_renderOp;
		op.Reset(groupId);
		first.PrepareInstancedRenderOperation(op);
		if (op.vertexData == nullptr || op.vertexData->vertexCount == 0 || !op.material)
		{
			return;
		}

		op.pixelShaderType = m_pixelShaderType;
		op.instanceBuffer = m_mergedInstanceBuffer.get();
		op.instanceStart = run.instanceStart;
		op.instanceCount = run.instanceCount;
		op.mirrored = run.mirrored;

		// See RenderSingleObject
		if (m_pixelShaderType == PixelShaderType::GBuffer)
		{
			gx.SetStencilRef(first.GetCastsShadows() ? 0 : kStencilNonShadowCaster);
		}

		ASSERT(m_psCameraBuffer);
		op.pixelConstantBuffers.push_back(m_psCameraBuffer.get());

		gx.Render(op);
	}
	
	void Scene::RenderQueueGroupObjects(RenderQueueGroup& group)
	{
		// Water and other scene colour samplers first, see RenderQueueGroup::AddSceneColorSampler.
		RenderObjects(group.GetSceneColorSamplers());

		for(const auto& [priority, priorityGroup] : group)
		{
			RenderObjects(priorityGroup->GetSolids());
		}
	}

	void Scene::GatherShadowCasters(const AABB& worldRegion, std::vector<MovableObject*>& outCasters)
	{
		// Base (non-spatial) fallback: linear scan over entities. OctreeScene overrides this with an
		// octree traversal. Preview/editor scenes that use this base path have few objects.
		outCasters.clear();
		outCasters.reserve(m_entities.size());

		for (const auto& [name, entity] : m_entities)
		{
			MovableObject* obj = entity.get();
			if (!obj->ShouldBeVisible() || !obj->IsCastingShadows())
			{
				continue;
			}

			if (!worldRegion.Intersects(obj->GetWorldBoundingBox(true)))
			{
				continue;
			}

			outCasters.push_back(obj);
		}
	}

	void Scene::RenderShadowCasters(Camera& cascadeCamera, const std::vector<MovableObject*>& casters, float minCasterWorldRadius, const ShadowCasterKind kind)
	{
		PROFILE_SCOPE("Scene::RenderShadowCasters");

		// Objects may ask for the active camera while they are queued
		m_pixelShaderType = PixelShaderType::ShadowMap;
		m_activeCamera = &cascadeCamera;

		// Build the render queue directly from the pre-gathered caster list — no octree walk. This is
		// the per-cascade work that replaces a full FindVisibleObjects pass per cascade.
		auto& queue = GetRenderQueue();
		queue.Clear();

		{
			PROFILE_SCOPE("ShadowCasters: queue build");

			// Snapshot the cascade frustum on the main thread: Camera::IsVisible is NOT a
			// const read (it may rewrite the view and projection matrices first), which makes
			// it unusable from workers.
			// CachedFrustumPlanes::IsVisible replicates its semantics against an immutable copy.
			const CachedFrustumPlanes cachedFrustum(cascadeCamera);

			// Pure-math visibility filter on workers. World bounds were derived during
			// GatherShadowCasters this frame; the only mid-render movers are tag-point
			// attachments updated by the serial animation path, whose one-frame-stale bounds
			// are acceptable for shadow culling. Every caster appears once, so the per-caster
			// flag writes are disjoint.
			std::vector<uint8> casterVisible(casters.size(), 0);
			TaskSystem::Get().ParallelFor(casters.size(), 1024,
				[&casters, &casterVisible, &cachedFrustum, minCasterWorldRadius](const size_t begin, const size_t end)
			{
				for (size_t i = begin; i < end; ++i)
				{
					const MovableObject* caster = casters[i];

					const AABB& worldBounds = caster->GetWorldBoundingBox(false);

					// Sub-texel small-object culling: a caster smaller than the cascade's world texel
					// size produces a shadow under one shadow-map texel, i.e. invisible. Skipping it is free.
					if (minCasterWorldRadius > 0.0f)
					{
						if (caster->GetShadowCasterRadius() < minCasterWorldRadius)
						{
							continue;
						}
					}

					if (!cachedFrustum.IsVisible(worldBounds))
					{
						continue;
					}

					casterVisible[i] = 1;
				}
			});

			// Queue population mutates the shared render queue (and defers skinned entities to
			// the batched animation pass) — main thread only.
			const std::vector<String>& hidden = RenderDebugFilter::hiddenInShadows;
			queue.SetMergingFigureParts(s_figureShadowMerging);
			queue.SetJoiningModelShadows(s_modelShadowMerging);
			queue.SetQueueingShadowCasters(true);
			for (size_t i = 0; i < casters.size(); ++i)
			{
				if (!casterVisible[i])
				{
					continue;
				}

				// The camera as in RenderQueue::ProcessVisibleObject, only for what the cascade sees. On the main
				// thread, since SetCurrentCamera emits the rendering signal.
				MovableObject& caster = *casters[i];
				caster.SetCurrentCamera(cascadeCamera);

				// No rendering-distance cut-off for shadow casters: the cascade frustum already bounds what
				// can shade the cascade (CascadedShadowConfig::GetLightwardReach), and a cut-off measured from
				// any moving camera sweeps through the forest as the player walks, so a low sun's shafts popped
				// in and out with every step (worse from the cascade camera, which sits hundreds of metres
				// toward the sun).
				caster.ClearRenderingDistanceCull();

				if (caster.IsVisible() && caster.IsCastingShadows() &&
					(hidden.empty() || !RenderDebugFilter::Contains(hidden, caster.GetMovableType())))
				{
					caster.PopulateRenderQueue(queue);
				}
			}

			// The view passes share the queue and need every part with its own material
			queue.SetMergingFigureParts(false);
			queue.SetJoiningModelShadows(false);
			queue.SetQueueingShadowCasters(false);
		}

		RenderQueuedShadowCasters(cascadeCamera, kind);
	}

	void Scene::RenderQueuedShadowCasters(Camera& cascadeCamera, const ShadowCasterKind kind)
	{
		m_pixelShaderType = PixelShaderType::ShadowMap;
		m_activeCamera = &cascadeCamera;
		m_renderableVisitor.targetScene = this;
		m_renderableVisitor.scissoring = false;

		// Shadow passes write depth with the cascade camera; match the state Scene::Render sets for a
		// ShadowMap pass.
		auto& gx = GraphicsDevice::Get();
		gx.SetFillMode(cascadeCamera.GetFillMode());
		gx.SetDepthEnabled(true);
		gx.SetDepthWriteEnabled(true);
		gx.SetDepthTestComparison(DepthTestMethod::Less);
		gx.SetTransformMatrix(World, Matrix4::Identity);
		gx.SetTransformMatrix(Projection, cascadeCamera.GetProjectionMatrix());
		gx.SetTransformMatrix(View, cascadeCamera.GetViewMatrix());

		RefreshCameraBuffer(cascadeCamera);

		m_shadowCasterKind = kind;
		RenderVisibleObjects();
		m_shadowCasterKind = ShadowCasterKind::All;

		m_activeCamera = nullptr;
	}

	void Scene::NotifyLightsDirty()
	{
		++m_lightsDirtyCounter;
	}

	void Scene::FindLightsAffectingCamera(const Camera& camera)
	{
		m_testLightInfos.clear();
		m_testLightInfos.reserve(m_lights.size());

		for (const auto& [name, light] : m_lights)
		{
			if (!light->IsVisible())
			{
				continue;
			}

			LightInfo lightInfo;
			lightInfo.light = light.get();
			lightInfo.type = light->GetType();
			lightInfo.lightMask = 0;	// TODO
			lightInfo.castsShadow = false;	// TODO

			// Directional lights don't have a position and thus are always visible
			if (lightInfo.type == LightType::Directional)
			{
				lightInfo.position = Vector3::Zero;
				lightInfo.range = 0.0f;
			}
			else
			{
				// Do a visibility check (culling) for each non directional light
				lightInfo.range = light->GetRange();
				lightInfo.position = light->GetDerivedPosition();

				const Sphere sphere{lightInfo.position, lightInfo.range};
				if (!camera.IsVisible(sphere))
				{
					continue;
				}
			}
			
			m_testLightInfos.emplace_back(std::move(lightInfo));
		}

		if (m_cachedLightInfos != m_testLightInfos)
		{
			m_cachedLightInfos = m_testLightInfos;
			NotifyLightsDirty();
		}
	}

	void Scene::RenderSingleObject(Renderable& renderable, uint32 groupId, const size_t joinedIndexCount)
	{
		if (IsLeftOutOfPass(renderable))
		{
			return;
		}

		auto& gx = GraphicsDevice::Get();

		// PreRender runs before the operation is prepared: terrain picks its LOD there, and the
		// draw must use the index data of the LOD it just picked. Prepared the other way round,
		// the first draw after a LOD change still used the old mesh - harmless alone, but with a
		// depth pre-pass the pre-pass and the G-Buffer pass drew different meshes, which leaves
		// depth without colour (black holes in distant terrain while moving).
		renderable.PreRender(*this, gx, *m_activeCamera);

		// Reuse a single RenderOperation (cleared, capacity retained) to avoid a per-draw heap
		// allocation for its constant-buffer vectors.
		RenderOperation& op = m_renderOp;
		op.Reset(groupId);
		renderable.PrepareRenderOperation(op);
		op.pixelShaderType = m_pixelShaderType;

		if (joinedIndexCount > 0)
		{
			ASSERT(op.indexData);
			m_joinedIndices.indexBuffer = op.indexData->indexBuffer;
			m_joinedIndices.indexStart = op.indexData->indexStart;
			m_joinedIndices.indexCount = joinedIndexCount;
			op.indexData = &m_joinedIndices;
		}

		if (op.vertexData == nullptr || op.vertexData->vertexCount == 0)
		{
			// Close whatever PreRender opened (terrain wraps its draw in an occlusion query).
			renderable.PostRender(*this, gx, *m_activeCamera);
			return;
		}

		// Grab material with fallback to default material of the scene
		if (!op.material)
		{
			auto material = renderable.GetMaterial();
			if (!material)
			{
				material = m_defaultMaterial;
			}

			op.material = material;
		}

		// Tag non-shadow-casting geometry in the stencil buffer so the contact shadow pass can skip
		// it as an occluder. Only meaningful in the G-Buffer pass: that is the only pass whose
		// stencil the contact shadow pass reads, and the shadow-map passes have no stencil target
		// worth writing. Stencil writes stay disabled elsewhere, so this costs nothing there.
		if (m_pixelShaderType == PixelShaderType::GBuffer)
		{
			gx.SetStencilRef(renderable.GetCastsShadows() ? 0 : kStencilNonShadowCaster);
		}

		gx.SetTransformMatrix(World, renderable.GetWorldTransform());

		// A mirrored transform reverses the winding, so the device has to cull the other face
		if (renderable.GetWorldTransform().HasNegativeScale())
		{
			op.mirrored = !op.mirrored;
		}

		// Reserve space to avoid heap allocation on push_back
		ASSERT(m_psCameraBuffer);
		if (op.pixelConstantBuffers.empty())
		{
			op.pixelConstantBuffers.reserve(4);
		}
		op.pixelConstantBuffers.push_back(m_psCameraBuffer.get());

		const bool isFaded = m_pixelShaderType == PixelShaderType::GBuffer && renderable.GetOpacity() < 1.0f;
		if (isFaded)
		{
			gx.SetObjectOpacity(renderable.GetOpacity());
		}

		gx.Render(op);

		if (isFaded)
		{
			gx.SetObjectOpacity(1.0f);
		}
		renderable.PostRender(*this, gx, *m_activeCamera);
	}

	ManualRenderObject* Scene::CreateManualRenderObject(const String& name)
	{
		ASSERT(m_manualRenderObjects.find(name) == m_manualRenderObjects.end());

		// TODO: No longer use singleton graphics device
		auto [iterator, created] = 
			m_manualRenderObjects.emplace(
				name, 
				std::make_unique<ManualRenderObject>(GraphicsDevice::Get(), name));
		
		return iterator->second.get();
	}

	void Scene::DestroyManualRenderObject(const ManualRenderObject& object)
	{
		auto it = m_manualRenderObjects.find(object.GetName());
		if (it != m_manualRenderObjects.end())
		{
			m_manualRenderObjects.erase(it);
		}
	}

	SceneNode& Scene::GetRootSceneNode() 
	{
		if (!m_rootNode)
		{
			m_rootNode = &CreateSceneNode("__root__");
			m_rootNode->NotifyRootNode();
		}

		return *m_rootNode;
	}

	SceneNode& Scene::CreateSceneNode()
	{
		auto sceneNode = CreateSceneNodeImpl();
		SceneNode* rawNode = sceneNode.get();

		ASSERT(m_sceneNodes.find(rawNode->GetName()) == m_sceneNodes.end());
		m_sceneNodes[sceneNode->GetName()] = std::move(sceneNode);

		return *rawNode;
	}

	SceneNode& Scene::CreateSceneNode(const String& name)
	{
		ASSERT(m_sceneNodes.find(name) == m_sceneNodes.end());
		
		auto sceneNode = CreateSceneNodeImpl(name);
		m_sceneNodes[name] = std::move(sceneNode);
		return *m_sceneNodes[name];
	}

	Entity* Scene::CreateEntity(const String& entityName, const String& meshName)
	{
		const auto mesh = MeshManager::Get().Load(meshName);
        if (!mesh)
        {
            ELOG("Failed to load mesh " << meshName);
			return nullptr;
        }
        
		return CreateEntity(entityName, mesh);
	}

	Entity* Scene::CreateEntity(const String& entityName, const MeshPtr& mesh)
	{
		ASSERT(m_entities.find(entityName) == m_entities.end());

		auto [entityIt, created] = m_entities.emplace(entityName, std::make_unique<Entity>(entityName, mesh));

		// The entity must know its scene so PopulateRenderQueue can defer bone-matrix
		// evaluation to the scene's batched parallel pass.
		entityIt->second->SetScene(this);

		return entityIt->second.get();
	}

	RenderQueue& Scene::GetRenderQueue()
	{
		if (!m_renderQueue)
		{
			InitRenderQueue();
		}

		ASSERT(m_renderQueue);
		return *m_renderQueue;
	}

	std::vector<Entity*> Scene::GetAllEntities() const
	{
		// TODO: this is bad performance-wise but should serve for now
		std::vector<Entity*> result;
		result.reserve(m_entities.size());

		for (const auto& pair : m_entities)
		{
			result.push_back(pair.second.get());
		}

		return result;
	}

	void Scene::RegisterWorldModelInstance(WorldModelInstance* instance)
	{
		if (instance)
		{
			auto it = std::find(m_worldModelInstances.begin(), m_worldModelInstances.end(), instance);
			if (it == m_worldModelInstances.end())
			{
				m_worldModelInstances.push_back(instance);
			}
		}
	}

	void Scene::UnregisterWorldModelInstance(WorldModelInstance* instance)
	{
		if (instance)
		{
			auto it = std::find(m_worldModelInstances.begin(), m_worldModelInstances.end(), instance);
			if (it != m_worldModelInstances.end())
			{
				m_worldModelInstances.erase(it);
			}
		}
	}

	std::unique_ptr<AABBSceneQuery> Scene::CreateAABBQuery(const AABB& box)
	{
		auto query = std::make_unique<AABBSceneQuery>(*this);
		query->SetBox(box);

		return std::move(query);
	}

	std::unique_ptr<SphereSceneQuery> Scene::CreateSphereQuery(const Sphere& sphere)
	{
		auto query = std::make_unique<SphereSceneQuery>(*this);
		query->SetSphere(sphere);

		return std::move(query);
	}

	std::unique_ptr<RaySceneQuery> Scene::CreateRayQuery(const Ray& ray)
	{
		auto query = std::make_unique<RaySceneQuery>(*this);
		query->SetRay(ray);

		return std::move(query);
	}

	void Scene::RefreshCameraBuffer(const Camera& camera)
	{
		// Update elapsed time
		m_elapsedTime = RenderClock::IsFixed() ? RenderClock::GetFixedSeconds() : std::chrono::duration<float>(RenderClock::Now() - m_startTime).count();

		const AtmosphereConstants atmosphere = CombineAtmosphere(m_atmosphereParameters, m_atmosphereTimeOfDay, m_fogEnabled);

		PsCameraConstantBuffer buffer;
		buffer.cameraPosition = camera.GetDerivedPosition();
		buffer.fogDensity = atmosphere.density;
		buffer.fogHeightFalloff = atmosphere.heightFalloff;
		buffer.fogTint = Vector3(atmosphere.fogTint[0], atmosphere.fogTint[1], atmosphere.fogTint[2]);
		buffer.inverseViewMatrix = camera.GetViewMatrix().Inverse();
		buffer.time = m_elapsedTime;
		buffer.fogBaseHeight = atmosphere.baseHeight;
		buffer.fogAnisotropy = atmosphere.anisotropy;
		buffer._cameraPadding0 = 0.0f;

		// Forward lighting — populate from the primary directional light so that translucent
		// forward-rendered objects (water, glass …) receive the real sky/sun lighting instead
		// of the previously hardcoded placeholder values in the generated pixel shader.
		Vector3 ambientColor = m_ambientColor;
		if (m_primaryDirectionalLight != nullptr)
		{
			// GetDerivedDirection returns the LOCAL direction of the light (set by SkyComponent).
			// Negate it so the shader receives a vector that points *toward* the light source.
			const Vector3 rawDir = m_primaryDirectionalLight->GetDirection();
			Vector3 towardSun = -rawDir;
			towardSun.Normalize();
			buffer.sunDirection = towardSun;
			buffer.sunIntensity  = m_primaryDirectionalLight->GetIntensity();
			const Vector4& col   = m_primaryDirectionalLight->GetColor();
			buffer.sunColor      = Vector3(col.x, col.y, col.z);
		}
		else if (m_pixelShaderType == PixelShaderType::Forward && !m_forwardOutputLinear)
		{
			// A standalone forward render without a light is a preview: a character window, a
			// portrait or an editor viewport. Light it from the camera's side.
			buffer.sunDirection = preview_lighting::GetDirectionToKeyLight(camera.GetDerivedOrientation());
			buffer.sunIntensity = preview_lighting::KeyIntensity;
			buffer.sunColor = preview_lighting::KeyColor;
			ambientColor = preview_lighting::AmbientColor;
		}
		else
		{
			// Sensible fallback so forward objects are never black with no sky set up.
			buffer.sunDirection = Vector3(0.0f, 1.0f, 0.0f);
			buffer.sunIntensity  = 1.0f;
			buffer.sunColor      = Vector3(1.0f, 0.95f, 0.8f);
		}

		buffer.ambientColor   = ambientColor;
		buffer.forwardOutputLinear = m_forwardOutputLinear ? 1.0f : 0.0f;

		// Unlit forward materials undo the tone map to reach the linear value the TonemapPass maps back
		// onto their authored display colour, and scene-colour samples are tone mapped the same way.
		// Both round trips need the exposure that pass will apply. Outside it, nothing scales the frame.
		buffer.forwardExposure = m_forwardOutputLinear ? std::max(m_forwardExposure, 1e-4f) : 1.0f;

		buffer.sunScatterColor = Vector3(atmosphere.sunScatterColor[0], atmosphere.sunScatterColor[1], atmosphere.sunScatterColor[2]);
		buffer.shaftStrength = atmosphere.shaftStrength;

		buffer.distanceFogColor = Vector3(atmosphere.distanceFogColor[0], atmosphere.distanceFogColor[1], atmosphere.distanceFogColor[2]);
		buffer.distanceFogOpacity = atmosphere.distanceFogOpacity;
		buffer.distanceFogStart = atmosphere.distanceFogStart;
		buffer.distanceFogInverseRange = atmosphere.distanceFogInverseRange;
		buffer.distanceFogSkyBand = atmosphere.distanceFogSkyBand;
		buffer._cameraPadding1 = 0.0f;

		m_psCameraBuffer->Update(&buffer);
	}

	float Scene::GetCombinedFogDensity() const
	{
		return CombineAtmosphere(m_atmosphereParameters, m_atmosphereTimeOfDay, m_fogEnabled).density;
	}

	bool Scene::HasActiveDistanceFog() const
	{
		return CombineAtmosphere(m_atmosphereParameters, m_atmosphereTimeOfDay, m_fogEnabled).distanceFogOpacity > 0.0f;
	}

	std::unique_ptr<SceneNode> Scene::CreateSceneNodeImpl()
	{
		return std::make_unique<SceneNode>(*this);
	}

	std::unique_ptr<SceneNode> Scene::CreateSceneNodeImpl(const String& name)
	{
		return std::make_unique<SceneNode>(*this, name);
	}

	RaySceneQuery::RaySceneQuery(Scene& scene)
		: SceneQuery(scene)
	{
	}

	void RaySceneQuery::NotifyObjectChecked(MovableObject& obj)
	{
		if (!m_debugHitTests)
		{
			return;
		}

		m_debugHitTestResults.push_back(&obj);
	}

	const RaySceneQueryResult& RaySceneQuery::Execute()
	{
		if (m_debugHitTests)
		{
			m_debugHitTestResults.clear();
		}
		
		Execute(*this);

		return m_result;
	}

	void RaySceneQuery::Execute(RaySceneQueryListener& listener)
	{
		// TODO: Instead of iterating over ALL objects in the scene, be smarter (for example octree)

		for (const auto& entity : m_scene.GetAllEntities())
		{
			// We check all
			if (m_debugHitTests)
			{
				listener.NotifyObjectChecked(*entity);
			}

			// Filtered due to type flags
			if ((entity->GetTypeFlags() & m_queryTypeMask) == 0)
			{
				continue;
			}

			// Filtered due to query flags
			if ((entity->GetQueryFlags() & m_queryMask) == 0)
			{
				continue;
			}

			const auto hitResult = m_ray.IntersectsAABB(entity->GetWorldBoundingBox(true));
			if (!hitResult.first)
			{
				continue;
			}

			if (!listener.QueryResult(*entity, hitResult.second))
			{
				return;
			}
		}
	}

	bool RaySceneQuery::QueryResult(MovableObject& obj, float distance)
	{
		RaySceneQueryResultEntry result;
		result.movable = &obj;
		result.distance = distance;
		
		const bool response = m_maxResults == 0 || m_result.size() + 1 < m_maxResults;

		if (m_sortByDistance)
		{
			auto it = m_result.begin();

			while (it != m_result.end())
			{
				if (it->distance > distance)
				{
					m_result.insert(it, std::move(result));
					return response;
				}

				it++;
			}
		}

		m_result.emplace_back(std::move(result));
		return response;
	}

	AABBSceneQuery::AABBSceneQuery(Scene& scene)
		: RegionSceneQuery(scene)
	{
	}

	void AABBSceneQuery::Execute(SceneQueryListener& listener)
	{
		// TODO
	}

	RegionSceneQuery::RegionSceneQuery(Scene& scene)
		: SceneQuery(scene)
	{
	}

	const SceneQueryResult& RegionSceneQuery::Execute()
	{
		Execute(*this);

		return m_lastResult;
	}

	bool RegionSceneQuery::QueryResult(MovableObject& first)
	{
		m_lastResult.push_back(&first);
		return true;
	}

	SceneQuery::SceneQuery(Scene& scene)
		: m_scene(scene)
	{
	}

	SphereSceneQuery::SphereSceneQuery(Scene& scene)
		: RegionSceneQuery(scene)
	{
	}

	void SphereSceneQuery::Execute(SceneQueryListener& listener)
	{
		// TODO
	}
}
