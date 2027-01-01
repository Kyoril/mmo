// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include <algorithm>
#include <array>
#include <map>

#include "base/typedefs.h"

#include "graphics/shader_base.h"
#include "graphics/texture.h"
#include "graphics/shader_types.h"
#include "graphics/shader_build_info.h"

#include <functional>
#include <optional>
#include <span>
#include <string_view>
#include <memory>

#include "constant_buffer.h"
#include "material_foliage.h"
#include "material_layer_binding.h"
#include "math/vector3.h"
#include "math/vector4.h"

namespace mmo
{
	class Material;
	class ShaderCompiler;
	class GraphicsDevice;
	class MaterialCompiler;

	/// @brief Enumerates possible material types.
	enum class MaterialType : uint8_t
	{
		/// @brief The material is completely opaque and lit.
		Opaque,

		/// @brief The material is unlit.
		Unlit,

		/// @brief The material is lit and masked (binary alpha).
		Masked,

		/// @brief The material is lit and translucent (support for non-binary alpha channel).
		Translucent,

		UserInterface,
	};

	enum class MaterialDomain : uint8_t
	{
		Surface,

		UserInterface,
	};

	struct ScalarParameterValue
	{
		String name;
		float value;
	};

	struct VectorParameterValue
	{
		String name;
		Vector4 value;
	};

	struct TextureParameterValue
	{
		String name;
		String texture;
	};

	enum class MaterialParameterType : uint8
	{
		Scalar,
		Vector,
		Texture
	};

	class MaterialInterface : public std::enable_shared_from_this<MaterialInterface>
	{
	public:
		virtual ~MaterialInterface() = default;

	public:

		/// @brief Ensures that the material is loaded.
		virtual void Update() = 0;

		virtual std::shared_ptr<Material> GetBaseMaterial() = 0;

		virtual ShaderPtr& GetVertexShader(VertexShaderType type) = 0;

		virtual ShaderPtr& GetPixelShader(PixelShaderType type = PixelShaderType::Forward) = 0;

		virtual void Apply(GraphicsDevice& device, MaterialDomain domain, PixelShaderType pixelShaderType = PixelShaderType::Forward) = 0;

		virtual ConstantBufferPtr GetParameterBuffer(MaterialParameterType type, GraphicsDevice& device) = 0;

		/// @brief Sets whether this material should render geometry without backface culling.
		/// @param value True if both sides of geometry should be rendered, false to cull the back face.
		virtual void SetTwoSided(const bool value) = 0;

		/// @brief Gets whether this material should render geometry without backface culling.
		[[nodiscard]] virtual bool IsTwoSided() const = 0;

		/// @brief Sets whether this material casts shadows.
		/// @param value True if this material should cast shadows.
		virtual void SetCastShadows(const bool value) = 0;

		/// @brief Gets whether this material casts shadows.
		[[nodiscard]] virtual bool IsCastingShadows() const = 0;

		/// @brief Sets whether this material should receive shadows.
		/// @param receive True if the material should receive shadows.
		virtual void SetReceivesShadows(const bool receive) = 0;

		/// @brief Gets whether this material is receiving shadows.
		[[nodiscard]] virtual bool IsReceivingShadows() const = 0;

		/// @brief Sets the type of the material.
		/// @param value The new material type.
		virtual void SetType(const MaterialType value) = 0;

		/// @brief Gets the type of this material.
		[[nodiscard]] virtual MaterialType GetType() const = 0;

		/// @brief Gets whether this material is translucent.
		[[nodiscard]] virtual bool IsTranslucent() const = 0;

		/// @brief Gets whether this material is receiving light.
		[[nodiscard]] virtual bool IsLit() const = 0;

		/// @brief Gets whether the forward pixel shader reads the scene colour copy (refraction,
		///        screen-space reflections), as water surfaces do.
		/// @details Such a surface replaces whatever is behind it with the opaque scene, so the
		///          forward pass draws it before all other translucent objects and lets it write
		///          depth: effects in front of it stay visible, effects behind it stay hidden.
		[[nodiscard]] virtual bool SamplesSceneColor() const = 0;

		/// @brief Gets whether the forward pixel shader reads the simulated waves of lakes and rivers
		///        (see water_waves.h).
		[[nodiscard]] virtual bool SamplesWaterWaves() const = 0;

		[[nodiscard]] virtual bool IsDepthTestEnabled() const = 0;

		void virtual SetDepthTestEnabled(const bool enable) = 0;

		[[nodiscard]] virtual bool IsDepthWriteEnabled() const = 0;

		virtual void SetDepthWriteEnabled(const bool enable) = 0;

		[[nodiscard]] virtual std::string_view GetName() const = 0;

		virtual void ClearParameters() = 0;

		virtual const std::vector<ScalarParameterValue>& GetScalarParameters() const = 0;

		virtual void AddScalarParameter(std::string_view name, float defaultValue) = 0;

		virtual void SetScalarParameter(std::string_view name, float value) = 0;

		virtual bool GetScalarParameter(std::string_view name, float& out_value) = 0;

		virtual const std::vector<VectorParameterValue>& GetVectorParameters() const = 0;

		virtual void AddVectorParameter(std::string_view name, const Vector4& defaultValue) = 0;

		virtual void SetVectorParameter(std::string_view name, const Vector4& value) = 0;

		virtual bool GetVectorParameter(std::string_view name, Vector4& out_value) = 0;

		virtual const std::vector<TextureParameterValue>& GetTextureParameters() const = 0;

		virtual void AddTextureParameter(std::string_view name, const String& defaultValue) = 0;

		virtual void SetTextureParameter(std::string_view name, const String& value) = 0;

		virtual void SetTextureParameter(std::string_view name, const TexturePtr& value) = 0;

		virtual bool GetTextureParameter(std::string_view name, String& out_value) = 0;

		virtual bool IsWireframe() const = 0;

		virtual void SetWireframe(bool value) = 0;

		/// @brief Gets the effective data-driven terrain foliage entries for this material.
		/// @details For a base material this is its own list; for an instance it is the instance's
		///          override list if set, otherwise the parent's effective list.
		[[nodiscard]] virtual const std::vector<MaterialFoliageEntry>& GetFoliageEntries() const = 0;

		/// @brief Gets the surface type id of this material (0 = unset). Surface types are
		///        proto data entries driving per-surface behavior such as footstep sounds.
		[[nodiscard]] virtual uint32 GetSurfaceTypeId() const { return 0; }

		/// @brief Gets the surface type id of a terrain splatting layer (0 = fall back to
		///        the base surface type). Only meaningful for terrain splatting materials.
		/// @param layer The splat layer index (0-3).
		[[nodiscard]] virtual uint32 GetLayerSurfaceTypeId(uint8 layer) const { return 0; }

		/// @brief Gets the parameter binding of a terrain splatting layer. Only meaningful for
		///        terrain splatting materials; everything else returns an empty binding.
		/// @param layer The splat layer index (0-3).
		[[nodiscard]] virtual const MaterialLayerBinding& GetLayerBinding(uint8 layer) const
		{
			static const MaterialLayerBinding s_empty{};
			return s_empty;
		}

		/// @brief Gets the name of the scalar parameter controlling terrain height blend
		///        hardness, or an empty string when the material does not expose one.
		[[nodiscard]] virtual const String& GetLayerBlendSharpnessParam() const
		{
			static const String s_empty{};
			return s_empty;
		}

		/// @brief Gets a counter that changes whenever this material's parameter LIST changes,
		///        i.e. a parameter is added or the list is cleared and rebuilt by a recompile.
		/// @details Instances copy the parameter list from their parent, and the generated
		///          shader binds textures by list position. If a material is recompiled with a
		///          different parameter list while instances of it are alive, those instances
		///          keep binding the old list against the new shader, and every resource past
		///          the first change lands in the wrong register. Instances compare this
		///          against the revision they last synced and re-derive when it moves.
		[[nodiscard]] virtual uint32 GetParameterRevision() const { return 0; }

		/// @brief Re-derives this material's parameter list from its own parent if that parent
		///        has been recompiled since. A no-op for a base material, which has no parent.
		/// @details Instance chains can be more than two deep - a terrain tile wraps the world's
		///          .hmi, which in turn wraps the .hmat - and only the leaf is ever rendered.
		///          Syncing must therefore walk up, or a leaf re-derives from a stale middle and
		///          then marks itself current against the root it never actually read.
		virtual void SyncParametersIfStale() {}
	};

	/// @brief This class represents a material which describes how geometry in the scene
	///	       graph should be rendered.
	class Material : public MaterialInterface
	{
	public:
		/// @brief Creates a new instance of the Material class and initializes it.
		explicit Material(std::string_view name);
		
		virtual ~Material() override = default;

	public:
		virtual std::shared_ptr<Material> GetBaseMaterial() override { return AsShared(); }

		/// @brief Sets whether this material should render geometry without backface culling.
		/// @param value True if both sides of geometry should be rendered, false to cull the back face.
		void SetTwoSided(const bool value) override { m_twoSided = value; }

		/// @brief Gets whether this material should render geometry without backface culling.
		[[nodiscard]] bool IsTwoSided() const override { return m_twoSided; }

		/// @brief Sets whether this material casts shadows.
		/// @param value True if this material should cast shadows.
		void SetCastShadows(const bool value) override { m_castShadow = value; }

		/// @brief Gets whether this material casts shadows.
		[[nodiscard]] bool IsCastingShadows() const override { return m_castShadow; }

		/// @brief Sets whether this material should receive shadows.
		/// @param receive True if the material should receive shadows.
		void SetReceivesShadows(const bool receive) override { m_receiveShadows = receive; }

		/// @brief Gets whether this material is receiving shadows.
		[[nodiscard]] bool IsReceivingShadows() const override { return m_receiveShadows; }

		/// @brief Sets the type of the material.
		/// @param value The new material type.
		void SetType(const MaterialType value) override { m_type = value; }

		/// @brief Gets the type of this material.
		[[nodiscard]] MaterialType GetType() const override { return m_type; }

		/// @brief Gets whether this material is translucent.
		[[nodiscard]] bool IsTranslucent() const override { return m_type == MaterialType::Translucent || m_type == MaterialType::UserInterface; }

		/// @brief Gets whether this material is receiving light.
		[[nodiscard]] bool IsLit() const override { return m_type == MaterialType::Masked || m_type == MaterialType::Translucent || m_type == MaterialType::Opaque; }

		/// @copydoc MaterialInterface::SamplesSceneColor
		[[nodiscard]] bool SamplesSceneColor() const override { return m_samplesSceneColor; }

		/// @copydoc MaterialInterface::SamplesWaterWaves
		[[nodiscard]] bool SamplesWaterWaves() const override { return m_samplesWaterWaves; }

		[[nodiscard]] std::string_view GetName() const override { return m_name; }

		/// @brief Sets the name of the material.
		/// @param name The material name.
		void SetName(const std::string_view name) { m_name = name; }

		void ClearTextures();

		void AddTexture(std::string_view texture);

		void SetVertexShaderCode(VertexShaderType shaderType, std::span<uint8> code);

		void SetPixelShaderCode(PixelShaderType shaderType, std::span<uint8> code);

		/// @brief Called when a material is drawn with a shader variant it has no shader for.
		using MissingShaderHandler = std::function<void(const String& materialName, std::string_view variant)>;

		/// @brief Installs the handler for missing shader variants (release clients abort there). Without
		///        one, a missing variant is logged once per material and variant and nothing is drawn.
		/// @param handler The handler, or nullptr to remove it.
		static void SetMissingShaderHandler(MissingShaderHandler handler);

		/// @brief Reports that a vertex shader variant was needed for drawing but is missing. Fires the
		///        missing shader handler once per variant.
		/// @param type The missing variant.
		void ReportMissingVertexShader(VertexShaderType type);

		/// @brief Reports that a pixel shader variant was needed for drawing but is missing. Fires the
		///        missing shader handler once per variant.
		/// @param type The missing variant.
		void ReportMissingPixelShader(PixelShaderType type);

		/// @brief Sets vertex shader bytecode for a specific platform.
		/// If the platform matches the current runtime platform the flat runtime
		/// array is also updated so Update() picks up the new bytecode immediately.
		void SetVertexShaderCode(std::string_view platform, VertexShaderType shaderType, std::span<uint8> code);

		/// @brief Sets pixel shader bytecode for a specific platform.
		void SetPixelShaderCode(std::string_view platform, PixelShaderType shaderType, std::span<uint8> code);

        [[nodiscard]] std::span<uint8 const> GetVertexShaderCode(VertexShaderType type) const { return { m_vertexShaderCode[static_cast<uint32_t>(type)]}; }

		[[nodiscard]] std::span<uint8 const> GetPixelShaderCode(PixelShaderType type = PixelShaderType::Forward) const { return { m_pixelShaderCode[static_cast<uint32_t>(type)] }; }

		/// @brief Gets vertex shader bytecode stored for a specific platform.
		[[nodiscard]] std::span<uint8 const> GetVertexShaderCode(std::string_view platform, VertexShaderType type) const;

		/// @brief Gets pixel shader bytecode stored for a specific platform.
		[[nodiscard]] std::span<uint8 const> GetPixelShaderCode(std::string_view platform, PixelShaderType type) const;

		/// @brief Returns all per-platform vertex shader bytecodes (used by the serializer).
		[[nodiscard]] const std::map<std::string, std::array<std::vector<uint8>, 6>>& GetAllVertexShaderCodes() const { return m_allVertexShaderCodes; }

		/// @brief Returns all per-platform pixel shader bytecodes (used by the serializer).
		[[nodiscard]] const std::map<std::string, std::array<std::vector<uint8>, 4>>& GetAllPixelShaderCodes() const { return m_allPixelShaderCodes; }

		/// @brief Stores what a platform's shaders were built from. The function list is sorted by path.
		void SetShaderBuildInfo(std::string_view platform, ShaderBuildInfo info)
		{
			std::sort(info.functions.begin(), info.functions.end(), [](const FunctionHash& a, const FunctionHash& b) { return a.path < b.path; });
			m_shaderBuildInfo[std::string(platform)] = std::move(info);
		}

		/// @brief Gets the build info of a platform's shaders, or nullptr if none is recorded.
		[[nodiscard]] const ShaderBuildInfo* GetShaderBuildInfo(std::string_view platform) const
		{
			const auto it = m_shaderBuildInfo.find(std::string(platform));
			return it != m_shaderBuildInfo.end() ? &it->second : nullptr;
		}

		/// @brief Gets all recorded per-platform shader build infos (used by the serializer).
		[[nodiscard]] const std::map<std::string, ShaderBuildInfo>& GetAllShaderBuildInfo() const { return m_shaderBuildInfo; }

		/// @brief Sets the hash of the material graph this material was last compiled from.
		void SetGraphHash(const SHA1Hash& hash) { m_graphHash = hash; }

		/// @brief Gets the hash of the material graph, if recorded.
		[[nodiscard]] std::optional<SHA1Hash> GetGraphHash() const { return m_graphHash; }

		[[nodiscard]] bool IsDepthTestEnabled() const override { return m_depthTest; }
		
		void SetDepthTestEnabled(const bool enable) override { m_depthTest = enable; }

		[[nodiscard]] bool IsDepthWriteEnabled() const override { return m_depthWrite; }
		
		void SetDepthWriteEnabled(const bool enable) override { m_depthWrite = enable; }

		virtual ConstantBufferPtr GetParameterBuffer(MaterialParameterType type, GraphicsDevice& device) override;

		virtual void ClearParameters() override;

		virtual void AddScalarParameter(std::string_view name, float defaultValue) override;

		virtual void SetScalarParameter(std::string_view name, float value) override;

		virtual bool GetScalarParameter(std::string_view name, float& out_value) override;

		virtual void AddVectorParameter(std::string_view name, const Vector4& defaultValue) override;

		virtual void SetVectorParameter(std::string_view name, const Vector4& value) override;

		virtual bool GetVectorParameter(std::string_view name, Vector4& out_value) override;

		virtual void AddTextureParameter(std::string_view name, const String& defaultValue) override;

		virtual void SetTextureParameter(std::string_view name, const String& value) override;

		virtual void SetTextureParameter(std::string_view name, const TexturePtr& value) override;

		virtual bool GetTextureParameter(std::string_view name, String& out_value) override;

		std::shared_ptr<Material> AsShared();

		virtual bool IsWireframe() const override { return m_wireframe; }

		virtual void SetWireframe(bool value) override { m_wireframe = value; }

	public:
		/// @brief Gets the texture files referenced by this material, in order.
		[[nodiscard]] const std::vector<String>& GetTextureFiles() const { return m_textureFiles; }

		/// @brief Ensures that the material is loaded.
		void Update() override;

		ShaderPtr& GetVertexShader(VertexShaderType type) override { return m_vertexShader[static_cast<uint32_t>(type)]; }

		ShaderPtr& GetPixelShader(PixelShaderType type = PixelShaderType::Forward) override { return m_pixelShader[static_cast<uint32_t>(type)]; }

		void Apply(GraphicsDevice& device, MaterialDomain domain, PixelShaderType pixelShaderType = PixelShaderType::Forward) override;

		/// @brief Compiles the material.
		/// @param compiler The compiler to use for compiling the material.
		bool Compile(MaterialCompiler& compiler, ShaderCompiler& shaderCompiler);

		void BindTextures(GraphicsDevice& device);

	public:
		const std::vector<ScalarParameterValue>& GetScalarParameters() const override { return m_scalarParameters; }

		const std::vector<VectorParameterValue>& GetVectorParameters() const override { return m_vectorParameters; }

		const std::vector<TextureParameterValue>& GetTextureParameters() const override { return m_textureParameters; }

	public:
		/// @brief Gets the data-driven terrain foliage entries carried by this material.
		[[nodiscard]] const std::vector<MaterialFoliageEntry>& GetFoliageEntries() const override { return m_foliage; }

		/// @brief Gets mutable access to the terrain foliage entries (used by the editor).
		[[nodiscard]] std::vector<MaterialFoliageEntry>& GetFoliageEntries() { return m_foliage; }

		/// @brief Replaces all terrain foliage entries.
		void SetFoliageEntries(std::vector<MaterialFoliageEntry> entries) { m_foliage = std::move(entries); }

		/// @brief Appends a single terrain foliage entry.
		void AddFoliageEntry(const MaterialFoliageEntry& entry) { m_foliage.push_back(entry); }

		/// @brief Removes all terrain foliage entries.
		void ClearFoliageEntries() { m_foliage.clear(); }

	public:
		/// @copydoc MaterialInterface::GetSurfaceTypeId
		[[nodiscard]] uint32 GetSurfaceTypeId() const override { return m_surfaceTypeId; }

		/// @brief Sets the surface type id of this material (0 = unset).
		void SetSurfaceTypeId(const uint32 id) { m_surfaceTypeId = id; }

		/// @copydoc MaterialInterface::GetLayerSurfaceTypeId
		[[nodiscard]] uint32 GetLayerSurfaceTypeId(const uint8 layer) const override { return layer < m_layerSurfaceTypeIds.size() ? m_layerSurfaceTypeIds[layer] : 0; }

		/// @brief Sets the surface type id of a terrain splatting layer (0 = fall back to base).
		void SetLayerSurfaceTypeId(const uint8 layer, const uint32 id)
		{
			if (layer < m_layerSurfaceTypeIds.size())
			{
				m_layerSurfaceTypeIds[layer] = id;
			}
		}

		/// @copydoc MaterialInterface::GetParameterRevision
		[[nodiscard]] uint32 GetParameterRevision() const override { return m_parameterRevision; }

		/// @copydoc MaterialInterface::GetLayerBinding
		[[nodiscard]] const MaterialLayerBinding& GetLayerBinding(const uint8 layer) const override
		{
			static const MaterialLayerBinding s_empty{};
			return layer < m_layerBindings.size() ? m_layerBindings[layer] : s_empty;
		}

		/// @brief Sets the parameter binding of a terrain splatting layer.
		void SetLayerBinding(const uint8 layer, MaterialLayerBinding binding)
		{
			if (layer < m_layerBindings.size())
			{
				m_layerBindings[layer] = std::move(binding);
			}
		}

		/// @brief Gets mutable access to the whole binding table, for the material editor.
		[[nodiscard]] std::array<MaterialLayerBinding, MaterialLayerBindingCount>& GetLayerBindings() { return m_layerBindings; }

		/// @brief Gets the name of the scalar parameter controlling terrain height blend
		///        hardness, or an empty string when the material does not expose one.
		[[nodiscard]] const String& GetLayerBlendSharpnessParam() const override { return m_layerBlendSharpnessParam; }

		/// @brief Sets the name of the terrain height blend hardness scalar parameter.
		void SetLayerBlendSharpnessParam(String name) { m_layerBlendSharpnessParam = std::move(name); }

	private:
		void ReportMissingShader(uint32 bit, std::string_view variant, bool hasCode);

	private:
		String m_name;
		/// Bits of the shader variants already reported missing (vertex 0-5, pixel 8-11).
		uint32 m_reportedMissingShaders { 0 };
		bool m_twoSided { false };
		bool m_castShadow { true };
		bool m_receiveShadows { true };
		MaterialType m_type { MaterialType::Opaque };
		ShaderPtr m_vertexShader[6];	// Non-skinned, skinned low, skinned medium, skinned high, UI and Instanced
		ShaderPtr m_pixelShader[4]; // Forward, GBuffer, ShadowMap and UI
		std::vector<String> m_textureFiles;
		std::vector<TexturePtr> m_textures;
		bool m_texturesChanged { true };
		std::vector<uint8> m_vertexShaderCode[6];
		bool m_vertexShaderChanged { true };
		std::vector<uint8> m_pixelShaderCode[4]; // Forward, GBuffer and ShadowMap
		bool m_pixelShaderChanged[4] { true, true, true, true };

		// Per-platform bytecode storage for multi-platform .hmat serialization (v0.5+).
		// Keyed by platform ID (see shader_platform.h). The flat arrays above are a
		// runtime mirror of the current-platform entry in these maps.
		std::map<std::string, std::array<std::vector<uint8>, 6>> m_allVertexShaderCodes;
		std::map<std::string, std::array<std::vector<uint8>, 4>> m_allPixelShaderCodes;
		/// Per-platform record of what the shaders were built from (v0.9+).
		std::map<std::string, ShaderBuildInfo> m_shaderBuildInfo;
		std::optional<SHA1Hash> m_graphHash;
		bool m_depthWrite { true };
		bool m_depthTest { true };
		/// Whether the running platform's forward pixel shader reads the scene colour copy.
		bool m_samplesSceneColor { false };
		/// Whether the running platform's forward pixel shader reads the waves of lakes and rivers.
		bool m_samplesWaterWaves { false };

		bool m_wireframe{ false };

		std::vector<ScalarParameterValue> m_scalarParameters;
		std::vector<VectorParameterValue> m_vectorParameters;
		std::vector<TextureParameterValue> m_textureParameters;

		/// Bumped whenever the parameter list changes shape. See GetParameterRevision.
		uint32 m_parameterRevision { 0 };

		bool m_bufferLayoutDirty[3] { true, true, true };
		bool m_bufferDataDirty[3] { true, true, true };
		ConstantBufferPtr m_parameterBuffers[3]{ nullptr, nullptr, nullptr };
		/// The textures of m_textureParameters, in the same order: every draw with another material binds them.
		std::vector<TexturePtr> m_textureParamTextures;

		/// Data-driven terrain foliage definitions (serialized via the MFOL chunk, v0.6+).
		std::vector<MaterialFoliageEntry> m_foliage;

		/// Surface type of this material and per-splat-layer surface types for terrain
		/// splatting materials (serialized via the MSRF chunk, v0.7+).
		uint32 m_surfaceTypeId = 0;
		std::array<uint32, 4> m_layerSurfaceTypeIds{};

		/// Per-splat-layer shader parameter bindings and the name of the height blend hardness
		/// parameter (serialized via the MBND chunk, v0.8+). Names only, never values.
		std::array<MaterialLayerBinding, MaterialLayerBindingCount> m_layerBindings{};
		String m_layerBlendSharpnessParam;
	};

	typedef std::shared_ptr<MaterialInterface> MaterialPtr;
}
