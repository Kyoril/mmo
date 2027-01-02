// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "graphics/global_shader_parameters.h"
#include "graphics/graphics_device.h"
#include "base/typedefs.h"

#include <map>

// D3D11 header files and namespaces
#include <d3d11_4.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;

namespace mmo
{
	class VertexShaderD3D11;
	class PixelShaderD3D11;
	class ComputeShaderD3D11;
	D3D11_MAP MapLockOptionsToD3D11(LockOptions options);

	/// Reserved constant-buffer register for the per-view matrix block (view/proj + inverses), bound
	/// on both shader stages. b13 holds the global shader parameters, b0 the per-object world matrix.
	constexpr uint32 kPerViewMatrixBufferSlot = 12;

	/// This is the d3d11 implementation of the graphics device class.
	class GraphicsDeviceD3D11 final
		: public GraphicsDevice
	{
		friend class VertexShaderD3D11;
		friend class PixelShaderD3D11;
		friend class ComputeShaderD3D11;
		friend class VertexDeclarationD3D11;
		friend class VertexBufferD3D11;
		friend class IndexBufferD3D11;
		friend class ConstantBufferD3D11;

	public:
		GraphicsDeviceD3D11();

		~GraphicsDeviceD3D11() override;
		
	public:
		// ~ Begin GraphicsDevice
		Matrix4 MakeProjectionMatrix(const Radian& fovY, float aspect, float nearPlane, float farPlane) override;

		Matrix4 MakeOrthographicMatrix(float left, float top, float right, float bottom, float nearPlane, float farPlane) override;

		void Reset() override;

		void SetClearColor(uint32 clearColor) override;

		void Create(const GraphicsDeviceDesc& desc) override;

		void Clear(ClearFlags flags = ClearFlags::None) override;

		VertexBufferPtr CreateVertexBuffer(size_t vertexCount, size_t vertexSize, BufferUsage usage, const void* initialData = nullptr) override;

		VertexBufferPtr CreateWritableVertexBuffer(size_t vertexCount, size_t vertexSize) override;

		IndexBufferPtr CreateIndexBuffer(size_t indexCount, IndexBufferSize indexSize, BufferUsage usage, const void* initialData = nullptr) override;

		ConstantBufferPtr CreateConstantBuffer(size_t size, const void* initialData) override;

		StructuredBufferPtr CreateStructuredBuffer(size_t elementSize, size_t elementCount, const void* initialData) override;

		ShaderPtr CreateShader(ShaderType type, const void* shaderCode, size_t shaderCodeSize) override;

		[[nodiscard]] bool SupportsNullPixelShaderForShadows() const override { return true; }

		void BindNullPixelShader() override;

		void SetDepthBias(float bias) override;

		void SetSlopeScaledDepthBias(float bias) override;

		void SetDepthBiasClamp(float bias) override;

		void UpdateSamplerState();

		void Draw(uint32 vertexCount, uint32 start = 0) override;

		void DrawIndexed(uint32 startIndex = 0, uint32 endIndex = 0, int32 baseVertex = 0) override;

		void DrawIndexedInstanced(uint32 indexCount, uint32 instanceCount, uint32 startIndex = 0, int32 baseVertex = 0, uint32 startInstance = 0) override;

		void SetTopologyType(TopologyType type) override;

		void SetVertexFormat(VertexFormat format) override;

		void SetBlendMode(BlendMode blendMode) override;

		/// @copydoc GraphicsDevice::SetObjectOpacity
		void SetObjectOpacity(float opacity) override;

		void CaptureState() override;

		void RestoreState() override;

		void SetTransformMatrix(TransformType type, Matrix4 const& matrix) override;

		[[nodiscard]] bool CanCreateTexturesOnAnyThread() const override;

		TexturePtr CreateTexture(uint16 width = 0, uint16 height = 0, BufferUsage usage = BufferUsage::Static) override;

		void BindTexture(TexturePtr texture, ShaderType shader, uint32 slot) override;

		void SetViewport(int32 x, int32 y, int32 w, int32 h, float minZ, float maxZ) override;

		void SetClipRect(int32 x, int32 y, int32 w, int32 h) override;

		void ResetClipRect() override;

		RenderWindowPtr CreateRenderWindow(std::string name, uint16 width, uint16 height, bool fullScreen) override;

		RenderTexturePtr CreateRenderTexture(std::string name, uint16 width, uint16 height, RenderTextureFlags flags, PixelFormat colorFormat = PixelFormat::R8G8B8A8, PixelFormat depthFormat = PixelFormat::D32F) override;

		void SetRenderTargets(RenderTexturePtr* renderTargets, uint32 count) override;

		void SetRenderTargetsWithDepthStencil(RenderTexturePtr* renderTargets, uint32 count, RenderTexturePtr depthStencilRT) override;

		void SetFillMode(FillMode mode) override;

		void SetFaceCullMode(FaceCullMode mode) override;

		void SetTextureAddressMode(TextureAddressMode modeU, TextureAddressMode modeV, TextureAddressMode modeW) override;

		void SetTextureFilter(TextureFilter filter) override;
		
		void SetDepthEnabled(bool enable) override;

		void SetDepthWriteEnabled(bool enable) override;

		void SetStencilWriteEnabled(bool enable) override;

		void SetStencilRef(uint8 reference) override;

		void SetDepthTestComparison(DepthTestMethod comparison) override;
		
		std::unique_ptr<MaterialCompiler> CreateMaterialCompiler() override;

		std::unique_ptr<ShaderCompiler> CreateShaderCompiler() override;

		VertexDeclaration* CreateVertexDeclaration() override;

		void FlushCommands() override;

		VertexBufferBinding* CreateVertexBufferBinding() override;

		void Render(const RenderOperation& operation) override;

		OcclusionQueryPtr CreateOcclusionQuery() override;

		VolumeTexturePtr CreateVolumeTexture(uint16 width, uint16 height, uint16 depth, VolumeFormat format, bool writable) override;

		TextureArrayPtr CreateTextureArray(uint16 width, uint16 height, uint16 layers, TextureArrayFormat format, bool writable, bool mipmapped) override;

		SamplerStatePtr CreateSamplerState(const SamplerDesc& desc) override;

		void Dispatch(uint32 groupsX, uint32 groupsY, uint32 groupsZ) override;

		void ClearComputeBindings() override;

		void SetHardwareCursor(void* osCursorData) override;

		void* GetHardwareCursor() override;

		uint64 GetBatchCount() const override { return m_lastFrameBatchCount; }

		/// @brief Latches the draw-call counter for the finished frame and restarts counting.
		/// @details Called once per frame by the render window right before Present. Reset() must not
		///          latch this because it can run multiple times per frame (world pass, UI pass, ...).
		void LatchFrameBatchCount()
		{
			m_lastFrameBatchCount = m_batchCount;
			m_batchCount = 0;
		}

		std::string GetPrimaryMonitorResolution() const override;

		bool ValidateFullscreenResolution(uint16 width, uint16 height) const override;

		std::vector<std::pair<uint16, uint16>> GetSupportedResolutions() const override;
		std::vector<DisplayMonitor> GetDisplayMonitors() const override;
		std::vector<std::pair<uint16, uint16>> GetMonitorResolutions(uint32 monitorIndex) const override;
		GpuInfo GetGpuInfo() const override;

		std::string GetAdapterDescription() const override;

		void SetVSyncEnabled(const bool enable) override { m_vsync = enable; }

		void SetMaxAnisotropy(uint32 maxAnisotropy) override;

		void SetTextureFilterCap(TextureFilter maxFilter) override;

		void InvalidateBoundMaterial() override { m_lastBoundMaterial = nullptr; }

		void BeginFrameGpuTimer() override;

		void EndFrameGpuTimer() override;

		void BeginGpuScope(const char* name) override;

		void EndGpuScope() override;

		[[nodiscard]] double GetLastFrameGpuTimeMs() const override { return m_lastFrameGpuTimeMs; }

		[[nodiscard]] double GetLastFrameGpuWorkMs() const override { return m_lastFrameGpuWorkMs; }

		[[nodiscard]] uint64 GetTotalDrawCount() const override { return m_totalDrawCount; }

		[[nodiscard]] uint64 GetTotalPrimitiveCount() const override { return m_totalPrimitiveCount; }
		// ~ End GraphicsDevice

	public:
		void SetIndexCount(const UINT indexCount)
		{
			m_indexCount = indexCount;
		}

		bool HasTearingSupport() const { return m_tearingSupport; }

		bool IsVSyncEnabled() const { return m_vsync; }

		// Method to get or create an input layout
		ID3D11InputLayout* GetOrCreateInputLayout(
			const VertexDeclaration* vertexDecl, 
			VertexShaderD3D11* shader,
			const std::vector<D3D11_INPUT_ELEMENT_DESC>& elements);

	public:
		operator ID3D11Device&() const { return *m_device.Get(); }

		operator ID3D11DeviceContext&() const { return *m_immContext.Get(); }

	private:
		/// Checks support for GSync displays.
		void CheckTearingSupport();

		/// Creates the d3d11 device objects.
		void CreateD3D11();

		/// Creates the supported input layouts so that we have them loaded right up front.
		void CreateInputLayouts();

		/// Creates all supported blend states.
		void CreateBlendStates();

		/// Creates default constant buffers for internal shaders.
		void CreateConstantBuffers();

		/// Creates the supported rasterizer states.
		void InitRasterizerState();

		/// Initializes the default sampler state desc.
		void InitSamplerState();

		/// Creates the supported sampler state.
		ID3D11SamplerState* CreateSamplerState();

		/// Creates the supported depth states.
		void CreateDepthStates();

		void CreateRasterizerState(bool set = true);

		void UpdateCurrentRasterizerState();

		void UpdateDepthStencilState();
		
		ID3D11SamplerState* GetCurrentSamplerState();

		/// @brief Uploads the per-object constant buffer (world matrix, register b0).
		void UpdateObjectMatrixBuffer();

		/// Forgets which vertex and index buffers are bound.
		void InvalidateBoundBuffers();

		/// @brief Binds a constant buffer to the pixel shader unless it is bound there already.
		/// @remark Every draw of a scene names the same camera buffer. All binds to the pixel shader have to come
		///         through here, or the cache goes wrong.
		void BindPixelConstantBuffer(uint32 slot, ID3D11Buffer* buffer);

		/// @brief Uploads the per-view constant buffer (view/proj + inverses, register b12).
		void UpdateViewMatrixBuffer();

		/// @brief Flushes whichever of the two matrix constant buffers is dirty before a draw.
		void FlushMatrixBuffers()
		{
			if (m_worldMatrixDirty)
			{
				m_worldMatrixDirty = false;
				UpdateObjectMatrixBuffer();
			}
			if (m_viewMatrixDirty)
			{
				m_viewMatrixDirty = false;
				UpdateViewMatrixBuffer();
			}
		}

		// Structure to identify a unique vertex declaration + shader combination
		struct InputLayoutCacheKey
		{
			size_t vertexDeclHash;
			VertexShaderD3D11* shader;

			bool operator<(const InputLayoutCacheKey& other) const
			{
				if (vertexDeclHash != other.vertexDeclHash)
				{
					return vertexDeclHash < other.vertexDeclHash;
				}

				return shader < other.shader;
			}
		};
				
		// The global input layout cache
		std::map<InputLayoutCacheKey, ComPtr<ID3D11InputLayout>> m_inputLayoutCache;

	private:
		/// The d3d11 device object.
		ComPtr<ID3D11Device> m_device;
		/// The immediate context used to generate the final image.
		ComPtr<ID3D11DeviceContext> m_immContext;
		/// Opaque blend state (default).
		ComPtr<ID3D11BlendState> m_opaqueBlendState;
		/// Blend state with alpha blending enabled.
		ComPtr<ID3D11BlendState> m_alphaBlendState;
		/// Mixes opaque geometry with the render target by a constant factor.
		ComPtr<ID3D11BlendState> m_fadeBlendState;
		/// The factor for m_fadeBlendState, see SetObjectOpacity.
		float m_objectOpacity { 1.0f };
		/// Rasterizer states.
		std::map<size_t, ComPtr<ID3D11RasterizerState>> m_rasterizerStates;
		/// Sampler states.
		std::map<size_t, ComPtr<ID3D11SamplerState>> m_samplerStates;
		std::map<size_t, ComPtr<ID3D11DepthStencilState>> m_depthStencilStates;
		/// Per-object constant buffer (world matrix only), bound at register b0. Re-uploaded per object.
		ComPtr<ID3D11Buffer> m_objectMatrixBuffer;
		/// Per-view constant buffer (view/proj + inverses), bound at register b12. Only re-uploaded when
		/// the camera or projection changes (per pass), not per object.
		ComPtr<ID3D11Buffer> m_viewMatrixBuffer;
		/// Input layouts.
		std::map<VertexFormat, ComPtr<ID3D11InputLayout>> InputLayouts;
		std::map<VertexFormat, ShaderPtr> VertexShaders;
		std::map<VertexFormat, ShaderPtr> PixelShaders;
		VertexFormat m_vertexFormat;
		/// The best supported feature level.
		D3D_FEATURE_LEVEL m_featureLevel = D3D_FEATURE_LEVEL_11_0;
		/// Whether the device supports GSync displays.
		bool m_tearingSupport = false;
		bool m_worldMatrixDirty = false;
		bool m_viewMatrixDirty = false;
		uint32 m_indexCount = 0;
		FLOAT m_clearColorFloat[4] = {};
		bool m_vsync = true;
		RenderTargetPtr m_renderTarget;
		D3D11_RASTERIZER_DESC m_rasterizerDesc;
		bool m_rasterizerDescChanged = false;
		size_t m_rasterizerHash = 0;
		ID3D11RasterizerState* m_currentRasterizerState = nullptr;
		D3D11_SAMPLER_DESC m_samplerDesc;
		bool m_samplerDescChanged = false;
		size_t m_samplerHash = 0;
		D3D11_DEPTH_STENCIL_DESC m_depthStencilDesc;
		size_t m_depthStencilHash = 0;
		bool m_depthStencilChanged = false;
		ID3D11DepthStencilState* m_currentDepthStencilState = nullptr;

		/// @brief Value written to stencil by subsequent draws while stencil writes are enabled.
		/// @remark NOT part of D3D11_DEPTH_STENCIL_DESC, so it is not covered by the state hash and
		///         cannot be cached alongside the state object - it is a separate argument to
		///         OMSetDepthStencilState. Hence its own dirty flag: without one, changing only the
		///         ref would hash identically and the redundant-call guard would skip the update.
		uint8 m_stencilRef = 0;
		bool m_stencilRefChanged = false;

#ifdef _DEBUG
		ComPtr<ID3D11Debug> m_d3dDebug;
#endif
		
		Matrix4 m_inverseView;
		Matrix4 m_restoreInverseView;

		Matrix4 m_inverseProj;
		Matrix4 m_restoreInverseProj;

		HCURSOR m_hardwareCursor = nullptr;

		/// Cache of the currently bound pixel shader textures, indexed by register. Must stay
		/// large enough to cover the reserved scene colour/depth registers; BindTexture asserts
		/// on the bound.
		Texture* m_textureSlots[kSceneDepthTextureSlot + 1]{ };

		/// Currently bound vertex shader (for caching to avoid redundant VSSetShader calls).
		ShaderBase* m_currentVertexShader { nullptr };

		/// Currently bound pixel shader (for caching to avoid redundant PSSetShader calls).
		ShaderBase* m_currentPixelShader { nullptr };

		/// Currently bound compute shader (for caching to avoid redundant CSSetShader calls).
		ShaderBase* m_currentComputeShader { nullptr };

		/// Last bound material pointer. When consecutive draws use the same material,
		/// we skip Material::Apply entirely since shaders/textures/state are already set.
		MaterialInterface* m_lastBoundMaterial { nullptr };

		/// Last pixel shader type used with the last bound material.
		PixelShaderType m_lastBoundPixelShaderType { PixelShaderType::Forward };

		ID3D11InputLayout* m_lastInputLayout{ nullptr };

		/// Slots of vertex buffers whose binding is remembered, so that consecutive draws from the same buffers (parts
		/// of a mesh, and the same mesh in another pass) do not bind them again.
		static constexpr uint16 CachedVertexBufferSlots = 4;

		/// The bound vertex and index buffers. The context holds a reference to what is bound, so a pointer in here
		/// cannot belong to a newer buffer at the same address. Invalidated along with m_lastInputLayout.
		ID3D11Buffer* m_lastVertexBuffers[CachedVertexBufferSlots]{};
		uint32 m_lastVertexStrides[CachedVertexBufferSlots]{};
		ID3D11Buffer* m_lastIndexBuffer{ nullptr };
		ID3D11Buffer* m_lastPixelConstantBuffers[8]{};

		/// Last raw D3D buffer bound to the reserved global-shader-parameter slot. The global param
		/// buffer only changes when a global changes, so we skip the per-draw PSSetConstantBuffers when
		/// the same buffer is already bound. Invalidated in RestoreState like the other state caches.
		ID3D11Buffer* m_lastBoundGlobalParamBuffer{ nullptr };

		uint64 m_batchCount = 0;
		uint64 m_lastFrameBatchCount = 0;
		uint64 m_totalDrawCount = 0;
		uint64 m_totalPrimitiveCount = 0;

		/// Highest anisotropy for anisotropically filtered textures (see SetMaxAnisotropy).
		uint32 m_maxAnisotropy = D3D11_MAX_MAXANISOTROPY;

		/// Filter limit of the current pass (see SetTextureFilterCap).
		TextureFilter m_textureFilterCap = TextureFilter::Anisotropic;

		/// Derives the sampler filter from the requested filter, the pass cap and the anisotropy.
		void ApplyEffectiveTextureFilter();

		/// Number of frames the whole-frame GPU timer keeps in flight. Results are read this many
		/// frames late so GetData never has to wait on the GPU.
		static constexpr uint32 FrameGpuTimerLatency = 4;

		/// A named GPU timing scope recorded inside a timed frame.
		struct GpuScope
		{
			const char* name = nullptr;
			ComPtr<ID3D11Query> begin;
			ComPtr<ID3D11Query> end;
			uint64 drawsAtBegin = 0;
			uint64 primitivesAtBegin = 0;
			bool outermost = false;
		};

		/// One in-flight whole-frame GPU measurement.
		struct FrameGpuTimer
		{
			ComPtr<ID3D11Query> disjoint;
			ComPtr<ID3D11Query> begin;
			ComPtr<ID3D11Query> end;
			bool pending = false;

			/// Scope queries of this frame. The vector is reused; only the first scopeCount are live.
			std::vector<GpuScope> scopes;
			uint32 scopeCount = 0;
		};

		/// Indices (into the open frame's scopes) of the scopes that have begun but not ended.
		std::vector<uint32> m_openGpuScopes;

		FrameGpuTimer m_frameGpuTimers[FrameGpuTimerLatency];
		uint32 m_frameGpuTimerIndex = 0;
		bool m_frameGpuTimerOpen = false;
		double m_lastFrameGpuTimeMs = -1.0;
		double m_lastFrameGpuWorkMs = -1.0;
	};
}
