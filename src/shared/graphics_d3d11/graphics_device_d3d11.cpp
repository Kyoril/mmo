// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "graphics_device_d3d11.h"

#include "base/thread_checks.h"
#include "compute_shader_d3d11.h"
#include "constant_buffer_d3d11.h"
#include "occlusion_query_d3d11.h"
#include "sampler_state_d3d11.h"
#include "volume_texture_d3d11.h"
#include "texture_array_d3d11.h"
#include "structured_buffer_d3d11.h"
#include "index_buffer_d3d11.h"
#include "graphics/material_compiler_hlsl.h"
#include "pixel_shader_d3d11.h"
#include "rasterizer_state_hash.h"
#include "render_texture_d3d11.h"
#include "render_window_d3d11.h"
#include "display_monitors_d3d11.h"
#include "sampler_state_hash.h"
#include "shader_compiler_d3d11.h"
#include "texture_d3d11.h"
#include "vertex_buffer_d3d11.h"
#include "vertex_shader_d3d11.h"
#include "vertex_declaration_d3d11.h"

#include "base/macros.h"
#include "base/profiler.h"
#include "graphics/depth_stencil_hash.h"
#include "graphics/global_shader_parameters.h"
#include "log/default_log_levels.h"

#include <set>
#include <string>
#include <algorithm>
#include <iterator>
#include "luabind/operator.hpp"
#include "math/radian.h"
#include "scene_graph/render_operation.h"

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3dcompiler.lib")

#ifdef _DEBUG
#ifndef MMO_GPU_DEBUG
#	define MMO_GPU_DEBUG 0
#endif
#else
#	define MMO_GPU_DEBUG 0
#endif

namespace mmo
{
	namespace
	{
		constexpr D3D11_FILL_MODE D3D11FillMode(const FillMode mode)
		{
			return (mode == FillMode::Wireframe) ? D3D11_FILL_WIREFRAME : D3D11_FILL_SOLID;
		}

		constexpr D3D11_CULL_MODE D3D11CullMode(const FaceCullMode mode)
		{
			switch (mode)
			{
			case FaceCullMode::Back: return D3D11_CULL_BACK;
			case FaceCullMode::Front: return D3D11_CULL_FRONT;
			default: return D3D11_CULL_NONE;
			}
		}

		// Use a lookup table for TextureAddressMode
		constexpr D3D11_TEXTURE_ADDRESS_MODE TextureAddressModeTable[] = {
			D3D11_TEXTURE_ADDRESS_CLAMP,  // TextureAddressMode::Clamp
			D3D11_TEXTURE_ADDRESS_WRAP,   // TextureAddressMode::Wrap
			D3D11_TEXTURE_ADDRESS_BORDER, // TextureAddressMode::Border
			D3D11_TEXTURE_ADDRESS_MIRROR  // TextureAddressMode::Mirror
		};

		constexpr D3D11_TEXTURE_ADDRESS_MODE D3D11TextureAddressMode(const TextureAddressMode mode)
		{
			return (static_cast<int>(mode) >= 0 && static_cast<int>(mode) < std::size(TextureAddressModeTable)) ? TextureAddressModeTable[static_cast<int>(mode)] : D3D11_TEXTURE_ADDRESS_CLAMP;
		}

		// Use a lookup table for TextureFilter
		constexpr D3D11_FILTER TextureFilterTable[] = {
			D3D11_FILTER_MIN_MAG_MIP_POINT,       // TextureFilter::None
			D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT, // TextureFilter::Bilinear
			D3D11_FILTER_MIN_MAG_MIP_LINEAR,      // TextureFilter::Trilinear
			D3D11_FILTER_ANISOTROPIC              // TextureFilter::Anisotropic
		};

		constexpr D3D11_FILTER D3D11TextureFilter(const TextureFilter mode)
		{
			return (static_cast<int>(mode) >= 0 && static_cast<int>(mode) < std::size(TextureFilterTable)) ? TextureFilterTable[static_cast<int>(mode)] : D3D11_FILTER_ANISOTROPIC;
		}
	}

	
	void GraphicsDeviceD3D11::CheckTearingSupport()
	{
		// Rather than create the 1.5 factory interface directly, we create the 1.4
		// interface and query for the 1.5 interface. This will enable the graphics
		// debugging tools which might not support the 1.5 factory interface.

		ComPtr<IDXGIFactory4> factory4;
		HRESULT hr = CreateDXGIFactory1(IID_PPV_ARGS(&factory4));

		BOOL allowTearing = FALSE;
		if (SUCCEEDED(hr))
		{
			ComPtr<IDXGIFactory5> factory5;
			hr = factory4.As(&factory5);
			if (SUCCEEDED(hr))
			{
				hr = factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allowTearing, sizeof(allowTearing));
			}
		}

		m_tearingSupport = SUCCEEDED(hr) && allowTearing;
	}

	void GraphicsDeviceD3D11::CreateD3D11()
	{
		// Check for variable refresh rate display support on the platform
		CheckTearingSupport();

		// A list of supported feature levels.
		constexpr D3D_FEATURE_LEVEL supportedFeatureLevels[] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_11_1 };

		// Setup device flags
		UINT deviceCreationFlags = 0;

#if MMO_GPU_DEBUG
		// If the project is in a debug build, enable the debug layer.
		deviceCreationFlags |= D3D11_CREATE_DEVICE_DEBUG;
#endif

		// Create the device object
		VERIFY(SUCCEEDED(D3D11CreateDevice(
			nullptr,
			D3D_DRIVER_TYPE_HARDWARE,
			nullptr,
			deviceCreationFlags,
			supportedFeatureLevels,
			ARRAYSIZE(supportedFeatureLevels),
			D3D11_SDK_VERSION,
			&m_device,
			&m_featureLevel,
			&m_immContext)));

#if MMO_GPU_DEBUG
		m_device->QueryInterface(__uuidof(ID3D11Debug), &m_d3dDebug);
#endif
		
		// Create input layouts
		CreateInputLayouts();

		// Create blend states
		CreateBlendStates();

		// Setup constant buffers
		CreateConstantBuffers();

		// Create rasterizer state
		InitRasterizerState();

		// Create sampler state
		InitSamplerState();

		// Setup depth states
		CreateDepthStates();
	}

	void GraphicsDeviceD3D11::CreateInputLayouts()
	{
		// Include shader code
		#include "shaders/VS_Pos.h"
		#include "shaders/VS_PosColor.h"
		#include "shaders/VS_PosColorNormal.h"
		#include "shaders/VS_PosColorNormalTex.h"
		#include "shaders/VS_PosColorNormalBinormalTangentTex.h"
		#include "shaders/VS_PosColorTex.h"

		// Setup vertex shaders
		VertexShaders[VertexFormat::Pos] = CreateShader(ShaderType::VertexShader, g_VS_Pos, ARRAYSIZE(g_VS_Pos));
		VertexShaders[VertexFormat::PosColor] = CreateShader(ShaderType::VertexShader, g_VS_PosColor, ARRAYSIZE(g_VS_PosColor));
		VertexShaders[VertexFormat::PosColorNormal] = CreateShader(ShaderType::VertexShader, g_VS_PosColorNormal, ARRAYSIZE(g_VS_PosColorNormal));
		VertexShaders[VertexFormat::PosColorNormalTex1] = CreateShader(ShaderType::VertexShader, g_VS_PosColorNormalTex, ARRAYSIZE(g_VS_PosColorNormalTex));
		VertexShaders[VertexFormat::PosColorNormalBinormalTangentTex1] = CreateShader(ShaderType::VertexShader, g_VS_PosColorNormalBinormalTangentTex, ARRAYSIZE(g_VS_PosColorNormalBinormalTangentTex));
		VertexShaders[VertexFormat::PosColorTex1] = CreateShader(ShaderType::VertexShader, g_VS_PosColorTex, ARRAYSIZE(g_VS_PosColorTex));

		#include "shaders/PS_Pos.h"
		#include "shaders/PS_PosColor.h"
		#include "shaders/PS_PosColorNormal.h"
		#include "shaders/PS_PosColorNormalTex.h"
		#include "shaders/PS_PosColorNormalBinormalTangentTex.h"
		#include "shaders/PS_PosColorTex.h"

		// Setup pixel shaders
		PixelShaders[VertexFormat::Pos] = CreateShader(ShaderType::PixelShader, g_PS_Pos, ARRAYSIZE(g_PS_Pos));
		PixelShaders[VertexFormat::PosColor] = CreateShader(ShaderType::PixelShader, g_PS_PosColor, ARRAYSIZE(g_PS_PosColor));
		PixelShaders[VertexFormat::PosColorNormal] = CreateShader(ShaderType::PixelShader, g_PS_PosColorNormal, ARRAYSIZE(g_PS_PosColorNormal));
		PixelShaders[VertexFormat::PosColorNormalTex1] = CreateShader(ShaderType::PixelShader, g_PS_PosColorNormalTex, ARRAYSIZE(g_PS_PosColorNormalTex));
		PixelShaders[VertexFormat::PosColorNormalBinormalTangentTex1] = CreateShader(ShaderType::PixelShader, g_PS_PosColorNormalBinormalTangentTex, ARRAYSIZE(g_PS_PosColorNormalBinormalTangentTex));
		PixelShaders[VertexFormat::PosColorTex1] = CreateShader(ShaderType::PixelShader, g_PS_PosColorTex, ARRAYSIZE(g_PS_PosColorTex));

		ComPtr<ID3D11InputLayout> InputLayout;

		// EGxVertexFormat::Pos
		const D3D11_INPUT_ELEMENT_DESC PosElements[] = {
			{ "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 }
		};
		VERIFY(SUCCEEDED(m_device->CreateInputLayout(PosElements, ARRAYSIZE(PosElements), g_VS_Pos, ARRAYSIZE(g_VS_Pos), &InputLayout)));
		InputLayouts[VertexFormat::Pos] = InputLayout;

		// EGxVertexFormat::PosColor
		const D3D11_INPUT_ELEMENT_DESC PosColElements[] = {
			{ "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
			{ "COLOR", 0, DXGI_FORMAT_B8G8R8A8_UNORM, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 }
		};
		VERIFY(SUCCEEDED(m_device->CreateInputLayout(PosColElements, ARRAYSIZE(PosColElements), g_VS_PosColor, ARRAYSIZE(g_VS_PosColor), &InputLayout)));
		InputLayouts[VertexFormat::PosColor] = InputLayout;

		// EGxVertexFormat::PosColorNormal
		const D3D11_INPUT_ELEMENT_DESC PosColNormElements[] = {
			{ "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
			{ "COLOR", 0, DXGI_FORMAT_B8G8R8A8_UNORM, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
			{ "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0 }
		};
		VERIFY(SUCCEEDED(m_device->CreateInputLayout(PosColNormElements, ARRAYSIZE(PosColNormElements), g_VS_PosColorNormal, ARRAYSIZE(g_VS_PosColorNormal), &InputLayout)));
		InputLayouts[VertexFormat::PosColorNormal] = InputLayout;

		// EGxVertexFormat::PosColorNormalTex1
		const D3D11_INPUT_ELEMENT_DESC PosColNormTexElements[] = {
			{ "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
			{ "COLOR", 0, DXGI_FORMAT_B8G8R8A8_UNORM, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
			{ "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0 },
			{ "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 28, D3D11_INPUT_PER_VERTEX_DATA, 0 }
		};
		VERIFY(SUCCEEDED(m_device->CreateInputLayout(PosColNormTexElements, ARRAYSIZE(PosColNormTexElements), g_VS_PosColorNormalTex, ARRAYSIZE(g_VS_PosColorNormalTex), &InputLayout)));
		InputLayouts[VertexFormat::PosColorNormalTex1] = InputLayout;
		
		// EGxVertexFormat::PosColorNormalBinormalTangentTex1
		const D3D11_INPUT_ELEMENT_DESC PosColNormBinormalTangentTexElements[] = {
			{ "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
			{ "COLOR", 0, DXGI_FORMAT_B8G8R8A8_UNORM, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
			{ "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0 },
			{ "BINORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 28, D3D11_INPUT_PER_VERTEX_DATA, 0 },
			{ "TANGENT", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 40, D3D11_INPUT_PER_VERTEX_DATA, 0 },
			{ "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 52, D3D11_INPUT_PER_VERTEX_DATA, 0 }
		};
		VERIFY(SUCCEEDED(m_device->CreateInputLayout(PosColNormBinormalTangentTexElements, ARRAYSIZE(PosColNormBinormalTangentTexElements), g_VS_PosColorNormalBinormalTangentTex, ARRAYSIZE(g_VS_PosColorNormalBinormalTangentTex), &InputLayout)));
		InputLayouts[VertexFormat::PosColorNormalBinormalTangentTex1] = InputLayout;

		// EGxVertexFormat::PosColorTex1
		const D3D11_INPUT_ELEMENT_DESC PosColTexElements[] = {
			{ "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
			{ "COLOR", 0, DXGI_FORMAT_B8G8R8A8_UNORM, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
			{ "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0 }
		};
		VERIFY(SUCCEEDED(m_device->CreateInputLayout(PosColTexElements, ARRAYSIZE(PosColTexElements), g_VS_PosColorTex, ARRAYSIZE(g_VS_PosColorTex), &InputLayout)));
		InputLayouts[VertexFormat::PosColorTex1] = InputLayout;
	}

	void GraphicsDeviceD3D11::CreateBlendStates()
	{
		D3D11_BLEND_DESC bd;
		ZeroMemory(&bd, sizeof(bd));
		bd.RenderTarget[0].BlendEnable = true;
		bd.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
		bd.RenderTarget[0].DestBlend = D3D11_BLEND_ZERO;
		bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
		bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
		bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ZERO;
		bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
		bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
		VERIFY(SUCCEEDED(m_device->CreateBlendState(&bd, &m_opaqueBlendState)));

		// Create the blend state
		ZeroMemory(&bd, sizeof(bd));
		bd.RenderTarget[0].BlendEnable = true;
		bd.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
		bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
		bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
		bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
		bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
		bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
		bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
		VERIFY(SUCCEEDED(m_device->CreateBlendState(&bd, &m_alphaBlendState)));

		bd.RenderTarget[0].SrcBlend = D3D11_BLEND_BLEND_FACTOR;
		bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_BLEND_FACTOR;
		bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_BLEND_FACTOR;
		bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_BLEND_FACTOR;
		VERIFY(SUCCEEDED(m_device->CreateBlendState(&bd, &m_fadeBlendState)));
	}

	void GraphicsDeviceD3D11::CreateConstantBuffers()
	{
		// Fill matrix array with identity matrices
		m_transform[0] = Matrix4::Identity;
		m_transform[1] = Matrix4::Identity;
		m_transform[2] = Matrix4::Identity;
		m_inverseView = Matrix4::Identity.Inverse();
		m_inverseProj = Matrix4::Identity.Inverse();

		D3D11_BUFFER_DESC cbd;
		ZeroMemory(&cbd, sizeof(cbd));
		cbd.Usage = D3D11_USAGE_DYNAMIC;
		cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
		cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;

		// Per-object buffer: world matrix only (b0). Re-uploaded per object, so keep it minimal.
		cbd.ByteWidth = sizeof(Matrix4);
		VERIFY(SUCCEEDED(m_device->CreateBuffer(&cbd, nullptr, &m_objectMatrixBuffer)));

		// Per-view buffer: view/proj + inverses (b12). Only re-uploaded when the camera changes.
		cbd.ByteWidth = sizeof(Matrix4) * 4;
		VERIFY(SUCCEEDED(m_device->CreateBuffer(&cbd, nullptr, &m_viewMatrixBuffer)));

		// The buffers above are created with no initial data, so their GPU-side contents are
		// undefined until the first real upload. m_transform was just seeded with identity above,
		// but SetTransformMatrix() only re-uploads a buffer when the requested value differs from
		// that cache - since everything already matches identity, that first upload would otherwise
		// never happen and the buffers would stay uninitialized until something unrelated (e.g. a
		// 3D model with a non-identity world matrix) coincidentally forced a real change. Write them
		// for real now so they can never be read while still uninitialized.
		UpdateObjectMatrixBuffer();
		UpdateViewMatrixBuffer();
	}

	void GraphicsDeviceD3D11::InitRasterizerState()
	{
		ZeroMemory(&m_rasterizerDesc, sizeof(m_rasterizerDesc));
		m_rasterizerDesc.FillMode = D3D11_FILL_SOLID;
		m_rasterizerDesc.CullMode = D3D11_CULL_NONE;
		m_rasterizerDescChanged = true;
	}

	void GraphicsDeviceD3D11::InitSamplerState()
	{
		ZeroMemory(&m_samplerDesc, sizeof(m_samplerDesc));
		m_samplerDesc.Filter = D3D11TextureFilter(m_texFilter);
		m_samplerDesc.MaxAnisotropy = m_maxAnisotropy;
		m_samplerDesc.AddressU = D3D11TextureAddressMode(m_texAddressMode[0]);
		m_samplerDesc.AddressV = D3D11TextureAddressMode(m_texAddressMode[1]);
		m_samplerDesc.AddressW = D3D11TextureAddressMode(m_texAddressMode[2]);
		m_samplerDesc.MaxLOD = D3D11_FLOAT32_MAX;
		m_samplerDescChanged = true;
	}

	ID3D11SamplerState* GraphicsDeviceD3D11::CreateSamplerState()
	{
		// Create hash generator
		constexpr SamplerStateHash hashGen;
		m_samplerHash = hashGen(m_samplerDesc);

		ComPtr<ID3D11SamplerState> state;
		VERIFY(SUCCEEDED(m_device->CreateSamplerState(&m_samplerDesc, &state)));
		m_samplerStates[m_samplerHash] = state;

		return state.Get();
	}

	void GraphicsDeviceD3D11::CreateDepthStates()
	{
		m_depthStencilDesc.DepthEnable = FALSE;
		m_depthStencilDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
		m_depthStencilDesc.DepthFunc = D3D11_COMPARISON_ALWAYS;
		m_depthStencilDesc.StencilEnable = FALSE;
		m_depthStencilDesc.StencilReadMask = 0xFF;
		m_depthStencilDesc.StencilWriteMask = 0xFF;

		// Stencil operations if pixel is front-facing
		m_depthStencilDesc.FrontFace.StencilFailOp = D3D11_STENCIL_OP_KEEP;
		m_depthStencilDesc.FrontFace.StencilDepthFailOp = D3D11_STENCIL_OP_INCR;
		m_depthStencilDesc.FrontFace.StencilPassOp = D3D11_STENCIL_OP_KEEP;
		m_depthStencilDesc.FrontFace.StencilFunc = D3D11_COMPARISON_ALWAYS;

		// Stencil operations if pixel is back-facing
		m_depthStencilDesc.BackFace.StencilFailOp = D3D11_STENCIL_OP_KEEP;
		m_depthStencilDesc.BackFace.StencilDepthFailOp = D3D11_STENCIL_OP_DECR;
		m_depthStencilDesc.BackFace.StencilPassOp = D3D11_STENCIL_OP_KEEP;
		m_depthStencilDesc.BackFace.StencilFunc = D3D11_COMPARISON_ALWAYS;
		
		m_depthStencilChanged = true;
	}

	void GraphicsDeviceD3D11::CreateRasterizerState(const bool set)
	{
		// Create hash generator
		constexpr RasterizerStateHash hashGen;

		// Generate hash from rasterizer desc
		m_rasterizerHash = hashGen(m_rasterizerDesc);
		
		ComPtr<ID3D11RasterizerState> state;
		VERIFY(SUCCEEDED(m_device->CreateRasterizerState(&m_rasterizerDesc, state.GetAddressOf())));
		m_rasterizerStates[m_rasterizerHash] = state;

		// Activate new state if requested
		if (set)
		{
			m_currentRasterizerState = state.Get();
			m_immContext->RSSetState(m_currentRasterizerState);
		}
	}

	void GraphicsDeviceD3D11::UpdateCurrentRasterizerState()
	{
		// Need rasterizer state update?
		if (m_rasterizerDescChanged)
		{
			// Calculate the current hash
			constexpr RasterizerStateHash hashGen;
			m_rasterizerHash = hashGen(m_rasterizerDesc);

			m_rasterizerDescChanged = false;
		}
		
		// Check if rasterizer state for this hash has already been created
		const auto it = m_rasterizerStates.find(m_rasterizerHash);
		if (it == m_rasterizerStates.end())
		{
			// Not yet created, so create and activate it
			CreateRasterizerState(true);
		}
		else
		{
			// Only set if actually different from current bound state
			if (m_currentRasterizerState != it->second.Get())
			{
				m_currentRasterizerState = it->second.Get();
				m_immContext->RSSetState(m_currentRasterizerState);
			}
		}
	}

	void GraphicsDeviceD3D11::UpdateDepthStencilState()
	{
		if (m_depthStencilChanged || m_stencilRefChanged)
		{
			const auto hash = DepthStencilHash()(m_depthStencilDesc);
			if (hash != m_depthStencilHash || m_stencilRefChanged)
			{
				auto it = m_depthStencilStates.find(hash);
				if (it == m_depthStencilStates.end())
				{
					ComPtr<ID3D11DepthStencilState> depthStencilState;
					VERIFY( SUCCEEDED(m_device->CreateDepthStencilState(&m_depthStencilDesc, depthStencilState.GetAddressOf())));

					it = m_depthStencilStates.emplace(hash, depthStencilState).first;
					ASSERT(it != m_depthStencilStates.end());
				}

				// Re-issue when the state object changed OR when only the stencil ref changed: the
				// ref is a separate argument to OMSetDepthStencilState rather than part of the state
				// object, so it is invisible to the hash and to the pointer comparison below.
				if (m_currentDepthStencilState != it->second.Get() || m_stencilRefChanged)
				{
					m_currentDepthStencilState = it->second.Get();
					m_immContext->OMSetDepthStencilState(m_currentDepthStencilState, m_stencilRef);
				}
				m_depthStencilHash = hash;
				m_stencilRefChanged = false;
			}
			// else: hash matches, state is already bound — skip redundant API call

			m_depthStencilChanged = false;
		}
	}

	ID3D11SamplerState* GraphicsDeviceD3D11::GetCurrentSamplerState()
	{
		ID3D11SamplerState* result = nullptr;

		if (m_samplerDescChanged)
		{
			constexpr SamplerStateHash hashGen;
			m_samplerHash = hashGen(m_samplerDesc);
			m_samplerDescChanged = false;
		}

		// Check if sampler state for this hash has already been created
		const auto it = m_samplerStates.find(m_samplerHash);
		if (it == m_samplerStates.end())
		{
			result = CreateSamplerState();
		}
		else
		{
			result = it->second.Get();
		}

		return result;
	}

	void GraphicsDeviceD3D11::UpdateObjectMatrixBuffer()
	{
		D3D11_MAPPED_SUBRESOURCE mappedResource;
		const HRESULT hr = m_immContext->Map(m_objectMatrixBuffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mappedResource);
		if (SUCCEEDED(hr))
		{
			memcpy(mappedResource.pData, &m_transform[World], sizeof(Matrix4));
			m_immContext->Unmap(m_objectMatrixBuffer.Get(), 0);
		}
		else
		{
			ASSERT(false);
		}
	}

	void GraphicsDeviceD3D11::InvalidateBoundBuffers()
	{
		for (uint16 slot = 0; slot < CachedVertexBufferSlots; ++slot)
		{
			m_lastVertexBuffers[slot] = nullptr;
			m_lastVertexStrides[slot] = 0;
		}
		m_lastIndexBuffer = nullptr;
		std::fill(std::begin(m_lastPixelConstantBuffers), std::end(m_lastPixelConstantBuffers), nullptr);
	}

	void GraphicsDeviceD3D11::BindPixelConstantBuffer(const uint32 slot, ID3D11Buffer* buffer)
	{
		if (slot < std::size(m_lastPixelConstantBuffers))
		{
			if (buffer && m_lastPixelConstantBuffers[slot] == buffer)
			{
				return;
			}
			m_lastPixelConstantBuffers[slot] = buffer;
		}

		m_immContext->PSSetConstantBuffers(slot, 1, &buffer);
	}

	void GraphicsDeviceD3D11::UpdateViewMatrixBuffer()
	{
		D3D11_MAPPED_SUBRESOURCE mappedResource;
		const HRESULT hr = m_immContext->Map(m_viewMatrixBuffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mappedResource);
		if (SUCCEEDED(hr))
		{
			uint8* dest = static_cast<uint8*>(mappedResource.pData);
			memcpy(dest, &m_transform[View], sizeof(Matrix4));
			memcpy(dest + sizeof(Matrix4), &m_transform[Projection], sizeof(Matrix4));
			memcpy(dest + sizeof(Matrix4) * 2, &m_inverseView, sizeof(Matrix4));
			memcpy(dest + sizeof(Matrix4) * 3, &m_inverseProj, sizeof(Matrix4));
			m_immContext->Unmap(m_viewMatrixBuffer.Get(), 0);

#if MMO_GPU_DEBUG
			// Double check here
			ASSERT(Matrix4::Identity.IsNearlyEqual(m_inverseView * m_transform[View]));
			//ASSERT(Matrix4::Identity.IsNearlyEqual(m_inverseProj * m_transform[Projection]));
#endif
		}
		else
		{
			ASSERT(false);
		}
	}

	ID3D11InputLayout* GraphicsDeviceD3D11::GetOrCreateInputLayout(
		const VertexDeclaration* vertexDecl, 
		VertexShaderD3D11* shader,
		const std::vector<D3D11_INPUT_ELEMENT_DESC>& elements)
	{
		// Create the cache key
		InputLayoutCacheKey key{vertexDecl->GetHash(), shader};
		
		// Check if we already have this input layout
		auto it = m_inputLayoutCache.find(key);
		if (it != m_inputLayoutCache.end())
		{
			return it->second.Get();
		}
		
		// Create a new input layout
		ComPtr<ID3D11InputLayout> inputLayout;
		const auto& microcode = shader->GetByteCode();
		
		HRESULT hr = m_device->CreateInputLayout(
			elements.data(), 
			elements.size(), 
			microcode.data(), 
			microcode.size(), 
			&inputLayout);
			
		if (SUCCEEDED(hr))
		{
			// Add to cache and return
			m_inputLayoutCache[key] = inputLayout;
			return inputLayout.Get();
		}
		
		// Return null on failure
		return nullptr;
	}
	
	D3D11_MAP MapLockOptionsToD3D11(LockOptions options)
	{
		switch(options)
		{
		case LockOptions::Discard:
			return D3D11_MAP_WRITE_DISCARD;
		case LockOptions::NoOverwrite:
			return D3D11_MAP_WRITE_NO_OVERWRITE;
		case LockOptions::WriteOnly:
			return D3D11_MAP_WRITE;
		case LockOptions::ReadOnly:
			return D3D11_MAP_READ;
		case LockOptions::Normal:
			return D3D11_MAP_WRITE_DISCARD;
		}

		UNREACHABLE();
		return D3D11_MAP_WRITE_DISCARD;
	}

	GraphicsDeviceD3D11::GraphicsDeviceD3D11()
		: m_rasterizerDesc()
		  , m_samplerDesc(), m_depthStencilDesc()
	{
	}

	GraphicsDeviceD3D11::~GraphicsDeviceD3D11()
	{
		InputLayouts.clear();
		VertexShaders.clear();
		PixelShaders.clear();
		m_renderTarget.reset();

		m_objectMatrixBuffer.Reset();
		m_viewMatrixBuffer.Reset();
		m_rasterizerStates.clear();
		m_samplerStates.clear();
		m_depthStencilStates.clear();

		m_fadeBlendState.Reset();
		m_alphaBlendState.Reset();
		m_opaqueBlendState.Reset();
		m_immContext.Reset();
		m_device.Reset();

#if MMO_GPU_DEBUG
		if (m_d3dDebug)
		{
			m_d3dDebug->ReportLiveDeviceObjects(D3D11_RLDO_IGNORE_INTERNAL);
		}
#endif
	}

	Matrix4 GraphicsDeviceD3D11::MakeProjectionMatrix(const Radian& fovY, const float aspect, const float nearPlane, const float farPlane)
	{
		Matrix4 dest = Matrix4::Zero;

		const float theta = fovY.GetValueRadians() * 0.5f;
		const float h = 1 / std::tan(theta);
		const float w = h / aspect;

		const float q = farPlane / (farPlane - nearPlane);
		const float qn = -q * nearPlane;

		dest[0][0] = w;
		dest[1][1] = h;
		dest[2][2] = -q;
		dest[3][2] = -1.0f;
		dest[2][3] = qn;

		return dest;
	}

	Matrix4 GraphicsDeviceD3D11::MakeOrthographicMatrix(const float left, const float top, const float right, const float bottom, const float nearPlane, const float farPlane)
	{
		const float invW = 1.0f / (right - left);
		const float invH = 1.0f / (top - bottom);
		const float invD = 1.0f / (farPlane - nearPlane);

		Matrix4 result = Matrix4::Zero;
		result[0][0] = 2.0f * invW;
		result[0][3] = -(right + left) * invW;
		result[1][1] = 2.0f * invH;
		result[1][3] = -(top + bottom) * invH;
		result[2][2] = invD;
		result[2][3] = -nearPlane * invD;
		result[3][3] = 1.0f;

		return result;
	}

	void GraphicsDeviceD3D11::Reset()
	{
		PROFILE_SCOPE("D3D11::Reset");

		// Instead of ClearState() which nukes ALL GPU state and forces full rebinding,
		// we only reset the specific state we need to. This avoids the driver having to
		// re-validate every single binding on the next draw call.

		m_vertexFormat = VertexFormat::Last;
		m_blendMode = BlendMode::Undefined;
		m_topologyType = TopologyType::Undefined;

		// Reset rasterizer
		m_rasterizerDesc.DepthBias = 0;
		m_rasterizerDesc.DepthBiasClamp = 0.0f;
		m_rasterizerDesc.SlopeScaledDepthBias = 0.0f;
		m_rasterizerDescChanged = true;

		// Force depth stencil state to be re-applied
		m_depthStencilChanged = true;

		m_lastInputLayout = nullptr;
		InvalidateBoundBuffers();
		m_currentRasterizerState = nullptr;
		m_currentDepthStencilState = nullptr;
		m_currentVertexShader = nullptr;
		m_currentPixelShader = nullptr;
		m_currentComputeShader = nullptr;
		m_lastBoundMaterial = nullptr;

		// Note: the frame batch count is deliberately NOT latched here. Reset() can run multiple times
		// per frame (world pass, UI pass, ...), which would zero the counter mid-frame and make the
		// perf overlay report 0. The latch happens once per frame in LatchFrameBatchCount(), called
		// from the render window right before Present.

		// Update the constant buffers
		if (m_worldMatrixDirty || m_viewMatrixDirty)
		{
			// Reset transforms
			m_transform[0] = Matrix4::Identity;
			m_transform[1] = Matrix4::Identity;
			m_transform[2] = Matrix4::Identity;
			m_inverseView = m_transform[1].InverseAffine();
			m_inverseProj = m_transform[2].Inverse();
			UpdateObjectMatrixBuffer();
			UpdateViewMatrixBuffer();
			m_worldMatrixDirty = false;
			m_viewMatrixDirty = false;
		}

		// Reset bound texture slots
		for (size_t i = 0; i < std::size(m_textureSlots); ++i)
		{
			m_textureSlots[i] = nullptr;
		}

		// Force the global-param constant buffer to be re-bound on the first draw of this render bracket.
		m_lastBoundGlobalParamBuffer = nullptr;

		// Unbind shaders explicitly (cheaper than ClearState)
		m_immContext->VSSetShader(nullptr, nullptr, 0);
		m_immContext->PSSetShader(nullptr, nullptr, 0);

		// Set the constant buffers: per-object world matrix at b0, per-view matrices at b12.
		ID3D11Buffer* objectBuffers[] = { m_objectMatrixBuffer.Get() };
		m_immContext->VSSetConstantBuffers(0, 1, objectBuffers);
		m_immContext->PSSetConstantBuffers(0, 1, objectBuffers);

		ID3D11Buffer* viewBuffers[] = { m_viewMatrixBuffer.Get() };
		m_immContext->VSSetConstantBuffers(kPerViewMatrixBufferSlot, 1, viewBuffers);
		m_immContext->PSSetConstantBuffers(kPerViewMatrixBufferSlot, 1, viewBuffers);

		// Default blend state
		m_immContext->OMSetBlendState(m_opaqueBlendState.Get(), nullptr, 0xffffffff);

		// Rasterizer state
		UpdateCurrentRasterizerState();
		UpdateDepthStencilState();

		// Warning: By default we have no active render target nor any viewport set. This needs to be done afterwards
	}

	void GraphicsDeviceD3D11::SetClearColor(const uint32 clearColor)
	{
		// Set clear color value in base device
		GraphicsDevice::SetClearColor(clearColor);

		// Calculate d3d11 float clear color values
		const BYTE r = GetRValue(clearColor);
		const BYTE g = GetGValue(clearColor);
		const BYTE b = GetBValue(clearColor);
		m_clearColorFloat[0] = static_cast<float>(r) / 255.0f;
		m_clearColorFloat[1] = static_cast<float>(g) / 255.0f;
		m_clearColorFloat[2] = static_cast<float>(b) / 255.0f;
	}

	void GraphicsDeviceD3D11::Create(const GraphicsDeviceDesc& desc)
	{
		// Create the device
		GraphicsDevice::Create(desc);

		// Apply vertical sync value
		m_vsync = desc.vsync;

		// Initialize Direct3D
		CreateD3D11();

		// Create an automatic render window if requested
		if (desc.customWindowHandle == nullptr)
		{
			m_autoCreatedWindow = std::make_shared<RenderWindowD3D11>(*this, "__auto_window__", desc.width, desc.height, !desc.windowed, desc.monitor, desc.hidden);
		}
		else
		{
			m_autoCreatedWindow = std::make_shared<RenderWindowD3D11>(*this, "__auto_window__", static_cast<HWND>(desc.customWindowHandle));
		}
	}

	void GraphicsDeviceD3D11::Clear(const ClearFlags flags)
	{
		// Reset the current state
		Reset();

		// Set the current render target
		m_autoCreatedWindow->Activate();
		m_autoCreatedWindow->Clear(flags);
	}

	VertexBufferPtr GraphicsDeviceD3D11::CreateVertexBuffer(size_t vertexCount, size_t vertexSize, BufferUsage usage, const void * initialData)
	{
		return std::make_shared<VertexBufferD3D11>(*this, vertexCount, vertexSize, usage, initialData);
	}

	VertexBufferPtr GraphicsDeviceD3D11::CreateWritableVertexBuffer(const size_t vertexCount, const size_t vertexSize)
	{
		auto buffer = std::make_shared<VertexBufferD3D11>(*this, static_cast<uint32>(vertexCount), static_cast<uint32>(vertexSize));
		if (!buffer->IsValid())
		{
			WLOG("Failed to create a vertex buffer of " << vertexCount << " vertices that shaders can write");
			return nullptr;
		}

		return buffer;
	}

	IndexBufferPtr GraphicsDeviceD3D11::CreateIndexBuffer(size_t indexCount, IndexBufferSize indexSize, BufferUsage usage, const void * initialData)
	{
		return std::make_shared<IndexBufferD3D11>(*this, indexCount, indexSize, usage, initialData);
	}

	ConstantBufferPtr GraphicsDeviceD3D11::CreateConstantBuffer(size_t size, const void* initialData)
	{
		return std::make_shared<ConstantBufferD3D11>(*this, *this, size, initialData);
	}

	StructuredBufferPtr GraphicsDeviceD3D11::CreateStructuredBuffer(size_t elementSize, size_t elementCount, const void* initialData)
	{
		return std::make_shared<StructuredBufferD3D11>(*this, *this, elementSize, elementCount, initialData);
	}

	ShaderPtr GraphicsDeviceD3D11::CreateShader(const ShaderType type, const void * shaderCode, size_t shaderCodeSize)
	{
		switch (type)
		{
		case ShaderType::VertexShader:
			return std::make_unique<VertexShaderD3D11>(*this, shaderCode, shaderCodeSize);
		case ShaderType::PixelShader:
			return std::make_unique<PixelShaderD3D11>(*this, shaderCode, shaderCodeSize);
		case ShaderType::ComputeShader:
		{
			auto shader = std::make_unique<ComputeShaderD3D11>(*this, shaderCode, shaderCodeSize);
			if (!shader->IsValid())
			{
				ELOG("Failed to create compute shader (" << shaderCodeSize << " bytes) - CreateComputeShader failed");
				return nullptr;
			}

			return shader;
		}
		default:
			ASSERT(! "This shader type can't yet be created - implement it for D3D11!");
		}

		return nullptr;
	}

	void GraphicsDeviceD3D11::BindNullPixelShader()
	{
		if (m_currentPixelShader == nullptr)
		{
			return;
		}

		m_immContext->PSSetShader(nullptr, nullptr, 0);
		m_currentPixelShader = nullptr;
	}

	void GraphicsDeviceD3D11::SetDepthBias(float bias)
	{
		m_rasterizerDesc.DepthBias = static_cast<int32>(bias);
		m_rasterizerDescChanged = true;
	}

	void GraphicsDeviceD3D11::SetSlopeScaledDepthBias(float bias)
	{
		m_rasterizerDesc.SlopeScaledDepthBias = bias;
		m_rasterizerDescChanged = true;
	}

	void GraphicsDeviceD3D11::SetDepthBiasClamp(float bias)
	{
		m_rasterizerDesc.DepthBiasClamp = bias;
		m_rasterizerDescChanged = true;
	}

	void GraphicsDeviceD3D11::UpdateSamplerState()
	{
		if (m_samplerDescChanged)
		{
			constexpr SamplerStateHash hashGen;
			m_samplerHash = hashGen(m_samplerDesc);

			// Set sampler state
			ID3D11SamplerState* const samplerStates = GetCurrentSamplerState();
			m_immContext->PSSetSamplers(0, 1, &samplerStates);
			m_samplerDescChanged = false;
		}
	}

	void GraphicsDeviceD3D11::Draw(const uint32 vertexCount, const uint32 start)
	{
		UpdateCurrentRasterizerState();
		UpdateDepthStencilState();
		UpdateSamplerState();

		FlushMatrixBuffers();

		// Execute draw command
		m_immContext->Draw(vertexCount, start);
		m_batchCount++;
		++m_totalDrawCount;
		m_totalPrimitiveCount += vertexCount / 3;
	}

	void GraphicsDeviceD3D11::DrawIndexed(const uint32 startIndex, const uint32 endIndex, const int32 baseVertex)
	{
		UpdateCurrentRasterizerState();
		UpdateDepthStencilState();
		UpdateSamplerState();
		
		FlushMatrixBuffers();

		// Execute draw command
		const uint32 indexCount = endIndex == 0 ? m_indexCount - startIndex : endIndex - startIndex;
		m_immContext->DrawIndexed(indexCount, startIndex, baseVertex);
		m_batchCount++;
		++m_totalDrawCount;
		m_totalPrimitiveCount += indexCount / 3;
	}

	void GraphicsDeviceD3D11::DrawIndexedInstanced(const uint32 indexCount, const uint32 instanceCount, const uint32 startIndex, const int32 baseVertex, const uint32 startInstance)
	{
		UpdateCurrentRasterizerState();
		UpdateDepthStencilState();
		UpdateSamplerState();

		FlushMatrixBuffers();

		// Execute instanced draw command
		m_immContext->DrawIndexedInstanced(indexCount, instanceCount, startIndex, baseVertex, startInstance);
		m_batchCount++;
		++m_totalDrawCount;
		m_totalPrimitiveCount += static_cast<uint64>(indexCount / 3) * instanceCount;
	}

	namespace
	{
		/// Determines the D3D11_PRIMITIVE_TOPOLOGY value from an EGxTopologyType value.
		D3D11_PRIMITIVE_TOPOLOGY D3DTopologyType(const TopologyType type)
		{
			switch (type)
			{
			case TopologyType::PointList:
				return D3D11_PRIMITIVE_TOPOLOGY_POINTLIST;
			case TopologyType::LineList:
				return D3D11_PRIMITIVE_TOPOLOGY_LINELIST;
			case TopologyType::LineStrip:
				return D3D11_PRIMITIVE_TOPOLOGY_LINESTRIP;
			case TopologyType::TriangleList:
				return D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
			case TopologyType::TriangleStrip:
				return D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP;
			default:
				ASSERT(false);
				return D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
			}
		}
	}

	void GraphicsDeviceD3D11::SetTopologyType(const TopologyType type)
	{
		if (m_topologyType == type)
		{
			return;
		}

		GraphicsDevice::SetTopologyType(type);

		const D3D11_PRIMITIVE_TOPOLOGY topology = D3DTopologyType(type);
		ASSERT(topology != D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED);

		m_immContext->IASetPrimitiveTopology(topology);
	}

	void GraphicsDeviceD3D11::SetVertexFormat(const VertexFormat format)
	{
		m_vertexFormat = format;

		const auto it = InputLayouts.find(format);
		ASSERT(it != InputLayouts.end());

		if (m_lastInputLayout != it->second.Get())
		{
			m_lastInputLayout = it->second.Get();
			m_immContext->IASetInputLayout(it->second.Get());

			const auto vertexShaderIt = VertexShaders.find(format);
			if (vertexShaderIt != VertexShaders.end())
			{
				vertexShaderIt->second->Set();
			}

			const auto pixelShaderIt = PixelShaders.find(format);
			if (pixelShaderIt != PixelShaders.end())
			{
				pixelShaderIt->second->Set();
			}
		}
	}

	void GraphicsDeviceD3D11::SetBlendMode(const BlendMode blendMode)
	{
		if (m_blendMode == blendMode)
		{
			return;
		}

		GraphicsDevice::SetBlendMode(blendMode);

		ID3D11BlendState* blendState = nullptr;

		// Set blend state
		switch (blendMode)
		{
		case BlendMode::Opaque:
			if (m_objectOpacity < 1.0f)
			{
				const float factor[4] = { m_objectOpacity, m_objectOpacity, m_objectOpacity, m_objectOpacity };
				m_immContext->OMSetBlendState(m_fadeBlendState.Get(), factor, 0xFFFFFFFF);
				return;
			}
			blendState = m_opaqueBlendState.Get();
			break;
		case BlendMode::Alpha:
			blendState = m_alphaBlendState.Get();
			break;
		}

		ASSERT(blendState);
		m_immContext->OMSetBlendState(blendState, nullptr, 0xFFFFFFFF);
	}

	void GraphicsDeviceD3D11::SetObjectOpacity(const float opacity)
	{
		if (m_objectOpacity == opacity)
		{
			return;
		}

		m_objectOpacity = opacity;
		if (m_blendMode == BlendMode::Opaque)
		{
			// The blend state in use belongs to the opacity before.
			m_blendMode = BlendMode::Undefined;
			SetBlendMode(BlendMode::Opaque);
		}
	}

	void GraphicsDeviceD3D11::CaptureState()
	{
		GraphicsDevice::CaptureState();

		m_restoreInverseView = m_inverseView;
		m_restoreInverseProj = m_inverseProj;
	}

	void GraphicsDeviceD3D11::RestoreState()
	{
		GraphicsDevice::RestoreState();
		
		m_inverseView = m_restoreInverseView;
		m_inverseProj = m_restoreInverseProj;

		m_samplerDescChanged = true;
		m_lastInputLayout = nullptr;
		InvalidateBoundBuffers();
		m_worldMatrixDirty = true;
		m_viewMatrixDirty = true;

		// Invalidate texture slot cache
		for (size_t i = 0; i < std::size(m_textureSlots); ++i)
		{
			m_textureSlots[i] = nullptr;
		}

		// The reserved global-param constant-buffer slot may have been disturbed while state was
		// captured, so force a re-bind on the next draw.
		m_lastBoundGlobalParamBuffer = nullptr;
	}

	void GraphicsDeviceD3D11::SetTransformMatrix(const TransformType type, Matrix4 const & matrix)
	{
		if (GetTransformMatrix(type) == matrix)
		{
			return;
		}

		// Change the transform values
		GraphicsDevice::SetTransformMatrix(type, matrix);

		if (type == View)
		{
			m_inverseView = m_transform[View].InverseAffine();
			m_viewMatrixDirty = true;
#if MMO_GPU_DEBUG
			// First check on set (fail early)
			ASSERT(Matrix4::Identity.IsNearlyEqual(m_inverseView * m_transform[View]));
#endif
		}
		else if (type == Projection)
		{
			m_inverseProj = m_transform[Projection].Inverse();
			m_viewMatrixDirty = true;
#if MMO_GPU_DEBUG
			// First check on set (fail early)
			//ASSERT(Matrix4::Identity.IsNearlyEqual(m_inverseProj * m_transform[Projection]));
#endif
		}
		else
		{
			// Per-object world matrix: only the small b0 buffer needs a re-upload.
			m_worldMatrixDirty = true;
		}
	}

	bool GraphicsDeviceD3D11::CanCreateTexturesOnAnyThread() const
	{
		// The device itself can be used by several threads in any case. Without this, a creation would block the draws.
		D3D11_FEATURE_DATA_THREADING threading{};
		return SUCCEEDED(m_device->CheckFeatureSupport(D3D11_FEATURE_THREADING, &threading, sizeof(threading))) && threading.DriverConcurrentCreates;
	}

	TexturePtr GraphicsDeviceD3D11::CreateTexture(uint16 width, uint16 height, BufferUsage usage)
	{
		return std::make_shared<TextureD3D11>(*this, width, height, usage);
	}

	void GraphicsDeviceD3D11::BindTexture(const TexturePtr texture, const ShaderType shader, const uint32 slot)
	{
		ASSERT(slot < std::size(m_textureSlots));

		if (!texture)
		{
			m_textureSlots[slot] = nullptr;
			return;
		}

		// Texture already bound to slot? Then nothing to do here
		if (m_textureSlots[slot] == texture.get())
		{
			return;
		}

		// TODO: Mark the BindTexture method obsolete? Technically it's no longer being needed
		texture->Bind(shader, slot);
		
		ID3D11SamplerState* const samplerStates = GetCurrentSamplerState();
		m_immContext->PSSetSamplers(slot, 1, &samplerStates);
	}

	void GraphicsDeviceD3D11::SetViewport(const int32 x, const int32 y, const int32 w, const int32 h, const float minZ, const float maxZ)
	{
		// Call super class method
		GraphicsDevice::SetViewport(x, y, w, h, minZ, maxZ);

		// Setup a viewport struct and apply
		D3D11_VIEWPORT vp;
		vp.TopLeftX = x;
		vp.TopLeftY = y;
		vp.Width = w;
		vp.Height = h;
		vp.MinDepth = minZ;
		vp.MaxDepth = maxZ;

		// Apply to current context
		m_immContext->RSSetViewports(1, &vp);
	}

	void GraphicsDeviceD3D11::SetClipRect(const int32 x, const int32 y, const int32 w, const int32 h)
	{
		D3D11_RECT clipRect;
		clipRect.left = x;
		clipRect.top = y;
		clipRect.right = x + w;
		clipRect.bottom = y + h;
		m_immContext->RSSetScissorRects(1, &clipRect);

		m_rasterizerDesc.ScissorEnable = TRUE;
		m_rasterizerDescChanged = true;
	}

	void GraphicsDeviceD3D11::ResetClipRect()
	{
		m_rasterizerDesc.ScissorEnable = FALSE;
		m_rasterizerDescChanged = true;
	}

	RenderWindowPtr GraphicsDeviceD3D11::CreateRenderWindow(std::string name, uint16 width, uint16 height, bool fullScreen)
	{
		return std::make_shared<RenderWindowD3D11>(*this, std::move(name), width, height, fullScreen);
	}

	RenderTexturePtr GraphicsDeviceD3D11::CreateRenderTexture(std::string name, uint16 width, uint16 height, RenderTextureFlags flags, PixelFormat colorFormat, PixelFormat depthFormat)
	{
		return std::make_shared<RenderTextureD3D11>(*this, std::move(name), width, height, flags, colorFormat, depthFormat);
	}

	void GraphicsDeviceD3D11::SetRenderTargets(RenderTexturePtr* renderTargets, uint32 count)
	{
		ASSERT(count <= D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT);
		//ASSERT(renderTargets != nullptr);

		// Collect render target views
		ID3D11RenderTargetView* rtvs[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT] = {};
		for (uint32 i = 0; i < count; ++i)
		{
			ASSERT(renderTargets[i]);
			auto* rtd3d11 = static_cast<RenderTextureD3D11*>(renderTargets[i].get());
			rtvs[i] = rtd3d11->GetRenderTargetView();
		}

		// Set render targets
		m_immContext->OMSetRenderTargets(count, rtvs, nullptr);
	}

	void GraphicsDeviceD3D11::SetRenderTargetsWithDepthStencil(RenderTexturePtr* renderTargets, uint32 count, RenderTexturePtr depthStencilRT)
	{
		ASSERT(count <= D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT);
		ASSERT(depthStencilRT);

		// Collect render target views
		ID3D11RenderTargetView* rtvs[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT] = {};
		for (uint32 i = 0; i < count; ++i)
		{
			ASSERT(renderTargets[i]);
			auto* rtd3d11 = static_cast<RenderTextureD3D11*>(renderTargets[i].get());
			rtvs[i] = rtd3d11->GetRenderTargetView();
		}

		// Get the depth stencil view
		auto* depthStencilD3D11 = static_cast<RenderTextureD3D11*>(depthStencilRT.get());
		ID3D11DepthStencilView* dsv = depthStencilD3D11->GetDepthStencilView();
		ASSERT(dsv);

		// Set render targets with depth stencil
		m_immContext->OMSetRenderTargets(count, rtvs, dsv);
	}

	void GraphicsDeviceD3D11::SetFillMode(const FillMode mode)
	{
		if (m_fillMode == mode)
		{
			return;
		}

		GraphicsDevice::SetFillMode(mode);

		m_rasterizerDesc.FillMode = D3D11FillMode(mode);
		m_rasterizerDescChanged = true;
	}

	void GraphicsDeviceD3D11::SetFaceCullMode(const FaceCullMode mode)
	{
		if (m_cullMode == mode)
		{
			return;
		}

		GraphicsDevice::SetFaceCullMode(mode);

		m_rasterizerDesc.CullMode = D3D11CullMode(mode);
		m_rasterizerDescChanged = true;
	}

	void GraphicsDeviceD3D11::SetTextureAddressMode(const TextureAddressMode modeU, const TextureAddressMode modeV, const TextureAddressMode modeW)
	{
		// Early-out when nothing changes. TextureD3D11::Bind calls this on every texture bind, so without
		// the guard every bind re-dirties the sampler state and forces a hash recompute on the next Draw.
		if (m_texAddressMode[0] == modeU && m_texAddressMode[1] == modeV && m_texAddressMode[2] == modeW)
		{
			return;
		}

		GraphicsDevice::SetTextureAddressMode(modeU, modeV, modeW);

		m_samplerDesc.AddressU = D3D11TextureAddressMode(modeU);
		m_samplerDesc.AddressV = D3D11TextureAddressMode(modeV);
		m_samplerDesc.AddressW = D3D11TextureAddressMode(modeW);
		m_samplerDescChanged = true;
	}

	void GraphicsDeviceD3D11::SetTextureFilter(const TextureFilter filter)
	{
		// Early-out when unchanged (called on every texture bind via TextureD3D11::Bind).
		if (m_texFilter == filter)
		{
			return;
		}

		GraphicsDevice::SetTextureFilter(filter);
		ApplyEffectiveTextureFilter();
	}

	void GraphicsDeviceD3D11::ApplyEffectiveTextureFilter()
	{
		TextureFilter cap = m_textureFilterCap;
		if (m_maxAnisotropy <= 1 && cap == TextureFilter::Anisotropic)
		{
			cap = TextureFilter::Trilinear;
		}

		// The enum is ordered from cheapest to most expensive filter.
		const TextureFilter effective = static_cast<int>(m_texFilter) > static_cast<int>(cap) ? cap : m_texFilter;
		const D3D11_FILTER filter = D3D11TextureFilter(effective);
		const UINT anisotropy = std::clamp<UINT>(m_maxAnisotropy, 1u, D3D11_MAX_MAXANISOTROPY);

		if (m_samplerDesc.Filter != filter || m_samplerDesc.MaxAnisotropy != anisotropy)
		{
			m_samplerDesc.Filter = filter;
			m_samplerDesc.MaxAnisotropy = anisotropy;
			m_samplerDescChanged = true;
		}
	}

	void GraphicsDeviceD3D11::SetMaxAnisotropy(const uint32 maxAnisotropy)
	{
		const uint32 clamped = std::clamp<uint32>(maxAnisotropy, 1u, D3D11_MAX_MAXANISOTROPY);
		if (m_maxAnisotropy == clamped)
		{
			return;
		}

		m_maxAnisotropy = clamped;
		ApplyEffectiveTextureFilter();

		// Samplers are set per slot when a texture is bound, and bound textures are cached; forget
		// the cache so the next binds pick up the new sampler.
		std::fill(std::begin(m_textureSlots), std::end(m_textureSlots), nullptr);
	}

	void GraphicsDeviceD3D11::SetTextureFilterCap(const TextureFilter maxFilter)
	{
		if (m_textureFilterCap == maxFilter)
		{
			return;
		}

		m_textureFilterCap = maxFilter;
		ApplyEffectiveTextureFilter();
		std::fill(std::begin(m_textureSlots), std::end(m_textureSlots), nullptr);
	}

	void GraphicsDeviceD3D11::SetDepthEnabled(const bool enable)
	{
		if (m_depthEnabled == enable)
		{
			return;
		}

		GraphicsDevice::SetDepthEnabled(enable);

		m_depthStencilDesc.DepthEnable = enable ? TRUE : FALSE;
		m_depthStencilChanged = true;
	}

	void GraphicsDeviceD3D11::SetDepthWriteEnabled(const bool enable)
	{
		if (m_depthWrite == enable)
		{
			return;
		}

		GraphicsDevice::SetDepthWriteEnabled(enable);

		m_depthStencilDesc.DepthWriteMask = enable ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO;
		m_depthStencilChanged = true;

		UpdateDepthStencilState();
	}

	void GraphicsDeviceD3D11::SetStencilWriteEnabled(const bool enable)
	{
		if ((m_depthStencilDesc.StencilEnable == TRUE) == enable)
		{
			return;
		}

		m_depthStencilDesc.StencilEnable = enable ? TRUE : FALSE;

		// Tag mode: any pixel that survives depth stamps the stencil ref. Both faces are configured
		// identically because the tag is a property of the object, not of which side we happen to
		// see - and foliage, the first user of this, is two-sided.
		//
		// The defaults this replaces (FrontFace INCR / BackFace DECR on depth-fail) are a
		// shadow-volume setup that nothing ever enabled; they are wrong for tagging, so every op is
		// set explicitly here rather than inherited.
		const D3D11_DEPTH_STENCILOP_DESC tagOp
		{
			D3D11_STENCIL_OP_KEEP,      // StencilFailOp    - depth/stencil failed: leave the tag alone
			D3D11_STENCIL_OP_KEEP,      // StencilDepthFailOp - occluded pixel must not tag
			D3D11_STENCIL_OP_REPLACE,   // StencilPassOp    - visible pixel takes the ref
			D3D11_COMPARISON_ALWAYS     // StencilFunc      - write-only; there is no stencil test
		};
		m_depthStencilDesc.FrontFace = tagOp;
		m_depthStencilDesc.BackFace = tagOp;
		m_depthStencilChanged = true;

		UpdateDepthStencilState();
	}

	void GraphicsDeviceD3D11::SetStencilRef(const uint8 reference)
	{
		if (m_stencilRef == reference)
		{
			return;
		}

		m_stencilRef = reference;
		m_stencilRefChanged = true;

		UpdateDepthStencilState();
	}

	namespace
	{
		D3D11_COMPARISON_FUNC MapComparison(const DepthTestMethod comparison)
		{
			switch(comparison)
			{
			case DepthTestMethod::Never: return D3D11_COMPARISON_NEVER;
			case DepthTestMethod::Less: return D3D11_COMPARISON_LESS;
			case DepthTestMethod::Equal: return D3D11_COMPARISON_EQUAL;
			case DepthTestMethod::LessEqual: return D3D11_COMPARISON_LESS_EQUAL;;
			case DepthTestMethod::Greater: return D3D11_COMPARISON_GREATER;
			case DepthTestMethod::NotEqual: return D3D11_COMPARISON_NOT_EQUAL;
			case DepthTestMethod::GreaterEqual: return D3D11_COMPARISON_GREATER_EQUAL;
			}

			return D3D11_COMPARISON_ALWAYS;
		}
	}

	void GraphicsDeviceD3D11::SetDepthTestComparison(const DepthTestMethod comparison)
	{
		GraphicsDevice::SetDepthTestComparison(comparison);
		
		m_depthStencilDesc.DepthFunc = MapComparison(comparison);
		m_depthStencilChanged = true;
	}

	std::unique_ptr<MaterialCompiler> GraphicsDeviceD3D11::CreateMaterialCompiler()
	{
		return std::make_unique<MaterialCompilerHlsl>();
	}

	std::unique_ptr<ShaderCompiler> GraphicsDeviceD3D11::CreateShaderCompiler()
	{
		return std::make_unique<ShaderCompilerD3D11>();
	}

	VertexDeclaration* GraphicsDeviceD3D11::CreateVertexDeclaration()
	{
		return AdoptVertexDeclaration(std::make_unique<VertexDeclarationD3D11>(*this));
	}

	void GraphicsDeviceD3D11::FlushCommands()
	{
		m_immContext->Flush();
	}

	void GraphicsDeviceD3D11::BeginFrameGpuTimer()
	{
		if (m_frameGpuTimerOpen)
		{
			return;
		}

		FrameGpuTimer& timer = m_frameGpuTimers[m_frameGpuTimerIndex];

		// The slot about to be reused was written FrameGpuTimerLatency frames ago. Collect it first;
		// if the GPU still has not finished it, the result is dropped rather than waited for.
		if (timer.pending)
		{
			D3D11_QUERY_DATA_TIMESTAMP_DISJOINT disjoint = {};
			UINT64 begin = 0;
			UINT64 end = 0;
			if (m_immContext->GetData(timer.disjoint.Get(), &disjoint, sizeof(disjoint), D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK &&
				m_immContext->GetData(timer.begin.Get(), &begin, sizeof(begin), D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK &&
				m_immContext->GetData(timer.end.Get(), &end, sizeof(end), D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK &&
				!disjoint.Disjoint && disjoint.Frequency != 0 && end >= begin)
			{
				const double frequency = static_cast<double>(disjoint.Frequency);
				m_lastFrameGpuTimeMs = static_cast<double>(end - begin) * 1000.0 / frequency;

				double workMs = 0.0;
				bool workComplete = true;

				Profiler& profiler = Profiler::GetInstance();
				for (uint32 i = 0; i < timer.scopeCount; ++i)
				{
					const GpuScope& scope = timer.scopes[i];
					UINT64 scopeBegin = 0;
					UINT64 scopeEnd = 0;
					if (m_immContext->GetData(scope.begin.Get(), &scopeBegin, sizeof(scopeBegin), D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK &&
						m_immContext->GetData(scope.end.Get(), &scopeEnd, sizeof(scopeEnd), D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK &&
						scopeEnd >= scopeBegin)
					{
						const double scopeMs = static_cast<double>(scopeEnd - scopeBegin) * 1000.0 / frequency;
						profiler.AddTime(scope.name, scopeMs);
						if (scope.outermost)
						{
							workMs += scopeMs;
						}
					}
					else if (scope.outermost)
					{
						workComplete = false;
					}
				}

				if (workComplete)
				{
					m_lastFrameGpuWorkMs = workMs;
				}
			}

			timer.pending = false;
		}

		timer.scopeCount = 0;
		m_openGpuScopes.clear();

		if (!timer.disjoint)
		{
			D3D11_QUERY_DESC desc = {};
			desc.Query = D3D11_QUERY_TIMESTAMP_DISJOINT;
			m_device->CreateQuery(&desc, timer.disjoint.GetAddressOf());

			desc.Query = D3D11_QUERY_TIMESTAMP;
			m_device->CreateQuery(&desc, timer.begin.GetAddressOf());
			m_device->CreateQuery(&desc, timer.end.GetAddressOf());

			if (!timer.disjoint || !timer.begin || !timer.end)
			{
				return;
			}
		}

		m_immContext->Begin(timer.disjoint.Get());
		m_immContext->End(timer.begin.Get());
		m_frameGpuTimerOpen = true;
	}

	void GraphicsDeviceD3D11::EndFrameGpuTimer()
	{
		if (!m_frameGpuTimerOpen)
		{
			return;
		}

		FrameGpuTimer& timer = m_frameGpuTimers[m_frameGpuTimerIndex];

		// Close scopes a caller left open, so their queries are complete pairs.
		while (!m_openGpuScopes.empty())
		{
			EndGpuScope();
		}

		m_immContext->End(timer.end.Get());
		m_immContext->End(timer.disjoint.Get());
		timer.pending = true;

		m_frameGpuTimerOpen = false;
		m_frameGpuTimerIndex = (m_frameGpuTimerIndex + 1) % FrameGpuTimerLatency;
	}

	void GraphicsDeviceD3D11::BeginGpuScope(const char* name)
	{
		if (!m_frameGpuTimerOpen)
		{
			return;
		}

		// A runaway scope count would mean a missing EndGpuScope; stop recording rather than grow.
		constexpr uint32 maxScopesPerFrame = 64;
		FrameGpuTimer& timer = m_frameGpuTimers[m_frameGpuTimerIndex];
		if (timer.scopeCount >= maxScopesPerFrame)
		{
			return;
		}

		if (timer.scopeCount == timer.scopes.size())
		{
			GpuScope scope;
			D3D11_QUERY_DESC desc = {};
			desc.Query = D3D11_QUERY_TIMESTAMP;
			m_device->CreateQuery(&desc, scope.begin.GetAddressOf());
			m_device->CreateQuery(&desc, scope.end.GetAddressOf());
			if (!scope.begin || !scope.end)
			{
				return;
			}

			timer.scopes.push_back(std::move(scope));
		}

		GpuScope& scope = timer.scopes[timer.scopeCount];
		scope.name = name;
		scope.drawsAtBegin = m_totalDrawCount;
		scope.primitivesAtBegin = m_totalPrimitiveCount;
		scope.outermost = m_openGpuScopes.empty();
		m_immContext->End(scope.begin.Get());
		m_openGpuScopes.push_back(timer.scopeCount);
		++timer.scopeCount;
	}

	void GraphicsDeviceD3D11::EndGpuScope()
	{
		if (!m_frameGpuTimerOpen || m_openGpuScopes.empty())
		{
			return;
		}

		FrameGpuTimer& timer = m_frameGpuTimers[m_frameGpuTimerIndex];
		const GpuScope& scope = timer.scopes[m_openGpuScopes.back()];
		m_immContext->End(scope.end.Get());
		m_openGpuScopes.pop_back();

		// The geometry a scope submitted is known right away, unlike its GPU time.
		Profiler& profiler = Profiler::GetInstance();
		const std::string_view name(scope.name);
		const std::string_view shortName = name.substr(0, 5) == "GPU: " ? name.substr(5) : name;
		profiler.SetCounter("Draws: " + std::string(shortName), static_cast<double>(m_totalDrawCount - scope.drawsAtBegin));
		profiler.SetCounter("Tris (k): " + std::string(shortName), static_cast<double>(m_totalPrimitiveCount - scope.primitivesAtBegin) / 1000.0);
	}

	VertexBufferBinding* GraphicsDeviceD3D11::CreateVertexBufferBinding()
	{
		return GraphicsDevice::CreateVertexBufferBinding();
	}

	void GraphicsDeviceD3D11::Render(const RenderOperation& operation)
	{
		// The immediate context is main-thread-only; worker jobs must stage CPU data
		// and leave GPU uploads/draws to the main thread (see docs/threading.md).
		ASSERT_MAIN_THREAD();

		GraphicsDevice::Render(operation);

		ASSERT(operation.material);
		if (!operation.material)
		{
			return;
		}

		// Only re-apply material if it changed since the last draw call.
		// Material sorting in the render queue ensures consecutive draws often share materials.
		MaterialInterface* materialPtr = operation.material.get();
		const bool materialChanged = (materialPtr != m_lastBoundMaterial || operation.pixelShaderType != m_lastBoundPixelShaderType);
		if (materialChanged)
		{
			operation.material->Apply(*this, MaterialDomain::Surface, operation.pixelShaderType);
			m_lastBoundMaterial = materialPtr;
			m_lastBoundPixelShaderType = operation.pixelShaderType;
		}
		
		// Determine which vertex shader type to use
		const bool isInstanced = (operation.instanceBuffer != nullptr && operation.instanceCount > 0);
		VertexShaderType vsType = VertexShaderType::Default;
		
		if (isInstanced)
		{
			vsType = VertexShaderType::Instanced;
		}
		else
		{
			const bool hasVertexAnimData = static_cast<VertexDeclarationD3D11*>(operation.vertexData->vertexDeclaration)->HasBlendIndices();
			vsType = hasVertexAnimData ? VertexShaderType::SkinnedHigh : VertexShaderType::Default;
		}
		
		ShaderBase* vertexShader = operation.material->GetVertexShader(vsType).get();
		if (!vertexShader && vsType != VertexShaderType::Default)
		{
			vertexShader = operation.material->GetVertexShader(VertexShaderType::Default).get();
			// Don't use instanced rendering if we don't have the instanced shader
			if (vsType == VertexShaderType::Instanced)
			{
				// Warn once per material so missing instanced variants (e.g. on older mesh
				// materials reused for instanced foliage/trees) are diagnosable instead of
				// silently rendering nothing. Recompiling/resaving the material adds the variant.
				static std::set<std::string> s_warnedInstancedMaterials;
				const std::string materialName = operation.material ? std::string(operation.material->GetName()) : std::string("<unknown>");
				if (s_warnedInstancedMaterials.insert(materialName).second)
				{
					WLOG("Material '" << materialName << "' has no instanced vertex shader variant - instanced draw skipped (nothing rendered). Recompile/resave this material to enable instanced rendering.");
				}
				return; // Skip rendering - instanced shader required
			}
		}

		if (!vertexShader)
		{
			return;
		}

		// Set vertex shader (caching is handled inside Set())
		vertexShader->Set();

		// Bind vertex buffers
		for (const auto& bindings = operation.vertexData->vertexBufferBinding->GetBindings(); const auto & [slot, vertexBuffer] : bindings)
		{
			if (!vertexBuffer)
			{
				continue;
			}

			vertexBuffer->Set(slot);
		}

		// Bind additional constant buffers if any
		int startSlot = 1;
		for (auto& buffer : operation.vertexConstantBuffers)
		{
			ASSERT(buffer);

			ID3D11Buffer* buffers[] = { ((ConstantBufferD3D11*)buffer)->GetBuffer() };
			m_immContext->VSSetConstantBuffers(startSlot++, 1, buffers);
		}

		// Bind additional pixel constant buffers if any
		int psStartSlot = 1;
		for (auto& buffer : operation.pixelConstantBuffers)
		{
			ASSERT(buffer);

			BindPixelConstantBuffer(psStartSlot++, static_cast<const ConstantBufferD3D11*>(buffer)->GetBuffer());
		}

		// Bind the shared global shader parameter buffer to its fixed reserved register. This makes
		// global shader variables available to every material. The buffer itself is only rebuilt/
		// re-uploaded when a global changes (see GetBuffer), and a D3D11 constant-buffer binding
		// persists across draws, so we only re-issue the bind when the buffer actually changes. The
		// cache is invalidated in RestoreState (like the texture-slot cache) so it survives external
		// state changes by other systems.
		if (const ConstantBufferPtr globalParamBuffer = GlobalShaderParameters::Get().GetBuffer(*this))
		{
			ID3D11Buffer* const rawGlobalBuffer = static_cast<ConstantBufferD3D11*>(globalParamBuffer.get())->GetBuffer();
			if (rawGlobalBuffer != m_lastBoundGlobalParamBuffer)
			{
				globalParamBuffer->BindToStage(ShaderType::PixelShader, kGlobalShaderParametersPsSlot);
				m_lastBoundGlobalParamBuffer = rawGlobalBuffer;
			}
		}

		// Only update material parameter buffers when the material changed
		if (materialChanged)
		{
			if (const ConstantBufferPtr scalarBuffer = operation.material->GetParameterBuffer(MaterialParameterType::Scalar, *this))
			{
				scalarBuffer->BindToStage(ShaderType::PixelShader, psStartSlot++);
			}
			if (const ConstantBufferPtr vectorBuffer = operation.material->GetParameterBuffer(MaterialParameterType::Vector, *this))
			{
				vectorBuffer->BindToStage(ShaderType::PixelShader, psStartSlot++);
			}
		}

		SetFaceCullMode(GetMaterialCullMode(operation.material->IsTwoSided(), operation.mirrored));
		//SetBlendMode(operation.material->IsTranslucent() ? BlendMode::Alpha : BlendMode::Opaque);

		// Handle instanced rendering
		if (isInstanced)
		{
			// Determine instance buffer slot (after all vertex buffer slots)
			uint16 instanceSlot = 0;
			for (const auto& bindings = operation.vertexData->vertexBufferBinding->GetBindings(); const auto& [slot, vb] : bindings)
			{
				if (slot >= instanceSlot)
				{
					instanceSlot = slot + 1;
				}
			}

			// Bind instance buffer
			operation.instanceBuffer->Set(instanceSlot);

			// Use instanced input layout
			static_cast<VertexDeclarationD3D11*>(operation.vertexData->vertexDeclaration)->BindInstanced(*static_cast<VertexShaderD3D11*>(vertexShader), operation.vertexData->vertexBufferBinding, instanceSlot);
			SetTopologyType(operation.topology);

			if (operation.indexData)
			{
				operation.indexData->indexBuffer->Set(0);
				DrawIndexedInstanced(
					operation.indexData->indexCount, 
					operation.instanceCount,
					operation.indexData->indexStart,
					0,
					operation.instanceStart);
			}
		}
		else
		{
			static_cast<VertexDeclarationD3D11*>(operation.vertexData->vertexDeclaration)->Bind(*static_cast<VertexShaderD3D11*>(vertexShader), operation.vertexData->vertexBufferBinding);
			SetTopologyType(operation.topology);

			if (operation.indexData)
			{
				operation.indexData->indexBuffer->Set(0);
				DrawIndexed(operation.indexData->indexStart, operation.indexData->indexStart + operation.indexData->indexCount, operation.baseVertex);
			}
			else
			{
				Draw(operation.vertexData->vertexCount, operation.vertexData->vertexStart);
			}
		}
	}

	OcclusionQueryPtr GraphicsDeviceD3D11::CreateOcclusionQuery()
	{
		return std::make_unique<OcclusionQueryD3D11>(*m_device.Get(), *m_immContext.Get());
	}

	VolumeTexturePtr GraphicsDeviceD3D11::CreateVolumeTexture(const uint16 width, const uint16 height, const uint16 depth, const VolumeFormat format, const bool writable)
	{
		auto texture = std::make_shared<VolumeTextureD3D11>(*this, width, height, depth, format, writable);
		if (!texture->IsValid())
		{
			const char* formatName = format == VolumeFormat::R8 ? "R8" : "RGBA16F";
			WLOG("Failed to create " << width << "x" << height << "x" << depth << " " << formatName
				<< (writable ? " writable" : "") << " volume texture - CreateTexture3D/SRV/UAV failed");
			return nullptr;
		}

		return texture;
	}

	TextureArrayPtr GraphicsDeviceD3D11::CreateTextureArray(const uint16 width, const uint16 height, const uint16 layers, const TextureArrayFormat format, const bool writable, const bool mipmapped)
	{
		auto texture = std::make_shared<TextureArrayD3D11>(*this, width, height, layers, format, writable, mipmapped);
		if (!texture->IsValid())
		{
			WLOG("Failed to create " << width << "x" << height << "x" << layers << " texture array"
				<< (writable ? " (writable)" : "") << (mipmapped ? " (mipmapped)" : "") << " - CreateTexture2D/SRV/UAV failed");
			return nullptr;
		}

		return texture;
	}

	SamplerStatePtr GraphicsDeviceD3D11::CreateSamplerState(const SamplerDesc& desc)
	{
		return std::make_shared<SamplerStateD3D11>(*this, desc);
	}

	void GraphicsDeviceD3D11::Dispatch(const uint32 groupsX, const uint32 groupsY, const uint32 groupsZ)
	{
		ASSERT_MAIN_THREAD();
		m_immContext->Dispatch(groupsX, groupsY, groupsZ);
	}

	void GraphicsDeviceD3D11::ClearComputeBindings()
	{
		ID3D11ShaderResourceView* nullViews[16] = {};
		ID3D11UnorderedAccessView* nullUavs[8] = {};
		m_immContext->CSSetShaderResources(0, static_cast<UINT>(std::size(nullViews)), nullViews);
		m_immContext->CSSetUnorderedAccessViews(0, static_cast<UINT>(std::size(nullUavs)), nullUavs, nullptr);
		m_immContext->CSSetShader(nullptr, nullptr, 0);
		m_currentComputeShader = nullptr;
	}

	void GraphicsDeviceD3D11::SetHardwareCursor(void* osCursorData)
	{
		m_hardwareCursor = static_cast<HCURSOR>(osCursorData);
	}
	void* GraphicsDeviceD3D11::GetHardwareCursor()
	{
		return m_hardwareCursor;
	}

	std::string GraphicsDeviceD3D11::GetPrimaryMonitorResolution() const
	{
		const int width = GetSystemMetrics(SM_CXSCREEN);
		const int height = GetSystemMetrics(SM_CYSCREEN);
		return std::to_string(width) + "x" + std::to_string(height);
	}

	bool GraphicsDeviceD3D11::ValidateFullscreenResolution(uint16 width, uint16 height) const
	{
		// Get primary monitor resolution
		const int maxWidth = GetSystemMetrics(SM_CXSCREEN);
		const int maxHeight = GetSystemMetrics(SM_CYSCREEN);
		
		// Check if requested resolution is within monitor bounds
		if (width > maxWidth || height > maxHeight)
		{
			WLOG("Requested fullscreen resolution " << width << "x" << height << 
				 " exceeds monitor resolution " << maxWidth << "x" << maxHeight << 
				 ". Using monitor resolution instead.");
			return false;
		}
		
		// For fullscreen, we should use exact monitor resolution for best performance
		if (width != maxWidth || height != maxHeight)
		{
			WLOG("Fullscreen resolution " << width << "x" << height <<
				 " differs from monitor resolution " << maxWidth << "x" << maxHeight <<
				 ". Consider using monitor resolution for optimal performance.");
		}

		return true;
	}

	std::string GraphicsDeviceD3D11::GetAdapterDescription() const
	{
		ComPtr<IDXGIDevice> dxgiDevice;
		ComPtr<IDXGIAdapter> adapter;
		DXGI_ADAPTER_DESC desc{};
		if (!m_device ||
			FAILED(m_device.As(&dxgiDevice)) ||
			FAILED(dxgiDevice->GetAdapter(&adapter)) ||
			FAILED(adapter->GetDesc(&desc)))
		{
			return {};
		}

		const int size = WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, nullptr, 0, nullptr, nullptr);
		if (size <= 1)
		{
			return {};
		}

		std::string name(static_cast<size_t>(size - 1), '\0');
		WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, name.data(), size, nullptr, nullptr);
		return name + " (" + std::to_string(desc.DedicatedVideoMemory / (1024 * 1024)) + " MB)";
	}

	std::vector<std::pair<uint16, uint16>> GraphicsDeviceD3D11::GetSupportedResolutions() const
	{
		return GetMonitorResolutions(0);
	}

	std::vector<DisplayMonitor> GraphicsDeviceD3D11::GetDisplayMonitors() const
	{
		std::vector<DisplayMonitor> result;
		for (Win32Monitor& monitor : EnumerateWin32Monitors())
		{
			result.push_back(std::move(monitor.info));
		}

		if (result.empty())
		{
			return GraphicsDevice::GetDisplayMonitors();
		}

		return result;
	}

	std::vector<std::pair<uint16, uint16>> GraphicsDeviceD3D11::GetMonitorResolutions(const uint32 monitorIndex) const
	{
		Win32Monitor monitor;
		if (!FindWin32Monitor(monitorIndex, monitor))
		{
			return GraphicsDevice::GetSupportedResolutions();
		}

		return GetWin32MonitorResolutions(monitor);
	}

	GpuInfo GraphicsDeviceD3D11::GetGpuInfo() const
	{
		GpuInfo info;

		ComPtr<IDXGIDevice> dxgiDevice;
		ComPtr<IDXGIAdapter> adapter;
		ComPtr<IDXGIAdapter1> adapter1;
		DXGI_ADAPTER_DESC1 desc{};
		if (!m_device ||
			FAILED(m_device.As(&dxgiDevice)) ||
			FAILED(dxgiDevice->GetAdapter(&adapter)) ||
			FAILED(adapter.As(&adapter1)) ||
			FAILED(adapter1->GetDesc1(&desc)))
		{
			return info;
		}

		const int size = WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, nullptr, 0, nullptr, nullptr);
		if (size > 1)
		{
			info.name.resize(static_cast<size_t>(size - 1));
			WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, info.name.data(), size, nullptr, nullptr);
		}

		info.vendorId = desc.VendorId;
		info.deviceId = desc.DeviceId;
		info.dedicatedVideoMemory = desc.DedicatedVideoMemory;
		info.software = (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0;

		// A GPU sharing the system memory (UMA) has a single, local memory segment: it reports no budget
		// for non-local memory, while a discrete GPU can always spill into system memory over the bus.
		ComPtr<IDXGIAdapter3> adapter3;
		DXGI_QUERY_VIDEO_MEMORY_INFO nonLocal{};
		if (SUCCEEDED(adapter.As(&adapter3)) &&
			SUCCEEDED(adapter3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &nonLocal)))
		{
			info.integrated = nonLocal.Budget == 0;
		}

		return info;
	}
}
