// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "buffer_base.h"

#include "base/typedefs.h"

#include <memory>


namespace mmo
{
	/// This class represents the base class of a vertex buffer.
	class VertexBuffer : public BufferBase
	{
	public:
		/// 
		VertexBuffer(uint32 vertexCount, uint32 vertexSize, BufferUsage usage);
		/// Virtual default destructor because of inheritance.
		virtual ~VertexBuffer() = default;

	public:

		[[nodiscard]] uint32 GetVertexCount() const { return m_vertexCount; }
		[[nodiscard]] uint32 GetVertexSize() const { return m_vertexSize; }
		[[nodiscard]] BufferUsage GetUsage() const { return m_usage; }
		virtual std::shared_ptr<VertexBuffer> Clone() = 0;

		/// @brief Lets the active compute shader write the vertices, as a raw buffer. Only for buffers made with
		///        GraphicsDevice::CreateWritableVertexBuffer. GraphicsDevice::ClearComputeBindings ends it.
		/// @param slot Slot of the unordered access view.
		virtual void BindWritable(uint32 slot) {}

	protected:
		uint32 m_vertexCount;
		uint32 m_vertexSize;
		BufferUsage m_usage;
	};

	typedef std::shared_ptr<VertexBuffer> VertexBufferPtr;
}
