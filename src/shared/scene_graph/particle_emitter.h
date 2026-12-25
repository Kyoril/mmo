// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

/**
 * @file particle_emitter.h
 *
 * @brief Core data structures and runtime classes for the particle system.
 *
 * The system follows an Unreal-Niagara-inspired model:
 *   - @ref ParticleSystem  is the scene object (a MovableObject) and owns one or more emitters.
 *   - @ref EmitterInstance is the simulation of a single emitter (its own particle pool + renderable).
 *   - @ref EmitterParameters is the serialized configuration of an emitter, grouped into
 *     "modules" (Emitter / Emission / Spawn / Update / Render) that the editor presents as a stack.
 *
 * For backward compatibility @c ParticleEmitter is a type alias of @ref ParticleSystem and
 * @c ParticleEmitterParameters is a type alias of @ref EmitterParameters.
 */

#pragma once

#include "base/typedefs.h"
#include "math/vector3.h"
#include "math/vector4.h"
#include "math/matrix4.h"
#include "math/aabb.h"
#include "graphics/color_curve.h"
#include "graphics/float_curve.h"
#include "renderable.h"
#include "graphics/vertex_index_data.h"
#include "movable_object.h"
#include "particle_geometry.h"
#include "particle_lod.h"
#include "particle_trail.h"

#include <chrono>
#include <cstddef>
#include <vector>
#include <memory>

namespace mmo
{
	class Camera;
	class GraphicsDevice;
	class EmitterInstance;
	class ParticleSystem;
	class RenderQueue;
	class Mesh;
	class Material;

	/**
	 * @struct Particle
	 * @brief Represents a single particle in the system. Two cache lines (80 bytes).
	 */
	struct Particle
	{
		Vector3 position;          ///< Current position (world space, or emitter-local in Local sim space)
		float size;                ///< Current size (baseSize * sizeOverLife)

		Vector3 velocity;          ///< Current velocity vector
		float rotation;            ///< Current rotation angle in radians

		Vector4 color;             ///< Current color (RGBA, each component 0-1)

		float age;                 ///< Current age in seconds
		float lifetime;            ///< Total lifetime in seconds
		float angularVelocity;     ///< Rotation speed in radians per second
		uint32 spriteIndex;        ///< Current sprite frame index for sprite-sheet animation

		float baseSize;            ///< Randomized base size chosen at spawn (multiplied by the size curve)
		float randomPhase;         ///< Per-particle [0,1) value used for noise decorrelation / random start frame
		uint32 trailSlot;          ///< Slot in the emitter's trail pool (renderMode == Trail)
		float pad1;                ///< Reserved

		Particle() = default;
	};

	static_assert(sizeof(Particle) == 80, "Particle struct expected to be 80 bytes");

	/// @brief Shape from which particles are spawned.
	enum class EmitterShape : uint8
	{
		Point,    ///< Single point
		Sphere,   ///< Within a sphere volume
		Box,      ///< Within a box volume
		Cone,     ///< Within a cone volume
		Cylinder  ///< On the side of an upright cylinder standing on the emitter (around a body, a ring on the ground)
	};

	/// @brief Space in which particles are simulated.
	enum class SimulationSpace : uint8
	{
		/// @brief Particles live in world space; once spawned they ignore emitter movement (trails, smoke).
		World,
		/// @brief Particles live in emitter-local space and follow the emitter (auras on a moving hand).
		Local
	};

	/// @brief How a particle quad is oriented when built.
	enum class ParticleRenderMode : uint8
	{
		BillboardFacing,     ///< Always faces the camera (default)
		VelocityAligned,     ///< Faces camera but the quad's up axis aligns with the velocity
		Stretched,           ///< Velocity-aligned and stretched along velocity (slashes, streaks)
		HorizontalBillboard, ///< Lies flat on the XZ plane (ground decals, shockwaves)
		Mesh,                ///< Renders a 3D mesh per particle via GPU instancing (debris, icons, shards)
		Trail,               ///< A ribbon through the particle's last positions, tapering towards its end (threads)
		Tumbling             ///< A flat splinter spinning freely in space, thin when seen from its edge (ice, glass)
	};

	/// @brief The axis of the emitter that particles with an orbital speed circle.
	enum class OrbitAxis : uint8
	{
		Up, ///< Y, around a standing body
		Forward, ///< Z, around the flight path of a projectile
		PerParticle ///< Every particle has its own axis, so that they wrap a ball from all sides
	};

	/// @brief Sprite-sheet animation mode.
	enum class SpriteAnimationMode : uint8
	{
		None,            ///< Always use frame 0
		AnimateOverLife, ///< Plays the sheet across the particle's lifetime
		RandomStatic     ///< Picks one random frame at spawn and keeps it
	};

	/// @brief A scheduled instantaneous spawn of a number of particles.
	struct EmitterBurst
	{
		float time { 0.0f };   ///< Time within the emitter cycle (seconds) at which the burst fires
		uint32 count { 10 };   ///< Number of particles spawned by the burst
	};

	/**
	 * @struct EmitterParameters
	 * @brief Full configuration of a single emitter (one "module stack").
	 */
	struct EmitterParameters
	{
		// --- Emitter module ---
		String name { "Emitter" };                       ///< Display name in the editor
		bool enabled { true };                           ///< Whether the emitter simulates / renders
		SimulationSpace simulationSpace { SimulationSpace::World };
		bool loop { true };                              ///< Loop forever, or run a single cycle (one-shot)
		float duration { 1.0f };                         ///< Length of one cycle in seconds (burst timing / one-shot)
		float startDelay { 0.0f };                       ///< Delay before the emitter starts emitting
		float warmupTime { 0.0f };                       ///< Pre-simulated time when (re)started, so it looks "already running"
		float inheritVelocity { 0.0f };                  ///< Fraction of the emitter's own velocity added to new particles

		// --- Emission module ---
		float spawnRate { 10.0f };                       ///< Continuous spawns per second
		uint32 maxParticles { 100 };                     ///< Hard cap on simultaneously alive particles
		std::vector<EmitterBurst> bursts;                ///< Instantaneous bursts within a cycle

		// --- Shape module ---
		EmitterShape shape { EmitterShape::Point };
		Vector3 shapeExtents { Vector3::Zero };          ///< radius (sphere), full extents (box), {angleRad,height,baseRadius} (cone), {radius,height,thickness} (cylinder)

		// --- Spawn module ---
		float minLifetime { 1.0f };
		float maxLifetime { 2.0f };
		Vector3 minVelocity { Vector3(0.0f, 1.0f, 0.0f) };
		Vector3 maxVelocity { Vector3(0.0f, 2.0f, 0.0f) };
		float minStartSpeed { 0.0f };                    ///< Extra speed along the shape's outward direction
		float maxStartSpeed { 0.0f };
		float minStartSize { 1.0f };
		float maxStartSize { 1.0f };
		float minStartRotation { 0.0f };                 ///< Radians
		float maxStartRotation { 0.0f };
		float minAngularVelocity { 0.0f };               ///< Radians/second
		float maxAngularVelocity { 0.0f };

		// --- Update / forces module ---
		Vector3 gravity { Vector3(0.0f, -9.81f, 0.0f) }; ///< Constant acceleration
		float drag { 0.0f };                             ///< Linear damping (per second); velocity *= (1 - drag*dt)
		float orbitalSpeed { 0.0f };                     ///< Swirl around the emitter's local Y axis (radians/second)
		float radialAcceleration { 0.0f };               ///< Outward (+) / inward (-) acceleration from the emitter center
		Vector3 attractorPosition { Vector3::Zero };     ///< Point attractor position (emitter-local)
		float attractorStrength { 0.0f };                ///< Acceleration toward the attractor
		float noiseAmplitude { 0.0f };                   ///< Turbulence/curl-noise strength
		float noiseFrequency { 1.0f };                   ///< Turbulence spatial frequency

		// --- Over-life curves ---
		FloatCurve sizeOverLife;                         ///< Size multiplier over normalized life (default flat 1.0)
		ColorCurve colorOverLifetime;                    ///< RGBA over normalized life

		// --- Sprite sheet ---
		uint32 spriteSheetColumns { 1 };
		uint32 spriteSheetRows { 1 };
		SpriteAnimationMode spriteAnimation { SpriteAnimationMode::None };
		float spriteAnimationFps { 0.0f };               ///< 0 => one full sheet cycle across the particle's lifetime

		// --- Render module ---
		ParticleRenderMode renderMode { ParticleRenderMode::BillboardFacing };
		float lengthScale { 1.0f };                      ///< Length in relation to the width for Stretched / Tumbling
		String materialName;                             ///< Material used to render this emitter's particles (billboard modes)

		// --- Mesh render module (renderMode == Mesh) ---
		String meshName;                                 ///< .hmsh rendered once per particle via GPU instancing

		// --- Trail render module (renderMode == Trail) ---
		float trailDuration { 0.4f };                    ///< Seconds the ribbon reaches back in time
		uint32 trailSegments { 16 };                     ///< Points along the ribbon, more for tighter curves
		Vector3 offset { Vector3::Zero };                ///< Where the emitter sits in its system. The orbit and the attractor move along
		bool trailInWorld { false };                     ///< The ribbon stays where the particle has been although the particle moves with the emitter (simulationSpace == Local)
		OrbitAxis orbitAxis { OrbitAxis::Up };           ///< What orbitalSpeed circles, in emitter space for Local and in world space for World

		// --- Tumbling render module (renderMode == Tumbling) ---
		float glint { 0.0f };                            ///< 0 = evenly visible, 1 = only lights up while facing the camera

		EmitterParameters()
		{
			// Default size curve is a flat 1.0 multiplier (size driven by min/maxStartSize).
			sizeOverLife = FloatCurve(1.0f, 1.0f);
			// Default colour fades opaque white to transparent white.
			colorOverLifetime = ColorCurve(
				Vector4(1.0f, 1.0f, 1.0f, 1.0f),
				Vector4(1.0f, 1.0f, 1.0f, 0.0f));
		}
	};

	/// @brief Backward-compatible alias for the previous flat parameter struct.
	using ParticleEmitterParameters = EmitterParameters;

	/**
	 * @struct ParticleSystemParameters
	 * @brief Configuration of a whole system: a collection of emitters.
	 */
	struct ParticleSystemParameters
	{
		std::vector<EmitterParameters> emitters;

		ParticleSystemParameters() = default;
	};

	/// @brief Makes the effects that the calling thread simulates from now on repeatable.
	/// @details For tests and for pictures that are compared with each other. The game never calls it.
	/// @param seed Equal seeds followed by the same steps give the same particles.
	void SeedParticleRandomness(uint32 seed);

	/// @brief Gets the normal that the light of the scene uses for a particle.
	/// @details A particle can be seen from both sides, so its normal always lies on the side of the viewer. One that
	///          points away gets neither sun nor ambient light, and dust or blood turns black.
	/// @param right Direction across the particle.
	/// @param up Direction along the particle.
	/// @param toCamera Vector from the particle to the camera.
	/// @return The unit normal.
	Vector3 GetParticleNormal(const Vector3& right, const Vector3& up, const Vector3& toCamera);

	/**
	 * @class ParticleRenderable
	 * @brief Draws the quads or ribbons of one @ref EmitterInstance, a part of the vertices in a @ref ParticleGeometry.
	 */
	class ParticleRenderable final : public Renderable
	{
	public:
		explicit ParticleRenderable(EmitterInstance& parent);
		~ParticleRenderable() override = default;

	public:
		void PrepareRenderOperation(RenderOperation& operation) override;
		[[nodiscard]] const Matrix4& GetWorldTransform() const override;
		[[nodiscard]] float GetSquaredViewDepth(const Camera& camera) const override;
		[[nodiscard]] MaterialPtr GetMaterial() const override;

	public:
		/// @brief Gets the part of the vertices to draw, which the geometry fills in.
		[[nodiscard]] ParticleDraw& GetDraw() { return m_draw; }

		/// @brief Sets where the vertices are. The geometry has to outlive the next call of any other method.
		void SetGeometry(const ParticleGeometry& geometry) { m_geometry = &geometry; }

		/// @brief Number of indices that are drawn.
		[[nodiscard]] size_t GetIndexCount() const { return IsReady() ? m_draw.indexData.indexCount : 0; }

		/// @brief Sorts particles back-to-front relative to the camera (for alpha blending). Safe on a worker thread, where
		///        touching the Camera (lazy scene-node caches) would not be.
		void SortParticles(std::vector<Particle>& particles, const Vector3& cameraPos) const;

		/// @brief Whether vertices were built in the current frame. An effect that is not in view gets none.
		[[nodiscard]] bool IsReady() const
		{
			return m_geometry && m_draw.frame == m_geometry->GetFrame() && m_draw.indexData.indexCount > 0;
		}

	private:
		EmitterInstance& m_parent;
		const ParticleGeometry* m_geometry { nullptr };
		ParticleDraw m_draw;
	};

	/**
	 * @struct ParticleMeshInstance
	 * @brief Per-particle instance data uploaded to the GPU when an emitter renders meshes.
	 *
	 * Layout matches the instanced vertex-shader input: a column-major world matrix at
	 * TEXCOORD8-11 followed by an RGBA tint at TEXCOORD12.
	 */
	struct ParticleMeshInstance
	{
		Matrix4 world;   ///< World transform (translate * rotate * uniform scale) for this particle
		Vector4 color;   ///< Per-particle tint (color-over-life), multiplied with the mesh vertex colour
	};

	static_assert(sizeof(ParticleMeshInstance) == 80, "ParticleMeshInstance must match the instanced VS input layout");

	/**
	 * @class ParticleMeshRenderable
	 * @brief Renders one submesh of an emitter's mesh once per particle using GPU instancing.
	 *
	 * The geometry (vertex/index data) is cloned from the source mesh's submesh; the per-frame
	 * instance buffer (transform + tint per live particle) is owned by the @ref EmitterInstance and
	 * shared across all of its submesh renderables.
	 */
	class ParticleMeshRenderable final : public Renderable
	{
	public:
		ParticleMeshRenderable(EmitterInstance& parent, VertexData* vertexData, IndexData* indexData,
			MaterialPtr material);
		~ParticleMeshRenderable() override = default;

	public:
		void PrepareRenderOperation(RenderOperation& operation) override;
		[[nodiscard]] const Matrix4& GetWorldTransform() const override;
		[[nodiscard]] float GetSquaredViewDepth(const Camera& camera) const override;
		[[nodiscard]] MaterialPtr GetMaterial() const override;

		[[nodiscard]] bool IsReady() const;

	private:
		EmitterInstance& m_parent;
		VertexData* m_vertexData;
		IndexData* m_indexData;
		MaterialPtr m_material;
	};

	/**
	 * @class EmitterInstance
	 * @brief Simulates a single emitter: owns its particle pool, material and renderable.
	 */
	class EmitterInstance final
	{
	public:
		EmitterInstance(GraphicsDevice& device, ParticleSystem& system);
		~EmitterInstance() = default;

	public:
		void SetParameters(const EmitterParameters& params);
		[[nodiscard]] const EmitterParameters& GetParameters() const { return m_parameters; }

		/// @brief True when this emitter draws a ribbon per particle.
		[[nodiscard]] bool IsTrailMode() const { return m_parameters.renderMode == ParticleRenderMode::Trail; }

		/// @brief Whether the trails hold world positions although the particles are simulated in emitter space.
		[[nodiscard]] bool IsTrailInWorld() const
		{
			return m_parameters.trailInWorld && m_parameters.simulationSpace == SimulationSpace::Local;
		}

		/// @brief The particles' trails, only filled in trail mode.
		[[nodiscard]] const ParticleTrailPool& GetTrails() const { return m_trails; }

		[[nodiscard]] EmitterParameters& GetParametersMutable() { return m_parameters; }

		void SetMaterial(const MaterialPtr& material) { m_material = material; }
		[[nodiscard]] MaterialPtr GetMaterial() const { return m_material; }

		/// @brief Sets how much of the emitter is spawned and drawn from now on.
		void SetDetail(const ParticleDetail& detail);

		/// @brief Number of points the trails are drawn with, at most the authored number.
		[[nodiscard]] uint32 GetDrawnTrailPoints() const
		{
			return particle_lod::GetTrailPoints(m_trails.GetSegments(), m_trailDetail);
		}

		/// @brief Advances the simulation: spawning, integration, sorting. Pure CPU — safe on a TaskSystem worker.
		/// @param deltaTime Time in seconds.
		/// @param systemWorld World transform of the owning system's node.
		/// @param systemWorldPos World position of the owning system.
		/// @param systemVelocity World-space velocity of the owning system (for inheritance).
		/// @param sortCameraPos World-space camera position for translucency sorting, or null
		///        when no camera is available (head-less warm-up: sorting is skipped).
		void UpdateSimulation(float deltaTime, const Matrix4& systemWorld, const Vector3& systemWorldPos,
			const Vector3& systemVelocity, const Vector3* sortCameraPos);

		/// @brief Describes the particles for the geometry. Safe on a TaskSystem worker.
		/// @param quads Receives the particles.
		/// @param count Number of particles to describe.
		/// @param style Index of the emitter's style.
		void DescribeQuads(ParticleQuad* quads, uint32 count, uint32 style) const;

		/// @brief Describes the particles' trails for the geometry. Safe on a TaskSystem worker.
		/// @param trails Receives the trails.
		/// @param points Receives the points, those of the first trail first.
		/// @param count Number of trails to describe.
		/// @param pointsPerTrail Number of points for each of them.
		/// @param firstTrail Index of the first trail among all trails of the frame.
		/// @param firstPoint Index of its first point among all points of the frame.
		void DescribeTrails(ParticleTrail* trails, ParticleTrailPoint* points, uint32 count, uint32 pointsPerTrail,
			uint32 firstTrail, uint32 firstPoint) const;

		/// @brief Rebuilds the per-particle GPU instance buffer (transform + tint) from live particles, in mesh mode.
		///        Main thread only.
		void RebuildInstanceBuffer(const Camera& camera);

		void Reset();
		void Play() { m_emitting = true; }
		void Stop() { m_emitting = false; }
		[[nodiscard]] bool IsEmitting() const { return m_emitting; }

		/// @brief True when a non-looping emitter has finished and all its particles are dead.
		[[nodiscard]] bool IsFinished() const;

		[[nodiscard]] const std::vector<Particle>& GetParticles() const { return m_particles; }
		[[nodiscard]] size_t GetParticleCount() const { return m_particles.size(); }

		[[nodiscard]] const Matrix4& GetWorldTransform() const { return m_renderTransform; }
		[[nodiscard]] Vector3 GetEmitterWorldPosition() const { return m_emitterWorldPos; }

		/// @brief Gets the position of the whole effect. All emitters of a system share it, whatever their offset, so that
		///        sorting by depth keeps them in the order in which they were authored.
		[[nodiscard]] const Vector3& GetSystemWorldPosition() const { return m_systemWorldPos; }

		[[nodiscard]] ParticleRenderable* GetRenderable() const { return m_renderable.get(); }
		[[nodiscard]] const AABB& GetBoundingBox() const { return m_boundingBox; }

		/// @brief True when this emitter renders meshes (renderMode == Mesh) and has valid geometry.
		[[nodiscard]] bool IsMeshMode() const { return m_meshMode && !m_meshRenderables.empty(); }

		/// @brief The per-particle instance buffer (transform + tint), valid only in mesh mode.
		[[nodiscard]] VertexBuffer* GetInstanceBuffer() const { return m_instanceBuffer.get(); }

		/// @brief Number of live instances currently in the instance buffer.
		[[nodiscard]] uint32 GetInstanceCount() const { return m_instanceCount; }

		/// @brief The submesh renderables used when rendering meshes (one per source submesh).
		[[nodiscard]] const std::vector<std::unique_ptr<ParticleMeshRenderable>>& GetMeshRenderables() const { return m_meshRenderables; }

	private:
		void SpawnOne(const Matrix4& systemWorld, const Vector3& systemWorldPos, const Vector3& systemVelocity);

		/// @brief Removes every particle along with its trail.
		void ClearParticles();

		void UpdateParticles(float deltaTime);
		void UpdateBoundingBox();
		[[nodiscard]] Vector3 GetSpawnPosition(Vector3& outDirection) const;
		void SimulateWarmup(const Matrix4& systemWorld, const Vector3& systemWorldPos, const Vector3& systemVelocity);

		/// @brief (Re)loads the source mesh and clones its submesh geometry for instanced rendering.
		void RebuildMeshResources();

	private:
		GraphicsDevice& m_device;
		ParticleSystem& m_system;
		EmitterParameters m_parameters;
		std::vector<Particle> m_particles;
		ParticleTrailPool m_trails;                    ///< Where the particles have been (renderMode == Trail)
		std::unique_ptr<ParticleRenderable> m_renderable;
		MaterialPtr m_material;

		float m_density { 1.0f };      ///< Share of the authored particles that is spawned
		float m_trailDetail { 1.0f };  ///< Share of the authored trail points that is drawn
		ParticleDetail m_detail;       ///< The detail these two were derived from
		float m_spawnAccumulator { 0.0f };
		float m_age { 0.0f };          ///< Total time since (re)start (drives one-shot completion)
		float m_cycleTime { 0.0f };    ///< Time within the current cycle (drives bursts / looping)
		float m_noiseTime { 0.0f };    ///< Accumulated time used to evolve the turbulence field
		std::vector<uint8> m_burstFired;
		bool m_emitting { true };
		bool m_warmedUp { false };

		Matrix4 m_renderTransform { Matrix4::Identity };

		/// The transform of the last step, for trails that stay in the world while the emitter moves on.
		Matrix4 m_lastTrailTransform { Matrix4::Identity };
		bool m_hasLastTrailTransform { false };
		Vector3 m_emitterWorldPos { Vector3::Zero };
		Vector3 m_systemWorldPos { Vector3::Zero };
		mutable AABB m_boundingBox;

		// --- Mesh rendering resources (renderMode == Mesh) ---
		bool m_meshMode { false };
		String m_loadedMeshName;                                       ///< Tracks which mesh is currently cloned
		std::shared_ptr<Mesh> m_mesh;                                  ///< Source mesh (keeps it alive)
		std::vector<std::unique_ptr<VertexData>> m_meshVertexData;     ///< Cloned per-submesh vertex data
		std::vector<std::unique_ptr<IndexData>> m_meshIndexData;       ///< Cloned per-submesh index data
		std::vector<std::unique_ptr<ParticleMeshRenderable>> m_meshRenderables; ///< One renderable per submesh
		VertexBufferPtr m_instanceBuffer;                              ///< Per-particle instance data
		size_t m_instanceBufferCapacity { 0 };
		uint32 m_instanceCount { 0 };
	};

	/**
	 * @class ParticleSystem
	 * @brief Scene object owning one or more @ref EmitterInstance objects.
	 *
	 * Replaces the former single-emitter @c ParticleEmitter; a backward-compatible alias is provided
	 * along with convenience methods that operate on the first emitter.
	 */
	class ParticleSystem final : public MovableObject
	{
	public:
		explicit ParticleSystem(const String& name, GraphicsDevice& device);
		~ParticleSystem() override = default;

	public:
		// MovableObject interface
		[[nodiscard]] const String& GetMovableType() const override;
		[[nodiscard]] const AABB& GetBoundingBox() const override;
		[[nodiscard]] float GetBoundingRadius() const override;
		/// @brief Returns the system's bounds, which are world-space already.
		/// @remark EmitterInstance::UpdateBoundingBox bakes every particle through the render
		///         transform before growing the box, so the box is in world space for both
		///         simulation spaces. Letting MovableObject transform it by the parent node's full
		///         transform would apply the emitter placement a second time, putting the box twice
		///         as far from the origin: SceneNode::UpdateBounds then stretches the owning node's
		///         world AABB from the emitter all the way out to that phantom position, which
		///         octree placement, region and ray queries all take at face value. The box also
		///         changes with every simulation step, which the base class' cached box would only
		///         pick up when something moves the node.
		[[nodiscard]] const AABB& GetWorldBoundingBox(bool derive = false) const override;
		/// @brief Does nothing: the scene draws its effects itself, see Queue.
		/// @remark The box of the node an effect hangs on is only refreshed when the node moves, and an effect grows
		///         without its node moving. Found by way of its node, it would be missing or, as an addition to the scene's
		///         own list, drawn twice.
		void PopulateRenderQueue(RenderQueue& queue) override;
		void VisitRenderables(Renderable::Visitor& visitor, bool debugRenderables) override;

	public:
		/// @brief Adds the emitters that have vertices in this frame to the render queue. Called by the scene.
		void Queue(RenderQueue& queue);

		/// @brief Advances all emitters and builds their vertices.
		/// @remark For callers that drive a system manually, see SetAutoUpdate. All others are updated by the scene.
		void Update(float deltaTime);

		/// @brief Self-timed overload kept for callers that don't have a frame delta.
		void Update();

		// --- Split update used by Scene::UpdateSimulation for parallel execution ---

		/// @brief Lets time pass without simulating it. The next simulation catches up.
		void Defer(const float deltaTime) { m_deferredTime += deltaTime; }

		/// @brief Time that has passed since the last simulation.
		[[nodiscard]] float GetDeferredTime() const { return m_deferredTime; }

		/// @brief Whether the system has been simulated since it was created or reset. Before that it has no box.
		[[nodiscard]] bool HasSimulated() const { return m_hasLastWorldPos; }

		/// @brief Gets a box that holds the effect even if it was not simulated for a moment, or if its node moved on.
		[[nodiscard]] AABB GetGenerousBounds() const;

		/// @brief Main-thread step: caches the parent node transform, system velocity and camera
		///        data used by the following RunSimulation call. Touches lazy scene-node caches,
		///        so it must not run concurrently with other scene access.
		/// @param deltaTime Time in seconds, to which the deferred time is added.
		void PrepareSimulation(float deltaTime);

		/// @brief Advances all emitters using the state cached by PrepareSimulation. Pure CPU —
		///        safe to run on a TaskSystem worker (no GPU, no signals, no scene-node access).
		void RunSimulation();

		/// @brief Main-thread step: adds the emitters to the geometry of a frame.
		void AddTo(ParticleGeometry& geometry);

		/// @brief Sets for whom the effect matters. The graphics options treat effects differently by this.
		void SetAudience(const ParticleAudience audience) { m_audience = audience; }

		[[nodiscard]] ParticleAudience GetAudience() const { return m_audience; }

		/// @brief Sets how much of the effect is spawned and drawn from now on. The scene does this for effects it updates.
		void SetDetail(const ParticleDetail& detail);

		/// @brief Gets an estimate of how far the effect reaches from its centre when it is fully developed.
		[[nodiscard]] float GetReach();

		// --- Multi-emitter API ---
		void SetSystemParameters(const ParticleSystemParameters& params);
		[[nodiscard]] ParticleSystemParameters GetSystemParameters() const;
		[[nodiscard]] size_t GetEmitterCount() const { return m_emitters.size(); }
		[[nodiscard]] EmitterInstance* GetEmitter(size_t index) const;
		EmitterInstance* AddEmitter(const EmitterParameters& params = EmitterParameters());
		void RemoveEmitter(size_t index);
		void ClearEmitters();

		// --- Backward-compatible single-emitter convenience (operate on emitter 0) ---
		void SetParameters(const EmitterParameters& params);
		[[nodiscard]] const EmitterParameters& GetParameters() const;
		void SetMaterial(const MaterialPtr& material);
		[[nodiscard]] MaterialPtr GetMaterial() const;

		void Play();
		void Stop();
		void Reset();
		[[nodiscard]] bool IsPlaying() const { return m_isPlaying; }

		/// @brief True when every emitter has finished (used to auto-destroy one-shot effects).
		[[nodiscard]] bool IsFinished() const;

		/// @brief When false the scene will not auto-advance this system; the owner drives Update()
		/// manually (used by the particle editor for pause / sim-speed / scrubbing control).
		void SetAutoUpdate(bool autoUpdate) { m_autoUpdate = autoUpdate; }
		[[nodiscard]] bool IsAutoUpdate() const { return m_autoUpdate; }

		[[nodiscard]] Vector3 GetDerivedPosition() const;

		/// @brief Total live particle count across all emitters (editor stats).
		[[nodiscard]] size_t GetTotalParticleCount() const;

		/// @brief Gets a default particle material (additive or alpha).
		[[nodiscard]] static MaterialPtr GetDefaultMaterial(bool additive = false);

	private:
		void UpdateBoundingBox();

	private:
		GraphicsDevice& m_device;
		std::vector<std::unique_ptr<EmitterInstance>> m_emitters;
		bool m_isPlaying { false };
		bool m_autoUpdate { true };
		mutable AABB m_boundingBox;
		std::chrono::high_resolution_clock::time_point m_lastUpdateTime;
		Vector3 m_lastWorldPos { Vector3::Zero };
		bool m_hasLastWorldPos { false };

		// --- State cached by PrepareSimulation for the worker-side RunSimulation ---
		float m_cachedDelta { 0.0f };
		Matrix4 m_cachedWorldMatrix { Matrix4::Identity };
		Vector3 m_cachedWorldPos { Vector3::Zero };
		Vector3 m_cachedSystemVelocity { Vector3::Zero };
		Camera* m_cachedCamera { nullptr };
		Vector3 m_cachedSortCameraPos { Vector3::Zero };

		ParticleAudience m_audience { ParticleAudience::World };
		float m_deferredTime { 0.0f };
		const ParticleGeometry* m_shownIn { nullptr };   ///< Holds the vertices of this system
		uint64 m_shownFrame { 0 };                       ///< Frame of that geometry the system was last added to
		float m_reach { -1.0f };                          ///< Below 0 until it is asked for
		std::unique_ptr<ParticleGeometry> m_ownGeometry;  ///< Only for systems that are updated manually

		static const String TYPE_NAME;
	};

	/// @brief Backward-compatible alias: the scene object used to be called ParticleEmitter.
	using ParticleEmitter = ParticleSystem;
}
