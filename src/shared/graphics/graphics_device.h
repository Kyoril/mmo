// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/non_copyable.h"
#include "math/matrix4.h"
#include "vertex_buffer.h"
#include "index_buffer.h"
#include "pixel_shader.h"
#include "vertex_format.h"
#include "texture.h"
#include "render_window.h"
#include "render_texture.h"
#include "material_compiler.h"
#include "vertex_declaration.h"
#include "shared/graphics/constant_buffer.h"
#include "shared/graphics/structured_buffer.h"
#include "shared/graphics/occlusion_query.h"
#include "shared/graphics/volume_texture.h"
#include "shared/graphics/texture_array.h"
#include "shared/graphics/sampler_state.h"
#include "shared/graphics/display_settings.h"

#include <unordered_map>
#include <string>
#include <utility>
#include <vector>


namespace mmo
{
	class RenderOperation;
}

namespace mmo
{
	class Radian;

	/// Enumerates supported graphics api's.
	enum class GraphicsApi : uint8
	{
		/// Default value for unknown / unsupported graphics api's. This value is considered an error.
		Unknown,

		/// Direct3D 11. Only on windows 7 and newer.
		D3D11,

		/// OpenGL. Should work on all platforms.
		OpenGL,
		
        /// Metal API for MacOS.
        Metal,
        
		/// Null. Should work on every platform but not render anything at all.
		Null,

		// TODO: Add more graphics api enum values here
	};


	/// This struct describes how a graphics device should be created.
	struct GraphicsDeviceDesc final
	{
		/// If a custom window handle should be used.
		void* customWindowHandle = nullptr;
		/// Client size of the window in windowed mode. A fullscreen window always covers its monitor.
		uint16 width = 1280;
		uint16 height = 720;
		bool vsync = true;
		/// False shows the game in a borderless window covering the whole monitor.
		bool windowed = true;
		/// Index of the monitor to show the window on, see GraphicsDevice::GetDisplayMonitors.
		uint32 monitor = 0;
		/// Never shows the window. For tools that only render pictures.
		bool hidden = false;
	};


	/// Describes a monitor attached to the desktop.
	struct DisplayMonitor final
	{
		/// Friendly name of the monitor, e.g. its model name. May be empty.
		std::string name;
		/// Position of the monitor on the virtual desktop, in pixels.
		int32 x = 0;
		int32 y = 0;
		/// Current desktop resolution of the monitor, in pixels.
		uint16 width = 0;
		uint16 height = 0;
		/// True for the primary monitor, which is always listed first.
		bool primary = false;
	};


	/// Enumerates possible blend modes.
	enum class BlendMode
	{
		Undefined,

		/// Opaque rendering. Most performant, default mode.
		Opaque,

		/// Alpha blending enabled.
		Alpha,
	};


	/// Enumerates primitive topology types.
	enum class TopologyType
	{
		Undefined,

		PointList,
		LineList,
		LineStrip,
		TriangleList,
		TriangleStrip
	};


	enum TransformType
	{
		World,
		View,
		Projection,

		Count
	};

	/// Enumerates possible polygon fill modes.
	enum class FillMode
	{
		/// Polygons will be rendered solid.
		Solid,

		/// Only the edges of polygons will be rendered.
		Wireframe,
	};

	/// Enumerates possible face cull modes.
	enum class FaceCullMode
	{
		/// No front- or backface culling enabled.
		None,

		/// Back-facing polygons will be culled.
		Back,

		/// Front-facing polygons will be culled.
		Front,
	};

	/// @brief The face cull mode a draw with the given material and transform needs.
	/// @details The engine's meshes are wound so that culling Front hides their inside. A transform
	///          with a negative determinant (an odd number of negative scale axes) mirrors the mesh and
	///          reverses its winding, so the other face has to be culled instead. Two-sided materials
	///          cull nothing either way.
	/// @param twoSided Whether the material is two-sided.
	/// @param mirrored Whether the draw's world transform mirrors the geometry.
	inline FaceCullMode GetMaterialCullMode(const bool twoSided, const bool mirrored)
	{
		if (twoSided)
		{
			return FaceCullMode::None;
		}

		return mirrored ? FaceCullMode::Back : FaceCullMode::Front;
	}

	enum class DepthTestMethod
	{
		Never,
        Less,
        Equal,
        LessEqual,
        Greater,
        NotEqual,
        GreaterEqual,
        Always
	};

	/// This is the base class of a graphics device object.
	class GraphicsDevice
		: public NonCopyable
	{
	protected:
		// Protected default constructor.
		GraphicsDevice();

	public:
		/// Virtual default destructor.
		virtual ~GraphicsDevice() = default;

	public:
		/// Creates a new null graphics device object and makes it the current one.
		static GraphicsDevice& CreateNull(const GraphicsDeviceDesc& desc);

#ifdef _WIN32
		/// Creates a new d3d11 graphics device object and makes it the current one.
		static GraphicsDevice& CreateD3D11(const GraphicsDeviceDesc& desc);
#endif
        
#ifdef MMO_HAS_METAL
        static GraphicsDevice& CreateMetal(const GraphicsDeviceDesc& desc);
#endif

		/// Gets the current graphics device object. Will throw an exception if there
		/// is no graphics device at the time.
		static GraphicsDevice& Get();

		/// @brief Determines whether a graphics device has been created.
		/// @remarks Get() asserts when there is none, so anything that may run before device
		///          creation or after Destroy() has to ask first.
		/// @returns true if Get() is safe to call.
		[[nodiscard]] static bool HasInstance();

		/// Destroys the current graphics device object if there is one.
		static void Destroy();

	public:
		virtual void SetHardwareCursor(void* osCursorData) = 0;

		virtual void* GetHardwareCursor() = 0;

		/// Resets the graphics device for a new frame.
		virtual void Reset() = 0;

		/// Sets the clear color.
		virtual void SetClearColor(uint32 clearColor);

		/// Called to create the device and do some initialization stuff.
		virtual void Create(const GraphicsDeviceDesc& desc);

		/// Clears the back buffer as well as the depth buffer.
		virtual void Clear(ClearFlags flags = ClearFlags::None) = 0;

		/// Creates a new vertex buffer.
		virtual VertexBufferPtr CreateVertexBuffer(size_t vertexCount, size_t vertexSize, BufferUsage usage, const void* initialData = nullptr) = 0;

		/// @brief Creates a vertex buffer that a compute shader fills, see VertexBuffer::BindWritable.
		/// @return The buffer, or null if the device cannot do this.
		virtual VertexBufferPtr CreateWritableVertexBuffer(size_t vertexCount, size_t vertexSize) { return nullptr; }

		/// Creates a new index buffer.
		virtual IndexBufferPtr CreateIndexBuffer(size_t indexCount, IndexBufferSize indexSize, BufferUsage usage, const void* initialData = nullptr) = 0;

		/// Creates a new constant buffer.
		virtual ConstantBufferPtr CreateConstantBuffer(size_t size, const void* initialData = nullptr) = 0;

		/// @brief Creates a new structured buffer.
		/// @param elementSize The size of a single element in bytes.
		/// @param elementCount The maximum number of elements the buffer can hold.
		/// @param initialData Optional initial data to populate the buffer with.
		/// @return A shared pointer to the newly created structured buffer.
		virtual StructuredBufferPtr CreateStructuredBuffer(size_t elementSize, size_t elementCount, const void* initialData = nullptr) = 0;

		/// Creates a new shader of a certain type if supported.
		virtual ShaderPtr CreateShader(ShaderType type, const void* shaderCode, size_t shaderCodeSize) = 0;

		/// @brief Whether this backend can render depth-only with no pixel shader bound. When true,
		///        opaque (non-alpha-tested) shadow casters bind no pixel shader, letting the GPU use
		///        its faster depth-only path. Backends that don't support this keep binding the normal
		///        shadow pixel shader (returned false by default).
		[[nodiscard]] virtual bool SupportsNullPixelShaderForShadows() const { return false; }

		/// @brief Unbinds the pixel shader (binds a null pixel shader). Only meaningful for depth-only
		///        rendering on backends where SupportsNullPixelShaderForShadows() returns true.
		virtual void BindNullPixelShader() {}

		virtual void SetDepthBias(float bias) {}

		virtual void SetSlopeScaledDepthBias(float bias) {}

		virtual void SetDepthBiasClamp(float bias) {}

		virtual void Render(const RenderOperation& operation) {}

		/// @brief Creates a GPU occlusion query object for visibility testing.
		/// @return A unique pointer to the occlusion query, or nullptr if not supported.
		virtual OcclusionQueryPtr CreateOcclusionQuery() { return nullptr; }

		/// @brief Creates a 3D texture. Backends without volume texture support return nullptr.
		/// @param width Width in texels.
		/// @param height Height in texels.
		/// @param depth Depth in texels.
		/// @param format Texel format.
		/// @param writable Whether compute shaders may write it (creates an unordered access view).
		virtual VolumeTexturePtr CreateVolumeTexture(uint16 width, uint16 height, uint16 depth, VolumeFormat format, bool writable) { return nullptr; }

		/// @brief Creates a 2D texture array. Backends without texture array support return nullptr.
		/// @param width Width in texels.
		/// @param height Height in texels.
		/// @param layers Number of layers.
		/// @param format Texel format.
		/// @param writable Whether compute shaders may write mip 0 (creates an unordered access view).
		/// @param mipmapped Whether the array carries a full mip chain that GenerateMips rebuilds.
		virtual TextureArrayPtr CreateTextureArray(uint16 width, uint16 height, uint16 layers, TextureArrayFormat format, bool writable, bool mipmapped) { return nullptr; }

		/// @brief Creates a sampler state. Backends without explicit sampler objects return nullptr.
		virtual SamplerStatePtr CreateSamplerState(const SamplerDesc& desc) { return nullptr; }

		/// @brief Runs the active compute shader over the given number of thread groups.
		virtual void Dispatch(uint32 groupsX, uint32 groupsY, uint32 groupsZ) {}

		/// @brief Unbinds every compute shader resource, unordered access view and the compute shader
		///        itself. Call after each compute step whose output is read next, because a resource
		///        cannot be bound for reading while it is still bound for writing.
		virtual void ClearComputeBindings() {}

		/// @brief Draws non-indexed primitives.
		/// @param vertexCount Number of vertices to draw.
		/// @param start Starting vertex offset.
		virtual void Draw(uint32 vertexCount, uint32 start = 0) = 0;

		/// @brief Draws indexed primitives.
		/// @param startIndex Starting index offset.
		/// @param endIndex Ending index (exclusive). If 0, draws all indices.
		/// @param baseVertex Vertex offset added to each index.
		virtual void DrawIndexed(uint32 startIndex = 0, uint32 endIndex = 0, int32 baseVertex = 0) = 0;

		/// @brief Draws indexed primitives using GPU instancing.
		/// @param indexCount Number of indices per instance.
		/// @param instanceCount Number of instances to draw.
		/// @param startIndex Starting index offset.
		/// @param baseVertex Vertex offset added to each index.
		/// @param startInstance Starting instance offset.
		virtual void DrawIndexedInstanced(uint32 indexCount, uint32 instanceCount, uint32 startIndex = 0, int32 baseVertex = 0, uint32 startInstance = 0) = 0;

		/// 
		virtual void SetTopologyType(TopologyType type);

		/// 
		virtual void SetVertexFormat(VertexFormat format) = 0;

		/// 
		virtual void SetBlendMode(BlendMode blendMode);

		/// @brief Lets opaque geometry shine through: its colour output is mixed with what is already in
		///        the render targets. Works in the G-Buffer as well, where alpha blending would not.
		/// @param opacity From 0 (invisible) to 1 (opaque, the default). Reset it after use.
		/// @remark Backends that do not support it draw everything opaque.
		virtual void SetObjectOpacity(float opacity) {}

		/// Captures the current render state so that it can be restored later on.
		virtual void CaptureState();

		/// Restores the pushed render state.
		virtual void RestoreState();

		/// Creates a projection matrix for this render api.
		virtual Matrix4 MakeProjectionMatrix(const Radian& fovY, float aspect, float nearPlane, float farPlane) = 0;

		/// Creates an orthographic projection matrix for this render api.
		virtual Matrix4 MakeOrthographicMatrix(float left, float top, float right, float bottom, float nearPlane, float farPlane) = 0;

		/// Gets the transform matrix for a certain type of transform.
		virtual Matrix4 GetTransformMatrix(TransformType type) const;

		/// Sets the transform matrix for a certain type of transform.
		virtual void SetTransformMatrix(TransformType type, Matrix4 const& matrix);

		/// @brief Whether another thread can create textures and load them from files while this one renders, without
		///        either waiting for the other.
		[[nodiscard]] virtual bool CanCreateTexturesOnAnyThread() const { return false; }

		/// Create a new texture object.
		virtual TexturePtr CreateTexture(uint16 width = 0, uint16 height = 0, BufferUsage usage = BufferUsage::Static) = 0;

		/// Binds a texture to the given slot for a given shader type.
		virtual void BindTexture(TexturePtr texture, ShaderType shader, uint32 slot) = 0;

		/// Gets the current viewport dimensions.
		virtual void GetViewport(int32* x = nullptr, int32* y = nullptr, int32* w = nullptr, int32* h = nullptr, float* minZ = nullptr, float* maxZ = nullptr);

		/// Sets the current viewport dimensions.
		virtual void SetViewport(int32 x, int32 y, int32 w, int32 h, float minZ, float maxZ);

		/// Sets the clipping rect.
		virtual void SetClipRect(int32 x, int32 y, int32 w, int32 h) = 0;

		/// Resets the clipping rect if there is any.
		virtual void ResetClipRect() = 0;

		/// Creates a new render window.
		virtual RenderWindowPtr CreateRenderWindow(std::string name, uint16 width, uint16 height, bool fullScreen) = 0;

		/// Creates a new render texture.
		virtual RenderTexturePtr CreateRenderTexture(std::string name, uint16 width, uint16 height, RenderTextureFlags flags, PixelFormat colorFormat = PixelFormat::R8G8B8A8, PixelFormat depthFormat = PixelFormat::D32F) = 0;

		/// Sets multiple render targets for rendering.
		/// @param renderTargets Array of render targets.
		/// @param count Number of render targets.
		virtual void SetRenderTargets(RenderTexturePtr* renderTargets, uint32 count) = 0;

		/// Sets multiple render targets for rendering with a depth stencil buffer.
		/// @param renderTargets Array of render targets.
		/// @param count Number of render targets.
		/// @param depthStencilRT The render texture to use as depth stencil buffer.
		virtual void SetRenderTargetsWithDepthStencil(RenderTexturePtr* renderTargets, uint32 count, RenderTexturePtr depthStencilRT) = 0;

		/// Sets the fill mode of polygons.
		virtual void SetFillMode(FillMode mode);

		/// Sets the cull mode of polygons.
		virtual void SetFaceCullMode(FaceCullMode mode);

		/// Sets the texture address mode used when sampling textures.
		virtual void SetTextureAddressMode(const TextureAddressMode mode) { SetTextureAddressMode(mode, mode, mode); }

		/// Sets the texture address mode used when sampling textures.
		virtual void SetTextureAddressMode(TextureAddressMode modeU, TextureAddressMode modeV, TextureAddressMode modeW);

		/// Sets the texture address mode used when sampling textures.
		void SetTextureAddressModeU(const TextureAddressMode mode) { SetTextureAddressMode(mode, m_texAddressMode[1], m_texAddressMode[2]); }

		/// Sets the texture address mode used when sampling textures.
		void SetTextureAddressModeV(const TextureAddressMode mode) { SetTextureAddressMode(m_texAddressMode[0], mode, m_texAddressMode[2]); }

		/// Sets the texture address mode used when sampling textures.
		void SetTextureAddressModeW(const TextureAddressMode mode)  { SetTextureAddressMode(m_texAddressMode[0], m_texAddressMode[1], mode); }

		/// Sets the texture filter to be used when sampling textures.
		virtual void SetTextureFilter(TextureFilter filter);

		virtual void SetDepthEnabled(bool enable);

		virtual void SetDepthWriteEnabled(bool enable);

		virtual void SetDepthTestComparison(DepthTestMethod comparison);

		/// @brief Enables or disables stencil writes.
		/// @remark When enabled, every pixel that passes depth REPLACES the stencil value with the
		///         current stencil reference (see SetStencilRef) - the only stencil mode the engine
		///         uses today is "tag pixels with an id for a later full-screen pass to read".
		///         There is deliberately no stencil *test* mode: nothing needs one yet.
		virtual void SetStencilWriteEnabled(bool enable) {}

		/// @brief Sets the value written into the stencil buffer by subsequent draws.
		/// @param reference The value to write. Only meaningful while SetStencilWriteEnabled(true).
		virtual void SetStencilRef(uint8 reference) {}

		/// @brief Enables/disables "depth pre-pass" mode for the G-Buffer geometry pass.
		/// @remark When active, opaque G-Buffer materials switch from (Less, depth-write on) to
		///         (LessEqual, depth-write off) because a prior depth-only pass has already
		///         populated the depth buffer with the front-most surface. This lets the hardware
		///         early-Z reject occluded pixels before the expensive G-Buffer pixel shader runs,
		///         eliminating overdraw shading. Has no effect when no pre-pass was rendered.
		void SetGBufferDepthPrepass(bool active) { m_gbufferDepthPrepass = active; }

		/// @brief Returns whether G-Buffer depth pre-pass mode is currently active.
		[[nodiscard]] bool IsGBufferDepthPrepass() const { return m_gbufferDepthPrepass; }

		/// @brief Enables or disables the alpha test of masked materials in depth-only passes.
		/// @remark When off, masked shadow casters (leaves, grass) render as solid geometry with no
		///         pixel shader: much cheaper, but cut-outs cast solid shadows.
		void SetAlphaTestedShadows(const bool enabled)
		{
			if (m_alphaTestedShadows != enabled)
			{
				m_alphaTestedShadows = enabled;
				InvalidateBoundMaterial();
			}
		}

		/// @brief Forgets which material is bound, so the next draw applies its material again.
		/// @remark Needed when something that changes how a material applies (not the material
		///         itself) changes, like the shadow alpha test above.
		virtual void InvalidateBoundMaterial() {}

		/// @brief Marks the main view's depth pre-pass as running.
		/// @remark The pre-pass has to reject exactly the pixels the G-Buffer pass rejects, and every
		///         G-Buffer shader alpha tests on its opacity - including materials not flagged as masked.
		///         So during the pre-pass every material binds its depth shader, never the null pixel
		///         shader that shadow passes use for supposedly solid casters.
		void SetDepthPrepassActive(const bool active)
		{
			if (m_depthPrepassActive != active)
			{
				m_depthPrepassActive = active;
				InvalidateBoundMaterial();
			}
		}

		/// @brief Returns whether the main view's depth pre-pass is running.
		[[nodiscard]] bool IsDepthPrepassActive() const { return m_depthPrepassActive; }

		/// @brief Returns whether masked materials alpha test in depth-only passes.
		[[nodiscard]] bool AreAlphaTestedShadowsEnabled() const { return m_alphaTestedShadows; }

		virtual std::unique_ptr<MaterialCompiler> CreateMaterialCompiler() = 0;

		virtual std::unique_ptr<ShaderCompiler> CreateShaderCompiler() = 0;

		virtual VertexDeclaration* CreateVertexDeclaration();

		virtual void DestroyVertexDeclaration(VertexDeclaration& declaration);

	protected:
		/// @brief Takes ownership of a declaration created by a derived device and returns it.
		VertexDeclaration* AdoptVertexDeclaration(std::unique_ptr<VertexDeclaration> declaration);

	public:

		virtual VertexBufferBinding* CreateVertexBufferBinding();

		virtual void DestroyVertexBufferBinding(VertexBufferBinding& binding);

		/// @brief Submits queued GPU work and lets the driver release resources destroyed since the last
		///        present. Only needed by code that renders without presenting (offline bakes).
		virtual void FlushCommands() {}

		virtual uint64 GetBatchCount() const = 0;

		/// Gets the primary monitor resolution as a string in "widthxheight" format.
		/// @return A string containing the monitor resolution (e.g., "1920x1080").
		virtual std::string GetPrimaryMonitorResolution() const = 0;

		/// Validates if the given resolution is supported for fullscreen mode.
		/// @param width The desired width in pixels.
		/// @param height The desired height in pixels.
		/// @return True if the resolution is supported, false otherwise.
		virtual bool ValidateFullscreenResolution(uint16 width, uint16 height) const = 0;

		/// Gets the list of display resolutions supported for fullscreen mode on the primary
		/// output, sorted ascending (by width, then height) with duplicates removed.
		/// The default implementation derives a list of common resolutions bounded by the
		/// primary monitor; backends may override to query the actual display modes.
		/// @return A list of supported {width, height} resolutions. At minimum the native one.
		virtual std::vector<std::pair<uint16, uint16>> GetSupportedResolutions() const;

		/// @brief Lists the monitors attached to the desktop, the primary one first, the others from
		///        left to right. The index into this list is what GraphicsDeviceDesc::monitor and
		///        RenderWindow::SetDisplayMode refer to.
		/// @remark The default implementation reports a single primary monitor.
		virtual std::vector<DisplayMonitor> GetDisplayMonitors() const;

		/// @brief Lists the resolutions a window on the given monitor can use, sorted ascending
		///        without duplicates, none of them larger than the monitor.
		/// @param monitorIndex Index into GetDisplayMonitors. Out of range means the primary monitor.
		/// @remark The default implementation returns GetSupportedResolutions.
		virtual std::vector<std::pair<uint16, uint16>> GetMonitorResolutions(uint32 monitorIndex) const { return GetSupportedResolutions(); }

		/// Gets a human readable description of the graphics adapter (GPU name), used for
		/// diagnostics such as bug reports. Empty if the backend cannot tell.
		virtual std::string GetAdapterDescription() const { return {}; }

		/// @brief Describes the graphics adapter, e.g. to recommend graphics settings for it.
		/// @remark Backends that cannot tell leave the vendor unknown.
		virtual GpuInfo GetGpuInfo() const { return {}; }

		/// @brief Sets the highest anisotropy used for anisotropically filtered textures (1 to 16).
		/// @remark 1 turns anisotropic filtering into plain trilinear filtering. Anisotropic taps are
		///         a large share of the texture cost on bandwidth-limited (integrated) GPUs.
		virtual void SetMaxAnisotropy(uint32 maxAnisotropy) {}

		/// @brief Limits the texture filter of every texture bound from now on, until reset.
		/// @remark Used by passes that only need a cheap lookup, e.g. alpha-tested shadow casters,
		///         which never need anisotropic filtering. Pass TextureFilter::Anisotropic to lift it.
		virtual void SetTextureFilterCap(TextureFilter maxFilter) {}

		/// @brief Enables or disables vertical sync for subsequent presents.
		/// @remark Backends that bake the setting into the swap chain at creation ignore this.
		virtual void SetVSyncEnabled(bool enable) {}

		/// @brief Marks the start of a frame for whole-frame GPU timing.
		/// @remark Pair with EndFrameGpuTimer before the frame is presented. The result becomes
		///         available a few frames later through GetLastFrameGpuTimeMs, so the GPU is never
		///         stalled waiting for it. Backends without timer queries do nothing.
		virtual void BeginFrameGpuTimer() {}

		/// @brief Marks the end of a frame for whole-frame GPU timing. See BeginFrameGpuTimer.
		virtual void EndFrameGpuTimer() {}

		/// @brief Starts a named GPU timing scope inside the current timed frame (see BeginFrameGpuTimer).
		/// @remark The result is reported to the profiler under the given name once it resolves, a few
		///         frames later. Scopes may nest. Does nothing while no frame timer is running.
		/// @param name Name of the scope. Must stay valid for the life of the device (a string literal).
		virtual void BeginGpuScope(const char* name) {}

		/// @brief Ends the innermost GPU timing scope started with BeginGpuScope.
		virtual void EndGpuScope() {}

		/// @brief Returns the GPU time of the most recently resolved timed frame in milliseconds.
		/// @return The GPU time, or a negative value when no measurement is available.
		/// @remark Measured from the first to the last command of the frame, so it includes the time the GPU
		///         waited for the CPU in between: in a CPU-bound frame it is about as long as the CPU time.
		[[nodiscard]] virtual double GetLastFrameGpuTimeMs() const { return -1.0; }

		/// @brief Returns the time the GPU spent in the outermost scopes (see BeginGpuScope) of the most
		///        recently resolved timed frame in milliseconds.
		/// @remark Leaves out what lies between the scopes, above all the wait for the CPU to build the next
		///         commands, so it tells how much work the GPU has.
		/// @return The GPU time, or a negative value when no measurement is available.
		[[nodiscard]] virtual double GetLastFrameGpuWorkMs() const { return -1.0; }

		/// @brief Returns the number of draw calls issued since the device was created.
		/// @remark Monotonic, so a caller measures a span of work by taking the difference.
		[[nodiscard]] virtual uint64 GetTotalDrawCount() const { return 0; }

		/// @brief Returns the number of triangles submitted since the device was created, counting
		///        every instance of an instanced draw. Monotonic like GetTotalDrawCount.
		[[nodiscard]] virtual uint64 GetTotalPrimitiveCount() const { return 0; }

	public:
		RenderWindowPtr GetAutoCreatedWindow() const { return m_autoCreatedWindow; }

		void RenderTargetActivated(const RenderTargetPtr target) { m_renderTarget = target; }

	protected:
		Matrix4 m_transform[Count];
		Matrix4 m_restoreTransforms[Count];
		uint32 m_clearColor = 0xFF000000;
		int32 m_viewX;
		int32 m_viewY;
		int32 m_viewW;
		int32 m_viewH;
		float m_viewMinZ;
		float m_viewMaxZ;
		RenderWindowPtr m_autoCreatedWindow;
		RenderTargetPtr m_renderTarget;
		RenderTargetPtr m_restoreRenderTarget;
		TopologyType m_topologyType;
		TopologyType m_captureTopologyType;
		BlendMode m_blendMode;
		BlendMode m_restoreBlendMode;
		FillMode m_fillMode;
		FillMode m_restoreFillMode;
		FaceCullMode m_cullMode { FaceCullMode::Front };
		FaceCullMode m_restoreCullMode { FaceCullMode::Front };
		TextureAddressMode m_texAddressMode[3];
		TextureAddressMode m_restoreTexAddressMode[3];
		TextureFilter m_texFilter;
		TextureFilter m_restoreTexFilter;
		bool m_depthEnabled { false };
		bool m_restoreDepthEnable { false };
		bool m_depthWrite { false };
		bool m_restoreDepthWrite { false };
		DepthTestMethod m_depthComparison { DepthTestMethod::Always };
		DepthTestMethod m_restoreDepthComparison { DepthTestMethod::Always };
		bool m_gbufferDepthPrepass { false };
		bool m_alphaTestedShadows { true };
		bool m_depthPrepassActive { false };
		/// Keyed by address so destroying one is O(1): every VertexData owns one of each.
		std::unordered_map<const VertexDeclaration*, std::unique_ptr<VertexDeclaration>> m_vertexDeclarations;
		std::unordered_map<const VertexBufferBinding*, std::unique_ptr<VertexBufferBinding>> m_vertexBufferBindings;
	};
}
