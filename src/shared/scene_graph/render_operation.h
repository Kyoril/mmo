// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "graphics/graphics_device.h"
#include "graphics/vertex_index_data.h"

namespace mmo
{
	class RenderOperation
	{
	public:
		explicit RenderOperation(const uint32 renderGroupId)
			: m_renderGroupId(renderGroupId)
		{
		}

		/// @brief Resets the operation to defaults for reuse without releasing the heap storage of its
		///        constant-buffer vectors. Reusing a single RenderOperation across draw calls (clearing
		///        instead of reconstructing) avoids a per-draw-call heap allocation for these vectors,
		///        which matters because RenderSingleObject runs once per visible object per pass.
		void Reset(const uint32 renderGroupId)
		{
			m_renderGroupId = renderGroupId;
			topology = TopologyType::TriangleList;
			vertexFormat = VertexFormat::PosColor;
			vertexData = nullptr;
			indexData = nullptr;
			baseVertex = 0;
			material.reset();
			pixelShaderType = PixelShaderType::Forward;
			vertexConstantBuffers.clear();
			pixelConstantBuffers.clear();
			instanceBuffer = nullptr;
			instanceStart = 0;
			instanceCount = 0;
			mirrored = false;
		}

	public:
		TopologyType topology { TopologyType::TriangleList };

		VertexFormat vertexFormat { VertexFormat::PosColor };

		VertexData* vertexData{ nullptr };

		IndexData* indexData{ nullptr };

		/// @brief Added to every index of a draw without instancing, for geometry that shares a vertex buffer.
		int32 baseVertex{ 0 };

		MaterialPtr material{nullptr};

		PixelShaderType pixelShaderType{ PixelShaderType::Forward };

		std::vector<ConstantBuffer*> vertexConstantBuffers{};

		std::vector<ConstantBuffer*> pixelConstantBuffers{};

		/// @brief Instance buffer for GPU instancing. If non-null, enables instanced rendering.
		VertexBuffer* instanceBuffer{ nullptr };

		/// @brief Index of the first instance to read from instanceBuffer.
		uint32 instanceStart{ 0 };

		/// @brief Number of instances to render when instanceBuffer is set.
		uint32 instanceCount{ 0 };

		/// @brief Whether the geometry is drawn mirrored (negative determinant), which reverses its
		///        winding and flips the face to cull. Set by renderables whose instance matrices carry
		///        the transform; the scene additionally flips it for a mirrored world transform.
		bool mirrored{ false };

		uint32 GetRenderGroupId() const { return m_renderGroupId; }

	private:
		uint32 m_renderGroupId;
	};
}
