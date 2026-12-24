// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "particle_geometry.h"

#include "camera.h"
#include "particle_emitter.h"
#include "particle_trail.h"

#include "base/profiler.h"
#include "base/task_system.h"
#include "graphics/vertex_declaration.h"
#include "math/quaternion.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <iterator>

// The shaders exist for Direct3D only. Everywhere else the processor builds the vertices.
#ifdef _WIN32
#	include <Windows.h>
#	include "shaders/CS_ParticleQuads.h"
#	include "shaders/CS_ParticleTrails.h"
#endif

namespace mmo
{
	namespace
	{
		/// Threads per group of the compute shaders.
		constexpr size_t ThreadsPerGroup = 64;

		/// Half the width of the thinnest ribbon as seen from the camera, in radians. About two pixels on a 1080p screen:
		/// the bright line in the middle of a thread is a quarter of its width.
		constexpr float MinTrailAngle = 0.0015f;

		/// Fewer emitters than this are not worth waking up another worker.
		constexpr size_t EmittersPerTask = 6;

		bool s_computeEnabled = true;

		/// The constants of ParticleCommon.hlsli.
		struct ParticleConstants
		{
			Vector3 viewPosition;
			uint32 quadCount;
			Vector3 viewRight;
			uint32 pointCount;
			Vector3 viewUp;
			uint32 firstTrailVertex;
			Vector3 viewForward;
			uint32 padding;
		};

		static_assert(sizeof(ParticleConstants) == 64, "ParticleConstants is read by ParticleCommon.hlsli");

		float Fraction(const float value)
		{
			return value - std::floor(value);
		}

		Vector3 NormalizeOr(const Vector3& vector, const Vector3& fallback)
		{
			const float squared = vector.GetSquaredLength();
			return squared > 1e-12f ? vector / std::sqrt(squared) : fallback;
		}

		uint32 ReplaceAlpha(const uint32 color, const float alpha)
		{
			return (color & 0x00ffffff) | (static_cast<uint32>(std::clamp(alpha, 0.0f, 1.0f) * 255.0f) << 24);
		}

		/// @brief Orients a tumbling splinter: it spins around its long axis while that axis slowly turns.
		void GetTumblingAxes(const ParticleQuad& quad, Vector3& right, Vector3& up)
		{
			constexpr float twoPi = 6.28318531f;

			// Evenly spread directions, so that a cloud of splinters has no common grain.
			const float height = Fraction(quad.randomPhase * 13.7f) * 2.0f - 1.0f;
			const float turn = Fraction(quad.randomPhase * 7.31f) * twoPi + quad.rotation * 0.37f;
			const float radius = std::sqrt(std::max(0.0f, 1.0f - height * height));
			up = Vector3(radius * std::cos(turn), height, radius * std::sin(turn));

			Vector3 side = up.Cross(std::abs(height) > 0.95f ? Vector3::UnitX : Vector3::UnitY);
			side.Normalize();
			const Vector3 front = side.Cross(up);

			right = side * std::cos(quad.rotation) + front * std::sin(quad.rotation);
		}

		/// @brief Gets the direction of a trail at one of its points, pointing towards the head.
		Vector3 GetTrailDirection(const ParticleTrail& trail, const ParticleTrailPoint* points, const uint32 index)
		{
			const uint32 before = index > 0 ? index - 1 : 0;
			const uint32 after = std::min(index + 1, trail.pointCount - 1);
			return points[trail.firstPoint + before].position - points[trail.firstPoint + after].position;
		}

		/// @brief Makes sure that a buffer for descriptions has room for a number of elements.
		void EnsureStructuredBuffer(GraphicsDevice& device, StructuredBufferPtr& buffer, const size_t elementSize, const size_t count)
		{
			if (!buffer || buffer->GetElementCount() < count)
			{
				buffer = device.CreateStructuredBuffer(elementSize, std::bit_ceil(std::max<size_t>(count, 256)));
			}
		}

		uint32 GetGroupCount(const size_t threads)
		{
			return static_cast<uint32>((threads + ThreadsPerGroup - 1) / ThreadsPerGroup);
		}
	}

	ParticleView::ParticleView(const Camera& camera)
		: position(camera.GetDerivedPosition())
		, right(camera.GetDerivedOrientation() * Vector3::UnitX)
		, up(camera.GetDerivedOrientation() * Vector3::UnitY)
		, forward(camera.GetDerivedOrientation() * Vector3::NegativeUnitZ)
	{
	}

	uint32 PackParticleColor(const Vector4& color)
	{
		const auto toByte = [](const float value) { return static_cast<uint32>(std::clamp(value, 0.0f, 1.0f) * 255.0f); };
		return toByte(color.w) << 24 | toByte(color.z) << 16 | toByte(color.y) << 8 | toByte(color.x);
	}

	void WriteQuadVertices(const ParticleQuad& quad, const ParticleQuadStyle& style, const ParticleView& view, ParticleVertex* vertices)
	{
		const Vector3 toCamera = view.position - quad.position;

		Vector3 right = view.right;
		Vector3 up = view.up;
		float halfLength = quad.halfSize;
		uint32 color = quad.color;

		switch (static_cast<ParticleRenderMode>(style.renderMode))
		{
		case ParticleRenderMode::Tumbling:
		{
			GetTumblingAxes(quad, right, up);

			// A splinter flashes in the moment it faces the camera, like a flake that catches the light.
			const float facing = std::abs(right.Cross(up).Dot(NormalizeOr(toCamera, Vector3::Zero)));
			const float glint = std::clamp(style.glint, 0.0f, 1.0f);
			const float alpha = static_cast<float>(color >> 24) / 255.0f;
			// The alpha has been rounded once already. Half a step more keeps it from losing another one.
			color = ReplaceAlpha(color, alpha * ((1.0f - glint) + glint * std::pow(facing, 8.0f)) + 0.5f / 255.0f);
			halfLength *= std::max(1.0f, style.lengthScale);
			break;
		}

		case ParticleRenderMode::VelocityAligned:
		case ParticleRenderMode::Stretched:
		{
			const float speed = quad.velocity.GetLength();
			up = speed > 1e-4f ? quad.velocity / speed : view.up;
			right = up.Cross(view.forward);
			if (right.GetSquaredLength() < 1e-6f)
			{
				right = view.right;
			}
			else
			{
				right.Normalize();
			}
			if (static_cast<ParticleRenderMode>(style.renderMode) == ParticleRenderMode::Stretched)
			{
				halfLength *= std::max(1.0f, style.lengthScale);
			}
			break;
		}

		case ParticleRenderMode::HorizontalBillboard:
			right = Vector3::UnitX;
			up = Vector3::UnitZ;
			[[fallthrough]];

		default:
			if (quad.rotation != 0.0f)
			{
				const float c = std::cos(quad.rotation);
				const float s = std::sin(quad.rotation);
				const Vector3 turned = right * c + up * s;
				up = up * c - right * s;
				right = turned;
			}
			break;
		}

		const Vector3 normal = GetParticleNormal(right, up, toCamera);
		const Vector3 across = right * quad.halfSize;
		const Vector3 along = up * halfLength;

		const uint32 columns = std::max<uint32>(1, style.spriteColumns);
		const uint32 rows = std::max<uint32>(1, style.spriteRows);
		const uint32 frame = quad.sprite % (columns * rows);
		const float du = 1.0f / static_cast<float>(columns);
		const float dv = 1.0f / static_cast<float>(rows);
		const float u = static_cast<float>(frame % columns) * du;
		const float v = static_cast<float>(frame / columns) * dv;

		vertices[0] = { quad.position - across - along, color, normal, up, right, { u, v + dv } };
		vertices[1] = { quad.position + across - along, color, normal, up, right, { u + du, v + dv } };
		vertices[2] = { quad.position + across + along, color, normal, up, right, { u + du, v } };
		vertices[3] = { quad.position - across + along, color, normal, up, right, { u, v } };
	}

	void WriteTrailVertices(const ParticleTrail& trail, const ParticleTrailPoint* points, const uint32 index, const ParticleView& view,
		ParticleVertex* vertices)
	{
		const Vector3& position = points[trail.firstPoint + index].position;
		const Vector3 toCamera = view.position - position;
		const float distance = toCamera.GetLength();

		Vector3 across = view.right;
		float slant = 1.0f;
		const Vector3 along = GetTrailDirection(trail, points, index);
		if (const Vector3 side = along.Cross(toCamera); side.GetSquaredLength() > 1e-10f)
		{
			// The sine of the angle between ribbon and line of sight. A ribbon seen almost end-on has no length on the
			// screen, and at full width its points would fan out into a star.
			slant = side.GetLength() / (along.GetLength() * distance);
			across = side.NormalizedCopy();
		}
		else
		{
			// Where the ribbon runs straight at the camera or has no length yet, the last side is kept, which avoids a
			// twist.
			for (uint32 other = index; other-- > 0;)
			{
				const Vector3 otherSide = GetTrailDirection(trail, points, other).Cross(view.position - points[trail.firstPoint + other].position);
				if (otherSide.GetSquaredLength() > 1e-10f)
				{
					across = otherSide.NormalizedCopy();
					break;
				}
			}
		}

		const float t = std::min(1.0f, static_cast<float>(index) / (static_cast<float>(trail.pointCount - 1) * trail.fill));
		// Pointed at both ends and widest in the front third: a ribbon that starts at full width looks cut off.
		const float profile = std::max(0.0f, std::sin(3.14159265f * std::pow(t, 0.6f)));
		const float halfWidth = trail.halfSize * profile * (0.15f + 0.85f * slant);

		// A line thinner than a pixel breaks up into dots. From where that starts it keeps its width on the screen and gets
		// fainter instead.
		const float minHalfWidth = std::max(distance * MinTrailAngle, 1e-5f);
		const Vector3 offset = across * std::max(halfWidth, minHalfWidth);
		const uint32 color = ReplaceAlpha(trail.color, trail.alpha * (1.0f - t) * std::min(1.0f, halfWidth / minHalfWidth));

		// The normal points towards the viewer, like that of every other particle.
		vertices[0] = { position - offset, color, -view.forward, Vector3::UnitY, across, { 0.0f, t } };
		vertices[1] = { position + offset, color, -view.forward, Vector3::UnitY, across, { 1.0f, t } };
	}

	ParticleGeometry::ParticleGeometry(GraphicsDevice& device)
		: m_device(device)
		, m_vertexData(std::make_unique<VertexData>(&device))
		, m_trailIndices(ParticleTrailPool::MaxSegments + 1)
	{
		size_t offset = 0;
		const auto addElement = [this, &offset](const VertexElementType type, const VertexElementSemantic semantic)
		{
			offset += m_vertexData->vertexDeclaration->AddElement(0, offset, type, semantic).GetSize();
		};
		addElement(VertexElementType::Float3, VertexElementSemantic::Position);
		addElement(VertexElementType::ColorArgb, VertexElementSemantic::Diffuse);
		addElement(VertexElementType::Float3, VertexElementSemantic::Normal);
		addElement(VertexElementType::Float3, VertexElementSemantic::Binormal);
		addElement(VertexElementType::Float3, VertexElementSemantic::Tangent);
		addElement(VertexElementType::Float2, VertexElementSemantic::TextureCoordinate);
	}

	ParticleGeometry::~ParticleGeometry() = default;

	void ParticleGeometry::SetComputeEnabled(const bool enabled)
	{
		s_computeEnabled = enabled;
	}

	bool ParticleGeometry::IsComputeEnabled()
	{
		return s_computeEnabled;
	}

	void ParticleGeometry::Begin(const Camera& camera)
	{
		m_view = ParticleView(camera);
		++m_frame;
		m_jobs.clear();
		m_styles.clear();
		m_quadCount = 0;
		m_trailCount = 0;
		m_pointCount = 0;
	}

	void ParticleGeometry::Add(EmitterInstance& emitter)
	{
		const size_t particles = emitter.GetParticleCount();
		if (particles == 0 || !emitter.GetParameters().enabled)
		{
			return;
		}

		Job job;
		job.emitter = &emitter;
		job.firstPoint = static_cast<uint32>(m_pointCount);
		if (emitter.IsTrailMode())
		{
			job.style = 0;
			job.trailPoints = emitter.GetDrawnTrailPoints();
			job.first = static_cast<uint32>(m_trailCount);
			job.count = static_cast<uint32>(std::min(particles, GetMaxTrails(job.trailPoints)));
			m_trailCount += job.count;
			m_pointCount += static_cast<size_t>(job.count) * job.trailPoints;
		}
		else
		{
			const EmitterParameters& parameters = emitter.GetParameters();
			job.style = static_cast<uint32>(m_styles.size());
			job.trailPoints = 0;
			job.first = static_cast<uint32>(m_quadCount);
			job.count = static_cast<uint32>(std::min(particles, MaxQuads));
			m_quadCount += job.count;

			ParticleQuadStyle style {};
			style.renderMode = static_cast<uint32>(parameters.renderMode);
			style.lengthScale = parameters.lengthScale;
			style.glint = parameters.glint;
			style.spriteColumns = parameters.spriteSheetColumns;
			style.spriteRows = parameters.spriteSheetRows;
			m_styles.push_back(style);
		}
		m_jobs.push_back(job);
	}

	void ParticleGeometry::Build()
	{
		if (m_jobs.empty())
		{
			return;
		}

		PROFILE_SCOPE("Particles: vertices");

		m_quads.resize(std::max(m_quads.size(), m_quadCount));
		m_trails.resize(std::max(m_trails.size(), m_trailCount));
		m_points.resize(std::max(m_points.size(), m_pointCount));

		EnsureVertexBuffer(GetVertexCount());
		if (m_useCompute)
		{
			Describe(nullptr);
			RunCompute();
		}
		else
		{
			// The workers write into the mapped buffer. Mapping it stays with the main thread.
			auto* vertices = static_cast<ParticleVertex*>(m_vertexBuffer->Map(LockOptions::Discard));
			Describe(vertices);
			m_vertexBuffer->Unmap();
		}

		AssignDraws();
	}

	void ParticleGeometry::Describe(ParticleVertex* vertices)
	{
		TaskSystem::Get().ParallelFor(m_jobs.size(), EmittersPerTask, [this, vertices](const size_t begin, const size_t end)
		{
			for (size_t i = begin; i < end; ++i)
			{
				const Job& job = m_jobs[i];
				if (job.trailPoints == 0)
				{
					job.emitter->DescribeQuads(&m_quads[job.first], job.count, job.style);
					for (uint32 quad = 0; vertices && quad < job.count; ++quad)
					{
						const size_t index = job.first + quad;
						WriteQuadVertices(m_quads[index], m_styles[job.style], m_view, vertices + index * 4);
					}
					continue;
				}

				job.emitter->DescribeTrails(&m_trails[job.first], &m_points[job.firstPoint], job.count, job.trailPoints, job.first, job.firstPoint);
				for (uint32 trail = 0; vertices && trail < job.count; ++trail)
				{
					const ParticleTrail& described = m_trails[job.first + trail];
					ParticleVertex* target = vertices + m_quadCount * 4 + static_cast<size_t>(described.firstPoint) * 2;
					for (uint32 point = 0; point < described.pointCount; ++point)
					{
						WriteTrailVertices(described, m_points.data(), point, m_view, target + static_cast<size_t>(point) * 2);
					}
				}
			}
		});
	}

	void ParticleGeometry::AssignDraws()
	{
		for (const Job& job : m_jobs)
		{
			ParticleDraw& draw = job.emitter->GetRenderable()->GetDraw();
			draw.frame = m_frame;
			draw.indexData.indexStart = 0;
			if (job.trailPoints == 0)
			{
				draw.baseVertex = static_cast<int32>(job.first * 4);
				draw.indexData.indexBuffer = GetQuadIndices(job.count);
				draw.indexData.indexCount = static_cast<size_t>(job.count) * 6;
			}
			else
			{
				draw.baseVertex = static_cast<int32>(m_quadCount * 4 + static_cast<size_t>(job.firstPoint) * 2);
				draw.indexData.indexBuffer = GetTrailIndices(job.trailPoints, job.count);
				draw.indexData.indexCount = static_cast<size_t>(job.count) * (job.trailPoints - 1) * 6;
			}
			job.emitter->GetRenderable()->SetGeometry(*this);
		}
	}

	void ParticleGeometry::EnsureVertexBuffer(const size_t vertexCount)
	{
		const bool wantsCompute = s_computeEnabled;
		if (m_vertexBuffer && m_vertexBuffer->GetVertexCount() >= vertexCount && m_vertexBufferIsWritable == wantsCompute)
		{
			return;
		}

		const size_t capacity = std::bit_ceil(std::max<size_t>(vertexCount, 1024));
		m_vertexBuffer = nullptr;
#ifdef _WIN32
		if (wantsCompute)
		{
			m_vertexBuffer = m_device.CreateWritableVertexBuffer(capacity, sizeof(ParticleVertex));
			if (m_vertexBuffer && !m_quadShader)
			{
				m_quadShader = m_device.CreateShader(ShaderType::ComputeShader, g_CS_ParticleQuads, std::size(g_CS_ParticleQuads));
				m_trailShader = m_device.CreateShader(ShaderType::ComputeShader, g_CS_ParticleTrails, std::size(g_CS_ParticleTrails));
				m_constants = m_device.CreateConstantBuffer(sizeof(ParticleConstants));
			}
			if (!m_quadShader || !m_trailShader || !m_constants)
			{
				m_vertexBuffer = nullptr;
			}
		}
#endif
		m_useCompute = m_vertexBuffer != nullptr;
		if (!m_vertexBuffer)
		{
			m_vertexBuffer = m_device.CreateVertexBuffer(capacity, sizeof(ParticleVertex), BufferUsage::DynamicWriteOnlyDiscardable, nullptr);
		}

		// Remembers what was asked for: a device that cannot do it is not asked again every frame.
		m_vertexBufferIsWritable = wantsCompute;
		m_vertexData->vertexBufferBinding->SetBinding(0, m_vertexBuffer);
		m_vertexData->vertexStart = 0;
		m_vertexData->vertexCount = static_cast<uint32>(capacity);
	}

	void ParticleGeometry::RunCompute()
	{
		m_device.BeginGpuScope("GPU: Particle vertices");

		ParticleConstants constants {};
		constants.viewPosition = m_view.position;
		constants.quadCount = static_cast<uint32>(m_quadCount);
		constants.viewRight = m_view.right;
		constants.pointCount = static_cast<uint32>(m_pointCount);
		constants.viewUp = m_view.up;
		constants.firstTrailVertex = static_cast<uint32>(m_quadCount * 4);
		constants.viewForward = m_view.forward;
		m_constants->Update(&constants);
		m_constants->BindToStage(ShaderType::ComputeShader, 0);

		if (m_quadCount > 0)
		{
			EnsureStructuredBuffer(m_device, m_quadBuffer, sizeof(ParticleQuad), m_quadCount);
			EnsureStructuredBuffer(m_device, m_styleBuffer, sizeof(ParticleQuadStyle), m_styles.size());
			m_quadBuffer->Update(m_quads.data(), m_quadCount);
			m_styleBuffer->Update(m_styles.data(), m_styles.size());

			m_quadShader->Set();
			m_quadBuffer->BindToStage(ShaderType::ComputeShader, 0);
			m_styleBuffer->BindToStage(ShaderType::ComputeShader, 1);
			m_vertexBuffer->BindWritable(0);
			m_device.Dispatch(GetGroupCount(m_quadCount), 1, 1);
			m_device.ClearComputeBindings();
		}

		if (m_pointCount > 0)
		{
			EnsureStructuredBuffer(m_device, m_trailBuffer, sizeof(ParticleTrail), m_trailCount);
			EnsureStructuredBuffer(m_device, m_pointBuffer, sizeof(ParticleTrailPoint), m_pointCount);
			m_trailBuffer->Update(m_trails.data(), m_trailCount);
			m_pointBuffer->Update(m_points.data(), m_pointCount);

			m_trailShader->Set();
			m_trailBuffer->BindToStage(ShaderType::ComputeShader, 0);
			m_pointBuffer->BindToStage(ShaderType::ComputeShader, 1);
			m_vertexBuffer->BindWritable(0);
			m_device.Dispatch(GetGroupCount(m_pointCount), 1, 1);
			m_device.ClearComputeBindings();
		}

		m_device.EndGpuScope();
	}

	const IndexBufferPtr& ParticleGeometry::GetQuadIndices(const size_t quads)
	{
		if (m_quadIndices.capacity < quads)
		{
			const size_t capacity = std::min(std::bit_ceil(std::max<size_t>(quads, 256)), MaxQuads);
			std::vector<uint16> indices;
			indices.reserve(capacity * 6);
			for (size_t i = 0; i < capacity; ++i)
			{
				const auto base = static_cast<uint16>(i * 4);
				for (const uint16 corner : { 0, 1, 2, 2, 3, 0 })
				{
					indices.push_back(static_cast<uint16>(base + corner));
				}
			}

			m_quadIndices.buffer = m_device.CreateIndexBuffer(indices.size(), IndexBufferSize::Index_16, BufferUsage::StaticWriteOnly, indices.data());
			m_quadIndices.capacity = capacity;
		}

		return m_quadIndices.buffer;
	}

	const IndexBufferPtr& ParticleGeometry::GetTrailIndices(const uint32 points, const size_t trails)
	{
		IndexSet& set = m_trailIndices[points];
		if (set.capacity < trails)
		{
			const size_t capacity = std::min(std::bit_ceil(std::max<size_t>(trails, 16)), GetMaxTrails(points));
			std::vector<uint16> indices;
			indices.reserve(capacity * (points - 1) * 6);
			for (size_t trail = 0; trail < capacity; ++trail)
			{
				for (uint32 point = 0; point + 1 < points; ++point)
				{
					const auto base = static_cast<uint16>((trail * points + point) * 2);
					for (const uint16 corner : { 0, 1, 2, 1, 3, 2 })
					{
						indices.push_back(static_cast<uint16>(base + corner));
					}
				}
			}

			set.buffer = m_device.CreateIndexBuffer(indices.size(), IndexBufferSize::Index_16, BufferUsage::StaticWriteOnly, indices.data());
			set.capacity = capacity;
		}

		return set.buffer;
	}
}
