// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "material.h"
#include "material_compiler.h"
#include "graphics/global_shader_parameters.h"
#include "graphics/graphics_device.h"
#include "graphics/shader_compiler.h"
#include "graphics/shader_platform.h"
#include "graphics/texture_mgr.h"
#include "log/default_log_levels.h"
#include "water_waves.h"

namespace mmo
{
	namespace
	{
		Material::MissingShaderHandler s_missingShaderHandler;

		constexpr std::string_view VertexShaderVariantNames[] = { "Default vertex", "SkinnedLow vertex", "SkinnedMedium vertex", "SkinnedHigh vertex", "UI vertex", "Instanced vertex" };
		constexpr std::string_view PixelShaderVariantNames[] = { "Forward pixel", "GBuffer pixel", "ShadowMap pixel", "UI pixel" };

		/// Whether compiled pixel shader code declares one of the engine's reserved textures. The compiler
		/// only declares it for graphs that sample it, and the compiled code keeps the name in its resource
		/// table, so no material has to be saved again to carry this as a flag of its own.
		bool DeclaresTexture(const std::span<const uint8> code, const std::string_view name)
		{
			return std::search(code.begin(), code.end(), name.begin(), name.end(),
				[](const uint8 byte, const char character) { return byte == static_cast<uint8>(character); }) != code.end();
		}
	}

	Material::Material(const std::string_view name)
		: m_name(name)
	{
	}

	void Material::SetMissingShaderHandler(MissingShaderHandler handler)
	{
		s_missingShaderHandler = std::move(handler);
	}

	void Material::ReportMissingVertexShader(const VertexShaderType type)
	{
		const auto index = static_cast<uint32>(type);
		ReportMissingShader(1u << index, index < std::size(VertexShaderVariantNames) ? VertexShaderVariantNames[index] : "unknown vertex",
			index < std::size(m_vertexShaderCode) && !m_vertexShaderCode[index].empty());
	}

	void Material::ReportMissingPixelShader(const PixelShaderType type)
	{
		const auto index = static_cast<uint32>(type);
		ReportMissingShader(1u << (8 + index), index < std::size(PixelShaderVariantNames) ? PixelShaderVariantNames[index] : "unknown pixel",
			index < std::size(m_pixelShaderCode) && !m_pixelShaderCode[index].empty());
	}

	void Material::ReportMissingShader(const uint32 bit, const std::string_view variant, const bool hasCode)
	{
		if ((m_reportedMissingShaders & bit) != 0)
		{
			return;
		}

		m_reportedMissingShaders |= bit;
		if (hasCode)
		{
			// The data is there but the device could not create the shader: not broken game data, so
			// the missing shader handler (release clients abort there) is not the right reaction.
			ELOG("Material " << m_name << ": the device rejected its " << variant << " shader; nothing is drawn with it");
			return;
		}

		if (s_missingShaderHandler)
		{
			s_missingShaderHandler(m_name, variant);
			return;
		}

		WLOG("Material " << m_name << " has no " << variant << " shader for this platform; nothing is drawn with it");
	}

	void Material::ClearTextures()
	{
		m_textures.clear();
		m_textureFiles.clear();
		m_texturesChanged = true;
	}

	void Material::AddTexture(std::string_view texture)
	{
		m_textureFiles.emplace_back(texture);
		m_texturesChanged = true;
	}

	void Material::SetVertexShaderCode(VertexShaderType vertexShaderType, std::span<uint8> code)
	{
		const uint32_t idx = static_cast<uint32_t>(vertexShaderType);
		m_vertexShaderCode[idx].assign(code.begin(), code.end());
		m_vertexShaderChanged = true;
		// Mirror into the per-platform map so Export() can find the bytecode.
		m_allVertexShaderCodes[std::string(shader_platform::GetCurrentPlatform())][idx].assign(code.begin(), code.end());
	}

	void Material::SetPixelShaderCode(PixelShaderType shaderType, std::span<uint8> code)
	{
		const uint32_t idx = static_cast<uint32_t>(shaderType);
		m_pixelShaderCode[idx].assign(code.begin(), code.end());
		m_pixelShaderChanged[idx] = true;
		if (shaderType == PixelShaderType::Forward)
		{
			m_samplesSceneColor = DeclaresTexture(m_pixelShaderCode[idx], kSceneColorTextureName);
			m_samplesWaterWaves = DeclaresTexture(m_pixelShaderCode[idx], kWaterWavesTextureName);
		}
		// Mirror into the per-platform map so Export() can find the bytecode.
		m_allPixelShaderCodes[std::string(shader_platform::GetCurrentPlatform())][idx].assign(code.begin(), code.end());
	}

	void Material::SetVertexShaderCode(std::string_view platform, VertexShaderType shaderType, std::span<uint8> code)
	{
		const uint32_t idx = static_cast<uint32_t>(shaderType);
		m_allVertexShaderCodes[std::string(platform)][idx].assign(code.begin(), code.end());
		// If this is the running platform, also refresh the runtime flat array for Update().
		if (platform == shader_platform::GetCurrentPlatform())
		{
			m_vertexShaderCode[idx].assign(code.begin(), code.end());
			m_vertexShaderChanged = true;
		}
	}

	void Material::SetPixelShaderCode(std::string_view platform, PixelShaderType shaderType, std::span<uint8> code)
	{
		const uint32_t idx = static_cast<uint32_t>(shaderType);
		m_allPixelShaderCodes[std::string(platform)][idx].assign(code.begin(), code.end());
		if (platform == shader_platform::GetCurrentPlatform())
		{
			m_pixelShaderCode[idx].assign(code.begin(), code.end());
			m_pixelShaderChanged[idx] = true;
			if (shaderType == PixelShaderType::Forward)
			{
				m_samplesSceneColor = DeclaresTexture(m_pixelShaderCode[idx], kSceneColorTextureName);
				m_samplesWaterWaves = DeclaresTexture(m_pixelShaderCode[idx], kWaterWavesTextureName);
			}
		}
	}

	std::span<uint8 const> Material::GetVertexShaderCode(std::string_view platform, VertexShaderType type) const
	{
		const auto it = m_allVertexShaderCodes.find(std::string(platform));
		if (it != m_allVertexShaderCodes.end())
		{
			return { it->second[static_cast<uint32_t>(type)] };
		}
		return {};
	}

	std::span<uint8 const> Material::GetPixelShaderCode(std::string_view platform, PixelShaderType type) const
	{
		const auto it = m_allPixelShaderCodes.find(std::string(platform));
		if (it != m_allPixelShaderCodes.end())
		{
			return { it->second[static_cast<uint32_t>(type)] };
		}
		return {};
	}

	ConstantBufferPtr Material::GetParameterBuffer(MaterialParameterType type, GraphicsDevice& device)
	{
		if (m_bufferLayoutDirty[0])
		{
			m_parameterBuffers[0].reset();

			if (!m_scalarParameters.empty())
			{
				std::vector<float> initialData;
				for (auto& param : m_scalarParameters)
				{
					initialData.push_back(param.value);
				}

				m_parameterBuffers[0] = device.CreateConstantBuffer(sizeof(float) * m_scalarParameters.size(), initialData.data());
			}
			
			m_bufferLayoutDirty[0] = false;
			m_bufferDataDirty[0] = false;
		}

		if (m_bufferDataDirty[0])
		{
			std::vector<float> initialData;
			for (auto& param : m_scalarParameters)
			{
				initialData.push_back(param.value);
			}
			m_parameterBuffers[0]->Update(initialData.data());
			m_bufferDataDirty[0] = false;
		}

		if (m_bufferLayoutDirty[1])
		{
			m_parameterBuffers[1].reset();

			if (!m_vectorParameters.empty())
			{
				std::vector<Vector4> initialData;
				for (auto& param : m_vectorParameters)
				{
					initialData.push_back(param.value);
				}

				m_parameterBuffers[1] = device.CreateConstantBuffer(sizeof(Vector4) * m_vectorParameters.size(), initialData.data());
			}

			m_bufferLayoutDirty[1] = false;
			m_bufferDataDirty[1] = false;
		}

		if (m_bufferDataDirty[1])
		{
			std::vector<Vector4> initialData;
			for (auto& param : m_vectorParameters)
			{
				initialData.push_back(param.value);
			}
			m_parameterBuffers[1]->Update(initialData.data());
			m_bufferDataDirty[1] = false;
		}

		return m_parameterBuffers[(uint8)type];
	}

	void Material::ClearParameters()
	{
		m_scalarParameters.clear();
		m_vectorParameters.clear();
		m_textureParameters.clear();
		m_textureParamTextures.clear();
		++m_parameterRevision;
	}

	void Material::AddScalarParameter(std::string_view name, float defaultValue)
	{
		const auto it = std::find_if(m_scalarParameters.begin(), m_scalarParameters.end(), [&name](const ScalarParameterValue& value) { return value.name == name; });
		if (it != m_scalarParameters.end())
		{
			return;
		}

		m_scalarParameters.emplace_back(String(name), defaultValue);
		m_bufferLayoutDirty[(uint8)MaterialParameterType::Scalar] = true;
		++m_parameterRevision;
	}

	void Material::SetScalarParameter(std::string_view name, float value)
	{
		const auto it = std::find_if(m_scalarParameters.begin(), m_scalarParameters.end(), [&name](const ScalarParameterValue& value) { return value.name == name; });
		if (it == m_scalarParameters.end())
		{
			return;
		}

		if (it->value != value)
		{
			m_bufferDataDirty[(uint8)MaterialParameterType::Scalar] = true;
			it->value = value;
		}
	}

	bool Material::GetScalarParameter(std::string_view name, float& out_value)
	{
		const auto it = std::find_if(m_scalarParameters.begin(), m_scalarParameters.end(), [&name](const ScalarParameterValue& value) { return value.name == name; });
		if (it == m_scalarParameters.end())
		{
			return false;
		}

		out_value = it->value;
		return true;
	}

	void Material::AddVectorParameter(std::string_view name, const Vector4& defaultValue)
	{
		const auto it = std::find_if(m_vectorParameters.begin(), m_vectorParameters.end(), [&name](const VectorParameterValue& value) { return value.name == name; });
		if (it != m_vectorParameters.end())
		{
			return;
		}

		m_vectorParameters.emplace_back(String(name), defaultValue);
		m_bufferLayoutDirty[(uint8)MaterialParameterType::Vector] = true;
		++m_parameterRevision;
	}

	void Material::SetVectorParameter(std::string_view name, const Vector4& value)
	{
		const auto it = std::find_if(m_vectorParameters.begin(), m_vectorParameters.end(), [&name](const VectorParameterValue& value) { return value.name == name; });
		if (it == m_vectorParameters.end())
		{
			return;
		}

		if (it->value != value)
		{
			m_bufferDataDirty[(uint8)MaterialParameterType::Vector] = true;
			it->value = value;
		}
	}

	bool Material::GetVectorParameter(std::string_view name, Vector4& out_value)
	{
		const auto it = std::find_if(m_vectorParameters.begin(), m_vectorParameters.end(), [&name](const auto& value) { return value.name == name; });
		if (it == m_vectorParameters.end())
		{
			return false;
		}

		out_value = it->value;
		return true;
	}

	void Material::AddTextureParameter(std::string_view name, const String& defaultValue)
	{
		const auto it = std::find_if(m_textureParameters.begin(), m_textureParameters.end(), [&name](const TextureParameterValue& value) { return value.name == name; });
		if (it != m_textureParameters.end())
		{
			return;
		}

		m_textureParamTextures.push_back(TextureManager::Get().CreateOrRetrieve(defaultValue));
		m_textureParameters.emplace_back(String(name), defaultValue);

		m_bufferLayoutDirty[(uint8)MaterialParameterType::Texture] = true;
		++m_parameterRevision;
	}

	void Material::SetTextureParameter(std::string_view name, const String& value)
	{
		const auto it = std::find_if(m_textureParameters.begin(), m_textureParameters.end(), [&name](const TextureParameterValue& value) { return value.name == name; });
		if (it == m_textureParameters.end())
		{
			return;
		}

		if (it->texture != value)
		{
			m_bufferDataDirty[(uint8)MaterialParameterType::Texture] = true;
			it->texture = value;
			m_textureParamTextures[std::distance(m_textureParameters.begin(), it)] = TextureManager::Get().CreateOrRetrieve(value);
		}
	}

	void Material::SetTextureParameter(std::string_view name, const TexturePtr& value)
	{
		const auto it = std::find_if(m_textureParameters.begin(), m_textureParameters.end(), [&name](const TextureParameterValue& value) { return value.name == name; });
		if (it == m_textureParameters.end())
		{
			return;
		}

		TexturePtr& texture = m_textureParamTextures[std::distance(m_textureParameters.begin(), it)];
		if (texture != value)
		{
			m_bufferDataDirty[(uint8)MaterialParameterType::Texture] = true;
			texture = value;
		}
	}

	bool Material::GetTextureParameter(std::string_view name, String& out_value)
	{
		const auto it = std::find_if(m_textureParameters.begin(), m_textureParameters.end(), [&name](const auto& value) { return value.name == name; });
		if (it == m_textureParameters.end())
		{
			return false;
		}

		out_value = it->texture;
		return true;
	}

	std::shared_ptr<Material> Material::AsShared()
	{
		return std::static_pointer_cast<Material>(shared_from_this());
	}

	void Material::Update()
	{
		if (m_texturesChanged)
		{
			m_textures.reserve(m_textureFiles.size());
			for (const auto& textureFile : m_textureFiles)
			{
				auto texture = TextureManager::Get().CreateOrRetrieve(textureFile);
				if (!texture)
				{
					ELOG("Unable to load texture " << textureFile << " (referenced by Material '" << m_name << "')");
					texture = TextureManager::Get().CreateOrRetrieve("Textures/Engine/DefaultGrid/T_Default_Material_Grid_M.htex");
				}

				// Still add nullptr - texture won't be rendered
				m_textures.emplace_back(texture);
			}

			m_texturesChanged = false;
		}

		if (m_vertexShaderChanged)
		{
			uint32 index = 0;
			for (const auto& code : m_vertexShaderCode)
			{
				if (!code.empty())
				{
					m_vertexShader[index] = GraphicsDevice::Get().CreateShader(ShaderType::VertexShader, code.data(), code.size());
				}
				else
				{
					m_vertexShader[index].reset();
				}

				index++;
			}

			m_vertexShaderChanged = false;
		}

		for (uint32 i = 0; i < 4; ++i)
		{
			if (m_pixelShaderChanged[i])
			{
				if (!m_pixelShaderCode[i].empty())
				{
					m_pixelShader[i] = GraphicsDevice::Get().CreateShader(ShaderType::PixelShader, m_pixelShaderCode[i].data(), m_pixelShaderCode[i].size());
				}
				else
				{
					m_pixelShader[i].reset();
				}

				m_pixelShaderChanged[i] = false;
			}
		}
	}

	bool Material::Compile(MaterialCompiler& compiler, ShaderCompiler& shaderCompiler)
	{
		compiler.Compile(*this, shaderCompiler);

		// Compile vertex shader
		for (uint32 i = 0; i < 6; ++i)
		{
			ShaderCompileResult vertexOutput;
			ShaderCompileInput vertexInput{ compiler.GetVertexShaderCode(), ShaderType::VertexShader };
			shaderCompiler.Compile(vertexInput, vertexOutput);
			if (vertexOutput.succeeded)
			{
				SetVertexShaderCode(static_cast<VertexShaderType>(i), { vertexOutput.code.data });
				m_vertexShader[i] = std::move(GraphicsDevice::Get().CreateShader(ShaderType::VertexShader, vertexOutput.code.data.data(), vertexOutput.code.data.size()));
			}
			else
			{
				ELOG("Error compiling vertex shader: " << vertexOutput.errorMessage);
				return false;
			}
		}

		// Compile pixel shader (forward rendering)
		ShaderCompileResult pixelOutput;
		ShaderCompileInput pixelInput { compiler.GetPixelShaderCode(PixelShaderType::Forward), ShaderType::PixelShader };
		shaderCompiler.Compile(pixelInput, pixelOutput);
		if (pixelOutput.succeeded)
		{
			SetPixelShaderCode(PixelShaderType::Forward, { pixelOutput.code.data });
			m_pixelShader[static_cast<uint32_t>(PixelShaderType::Forward)] = std::move(GraphicsDevice::Get().CreateShader(ShaderType::PixelShader, pixelOutput.code.data.data(), pixelOutput.code.data.size()));
		}
		else
		{
			ELOG("Error compiling pixel shader: " << pixelOutput.errorMessage);
			return false;
		}
		
		return true;
	}

	void Material::Apply(GraphicsDevice& device, MaterialDomain domain, PixelShaderType pixelShaderType)
	{
		// TODO: Determine what vertex shader type we need to bind based on the rendering context or from outside
		// Apply

		switch (domain)
		{
		case MaterialDomain::UserInterface:
			pixelShaderType = PixelShaderType::UI;	// Force UI pixel shader type for UI domain
			if (m_vertexShader[static_cast<uint32>(VertexShaderType::UI)])
			{
				m_vertexShader[static_cast<uint32>(VertexShaderType::UI)]->Set();
			}
			else
			{
				ReportMissingVertexShader(VertexShaderType::UI);
			}
			if (m_pixelShader[static_cast<uint32_t>(pixelShaderType)])
			{
				m_pixelShader[static_cast<uint32_t>(pixelShaderType)]->Set();
			}
			else
			{
				ReportMissingPixelShader(pixelShaderType);
			}
			break;
		default:
			if (m_vertexShader[0])
			{
				m_vertexShader[0]->Set();
			}
			else
			{
				ReportMissingVertexShader(VertexShaderType::Default);
			}

			// Opaque/unlit casters don't need a pixel shader to write shadow depth; binding none lets
			// the GPU use its faster depth-only path. Masked materials still need the alpha-test shader
			// to clip cut-out geometry, and other passes always bind their real shader.
			if (pixelShaderType == PixelShaderType::ShadowMap && !device.IsDepthPrepassActive()
				&& (m_type != MaterialType::Masked || !device.AreAlphaTestedShadowsEnabled())
				&& device.SupportsNullPixelShaderForShadows())
			{
				device.BindNullPixelShader();
			}
			else
			{
				if (m_pixelShader[static_cast<uint32_t>(pixelShaderType)])
				{
					m_pixelShader[static_cast<uint32_t>(pixelShaderType)]->Set();
				}
				else
				{
					ReportMissingPixelShader(pixelShaderType);
				}
			}
			break;
		}

		BindTextures(device);
		
		// Bind texture parameter textures
		uint32 shaderSlot = m_textures.size();
		ASSERT(m_textureParamTextures.size() == m_textureParameters.size());
		for (const TexturePtr& texture : m_textureParamTextures)
		{
			device.BindTexture(texture, ShaderType::PixelShader, shaderSlot++);
		}

		if (pixelShaderType == PixelShaderType::Forward && SamplesWaterWaves())
		{
			water_waves::NotifyDrawn();
		}

		if (pixelShaderType != PixelShaderType::ShadowMap)
		{
			// Only set depth state for non-UI domains to avoid interfering with 3D rendering
			if (domain != MaterialDomain::UserInterface)
			{
				if (pixelShaderType == PixelShaderType::GBuffer && device.IsGBufferDepthPrepass())
				{
					// A depth pre-pass has already written the front-most depth. Test LessEqual, so the
					// hardware early-Z rejects occluded pixels before this (expensive, 4-target) shader
					// runs — eliminating overdraw shading. Depth writes stay on: renderables kept out of
					// the pre-pass (see Renderable::IsExcludedFromDepthPrepass) still need their depth.
					device.SetDepthEnabled(true);
					device.SetDepthTestComparison(DepthTestMethod::LessEqual);
					device.SetDepthWriteEnabled(m_depthWrite);
				}
				else
				{
					device.SetDepthEnabled(m_depthTest);
					device.SetDepthTestComparison(m_depthTest ? DepthTestMethod::Less : DepthTestMethod::Always);
					// A forward surface that samples the scene colour copy (water) writes depth whatever its
					// setting: what is behind it is painted over by its own pixels anyway, and the depth
					// hides translucent effects under it that would otherwise be drawn on top unfogged.
					device.SetDepthWriteEnabled(m_depthWrite || (pixelShaderType == PixelShaderType::Forward && SamplesSceneColor()));
				}
			}
		}
		else
		{
			device.SetDepthEnabled(true);
			device.SetDepthWriteEnabled(true);
			device.SetDepthTestComparison(DepthTestMethod::LessEqual);
		}

		// G-Buffer pass must always use opaque blending - the G-Buffer stores material
		// properties (normals, roughness, depth) that are meaningless when alpha-blended.
		// Opacity masking is handled by shader discard.
		if (pixelShaderType == PixelShaderType::GBuffer || pixelShaderType == PixelShaderType::ShadowMap)
		{
			device.SetBlendMode(BlendMode::Opaque);
		}
		else if (m_type == MaterialType::Translucent || m_type == MaterialType::UserInterface)
		{
			device.SetBlendMode(BlendMode::Alpha);
		}
		else
		{
			device.SetBlendMode(BlendMode::Opaque);
		}

		if (m_twoSided /*|| pixelShaderType == PixelShaderType::ShadowMap*/)
		{
			device.SetFaceCullMode(FaceCullMode::None);
		}
		else
		{
			device.SetFaceCullMode(FaceCullMode::Back);
		}

		device.SetFillMode(m_wireframe ? FillMode::Wireframe : FillMode::Solid);
	}

	void Material::BindTextures(GraphicsDevice& device)
	{
		int shaderSlot = 0;
		for (const auto& texture : m_textures)
		{
			device.BindTexture(texture, ShaderType::PixelShader, shaderSlot++);
		}
	}
}
