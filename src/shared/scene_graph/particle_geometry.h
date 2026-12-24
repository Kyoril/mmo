// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

/**
 * @file particle_geometry.h
 *
 * @brief Turns the simulated particles of all visible effects into vertices, once per frame.
 *
 * Every emitter describes its particles in a compact form, on whichever thread is free. A compute shader makes the
 * vertices of all of them in two dispatches, straight into one vertex buffer that every emitter draws a part of. Where a
 * device cannot do that, the same description is turned into vertices by the functions below, spread over the worker
 * threads. The shaders in shaders/CS_Particle*.hlsl and these functions have to agree.
 */

#pragma once

#include "base/non_copyable.h"
#include "base/typedefs.h"
#include "graphics/constant_buffer.h"
#include "graphics/graphics_device.h"
#include "graphics/structured_buffer.h"
#include "graphics/vertex_format.h"
#include "graphics/vertex_index_data.h"
#include "math/vector3.h"

#include <memory>
#include <vector>

namespace mmo
{
	class Camera;
	class EmitterInstance;

	/// @brief The vertex every particle material reads.
	using ParticleVertex = POS_COL_NORMAL_BINORMAL_TANGENT_TEX_VERTEX;

	/// @brief The camera as the vertices of particles need it.
	struct ParticleView
	{
		Vector3 position { Vector3::Zero };
		Vector3 right { Vector3::UnitX };
		Vector3 up { Vector3::UnitY };
		Vector3 forward { Vector3::NegativeUnitZ };

		ParticleView() = default;

		explicit ParticleView(const Camera& camera);
	};

	/// @brief One particle that is drawn as a quad. Positions and directions are in world space.
	struct ParticleQuad
	{
		Vector3 position;
		float halfSize;
		Vector3 velocity;
		float rotation;
		uint32 color;        ///< RGBA, 8 bits each, red in the lowest
		uint32 style;        ///< Index into the styles
		float randomPhase;
		uint32 sprite;       ///< Frame of the sprite sheet
	};

	static_assert(sizeof(ParticleQuad) == 48, "ParticleQuad is read by CS_ParticleQuads.hlsl");

	/// @brief What all quads of an emitter have in common.
	struct ParticleQuadStyle
	{
		uint32 renderMode;   ///< ParticleRenderMode
		float lengthScale;
		float glint;
		uint32 spriteColumns;
		uint32 spriteRows;
		uint32 padding[3];
	};

	static_assert(sizeof(ParticleQuadStyle) == 32, "ParticleQuadStyle is read by CS_ParticleQuads.hlsl");

	/// @brief One particle that is drawn as a ribbon.
	struct ParticleTrail
	{
		uint32 color;        ///< RGBA like ParticleQuad::color, of which only RGB is used
		float alpha;
		float halfSize;
		float fill;          ///< How much of its full length the trail has reached, above 0
		uint32 firstPoint;   ///< Index of the head in the points
		uint32 pointCount;
		uint32 padding[2];
	};

	static_assert(sizeof(ParticleTrail) == 32, "ParticleTrail is read by CS_ParticleTrails.hlsl");

	/// @brief A point along a trail, in world space.
	struct ParticleTrailPoint
	{
		Vector3 position;
		uint32 trail;        ///< Index into the trails
	};

	static_assert(sizeof(ParticleTrailPoint) == 16, "ParticleTrailPoint is read by CS_ParticleTrails.hlsl");

	/// @brief Packs a colour with components from 0 to 1 into 8 bits each, red in the lowest.
	[[nodiscard]] uint32 PackParticleColor(const Vector4& color);

	/// @brief Writes the four vertices of a quad. Counterpart of CS_ParticleQuads.hlsl.
	void WriteQuadVertices(const ParticleQuad& quad, const ParticleQuadStyle& style, const ParticleView& view, ParticleVertex* vertices);

	/// @brief Writes the two vertices of a trail point. Counterpart of CS_ParticleTrails.hlsl.
	/// @param trail The trail.
	/// @param points All points, which the trail refers to.
	/// @param index Position of the point in the trail, 0 being the head.
	/// @param view The camera.
	/// @param vertices Receives two vertices.
	void WriteTrailVertices(const ParticleTrail& trail, const ParticleTrailPoint* points, uint32 index, const ParticleView& view,
		ParticleVertex* vertices);

	/// @brief The part of the shared vertices that one emitter draws.
	struct ParticleDraw
	{
		IndexData indexData;
		int32 baseVertex { 0 };
		uint64 frame { 0 };   ///< The frame it was made for, see ParticleGeometry::GetFrame
	};

	/// @brief Collects the visible emitters of a frame and builds their vertices.
	class ParticleGeometry final : public NonCopyable
	{
	public:
		explicit ParticleGeometry(GraphicsDevice& device);
		~ParticleGeometry() override;

	public:
		/// @brief Number of trails one emitter can draw, given that its indices are 16 bits wide.
		/// @param points Points per trail.
		[[nodiscard]] static size_t GetMaxTrails(const uint32 points) { return 65535 / (static_cast<size_t>(points) * 2); }

		/// @brief Number of quads one emitter can draw.
		static constexpr size_t MaxQuads = 65535 / 4;

		/// @brief Lets the processor build the vertices although the graphics card could, to compare the two.
		static void SetComputeEnabled(bool enabled);

		[[nodiscard]] static bool IsComputeEnabled();

		/// @brief Whether the graphics card builds the vertices.
		[[nodiscard]] bool UsesCompute() const { return m_useCompute; }

		/// @brief Starts a frame. The draws of the frame before are void from here on.
		void Begin(const Camera& camera);

		/// @brief Adds an emitter that draws quads or trails. It must not change before Build has returned.
		void Add(EmitterInstance& emitter);

		/// @brief Builds the vertices of everything that was added. Main thread only.
		void Build();

		/// @brief Identifies the current frame. A draw of another frame refers to vertices that have been overwritten.
		[[nodiscard]] uint64 GetFrame() const { return m_frame; }

		[[nodiscard]] VertexData* GetVertexData() const { return m_vertexData.get(); }

		/// @brief Number of vertices built in this frame.
		[[nodiscard]] size_t GetVertexCount() const { return m_quadCount * 4 + m_pointCount * 2; }

	private:
		/// @brief An emitter with the ranges it fills.
		struct Job
		{
			EmitterInstance* emitter;
			uint32 style;        ///< Quads: index of the style
			uint32 first;        ///< First quad or trail
			uint32 count;        ///< Number of quads or trails
			uint32 firstPoint;   ///< Trails: first point
			uint32 trailPoints;  ///< Trails: points per trail, 0 for quads
		};

		/// @brief Lets the emitters describe their particles, on the worker threads.
		/// @param vertices Where to write the vertices as well, or null if a compute shader makes them.
		void Describe(ParticleVertex* vertices);

		void AssignDraws();

		void EnsureVertexBuffer(size_t vertexCount);

		void RunCompute();

		[[nodiscard]] const IndexBufferPtr& GetQuadIndices(size_t quads);

		[[nodiscard]] const IndexBufferPtr& GetTrailIndices(uint32 points, size_t trails);

	private:
		struct IndexSet
		{
			IndexBufferPtr buffer;
			size_t capacity { 0 };   ///< Quads or trails the buffer has indices for
		};

		GraphicsDevice& m_device;
		ParticleView m_view;
		uint64 m_frame { 0 };
		std::vector<Job> m_jobs;

		// Descriptions of the frame. Only ever grown: clearing them would mean to initialise them again.
		std::vector<ParticleQuad> m_quads;
		std::vector<ParticleQuadStyle> m_styles;
		std::vector<ParticleTrail> m_trails;
		std::vector<ParticleTrailPoint> m_points;
		size_t m_quadCount { 0 };
		size_t m_trailCount { 0 };
		size_t m_pointCount { 0 };

		std::unique_ptr<VertexData> m_vertexData;
		VertexBufferPtr m_vertexBuffer;
		IndexSet m_quadIndices;
		std::vector<IndexSet> m_trailIndices;   ///< By number of points per trail

		// Resources of the compute shaders
		bool m_useCompute { false };
		bool m_vertexBufferIsWritable { false };
		ShaderPtr m_quadShader;
		ShaderPtr m_trailShader;
		ConstantBufferPtr m_constants;
		StructuredBufferPtr m_quadBuffer;
		StructuredBufferPtr m_styleBuffer;
		StructuredBufferPtr m_trailBuffer;
		StructuredBufferPtr m_pointBuffer;
	};
}
