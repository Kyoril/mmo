// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "vertex_buffer_d3d11.h"
#include "base/macros.h"
#include "base/thread_checks.h"


namespace mmo
{
	bool IsDynamicUsage(BufferUsage usage)
	{
		return (static_cast<uint32>(usage) & static_cast<uint32>(BufferUsage::Dynamic)) != 0;
	}

	VertexBufferD3D11::VertexBufferD3D11(GraphicsDeviceD3D11 & device, const uint32 vertexCount, const uint32 vertexSize, const BufferUsage usage, const void* initialData)
		: VertexBuffer(vertexCount, vertexSize, usage)
		, m_device(device)
	{
		// Allocate vertex buffer
		D3D11_BUFFER_DESC bufferDesc;
		ZeroMemory(&bufferDesc, sizeof(bufferDesc));
		bufferDesc.Usage = IsDynamicUsage(usage) ? D3D11_USAGE_DYNAMIC : D3D11_USAGE_DEFAULT;
		bufferDesc.ByteWidth = m_vertexSize * m_vertexCount;
		bufferDesc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
		bufferDesc.CPUAccessFlags = IsDynamicUsage(usage) ? D3D11_CPU_ACCESS_WRITE : 0;
		bufferDesc.MiscFlags = 0;

		// Fill buffer with initial data on creation to speed things up
		D3D11_SUBRESOURCE_DATA initData;
		initData.pSysMem = initialData;
		initData.SysMemPitch = 0;
		initData.SysMemSlicePitch = 0;

		ID3D11Device& D3DDevice = m_device;
		VERIFY(SUCCEEDED(D3DDevice.CreateBuffer(&bufferDesc, initialData == nullptr ? nullptr : &initData, &m_buffer)));
	}

	VertexBufferD3D11::VertexBufferD3D11(GraphicsDeviceD3D11& device, const uint32 vertexCount, const uint32 vertexSize)
		: VertexBuffer(vertexCount, vertexSize, BufferUsage::StaticWriteOnly)
		, m_device(device)
	{
		D3D11_BUFFER_DESC bufferDesc = {};
		bufferDesc.Usage = D3D11_USAGE_DEFAULT;
		bufferDesc.ByteWidth = m_vertexSize * m_vertexCount;
		bufferDesc.BindFlags = D3D11_BIND_VERTEX_BUFFER | D3D11_BIND_UNORDERED_ACCESS;
		bufferDesc.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;

		D3D11_UNORDERED_ACCESS_VIEW_DESC viewDesc = {};
		viewDesc.Format = DXGI_FORMAT_R32_TYPELESS;
		viewDesc.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
		viewDesc.Buffer.NumElements = bufferDesc.ByteWidth / 4;
		viewDesc.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_RAW;

		ID3D11Device& d3dDevice = m_device;
		if (FAILED(d3dDevice.CreateBuffer(&bufferDesc, nullptr, &m_buffer))
			|| FAILED(d3dDevice.CreateUnorderedAccessView(m_buffer.Get(), &viewDesc, &m_writeView)))
		{
			m_buffer.Reset();
		}
	}

	void VertexBufferD3D11::BindWritable(const uint32 slot)
	{
		ASSERT_MAIN_THREAD();
		ASSERT(m_writeView);

		ID3D11DeviceContext& context = m_device;
		context.CSSetUnorderedAccessViews(slot, 1, m_writeView.GetAddressOf(), nullptr);
	}

	void * VertexBufferD3D11::Map(const LockOptions lock)
	{
		// Maps the immediate context — main-thread-only (see docs/threading.md).
		ASSERT_MAIN_THREAD();

		ID3D11DeviceContext& context = m_device;

		D3D11_MAPPED_SUBRESOURCE sub;

		if (lock == LockOptions::ReadOnly)
		{
			ASSERT(!m_tempStagingBuffer);

			// Create a staging buffer
			D3D11_BUFFER_DESC bufferDesc;
			ZeroMemory(&bufferDesc, sizeof(bufferDesc));
			bufferDesc.Usage = D3D11_USAGE_STAGING;
			bufferDesc.ByteWidth = m_vertexSize * m_vertexCount;
			bufferDesc.BindFlags = 0;
			bufferDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE | D3D11_CPU_ACCESS_READ;
			bufferDesc.MiscFlags = 0;

			ID3D11Device& d3dDevice = m_device;
			VERIFY(SUCCEEDED(d3dDevice.CreateBuffer(&bufferDesc, nullptr, &m_tempStagingBuffer)));

			// Copy the resource from the hardware buffer over to the temp buffer
			context.CopyResource(m_tempStagingBuffer.Get(), m_buffer.Get());

			// Map the staging buffer instead
			VERIFY(SUCCEEDED(context.Map(m_tempStagingBuffer.Get(), 0, MapLockOptionsToD3D11(lock), 0, &sub)));
		}
		else
		{
			VERIFY(SUCCEEDED(context.Map(m_buffer.Get(), 0, MapLockOptionsToD3D11(lock), 0, &sub)));
		}

		return sub.pData;
	}

	void VertexBufferD3D11::Unmap()
	{
		ID3D11DeviceContext& context = m_device;

		if (m_tempStagingBuffer)
		{
			context.Unmap(m_tempStagingBuffer.Get(), 0);
			m_tempStagingBuffer.Reset();
		}
		else
		{
			context.Unmap(m_buffer.Get(), 0);
		}
	}

	void VertexBufferD3D11::Set(const uint16 slot)
	{
		ID3D11Buffer* buffers[1] = { m_buffer.Get() };

		const UINT stride = m_vertexSize;
		if (slot < GraphicsDeviceD3D11::CachedVertexBufferSlots)
		{
			// A buffer that compute shaders write is unbound by the runtime behind our back: bind it every time
			if (!m_writeView && m_device.m_lastVertexBuffers[slot] == buffers[0] && m_device.m_lastVertexStrides[slot] == stride)
			{
				return;
			}
			m_device.m_lastVertexBuffers[slot] = buffers[0];
			m_device.m_lastVertexStrides[slot] = stride;
		}

		constexpr UINT offset = 0;

		ID3D11DeviceContext& context = m_device;
		context.IASetVertexBuffers(slot, ARRAYSIZE(buffers), buffers, &stride, &offset);
	}

	VertexBufferPtr VertexBufferD3D11::Clone()
	{
		auto buffer = std::make_shared<VertexBufferD3D11>(m_device, m_vertexCount, m_vertexSize, m_usage);

		ID3D11DeviceContext& context = m_device;
		D3D11_MAPPED_SUBRESOURCE sub;
		VERIFY(SUCCEEDED(context.Map(m_buffer.Get(), 0, D3D11_MAP_READ, 0, &sub)));

		void* newBufferData = buffer->Map(LockOptions::Discard);
		memcpy(newBufferData, sub.pData, m_vertexSize * m_vertexCount);
		buffer->Unmap();

		context.Unmap(m_buffer.Get(), 0);

		return std::move(buffer);
	}
}
