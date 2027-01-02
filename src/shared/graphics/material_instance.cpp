// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "material_instance.h"
#include "graphics/graphics_device.h"
#include "graphics/texture_mgr.h"
#include "log/default_log_levels.h"
#include "water_waves.h"
#include "global_shader_parameters.h"

namespace mmo
{
	MaterialInstance::MaterialInstance(const std::string_view name, MaterialPtr parent)
		: m_name(name)
		, m_parent(nullptr)
	{
		ASSERT(parent);
		SetParent(parent);
	}

	void MaterialInstance::SetParent(MaterialPtr parent)
	{
		ASSERT(parent);

		// Parent must be valid
		if (!parent)
		{
			return;
		}

		// Anything new at all?
		if (m_parent == parent)
		{
			return;
		}

		// Can't set ourself as parent
		if (parent.get() == this)
		{
			return;
		}

		// TODO: We also need to prevent a parent loop. A material instance parent could be a material instance as well, whose parent could again be us.

		const bool hadParent = m_parent != nullptr;

		// Update parent
		m_parent = parent;

		// Make sure the parent is itself current before copying its list, or this instance
		// inherits a stale one and records the new revision against it.
		m_parent->SyncParametersIfStale();

		// Take parent parameter default values
		m_scalarParameters.clear();
		m_scalarParameters.reserve(m_parent->GetScalarParameters().size());
		m_vectorParameters.clear();
		m_vectorParameters.reserve(m_parent->GetVectorParameters().size());
		m_textureParameters.clear();
		m_textureParameters.reserve(m_parent->GetTextureParameters().size());
		m_textureParamTextures.clear();

		for (auto& param : m_parent->GetScalarParameters())
		{
			m_scalarParameters.push_back(param);
			m_bufferDataDirty[0] = true;
			m_bufferLayoutDirty[0] = true;
		}
		for (auto& param : m_parent->GetVectorParameters())
		{
			m_vectorParameters.push_back(param);
			m_bufferDataDirty[1] = true;
			m_bufferLayoutDirty[1] = true;
		}
		for (auto& param : m_parent->GetTextureParameters())
		{
			m_textureParameters.push_back(param);
			m_textureParamTextures.push_back(TextureManager::Get().CreateOrRetrieve(param.texture));
			m_bufferDataDirty[2] = true;
			m_bufferLayoutDirty[2] = true;
		}

		m_syncedParameterRevision = m_parent->GetParameterRevision();

		// Refresh base values from parent material if this is the first reference to a parent material
		if (!hadParent)
		{
			DerivePropertiesFromParent();
		}
	}

	std::shared_ptr<MaterialInstance> MaterialInstance::AsShared()
	{
		return std::static_pointer_cast<MaterialInstance>(shared_from_this());
	}

	void MaterialInstance::RefreshParametersFromBase()
	{
		MaterialPtr baseMaterial = GetBaseMaterial();
		if (!baseMaterial)
		{
			return;
		}

		// Iterate through base material parameters
		auto scalarParamsCopy = m_scalarParameters;
		m_scalarParameters.clear();

		for (auto& param : m_parent->GetScalarParameters())
		{
			m_scalarParameters.push_back(param);
			if (auto it = std::find_if(scalarParamsCopy.begin(), scalarParamsCopy.end(), [&param](const ScalarParameterValue& value) { return value.name == param.name; }); it != scalarParamsCopy.end())
			{
				m_scalarParameters.back().value = it->value;
			}
		}

		auto vectorParamsCopy = m_vectorParameters;
		m_vectorParameters.clear();

		for (auto& param : m_parent->GetVectorParameters())
		{
			m_vectorParameters.push_back(param);
			if (auto it = std::find_if(vectorParamsCopy.begin(), vectorParamsCopy.end(), [&param](const VectorParameterValue& value) { return value.name == param.name; }); it != vectorParamsCopy.end())
			{
				m_vectorParameters.back().value = it->value;
			}
		}

		auto textureParamsCopy = m_textureParameters;
		m_textureParameters.clear();
		m_textureParamTextures.clear();

		for (auto& param : m_parent->GetTextureParameters())
		{
			m_textureParameters.push_back(param);
			if (auto it = std::find_if(textureParamsCopy.begin(), textureParamsCopy.end(), [&param](const TextureParameterValue& value) { return value.name == param.name; }); it != textureParamsCopy.end())
			{
				m_textureParameters.back().texture = it->texture;
			}

			m_textureParamTextures.push_back(TextureManager::Get().CreateOrRetrieve(m_textureParameters.back().texture));
		}
	}

	void MaterialInstance::DerivePropertiesFromParent()
	{
		m_type = m_parent->GetType();
		m_receiveShadows = m_parent->IsReceivingShadows();
		m_castShadows = m_parent->IsCastingShadows();
		m_twoSided = m_parent->IsTwoSided();
		m_depthTest = m_parent->IsDepthTestEnabled();
		m_depthWrite = m_parent->IsDepthWriteEnabled();
		m_wireframe = m_parent->IsWireframe();
	}

	void MaterialInstance::Update()
	{
		m_parent->Update();
	}

	void MaterialInstance::Apply(GraphicsDevice& device, MaterialDomain domain, PixelShaderType pixelShaderType)
	{
		// The parent may have been recompiled with a different parameter list since this
		// instance copied it - saving a material in the editor does exactly that. The shader
		// binds textures by list position, so binding the old list against the new shader puts
		// every resource past the first change into the wrong register.
		SyncParametersIfStale();

		switch (domain)
		{
		case MaterialDomain::UserInterface:
			pixelShaderType = PixelShaderType::UI; // UI always uses the UI pixel shader
			if (m_parent->GetVertexShader(VertexShaderType::UI))
			{
				m_parent->GetVertexShader(VertexShaderType::UI)->Set();
			}
			else
			{
				GetBaseMaterial()->ReportMissingVertexShader(VertexShaderType::UI);
			}
			if (m_parent->GetPixelShader(pixelShaderType))
			{
				m_parent->GetPixelShader(pixelShaderType)->Set();
			}
			else
			{
				GetBaseMaterial()->ReportMissingPixelShader(pixelShaderType);
			}
			break;
		default:
			if (m_parent->GetVertexShader(VertexShaderType::Default))
			{
				m_parent->GetVertexShader(VertexShaderType::Default)->Set();
			}
			else
			{
				GetBaseMaterial()->ReportMissingVertexShader(VertexShaderType::Default);
			}

			// Opaque/unlit casters don't need a pixel shader to write shadow depth; binding none lets
			// the GPU use its faster depth-only path. Masked materials still need the alpha-test shader.
			if (pixelShaderType == PixelShaderType::ShadowMap && !device.IsDepthPrepassActive()
				&& (m_type != MaterialType::Masked || !device.AreAlphaTestedShadowsEnabled())
				&& device.SupportsNullPixelShaderForShadows())
			{
				device.BindNullPixelShader();
			}
			else
			{
				if (m_parent->GetPixelShader(pixelShaderType))
				{
					m_parent->GetPixelShader(pixelShaderType)->Set();
				}
				else
				{
					GetBaseMaterial()->ReportMissingPixelShader(pixelShaderType);
				}
			}
			break;
		}

		// Bind base material static textures
		auto baseMaterial = GetBaseMaterial();

		baseMaterial->BindTextures(device);
		// Bind texture parameter override textures
		uint32 shaderSlot = baseMaterial->GetTextureFiles().size();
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
			if (pixelShaderType == PixelShaderType::GBuffer && device.IsGBufferDepthPrepass())
			{
				// A depth pre-pass already wrote the front-most depth. Test LessEqual so occluded
				// pixels are early-Z rejected before this shader runs; keep depth writes for the
				// renderables the pre-pass skipped (Renderable::IsExcludedFromDepthPrepass).
				// (Must match Material::Apply, or instanced renderables like terrain — which use a
				// MaterialInstance — would test Less against the equal pre-pass depth and vanish.)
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

	ConstantBufferPtr MaterialInstance::GetParameterBuffer(MaterialParameterType type, GraphicsDevice& device)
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

	void MaterialInstance::ClearParameters()
	{
		m_scalarParameters.clear();
		m_vectorParameters.clear();
		m_textureParameters.clear();
		m_textureParamTextures.clear();
	}

	void MaterialInstance::AddScalarParameter(std::string_view name, float defaultValue)
	{
	}

	void MaterialInstance::SetScalarParameter(std::string_view name, float value)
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

	bool MaterialInstance::GetScalarParameter(std::string_view name, float& out_value)
	{
		const auto it = std::find_if(m_scalarParameters.begin(), m_scalarParameters.end(), [&name](const ScalarParameterValue& value) { return value.name == name; });
		if (it == m_scalarParameters.end())
		{
			return false;
		}

		out_value = it->value;
		return true;
	}

	void MaterialInstance::AddVectorParameter(std::string_view name, const Vector4& defaultValue)
	{
	}

	void MaterialInstance::SetVectorParameter(std::string_view name, const Vector4& value)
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

	bool MaterialInstance::GetVectorParameter(std::string_view name, Vector4& out_value)
	{
		const auto it = std::find_if(m_vectorParameters.begin(), m_vectorParameters.end(), [&name](const VectorParameterValue& value) { return value.name == name; });
		if (it == m_vectorParameters.end())
		{
			return false;
		}

		out_value = it->value;
		return true;
	}

	void MaterialInstance::AddTextureParameter(std::string_view name, const String& defaultValue)
	{
	}

	void MaterialInstance::SetTextureParameter(std::string_view name, const String& value)
	{
		const auto it = std::find_if(m_textureParameters.begin(), m_textureParameters.end(), [&name](const auto& value) { return value.name == name; });
		if (it == m_textureParameters.end())
		{
			return;
		}

		it->texture = value;
		m_textureParamTextures[std::distance(m_textureParameters.begin(), it)] = TextureManager::Get().CreateOrRetrieve(value);
	}

	void MaterialInstance::SetTextureParameter(std::string_view name, const TexturePtr& value)
	{
		const auto it = std::find_if(m_textureParameters.begin(), m_textureParameters.end(), [&name](const auto& value) { return value.name == name; });
		if (it == m_textureParameters.end())
		{
			return;
		}

		m_textureParamTextures[std::distance(m_textureParameters.begin(), it)] = value;
	}

	bool MaterialInstance::GetTextureParameter(std::string_view name, String& out_value)
	{
		const auto it = std::find_if(m_textureParameters.begin(), m_textureParameters.end(), [&name](const TextureParameterValue& value) { return value.name == name; });
		if (it == m_textureParameters.end())
		{
			return false;
		}

		out_value = it->texture;
		return true;
	}
}
