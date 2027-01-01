
#include "vertex_declaration_d3d11.h"
#include "graphics_device_d3d11.h"
#include "vertex_shader_d3d11.h"
#include "log/default_log_levels.h"

namespace mmo
{
	VertexDeclarationD3D11::VertexDeclarationD3D11(GraphicsDeviceD3D11& device)
		: VertexDeclaration()
		, m_device(device)
	{
	}

	VertexDeclarationD3D11::~VertexDeclarationD3D11() = default;

	DXGI_FORMAT MapDeclarationFormatD3D11(VertexElementType type)
	{
		switch(type)
		{
			case VertexElementType::Float1:
				return DXGI_FORMAT_R32_FLOAT;
			case VertexElementType::Float2:
				return DXGI_FORMAT_R32G32_FLOAT;
			case VertexElementType::Float3:
				return DXGI_FORMAT_R32G32B32_FLOAT;
			case VertexElementType::Float4:
				return DXGI_FORMAT_R32G32B32A32_FLOAT;

			case VertexElementType::Color:
			case VertexElementType::ColorAbgr:
			case VertexElementType::ColorArgb:
				return DXGI_FORMAT_R8G8B8A8_UNORM;

			case VertexElementType::UByte4:
				return DXGI_FORMAT_R8G8B8A8_UINT;

			case VertexElementType::Int1:
				return DXGI_FORMAT_R32_SINT;
			case VertexElementType::Int2:
				return DXGI_FORMAT_R32G32_SINT;
			case VertexElementType::Int3:
				return DXGI_FORMAT_R32G32B32_SINT;
			case VertexElementType::Int4:
				return DXGI_FORMAT_R32G32B32A32_SINT;

			case VertexElementType::UInt1:
				return DXGI_FORMAT_R32_UINT;
			case VertexElementType::UInt2:
				return DXGI_FORMAT_R32G32_UINT;
			case VertexElementType::UInt3:
				return DXGI_FORMAT_R32G32B32_UINT;
			case VertexElementType::UInt4:
				return DXGI_FORMAT_R32G32B32A32_UINT;

			case VertexElementType::Short1:
				return DXGI_FORMAT_R16_SINT;
			case VertexElementType::Short2:
				return DXGI_FORMAT_R16G16_SINT;
			case VertexElementType::Short4:
				return DXGI_FORMAT_R16G16B16A16_SINT;

			case VertexElementType::UShort1:
				return DXGI_FORMAT_R16_UINT;
			case VertexElementType::UShort2:
				return DXGI_FORMAT_R16G16_UINT;
			case VertexElementType::UShort4:
				return DXGI_FORMAT_R16G16B16A16_UINT;

		default:
			ASSERT(!! "Unsupported vertex element type!");
			return DXGI_FORMAT_UNKNOWN;
		}
	}

	const String& MapSemanticNameD3D11(VertexElementSemantic semantic)
	{
		static String semanticNames[8] = {
			"POSITION",
			"BLENDWEIGHT",
			"BLENDINDICES",
			"NORMAL",
			"COLOR",
			"TEXCOORD",
			"BINORMAL",
			"TANGENT"
		};

		ASSERT(static_cast<uint8>(semantic) < 8);
		return semanticNames[static_cast<uint8>(semantic)];
	}

	ID3D11InputLayout* VertexDeclarationD3D11::GetILayoutByShader(VertexShaderD3D11& boundVertexProgram, VertexBufferBinding* binding)
	{
		if (m_lastShader == &boundVertexProgram)
		{
			return m_lastLayout;
		}

		// For backward compatibility, check the local map first
		if (const auto it = m_shaderToILayoutMap.find(&boundVertexProgram); it != m_shaderToILayoutMap.end())
		{
			m_lastShader = &boundVertexProgram;
			m_lastLayout = it->second.Get();
			return m_lastLayout;
		}
		
		// Create the input element descriptions
		std::vector<D3D11_INPUT_ELEMENT_DESC> inputElements;
		inputElements.reserve(m_elementList.size());
		
		for (auto element : m_elementList)
		{
			D3D11_INPUT_ELEMENT_DESC elementDesc;
			
			elementDesc.SemanticName = MapSemanticNameD3D11(element.GetSemantic()).c_str();
			elementDesc.SemanticIndex = element.GetIndex();
			elementDesc.Format = MapDeclarationFormatD3D11(element.GetType());
			elementDesc.InputSlot = element.GetSource();
			elementDesc.AlignedByteOffset = element.GetOffset();
			elementDesc.InputSlotClass = D3D11_INPUT_PER_VERTEX_DATA;
			elementDesc.InstanceDataStepRate = 0;
			inputElements.push_back(elementDesc);
		}
		
		// Get the input layout from the global cache
		ID3D11InputLayout* layout = m_device.GetOrCreateInputLayout(
			this, &boundVertexProgram, inputElements);
		
		if (layout)
		{
			// Store in the local map for backward compatibility
			m_shaderToILayoutMap[&boundVertexProgram] = layout;
		}
		
		return layout;
	}

	bool VertexDeclarationD3D11::HasBlendIndices() const
	{
		if (!m_hasBlendIndices)
		{
			m_hasBlendIndices = FindElementBySemantic(VertexElementSemantic::BlendIndices) != nullptr;
		}

		return *m_hasBlendIndices;
	}

	void VertexDeclarationD3D11::NotifyElementsChanged()
	{
		m_needsRebuild = true;
		m_hasBlendIndices.reset();
	}

	const VertexElement& VertexDeclarationD3D11::AddElement(uint16 source, uint32 offset, VertexElementType theType, VertexElementSemantic semantic, uint16 index)
	{
		NotifyElementsChanged();
		return VertexDeclaration::AddElement(source, offset, theType, semantic, index);
	}

	const VertexElement& VertexDeclarationD3D11::InsertElement(uint16 atPosition, uint16 source, uint32 offset, VertexElementType theType, VertexElementSemantic semantic, uint16 index)
	{
		NotifyElementsChanged();
		return VertexDeclaration::InsertElement(atPosition, source, offset, theType, semantic, index);
	}

	void VertexDeclarationD3D11::RemoveElement(uint16 index)
	{
		NotifyElementsChanged();
		VertexDeclaration::RemoveElement(index);
	}

	void VertexDeclarationD3D11::RemoveElement(VertexElementSemantic semantic, uint16 index)
	{
		NotifyElementsChanged();
		VertexDeclaration::RemoveElement(semantic, index);
	}

	void VertexDeclarationD3D11::RemoveAllElements()
	{
		NotifyElementsChanged();
		VertexDeclaration::RemoveAllElements();
	}

	void VertexDeclarationD3D11::ModifyElement(uint16 elementIndex, uint16 source, uint32 offset, VertexElementType theType, VertexElementSemantic semantic, uint16 index)
	{
		NotifyElementsChanged();
		VertexDeclaration::ModifyElement(elementIndex, source, offset, theType, semantic, index);
	}

	void VertexDeclarationD3D11::Bind(VertexShaderD3D11& boundVertexProgram, VertexBufferBinding* binding)
	{
		ID3D11InputLayout* pVertexLayout = GetILayoutByShader(boundVertexProgram, binding);

		// Skip IASetInputLayout if the same layout is already bound
		if (pVertexLayout == m_device.m_lastInputLayout)
		{
			return;
		}

		ID3D11DeviceContext& context = m_device;
		context.IASetInputLayout(pVertexLayout);
		m_device.m_lastInputLayout = pVertexLayout;
	}

	void VertexDeclarationD3D11::BindInstanced(VertexShaderD3D11& boundVertexProgram, VertexBufferBinding* binding, uint16 instanceSlot)
	{
		// Check the instanced layout cache first
		auto instancedCacheIt = m_instancedLayoutCache.find(&boundVertexProgram);
		if (instancedCacheIt != m_instancedLayoutCache.end())
		{
			ID3D11DeviceContext& context = m_device;
			context.IASetInputLayout(instancedCacheIt->second.Get());
			// Keep the device's "currently bound layout" cache honest. Bind() early-outs when the
			// layout it wants already matches this field, so leaving it stale here would let a
			// non-instanced draw that follows an instanced one skip its rebind and inherit the
			// instanced layout.
			m_device.m_lastInputLayout = instancedCacheIt->second.Get();
			return;
		}

		// Create the input element descriptions including instance data
		std::vector<D3D11_INPUT_ELEMENT_DESC> inputElements;
		inputElements.reserve(m_elementList.size() + 4);
		
		for (const auto& element : m_elementList)
		{
			D3D11_INPUT_ELEMENT_DESC elementDesc;
			
			elementDesc.SemanticName = MapSemanticNameD3D11(element.GetSemantic()).c_str();
			elementDesc.SemanticIndex = element.GetIndex();
			elementDesc.Format = MapDeclarationFormatD3D11(element.GetType());
			elementDesc.InputSlot = element.GetSource();
			elementDesc.AlignedByteOffset = element.GetOffset();
			elementDesc.InputSlotClass = D3D11_INPUT_PER_VERTEX_DATA;
			elementDesc.InstanceDataStepRate = 0;
			inputElements.push_back(elementDesc);
		}

		// Add instance world matrix (4x float4 = 64 bytes)
		// This matches the HLSL: float4x4 instanceWorld : TEXCOORD8
		for (uint32 row = 0; row < 4; ++row)
		{
			D3D11_INPUT_ELEMENT_DESC instanceElement;
			instanceElement.SemanticName = "TEXCOORD";
			instanceElement.SemanticIndex = 8 + row;
			instanceElement.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
			instanceElement.InputSlot = instanceSlot;
			instanceElement.AlignedByteOffset = row * 16;
			instanceElement.InputSlotClass = D3D11_INPUT_PER_INSTANCE_DATA;
			instanceElement.InstanceDataStepRate = 1;
			inputElements.push_back(instanceElement);
		}

		// Add per-instance tint colour (float4 = 16 bytes) following the matrix.
		// This matches the HLSL: float4 instanceColor : TEXCOORD12
		// Shaders that don't consume it simply ignore the extra layout element. Instance buffers
		// that carry only a 64-byte matrix must not bind it; all engine instance buffers
		// (foliage, particles) use the 80-byte {matrix, colour} layout.
		{
			D3D11_INPUT_ELEMENT_DESC colorElement;
			colorElement.SemanticName = "TEXCOORD";
			colorElement.SemanticIndex = 12;
			colorElement.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
			colorElement.InputSlot = instanceSlot;
			colorElement.AlignedByteOffset = 64;
			colorElement.InputSlotClass = D3D11_INPUT_PER_INSTANCE_DATA;
			colorElement.InstanceDataStepRate = 1;
			inputElements.push_back(colorElement);
		}

		const auto& microcode = boundVertexProgram.GetByteCode();
		
		ComPtr<ID3D11InputLayout> inputLayout;
		HRESULT hr = static_cast<ID3D11Device&>(m_device).CreateInputLayout(
			inputElements.data(), 
			static_cast<UINT>(inputElements.size()), 
			microcode.data(), 
			microcode.size(), 
			&inputLayout);

		if (SUCCEEDED(hr))
		{
			ID3D11DeviceContext& context = m_device;
			context.IASetInputLayout(inputLayout.Get());
			m_device.m_lastInputLayout = inputLayout.Get();

			// Cache the instanced input layout for reuse
			m_instancedLayoutCache[&boundVertexProgram] = std::move(inputLayout);
		}
	}
}
